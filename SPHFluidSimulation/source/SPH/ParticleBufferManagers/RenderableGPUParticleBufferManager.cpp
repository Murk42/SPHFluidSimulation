#include "pch.h"
#include "SPH/ParticleBufferManagers/RenderableGPUParticleBufferManager.h"
#include "SPH/OpenCL/OpenCLDebug.h"
#include "SPH/OpenCL/EventWaitArray.h"

namespace SPH
{
	static void WaitForAndClearFence(Graphics::OpenGL::Fence& fence)
	{
		auto fenceState = fence.BlockClient(2);
		switch (fenceState)
		{
		case Graphics::OpenGL::FenceReturnState::AlreadySignaled:
		case Graphics::OpenGL::FenceReturnState::ConditionSatisfied:
		case Graphics::OpenGL::FenceReturnState::FenceNotSet:
			break;
		case Graphics::OpenGL::FenceReturnState::TimeoutExpired:
			Debug::Logger::LogWarning("Client", "System simulation fence timeout");
			break;
		case Graphics::OpenGL::FenceReturnState::Error:
			Debug::Logger::LogFatal("Client", "System simulation fence error");
			break;

		}

		fence.Clear();
	}

	RenderableGPUParticleBufferManagerWithoutCLGLInterop::RenderableGPUParticleBufferManagerWithoutCLGLInterop(cl_context clContext, cl_device_id clDevice, cl_command_queue clCommandQueue)
		: clContext(clContext), clDevice(clDevice), clCommandQueue(clCommandQueue),
		currentBuffer(0), bufferCL(nullptr), particleSize(0), particleCount(0), bufferGL(0)
	{
	}
	RenderableGPUParticleBufferManagerWithoutCLGLInterop::~RenderableGPUParticleBufferManagerWithoutCLGLInterop()
	{
		Clear();
	}
	void RenderableGPUParticleBufferManagerWithoutCLGLInterop::Clear()
	{
		//The buffers' locks must not be destroyed with GPU work still pending on them
		FlushAllOperations();
		buffers.Clear();
		bufferGL.Release();

		if (bufferCL != nullptr)
		{
			CL_CALL(clReleaseMemObject(bufferCL));
			bufferCL = nullptr;
		}

		particleCount = 0;
		particleSize = 0;
		currentBuffer = 0;
	}
	void RenderableGPUParticleBufferManagerWithoutCLGLInterop::Advance()
	{
		currentBuffer = (currentBuffer + 1) % buffers.Count();
	}
	void RenderableGPUParticleBufferManagerWithoutCLGLInterop::Allocate(uintMem newParticleSize, uintMem newParticleCount, void* particles, uintMem newBufferCount)
	{
		Clear();

		if (newParticleSize * newParticleCount == 0)
			return;

		if (newBufferCount == 0)
		{
			Debug::Logger::LogFatal("SPH Library", "bufferCount is 0");
			return;
		}

		particleCount = newParticleCount;
		particleSize = newParticleSize;

		buffers = Array<ParticlesBuffer>(newBufferCount, clCommandQueue);

		CreateBuffers(particles);
	}
	uintMem RenderableGPUParticleBufferManagerWithoutCLGLInterop::GetBufferCount() const
	{
		return buffers.Count();
	}
	uintMem RenderableGPUParticleBufferManagerWithoutCLGLInterop::GetParticleCount() const
	{
		return particleCount;
	}
	uintMem RenderableGPUParticleBufferManagerWithoutCLGLInterop::GetParticleSize() const
	{
		return particleSize;
	}
	Graphics::OpenGL::GraphicsBuffer* RenderableGPUParticleBufferManagerWithoutCLGLInterop::GetGraphicsBuffer(uintMem index, uintMem& bufferOffset)
	{
		bufferOffset = 0;
		return &bufferGL;
	}
	ResourceLockGuard RenderableGPUParticleBufferManagerWithoutCLGLInterop::LockRead(void* signalEvent)
	{
		if (buffers.Empty())
			return ResourceLockGuard();

		return buffers[currentBuffer].LockRead((cl_event*)signalEvent, false);
	}
	ResourceLockGuard RenderableGPUParticleBufferManagerWithoutCLGLInterop::LockWrite(void* signalEvent)
	{
		if (buffers.Empty())
			return ResourceLockGuard();

		return buffers[currentBuffer].LockWrite((cl_event*)signalEvent, false);
	}
	ResourceLockGuard RenderableGPUParticleBufferManagerWithoutCLGLInterop::LockForRendering(void* signalEvent)
	{
		if (buffers.Empty())
			return ResourceLockGuard();

		return buffers[currentBuffer].LockForRendering(bufferGL, particleSize * particleCount);
	}
	void RenderableGPUParticleBufferManagerWithoutCLGLInterop::PrepareForRendering()
	{
		if (buffers.Empty())
			return;

		buffers[currentBuffer].PrepareForRendering(bufferGL, particleSize * particleCount);
	}
	void RenderableGPUParticleBufferManagerWithoutCLGLInterop::FlushAllOperations()
	{
		for (auto& buffer : buffers)
			buffer.Flush(bufferGL);
	}
	void RenderableGPUParticleBufferManagerWithoutCLGLInterop::CreateBuffers(void* particles)
	{
		cl_int ret{ };
		const uintMem bufferSize = particleSize * particleCount;

		Graphics::OpenGL::ImmutableMappedGraphicsBuffer newBufferGL;
		cl::Buffer newBufferCL;

		newBufferGL.Allocate(particles, bufferSize, Graphics::OpenGL::GraphicsBufferMapAccessFlags::Write, Graphics::OpenGL::GraphicsBufferMapType::Temporary);

		uintMem alignedBufferSize = bufferSize;
		if (buffers.Count() == 1)
		{
			newBufferCL = clCreateBuffer(clContext, CL_MEM_READ_WRITE | (particles == nullptr ? 0 : CL_MEM_COPY_HOST_PTR), bufferSize, particles, &ret);
			if (!CL_CHECK_RET_VALUE(ret))
				return;
		}
		else
		{
			uint baseAddressAlign = 0;
			ret = clGetDeviceInfo(clDevice, CL_DEVICE_MEM_BASE_ADDR_ALIGN, sizeof(uint), &baseAddressAlign, nullptr);
			if (!CL_CHECK_RET_VALUE(ret))
				return;

			//Round up to a multiple of subBufferAlign
			alignedBufferSize = (bufferSize + baseAddressAlign - 1) / baseAddressAlign * baseAddressAlign;

			newBufferCL = clCreateBuffer(clContext, CL_MEM_READ_WRITE, (buffers.Count() - 1) * alignedBufferSize + bufferSize, nullptr, &ret);
			if (!CL_CHECK_RET_VALUE(ret))
				return;

			//TODO lock here and make write async by using events
			if (particles != nullptr)
			{
				ret = clEnqueueWriteBuffer(clCommandQueue, newBufferCL(), CL_TRUE, 0, bufferSize, particles, 0, nullptr, nullptr);
				if (!CL_CHECK_RET_VALUE(ret))
					return;
			}
		}

		Array<ParticlesBuffer> newBuffers{ buffers.Count(), clCommandQueue };

		for (uintMem i = 0; i < newBuffers.Count(); ++i)
			newBuffers[i].CreateBuffer(newBufferCL(), alignedBufferSize * i, bufferSize, false);

		bufferGL = std::move(newBufferGL);
		bufferCL = newBufferCL();
		CL_CALL(clRetainMemObject(bufferCL)); // newBufferCL drops its own reference when it goes out of scope
		buffers = std::move(newBuffers);
	}

	RenderableGPUParticleBufferManagerWithoutCLGLInterop::ParticlesBuffer::ParticlesBuffer(cl_command_queue clCommandQueue)
		: lock(clCommandQueue), copyForRenderingFinishedEvent(nullptr), buffer(nullptr), copyRequiredForRendering(false)
	{
	}
	RenderableGPUParticleBufferManagerWithoutCLGLInterop::ParticlesBuffer::~ParticlesBuffer()
	{
		if (buffer != nullptr)
			CL_CALL(clReleaseMemObject(buffer));

		if (copyForRenderingFinishedEvent != nullptr)
			CL_CALL(clReleaseEvent(copyForRenderingFinishedEvent));
	}
	void RenderableGPUParticleBufferManagerWithoutCLGLInterop::ParticlesBuffer::CreateBuffer(cl_mem parentBuffer, uintMem offset, uintMem size, bool copyRequiredForRendering)
	{
		if (buffer != nullptr)
		{
			lock.WaitForReadToFinish();
			lock.WaitForWriteToFinish();

			CL_CALL(clReleaseMemObject(buffer));
			buffer = nullptr;
		}

		if (parentBuffer != nullptr)
		{
			cl_buffer_region region{
					.origin = offset,
					.size = size
			};
			CL_CHECK_RET(buffer = clCreateSubBuffer(parentBuffer, 0, CL_BUFFER_CREATE_TYPE_REGION, &region, &ret));

			this->copyRequiredForRendering = copyRequiredForRendering;
		}
	}
	ResourceLockGuard RenderableGPUParticleBufferManagerWithoutCLGLInterop::ParticlesBuffer::LockRead(cl_event* signalEvent, bool acquireGLBuffers)
	{
		if (acquireGLBuffers)
		{
			EventWaitArray<1> lockAcquiredEvent;
			lock.LockRead(lockAcquiredEvent);

			CL_CALL(clEnqueueAcquireGLObjects(lock.GetCommandQueue(), 1, &buffer, lockAcquiredEvent.Count(), lockAcquiredEvent.Ptr(), signalEvent), ResourceLockGuard());
			lockAcquiredEvent.Release();

			return ResourceLockGuard([](ArrayView<void*> waitEvents, void* userData) {
				EventWaitArray<1> objectsReleasedEvent;
				clEnqueueReleaseGLObjects(((ParticlesBuffer*)userData)->lock.GetCommandQueue(), 1, &((ParticlesBuffer*)userData)->buffer, waitEvents.Count(), (const cl_event*)waitEvents.Ptr(), objectsReleasedEvent);
				((ParticlesBuffer*)userData)->lock.UnlockRead(objectsReleasedEvent);
				}, buffer, this);
		}
		else
		{
			lock.LockRead(signalEvent);

			return ResourceLockGuard([](ArrayView<void*> waitEvents, void* userData) {
				((ParticlesBuffer*)userData)->lock.UnlockRead({ (cl_event*)waitEvents.Ptr(), waitEvents.Count() });
				}, buffer, this);
		}
	}
	ResourceLockGuard RenderableGPUParticleBufferManagerWithoutCLGLInterop::ParticlesBuffer::LockWrite(cl_event* signalEvent, bool acquireGLBuffers)
	{
		if (acquireGLBuffers)
		{
			EventWaitArray<1> lockAcquiredEvent;
			lock.LockWrite(lockAcquiredEvent);

			CL_CALL(clEnqueueAcquireGLObjects(lock.GetCommandQueue(), 1, &buffer, lockAcquiredEvent.Count(), lockAcquiredEvent.Ptr(), signalEvent), ResourceLockGuard());
			lockAcquiredEvent.Release();

			return ResourceLockGuard([](ArrayView<void*> waitEvents, void* userData) {
				EventWaitArray<1> objectsReleasedEvent;
				clEnqueueReleaseGLObjects(((ParticlesBuffer*)userData)->lock.GetCommandQueue(), 1, &((ParticlesBuffer*)userData)->buffer, waitEvents.Count(), (const cl_event*)waitEvents.Ptr(), objectsReleasedEvent);
				((ParticlesBuffer*)userData)->lock.UnlockWrite(objectsReleasedEvent);
				}, buffer, this);
		}
		else
		{
			lock.LockWrite((cl_event*)signalEvent);

			copyRequiredForRendering = true;

			return ResourceLockGuard([](ArrayView<void*> waitEvents, void* userData) {
				((ParticlesBuffer*)userData)->lock.UnlockWrite(ArrayView<cl_event>((cl_event*)waitEvents.Ptr(), waitEvents.Count()));
				}, buffer, this);
		}
	}
	ResourceLockGuard RenderableGPUParticleBufferManagerWithoutCLGLInterop::ParticlesBuffer::LockForRendering(Graphics::OpenGL::ImmutableMappedGraphicsBuffer& bufferGL, uintMem bufferSize)
	{
		PrepareForRendering(bufferGL, bufferSize);

		if (copyForRenderingFinishedEvent != nullptr)
		{
			CL_CHECK_RET_VALUE(clWaitForEvents(1, &copyForRenderingFinishedEvent));
			CL_CALL(clReleaseEvent(copyForRenderingFinishedEvent), { });
			copyForRenderingFinishedEvent = nullptr;

			bufferGL.UnmapBuffer();
		}

		//No locks are made because the rendering buffer is sperate from the simulation buffers. The lock is locked while copying data in PrepareForRendering
		return ResourceLockGuard(nullptr, (void*)0, this);
	}
	void RenderableGPUParticleBufferManagerWithoutCLGLInterop::ParticlesBuffer::PrepareForRendering(Graphics::OpenGL::ImmutableMappedGraphicsBuffer& bufferGL, uintMem bufferSize)
	{
		if (!copyRequiredForRendering || bufferSize == 0)
			return;

		cl::Event lockAcquiredEvent;
		void* map = bufferGL.MapBufferRange(0, bufferSize, Graphics::OpenGL::GraphicsBufferMapOptions::InvalidateBuffer);

		lock.LockRead(&lockAcquiredEvent());
		CL_CALL(clEnqueueReadBuffer(lock.GetCommandQueue(), buffer, CL_FALSE, 0, bufferSize, map, lockAcquiredEvent() == nullptr ? 0 : 1, lockAcquiredEvent() == nullptr ? nullptr : &lockAcquiredEvent(), &copyForRenderingFinishedEvent));
		lock.UnlockRead({ copyForRenderingFinishedEvent });

		copyRequiredForRendering = false;
	}
	void RenderableGPUParticleBufferManagerWithoutCLGLInterop::ParticlesBuffer::Flush(Graphics::OpenGL::ImmutableMappedGraphicsBuffer& bufferGL)
	{
		//A pending copy for rendering writes into the mapped GL buffer, so it must finish before the buffer is unmapped or freed
		if (copyForRenderingFinishedEvent != nullptr)
		{
			CL_CALL(clWaitForEvents(1, &copyForRenderingFinishedEvent));
			CL_CALL(clReleaseEvent(copyForRenderingFinishedEvent));
			copyForRenderingFinishedEvent = nullptr;

			bufferGL.UnmapBuffer();
		}

		lock.WaitForReadToFinish();
		lock.WaitForWriteToFinish();
	}
}