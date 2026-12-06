#include "pch.h"
#include "SPH/Core/SceneBlueprint.h"
#include "SPH/Core/ParticleBufferManager.h"
#include "SPH/SimulationEngines/SimulationEngineGPU.h"

#include "MeshProcessor.h"
#include "SPH/kernels/SPHFunctions.h"
#include "SPH/OpenCL/OpenCLDebug.h"
#include "SPH/OpenCL/PerformanceProfile.h"
#include "SPH/OpenCL/EventWaitArray.h"

//#define DEBUG_BUFFERS_GPU

namespace SPH
{
	struct OpenCLTriangle
	{
		Vec4f p1;
		Vec4f p2;
		Vec4f p3;
	};
	static Array<OpenCLTriangle> GetOpenCLTriangles(ArrayView<Graphics::BasicIndexedMesh::Triangle> tris)
	{
		Array<OpenCLTriangle> out(tris.Count());
		for (uintMem i = 0; i < tris.Count(); ++i)
		{
			out[i].p1 = Vec4f(tris[i].p1, 0.0f);
			out[i].p2 = Vec4f(tris[i].p2, 0.0f);
			out[i].p3 = Vec4f(tris[i].p3, 0.0f);
		}
		return out;
	}

	template<typename T>
	using TransformToKernelArgType = Conditional<
		std::is_pointer_v<T>,
		cl_mem,
		T
	>;

	template<typename Function>
	struct KernelArgSetter;

	template<typename ... Args>
	struct KernelArgSetter<void(*)(Args...)>
	{
		static void SetArgs(cl_kernel kernel, TransformToKernelArgType<Args> ... args)
		{
			Tuple<TransformToKernelArgType<Args>&...> ref{ args... };

			TypeGroup<TransformToKernelArgType<Args>...>::ForEach([&]<typename T, uintMem index>() -> bool
			{
				cl_int ret = clSetKernelArg(kernel, index, sizeof(T), &ref.GetValueByIndex<index>());
				if (ret != 0)
				{
					BLAZE_LOG_DEBUG("Error happened for argument at place {}", index + 1);
					PrintOpenCLError(ret); 
					return false;
				}
				return true;
			});
		}
	};

	//Finished events of every stage of every step of one update
	struct SimulationEngineGPU::QueuedProfilingData
	{
		struct StepEvents
		{
			cl::Event events[static_cast<uintMem>(MeasurementType::COUNT)];
		};

		Array<StepEvents> steps;

		void RecordEvent(MeasurementType type, cl_event event)
		{
			steps.Last().events[static_cast<uintMem>(type)] = cl::Event(event, true);
		}
	};

	SimulationEngineGPU::SimulationEngineGPU(cl_context clContext, cl_device_id clDevice, cl_command_queue clCommandQueue) :
		clContext(clContext), clDevice(clDevice), clCommandQueue(clCommandQueue), kernels(clContext, clDevice, clCommandQueue)
	{
		if (!CheckKernelFeatures())
			return;

		if (!CheckDeviceExtensions())
			return;

		if (!CheckCommandQueueProperties())
			return;
	}

	SimulationEngineGPU::~SimulationEngineGPU()
	{
		Clear();
	}

	void SimulationEngineGPU::Clear()
	{
		if (dynamicParticlesBufferManager != nullptr)
		{
			dynamicParticlesBufferManager->FlushAllOperations();
			dynamicParticlesBufferManager = nullptr;
		}

		if (staticParticlesBufferManager != nullptr)
		{
			staticParticlesBufferManager->FlushAllOperations();
			staticParticlesBufferManager = nullptr;
		}

		clFinish(clCommandQueue);

		if (dynamicParticlesHashMap != nullptr)
		{
			clReleaseMemObject(dynamicParticlesHashMap);
			dynamicParticlesHashMap = nullptr;
		}
		if (particleMapBuffer != nullptr)
		{
			clReleaseMemObject(particleMapBuffer);
			particleMapBuffer = nullptr;
		}
		if (staticParticlesHashMap != nullptr)
		{
			clReleaseMemObject(staticParticlesHashMap);
			staticParticlesHashMap = nullptr;
		}
		if (particleBehaviourParametersBuffer != nullptr)
		{
			clReleaseMemObject(particleBehaviourParametersBuffer);
			particleBehaviourParametersBuffer = nullptr;
		}
		if (triangles != nullptr)
		{
			clReleaseMemObject(triangles);
			triangles = nullptr;
		}
		if (triangleHashMap != nullptr)
		{
			clReleaseMemObject(triangleHashMap);
			triangleHashMap = nullptr;
		}
		if (triangleIndices != nullptr)
		{
			clReleaseMemObject(triangleIndices);
			triangleIndices = nullptr;
		}
		triangleHashMapSize = 0;
		triangleCount = 0;


		dynamicParticlesHashMapSize = 0;
		staticParticlesHashMapSize = 0;

		dynamicParticlesHashMapGroupSize = 0;

		reorderElapsedTime = 0.0f;
		reorderTimeInterval = FLT_MAX;

		simulationTime = 0;

		profiling = false;
		queuedProfilingData.Clear();
		profilingReports.Clear();

		initialized = false;
	}

	void SimulationEngineGPU::Initialize(SceneBlueprint& scene, ParticleBufferManager& dynamicParticlesBufferManager, ParticleBufferManager& staticParticlesBufferManager)
	{
		Clear();

		this->dynamicParticlesBufferManager = &dynamicParticlesBufferManager;
		this->staticParticlesBufferManager = &staticParticlesBufferManager;

		if (!InitializeParticleBehaviourParameters(scene)) 
			return;

		if (!InitializeStaticParticles(scene))
			return;

		if (!InitializeDynamicParticles(scene))
			return;

		if (!InitializeMesh(scene)) 
			return;

		initialized = true;
	}
	void SimulationEngineGPU::Update(float deltaTime, uint simulationStepCount)
	{
		if (!initialized)
		{
			Debug::Logger::LogWarning("Client", "Updating a uninitialized SPHSystem");
			return;
		}

		if (dynamicParticlesBufferManager->GetParticleCount() == 0)
			return;

		QueuedProfilingData* stepProfilingData = nullptr;

		if (profiling)
		{
			if (queuedProfilingData.ReservedCount() == queuedProfilingData.Count())
				ProcessSimulationStepProfilingData();
			queuedProfilingData.Push();
			stepProfilingData = &queuedProfilingData.Back();
		}

		cl::Event staticParticlesReadStartEvent;
		auto staticParticlesLockGuard = staticParticlesBufferManager->LockRead(&staticParticlesReadStartEvent());
		auto staticParticles = static_cast<cl_mem>(staticParticlesLockGuard.GetResource());
		

		cl::Event updateEndEvent;

		for (uint i = 0; i < simulationStepCount; ++i)
		{
			if (stepProfilingData) stepProfilingData->steps.AddBack();

			cl::Event readLockAcquiredEvent;
			auto inputParticlesLockGuard = dynamicParticlesBufferManager->LockRead(&readLockAcquiredEvent);
			cl_mem inputParticles = static_cast<cl_mem>(inputParticlesLockGuard.GetResource());
			
			dynamicParticlesBufferManager->Advance();

			cl::Event writeLockAcquiredEvent;
			auto outputParticlesLockGuard = dynamicParticlesBufferManager->LockWrite(&writeLockAcquiredEvent);
			cl_mem outputParticles = static_cast<cl_mem>(outputParticlesLockGuard.GetResource());


#ifdef DEBUG_BUFFERS_GPU
			DebugDynamicParticles(clCommandQueue, debugParticlesArray, inputParticles, dynamicParticlesHashMapSize, particleBehaviourParameters.maxInteractionDistance);
#endif

			cl::Event updatePressureFinishedEvent;
			EnqueueUpdateParticlesPressureKernel(inputParticles, outputParticles, staticParticles, EventWaitArray<3>{ readLockAcquiredEvent, writeLockAcquiredEvent, staticParticlesReadStartEvent  }, & updatePressureFinishedEvent());
			if (stepProfilingData) stepProfilingData->RecordEvent(MeasurementType::UpdatePressure, updatePressureFinishedEvent());

			cl::Event updateDynamicsFinishedEvent;
			EnqueueUpdateParticlesDynamicsKernel(inputParticles, outputParticles, staticParticles, deltaTime, { &updatePressureFinishedEvent(), 1 }, &updateDynamicsFinishedEvent());
			if (stepProfilingData) stepProfilingData->RecordEvent(MeasurementType::UpdateDynamics, updateDynamicsFinishedEvent());

			inputParticlesLockGuard.Unlock({ (void**)&updateDynamicsFinishedEvent(), 1 });

#ifdef DEBUG_BUFFERS_GPU
			DebugDynamicParticles(clCommandQueue, debugParticlesArray, outputParticles, dynamicParticlesHashMapSize, particleBehaviourParameters.maxInteractionDistance);
#endif

			cl::Event clearHashMapFinishedEvent;
			uint32 zeroPattern = 0;
			CL_CALL(clEnqueueFillBuffer(clCommandQueue, dynamicParticlesHashMap, &zeroPattern, sizeof(zeroPattern), 0, dynamicParticlesHashMapSize * sizeof(zeroPattern), 1, &updateDynamicsFinishedEvent(), &clearHashMapFinishedEvent()));
			if (stepProfilingData) stepProfilingData->RecordEvent(MeasurementType::ClearHashMap, clearHashMapFinishedEvent());

			cl::Event incrementHashMapEventFinished;
			kernels.EnqueueComputeDynamicParticlesHashAndPrepareHashMapKernel(dynamicParticlesHashMap, dynamicParticlesHashMapSize, outputParticles, dynamicParticlesBufferManager->GetParticleCount(), particleBehaviourParameters.maxInteractionDistance, { &clearHashMapFinishedEvent(), 1 }, &incrementHashMapEventFinished());
			if (stepProfilingData) stepProfilingData->RecordEvent(MeasurementType::ComputeHash, incrementHashMapEventFinished());

#ifdef DEBUG_BUFFERS_GPU
			CL_CALL(clFinish(clCommandQueue));
			CL_CALL(clEnqueueReadBuffer(clCommandQueue, dynamicParticlesHashMap, CL_TRUE, 0, sizeof(uint32) * debugHashMapArray.Count(), debugHashMapArray.Ptr(), 0, nullptr, nullptr));

			DebugDynamicParticles(clCommandQueue, debugParticlesArray, outputParticles, dynamicParticlesHashMapSize, particleBehaviourParameters.maxInteractionDistance);
#endif

			cl::Event partialSumFinishedEvent;
			kernels.EnqueueInclusiveScanKernels(dynamicParticlesHashMap, dynamicParticlesHashMapSize, dynamicParticlesHashMapGroupSize, { &incrementHashMapEventFinished(), 1 }, &partialSumFinishedEvent());
			if (stepProfilingData) stepProfilingData->RecordEvent(MeasurementType::PartialSum, partialSumFinishedEvent());

#ifdef DEBUG_BUFFERS_GPU
			CL_CALL(clFinish(clCommandQueue));
			CL_CALL(clEnqueueReadBuffer(clCommandQueue, dynamicParticlesHashMap, CL_TRUE, 0, sizeof(uint32) * debugHashMapArray.Count(), debugHashMapArray.Ptr(), 0, nullptr, nullptr));
#endif
			
			cl::Event computeParticleMapFinishedEvent;
			if (reorderElapsedTime > reorderTimeInterval)
			{
				reorderElapsedTime = fmod(reorderElapsedTime, reorderTimeInterval);

				dynamicParticlesBufferManager->Advance();

				cl::Event startIntermediateEvent;
				auto intermediateParticlesLockGuard = dynamicParticlesBufferManager->LockWrite(&startIntermediateEvent());
				auto intermediateParticles = (cl_mem)intermediateParticlesLockGuard.GetResource();
				
				EventWaitArray<2> computeParticleMapWaitEvents{ startIntermediateEvent, partialSumFinishedEvent };
				kernels.EnqueueReorderDynamicParticlesAndFinishHashMapKernel(particleMapBuffer, dynamicParticlesHashMap, outputParticles, intermediateParticles, dynamicParticlesBufferManager->GetParticleCount(), computeParticleMapWaitEvents, &computeParticleMapFinishedEvent());
				computeParticleMapWaitEvents.Release();

				outputParticlesLockGuard.Unlock({ (void**)&computeParticleMapFinishedEvent(), 1 });

				std::swap(intermediateParticles, outputParticles);
				std::swap(intermediateParticlesLockGuard, outputParticlesLockGuard);
			}
			else
			{
				kernels.EnqueueFillDynamicParticleMapAndFinishHashMapKernel(particleMapBuffer, dynamicParticlesHashMap, outputParticles, dynamicParticlesBufferManager->GetParticleCount(), { &partialSumFinishedEvent(), 1 }, &computeParticleMapFinishedEvent());
			}
			if (stepProfilingData) stepProfilingData->RecordEvent(MeasurementType::ComputeParticleMap, computeParticleMapFinishedEvent());

#ifdef DEBUG_BUFFERS_GPU
			DebugDynamicParticleHashAndParticleMap(clCommandQueue, debugParticlesArray, debugHashMapArray, debugParticleMapArray, outputParticles, dynamicParticlesHashMap, particleMapBuffer);
#endif
			outputParticlesLockGuard.Unlock({ (void**)&computeParticleMapFinishedEvent(), 1 });

			if (i == simulationStepCount - 1)
				updateEndEvent = std::move(computeParticleMapFinishedEvent);
			else
				computeParticleMapFinishedEvent = cl::Event();

			reorderElapsedTime += deltaTime;
		}

		//TODO make the unlock acquire the event
		staticParticlesLockGuard.Unlock({ (void**)&updateEndEvent, 1 });
		updateEndEvent = cl::Event();

		simulationTime += deltaTime * simulationStepCount;		
	}
	void SimulationEngineGPU::StartProfiling()
	{
		profiling = true;
		queuedProfilingData.ReserveExactly(dynamicParticlesBufferManager->GetBufferCount());
		profilingReports.Clear();
	}
	SimulationEngineGPU::ProfilingReport SimulationEngineGPU::GetSummarizedProfilingReport(bool waitForQueued)
	{
		if (!profiling)
			return { };

		if (waitForQueued)
		{
			while (!queuedProfilingData.Empty())
				ProcessSimulationStepProfilingData();
		}

		ProfilingReport report;

		for (auto& profilingReport : profilingReports)
		{
			for (uintMem i = 0; i < static_cast<uintMem>(MeasurementType::COUNT); ++i)
				report.stageTime[i] += profilingReport.stageTime[i];

			report.updateTime += profilingReport.updateTime;
			report.stepCount += profilingReport.stepCount;
			report.updateCount += profilingReport.updateCount;
		}

		profilingReports.Clear();
		queuedProfilingData.ReserveExactly(dynamicParticlesBufferManager->GetBufferCount());

		return report;
	}
	void SimulationEngineGPU::StopProfiling()
	{
		profiling = false;
		queuedProfilingData.Clear();
		profilingReports.Clear();
	}
	uintMem SimulationEngineGPU::GetProcessorsCount() const
	{
		auto value = cl::Device(clDevice).getInfo<CL_DEVICE_MAX_COMPUTE_UNITS>();
		return static_cast<uintMem>(value);
	}
	u8String SimulationEngineGPU::GetDeviceName() const
	{
		auto name = cl::Device(clDevice).getInfo<CL_DEVICE_NAME>();
		return u8String(name.data(), name.size());
	}
	bool SimulationEngineGPU::CheckKernelFeatures()
	{
		cl_int ret{ };
		uint deviceMajorVersion, deviceMinorVersion;
		GetDeviceVersion(clDevice, deviceMajorVersion, deviceMinorVersion);

		if (deviceMajorVersion < 2)
			Debug::Logger::LogError("Client", "Given OpenCL device OpenCL version is less than 2.0");

		if (deviceMajorVersion == 3)
		{
			uintMem size;
			ret = clGetDeviceInfo(clDevice, CL_DEVICE_OPENCL_C_FEATURES, 0, nullptr, &size);
			if (CL_CHECK_RET_VALUE(ret))
				return false;

			Array<cl_name_version> features{ size / sizeof(cl_name_version) };
			ret = clGetDeviceInfo(clDevice, CL_DEVICE_OPENCL_C_FEATURES, size, features.Ptr(), nullptr);
			if (CL_CHECK_RET_VALUE(ret))
				return false;

			String openCLCFeaturesString;
			for (auto& feature : features)
				openCLCFeaturesString += Format("{} ", StringView(feature.name, strnlen(feature.name, sizeof(feature.name))));
			BLAZE_LOG_INFO("Available OpenCL C features: {}", openCLCFeaturesString);

			Set<String> featuresSet;
			for (auto& feature : features)
				featuresSet.Insert(feature.name);

			//if (!featuresSet.Contains("__opencl_c_device_enqueue"))
			//	Debug::Logger::LogError("Client", "Given OpenCL device doesn't support the \"__opencl_c_device_enqueue\" OpenCL C feature");
		}
		return true;
	}

	bool SimulationEngineGPU::CheckDeviceExtensions()
	{
		if (!CheckExtensions(clDevice, { "cl_khr_global_int32_base_atomics" }))
		{
			Debug::Logger::LogError("Client", "Given OpenCL device doesn't support all needed extensions");
			return false;
		}

		if (Graphics::OpenGL::GraphicsContext_OpenGL::IsExtensionSupported("GL_ARB_cl_event"))
			Debug::Logger::LogInfo("Client", "GL_ARB_cl_event extension supported. The application implementation could be made better to use this extension. This is just informative");
		else
			Debug::Logger::LogInfo("Client", "GL_ARB_cl_event extension not supported. Even if it was supported it isn't implemented in the application. This is just informative");

		return true;
	}

	bool SimulationEngineGPU::CheckCommandQueueProperties()
	{
		cl_command_queue_properties commandQueueProperties;
		clGetCommandQueueInfo(clCommandQueue, CL_QUEUE_PROPERTIES, sizeof(commandQueueProperties), &commandQueueProperties, nullptr);

		if (!static_cast<bool>(commandQueueProperties & CL_QUEUE_PROFILING_ENABLE))
		{
			Debug::Logger::LogError("Library SPH", "A command queue supplied to a GPU system must have the property CL_QUEUE_PROFILING_ENABLE set");
			return false;
		}

		return true;
	}

	bool SimulationEngineGPU::AllocateStaticParticlesHashMap(uintMem staticParticlesCount)
	{
		cl_int ret { };

		staticParticlesHashMapSize = staticParticlesCount;
		kernels.DetermineHashGroupSize(staticParticlesHashMapSize, staticParticlesHashMapGroupSize, staticParticlesHashMapSize);

#ifdef DEBUG_BUFFERS_GPU
		debugStaticParticlesArray.Resize(staticParticlesCount);
		debugStaticHashMapArray.Resize(staticParticlesHashMapSize + 1);
#endif

		uintMem staticParticleHashMapBufferSize = (staticParticlesHashMapSize + 1);
		staticParticlesHashMap = clCreateBuffer(clContext, CL_MEM_READ_WRITE, sizeof(uint32) * staticParticleHashMapBufferSize, nullptr, &ret);
		if (!CL_CHECK_RET_VALUE(ret))
			return false;

		return true;
	}
	bool SimulationEngineGPU::InitializeStaticParticlesHashMap(cl_mem staticParticles, uintMem staticParticleCount, const ArrayView<cl_event>& waitEvents, cl_event* finishedEvent)
	{
		cl_int ret{ };
		uint32 pattern0 = 0;
		uint32 patternCount = static_cast<uint32>(staticParticleCount);

		cl::Event fillHashMapFinishedEvent1;
		ret = clEnqueueFillBuffer(
			clCommandQueue, staticParticlesHashMap, 
			&pattern0, sizeof(uint32), 0, staticParticlesHashMapSize * sizeof(uint32), 
			waitEvents.Count(), waitEvents.Ptr(), &fillHashMapFinishedEvent1()
		);
		if (!CL_CHECK_RET_VALUE(ret))
			return false;

		cl::Event fillHashMapFinishedEvent2;
		ret = clEnqueueFillBuffer(
			clCommandQueue, staticParticlesHashMap, 
			&patternCount, sizeof(uint32), staticParticlesHashMapSize * sizeof(uint32), sizeof(uint32), 
			waitEvents.Count(), waitEvents.Ptr(), &fillHashMapFinishedEvent2()
		);
		if (!CL_CHECK_RET_VALUE(ret))
			return false;

		cl::Event prepareHashMapFinishedEvent;
		EventWaitArray<2> prepareHashMapWaitEvents{ fillHashMapFinishedEvent1, fillHashMapFinishedEvent2 };
		kernels.EnqueuePrepareStaticParticlesHashMapKernel(staticParticlesHashMap, staticParticlesHashMapSize, staticParticles, staticParticleCount, particleBehaviourParameters.maxInteractionDistance, prepareHashMapWaitEvents, &prepareHashMapFinishedEvent());

		EventWaitArray<1> scanWaitEvents{ prepareHashMapFinishedEvent };
		kernels.EnqueueInclusiveScanKernels(staticParticlesHashMap, staticParticlesHashMapSize, staticParticlesHashMapGroupSize, scanWaitEvents, finishedEvent);

		return true;
	}

	bool SimulationEngineGPU::LoadStaticParticlesToGPUMemory(SceneBlueprint& scene, uintMem& staticParticlesCount, cl_mem* tempStaticParticles)
	{
		cl_int ret;

		*tempStaticParticles = nullptr;
		staticParticlesCount = 0;

		Array<StaticParticle> staticParticles;
		scene.GenerateLayerParticles("static", staticParticles);

		if (staticParticles.Empty())
			return true;

		staticParticlesCount = staticParticles.Count();

		*tempStaticParticles = clCreateBuffer(clContext, CL_MEM_USE_HOST_PTR, staticParticles.Count() * sizeof(StaticParticle), staticParticles.Ptr(), &ret);
		if (!CL_CHECK_RET_VALUE(ret))
			return false;

		return true;
	}

	bool SimulationEngineGPU::ReorderStaticParticlesIntoBufferManager(uintMem staticParticlesCount, cl_mem staticParticles, const ArrayView<cl_event>& waitEvents, cl_event* finishedEvent)
	{
		staticParticlesBufferManager->Allocate(sizeof(StaticParticle), staticParticlesCount, nullptr, 1);

		cl::Event lockAcquiredEvent;
		ResourceLockGuard finalStaticParticlesLockGuard = staticParticlesBufferManager->LockWrite(&lockAcquiredEvent());
		cl_mem finalStaticParticles = (cl_mem)finalStaticParticlesLockGuard.GetResource();

		Array<cl_event> reorderWaitEvents{ waitEvents };
		reorderWaitEvents.AddBack(lockAcquiredEvent());

		kernels.EnqueueReorderStaticParticlesAndFinishHashMapKernel(staticParticlesHashMap, staticParticlesHashMapSize, staticParticles, finalStaticParticles, staticParticlesCount, particleBehaviourParameters.maxInteractionDistance, reorderWaitEvents, finishedEvent);

#ifdef DEBUG_BUFFERS_GPU
		DebugStaticParticles(clCommandQueue, debugStaticParticlesArray, finalStaticParticles, staticParticlesHashMapSize, particleBehaviourParameters.maxInteractionDistance);
		DebugStaticParticleHashAndParticleMap(clCommandQueue, debugStaticParticlesArray, debugStaticHashMapArray, finalStaticParticles, staticParticlesHashMap, particleBehaviourParameters.maxInteractionDistance);
#endif
		finalStaticParticlesLockGuard.Unlock({ *finishedEvent });

		return true;
	}

	bool SimulationEngineGPU::AllocateDynamicParticlesHashMap(uintMem dynamicParticlesCount)
	{
		cl_int ret;

		dynamicParticlesHashMapSize = dynamicParticlesCount * 2;
		kernels.DetermineHashGroupSize(dynamicParticlesHashMapSize, dynamicParticlesHashMapGroupSize, dynamicParticlesHashMapSize);

		dynamicParticlesHashMap = clCreateBuffer(clContext, CL_MEM_READ_WRITE, sizeof(uint32) * (dynamicParticlesHashMapSize + 1), nullptr, &ret);
		if (!CL_CHECK_RET_VALUE(ret))
			return false;

		return true;
	}

	bool SimulationEngineGPU::InitializeDynamicParticlesHashMap(cl_mem dynamicParticles, uintMem dynamicParticlesCount, const ArrayView<cl_event>& waitEvents, cl_event* finishedEvent)
	{
		cl_int ret;
		uint32 pattern0 = 0;
		uint32 patternCount = static_cast<uint32>(dynamicParticlesCount);

		cl::Event fillHashMapFinishedEvent1;
		ret = clEnqueueFillBuffer(clCommandQueue, dynamicParticlesHashMap, &pattern0, sizeof(uint32), 0, dynamicParticlesHashMapSize * sizeof(uint32), 0, nullptr, &fillHashMapFinishedEvent1());
		if (!CL_CHECK_RET_VALUE(ret))
			return false;

		cl::Event fillHashMapFinishedEvent2;
		ret = clEnqueueFillBuffer(clCommandQueue, dynamicParticlesHashMap, &patternCount, sizeof(uint32), dynamicParticlesHashMapSize * sizeof(uint32), sizeof(uint32), 0, nullptr, &fillHashMapFinishedEvent2());
		if (!CL_CHECK_RET_VALUE(ret))
			return false;

		cl::Event prepareHashMapFinishedEvent;
		Array<cl_event> prepareHashMapWaitEvents = waitEvents;
		prepareHashMapWaitEvents.Append(ArrayView<cl_event>{ fillHashMapFinishedEvent1(), fillHashMapFinishedEvent2() });

		kernels.EnqueueComputeDynamicParticlesHashAndPrepareHashMapKernel(dynamicParticlesHashMap, dynamicParticlesHashMapSize, dynamicParticles, dynamicParticlesCount, particleBehaviourParameters.maxInteractionDistance, prepareHashMapWaitEvents, &prepareHashMapFinishedEvent());

		EventWaitArray<1> scanWaitEvents{ prepareHashMapFinishedEvent };
		kernels.EnqueueInclusiveScanKernels(dynamicParticlesHashMap, dynamicParticlesHashMapSize, dynamicParticlesHashMapGroupSize, scanWaitEvents, finishedEvent);

		return true;
	}

	bool SimulationEngineGPU::LoadDynamicParticlesInfoBufferManager(SceneBlueprint& scene, uintMem& dynamicParticlesCount)
	{
		Array<DynamicParticle> dynamicParticles;
		scene.GenerateLayerParticles("dynamic", dynamicParticles);

		if (dynamicParticles.Empty())
			return true;

		dynamicParticlesBufferManager->Allocate(sizeof(DynamicParticle), dynamicParticles.Count(), dynamicParticles.Ptr(), 3);
		dynamicParticlesCount = dynamicParticles.Count();

		return true;
	}

	bool SimulationEngineGPU::ReorderDynamicParticlesIntoBufferManager(cl_mem dynamicParticles, uintMem dynamicParticlesCount, const ArrayView<cl_event>& waitEvents, cl_event* finishedEvent)
	{
		cl::Event finalDynamicParticlesLockAcquiredEvent;
		ResourceLockGuard finalDynamicParticlesLockGuard = dynamicParticlesBufferManager->LockWrite(&finalDynamicParticlesLockAcquiredEvent());
		cl_mem finalDynamicParticles = static_cast<cl_mem>(finalDynamicParticlesLockGuard.GetResource());

		Array<cl_event> reorderWaitEvents = waitEvents;
		if (finalDynamicParticlesLockAcquiredEvent() != nullptr)
			reorderWaitEvents.Append(ArrayView<cl_event>{ finalDynamicParticlesLockAcquiredEvent() });
		kernels.EnqueueReorderDynamicParticlesAndFinishHashMapKernel(particleMapBuffer, dynamicParticlesHashMap, dynamicParticles, finalDynamicParticles, dynamicParticlesCount, reorderWaitEvents, finishedEvent);


#ifdef DEBUG_BUFFERS_GPU
		debugParticlesArray.Resize(dynamicParticlesCount);
		debugHashMapArray.Resize(dynamicParticlesHashMapSize + 1);
		debugParticleMapArray.Resize(dynamicParticlesCount);

		DebugDynamicParticles(clCommandQueue, debugParticlesArray, finalDynamicParticles, dynamicParticlesHashMapSize, particleBehaviourParameters.maxInteractionDistance);
		DebugDynamicParticleHashAndParticleMap(clCommandQueue, debugParticlesArray, debugHashMapArray, debugParticleMapArray, finalDynamicParticles, dynamicParticlesHashMap, particleMapBuffer);
#endif

		finalDynamicParticlesLockGuard.Unlock({ (void**)finishedEvent, 1 });

		return true;
	}

	bool SimulationEngineGPU::AllocateParticleMap(uintMem dynamicParticlesCount)
	{
		cl_int ret;
		particleMapBuffer = clCreateBuffer(clContext, CL_MEM_READ_WRITE, sizeof(uint32) * dynamicParticlesCount, nullptr, &ret);
		if (!CL_CHECK_RET_VALUE(ret))
			return false;

		return true;
	}

	bool SimulationEngineGPU::InitializeParticleBehaviourParameters(SceneBlueprint& scene)
	{
		cl_int ret{ };
		auto parameters = scene.GetSystemParameters();
		parameters.ParseParameter("reorderTimeInterval", reorderTimeInterval);

		particleBehaviourParameters = parameters.particleBehaviourParameters;
		particleBehaviourParameters.smoothingKernelConstant = SmoothingKernelConstant(particleBehaviourParameters.maxInteractionDistance);
		particleBehaviourParameters.selfDensity = particleBehaviourParameters.particleMass * SmoothingKernelD0(0, particleBehaviourParameters.maxInteractionDistance) * particleBehaviourParameters.smoothingKernelConstant;

		particleBehaviourParametersBuffer = clCreateBuffer(clContext, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR, sizeof(ParticleBehaviourParameters), &particleBehaviourParameters, &ret);
		if (!CL_CHECK_RET_VALUE(ret))
			return false;

		return true;
	}

	bool SimulationEngineGPU::InitializeStaticParticles(SceneBlueprint& scene)
	{
		uintMem staticParticlesCount = 0;
		cl::Buffer staticParticles;

		if (!LoadStaticParticlesToGPUMemory(scene, staticParticlesCount, &staticParticles())) 
			return false;

		//Early return if no static particles
		if (staticParticlesCount == 0)
			return true;

		if (!AllocateStaticParticlesHashMap(staticParticlesCount))
			return false;

		cl::Event scanFinishedEvent;
		InitializeStaticParticlesHashMap(staticParticles(), staticParticlesCount, { }, &scanFinishedEvent());

		cl::Event reorderFinishedEvent;
		ReorderStaticParticlesIntoBufferManager(staticParticlesCount, staticParticles(), { scanFinishedEvent() }, &reorderFinishedEvent());

		//We have to wait so that 'staticParticles' memory doesn't get freed
		cl_int ret = reorderFinishedEvent.wait();
		if (!CL_CHECK_RET_VALUE(ret))
			return false;

		return true;
	}

	bool SimulationEngineGPU::InitializeDynamicParticles(SceneBlueprint& scene)
	{
		cl_int ret{};
		uintMem dynamicParticlesCount = 0;

		if (!LoadDynamicParticlesInfoBufferManager(scene, dynamicParticlesCount)) 
			return false;

		if (!AllocateDynamicParticlesHashMap(dynamicParticlesCount)) 
			return false;

		cl::Event dynamicParticlesLockAcquiredEvent;
		ResourceLockGuard dynamicParticlesLockGuard = dynamicParticlesBufferManager->LockWrite(&dynamicParticlesLockAcquiredEvent());
		cl_mem dynamicParticles = static_cast<cl_mem>(dynamicParticlesLockGuard.GetResource());

		EventWaitArray<1> initializeDynamicParticlesHashMapWaitEvents{ dynamicParticlesLockAcquiredEvent };
		cl::Event scanFinishedEvent;
		if (!InitializeDynamicParticlesHashMap(dynamicParticles, dynamicParticlesCount, initializeDynamicParticlesHashMapWaitEvents, & scanFinishedEvent()))
			return false;

		if (!AllocateParticleMap(dynamicParticlesCount)) 
			return false;

		dynamicParticlesBufferManager->Advance();

		cl::Event reorderFinishedEvent;
		if (!ReorderDynamicParticlesIntoBufferManager(dynamicParticles, dynamicParticlesCount, { scanFinishedEvent() }, &reorderFinishedEvent()))
			return false;

		dynamicParticlesLockGuard.Unlock({ (void**)&reorderFinishedEvent(), 1 });

		return true;
	}

	bool SimulationEngineGPU::InitializeMesh(SceneBlueprint& scene)
	{
		cl_int ret{ };

		auto meshTriangles = scene.GetMesh().CreateTriangleArray();
		if (meshTriangles.Empty())
		{
			triangleHashMap = nullptr;
			triangleIndices = nullptr;
			triangles = nullptr;

			triangleCount = 0;
			triangleHashMapSize = 0;
		}
		else
		{
			//The triangle cells must be the particle cells, the kernel looks triangles up by the particle's cell
			MeshMetadata meshMetadata{
				particleBehaviourParameters.maxInteractionDistance,
				Details::TriangleInteractionDistance(),
				meshTriangles
			};
			auto _triangles = GetOpenCLTriangles(meshTriangles);

			triangleHashMap = clCreateBuffer(clContext, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR, sizeof(uint32) * meshMetadata.hashMap.Count(), meshMetadata.hashMap.Ptr(), &ret);
			if (!CL_CHECK_RET_VALUE(ret))
				return false;

			triangleIndices = clCreateBuffer(clContext, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR, sizeof(uint32) * meshMetadata.indices.Count(), meshMetadata.indices.Ptr(), &ret);
			if (!CL_CHECK_RET_VALUE(ret))
				return false;

			triangles = clCreateBuffer(clContext, CL_MEM_READ_ONLY | CL_MEM_COPY_HOST_PTR, sizeof(OpenCLTriangle) * _triangles.Count(), _triangles.Ptr(), &ret);
			if (!CL_CHECK_RET_VALUE(ret))
				return false;

			triangleHashMapSize = meshMetadata.GetHashMapSize();
			triangleCount = _triangles.Count();
		}
		return true;
	}
	void SimulationEngineGPU::ProcessSimulationStepProfilingData()
	{
		auto profilingData = queuedProfilingData.Pop();

		constexpr uintMem stageCount = static_cast<uintMem>(MeasurementType::COUNT);

		ProfilingReport report;
		uint64 updateStart = UINT64_MAX;
		uint64 updateEnd = 0;

		for (auto& step : profilingData.steps)
		{
			uint64 start[stageCount];
			uint64 end[stageCount];

			// Profiling info is only available once the command completes, and a failed query leaves the value undefined, so skip steps that can't be fully read
			bool valid = true;
			for (uintMem i = 0; i < stageCount && valid; ++i)
			{
				auto& event = step.events[i];
				valid = event() != nullptr &&
					event.wait() == CL_SUCCESS &&
					event.getProfilingInfo(CL_PROFILING_COMMAND_START, &start[i]) == CL_SUCCESS &&
					event.getProfilingInfo(CL_PROFILING_COMMAND_END, &end[i]) == CL_SUCCESS &&
					start[i] != 0 && end[i] >= start[i];
			}

			if (!valid)
				continue;

			// The scan is several kernels and its event covers only the last one, so time it from the end of the stage it waits on
			start[static_cast<uintMem>(MeasurementType::PartialSum)] = end[static_cast<uintMem>(MeasurementType::ComputeHash)];

			for (uintMem i = 0; i < stageCount; ++i)
				report.stageTime[i] += end[i] - start[i];

			updateStart = std::min(updateStart, start[0]);
			updateEnd = std::max(updateEnd, end[stageCount - 1]);
			++report.stepCount;
		}

		if (report.stepCount != 0)
		{
			report.updateTime = updateEnd - updateStart;
			report.updateCount = 1;
		}

		profilingReports.AddBack(report);
	}
	void SimulationEngineGPU::EnqueueUpdateParticlesPressureKernel(cl_mem inputParticles, cl_mem outputParticles, cl_mem staticParticles, const ArrayView<cl_event>& waitEvents, cl_event* finishedEvent) const
	{
		KernelArgSetter<decltype(&Details::UpdateParticlePressure)>::SetArgs(kernels.updateParticlesPressureKernel,
		                                                                     { },
		                                                                     dynamicParticlesBufferManager->GetParticleCount(),
		                                                                     dynamicParticlesHashMapSize,
		                                                                     staticParticlesBufferManager->GetParticleCount(),
		                                                                     staticParticlesHashMapSize,
		                                                                     inputParticles,
		                                                                     outputParticles,
		                                                                     dynamicParticlesHashMap,
		                                                                     particleMapBuffer,
		                                                                     staticParticles,
		                                                                     staticParticlesHashMap,
		                                                                     particleBehaviourParametersBuffer
		);

		kernels.EnqueueUpdateParticlesPressureKernel(dynamicParticlesBufferManager->GetParticleCount(), waitEvents, finishedEvent);
	}
	void SimulationEngineGPU::EnqueueUpdateParticlesDynamicsKernel(cl_mem inputParticles, cl_mem outputParticles, cl_mem staticParticles, float deltaTime, const ArrayView<cl_event>& waitEvents, cl_event* finishedEvent) const
	{
		KernelArgSetter<decltype(&Details::UpdateParticleDynamics)>::SetArgs(kernels.updateParticlesDynamicsKernel, 
		                                                                     { },
		                                                                     dynamicParticlesBufferManager->GetParticleCount(),
		                                                                     dynamicParticlesHashMapSize,
		                                                                     staticParticlesBufferManager->GetParticleCount(),
		                                                                     staticParticlesHashMapSize,
		                                                                     inputParticles,
		                                                                     outputParticles,
		                                                                     dynamicParticlesHashMap,
		                                                                     particleMapBuffer,
		                                                                     staticParticles,
		                                                                     staticParticlesHashMap,
		                                                                     deltaTime,
		                                                                     particleBehaviourParametersBuffer,
		                                                                     triangleHashMapSize,
		                                                                     triangleHashMap,
		                                                                     triangleIndices,
		                                                                     triangles
		);

		kernels.EnqueueUpdateParticlesDynamicsKernel(dynamicParticlesBufferManager->GetParticleCount(), waitEvents, finishedEvent);
	}
	void SimulationEngineGPU::InspectStaticBuffers(cl_mem particles)
	{
		debugStaticParticlesArray.Resize(staticParticlesBufferManager->GetParticleCount());
		debugStaticHashMapArray.Resize(staticParticlesHashMapSize + 1);

		CL_CALL(clFinish(clCommandQueue));
		CL_CALL(clEnqueueReadBuffer(clCommandQueue, particles, CL_TRUE, 0, staticParticlesBufferManager->GetParticleCount() * sizeof(StaticParticle), debugStaticParticlesArray.Ptr(), 0, nullptr, nullptr))
		CL_CALL(clEnqueueReadBuffer(clCommandQueue, staticParticlesHashMap, CL_TRUE, 0, sizeof(uint32) * debugStaticHashMapArray.Count(), debugStaticHashMapArray.Ptr(), 0, nullptr, nullptr));

		__debugbreak();
	}
	void SimulationEngineGPU::DebugStaticParticles(cl_command_queue clCommandQueue, Array<StaticParticle>& tempBuffer, cl_mem particles, uintMem hashMapSize, float maxInteractionDistance)
	{
#ifdef DEBUG_BUFFERS_GPU
		CL_CALL(clFinish(clCommandQueue));
		CL_CALL(clEnqueueReadBuffer(clCommandQueue, particles, CL_TRUE, 0, tempBuffer.Count() * sizeof(StaticParticle), tempBuffer.Ptr(), 0, nullptr, nullptr))

		SimulationEngine::DebugParticles<StaticParticle>(tempBuffer, maxInteractionDistance, hashMapSize);
#endif
	}
	void SimulationEngineGPU::DebugDynamicParticles(cl_command_queue clCommandQueue, Array<DynamicParticle>& tempBuffer, cl_mem particles, uintMem hashMapSize, float maxInteractionDistance)
	{
#ifdef DEBUG_BUFFERS_GPU
		CL_CALL(clFinish(clCommandQueue));
		CL_CALL(clEnqueueReadBuffer(clCommandQueue, particles, CL_TRUE, 0, tempBuffer.Count() * sizeof(DynamicParticle), tempBuffer.Ptr(), 0, nullptr, nullptr))

		SimulationEngine::DebugParticles<DynamicParticle>(tempBuffer, maxInteractionDistance, hashMapSize);
#endif
	}
	void SimulationEngineGPU::DebugStaticParticleHashAndParticleMap(cl_command_queue clCommandQueue, Array<StaticParticle>& tempParticles, Array<uint32>& tempHashMap, cl_mem particles, cl_mem hashMap, float maxInteractionDistance)
	{
#ifdef DEBUG_BUFFERS_GPU
		CL_CALL(clFinish(clCommandQueue));
		CL_CALL(clEnqueueReadBuffer(clCommandQueue, hashMap, CL_FALSE, 0, sizeof(uint32) * tempHashMap.Count(), tempHashMap.Ptr(), 0, nullptr, nullptr));
		CL_CALL(clEnqueueReadBuffer(clCommandQueue, particles, CL_FALSE, 0, sizeof(StaticParticle) * tempParticles.Count(), tempParticles.Ptr(), 0, nullptr, nullptr));
		CL_CALL(clFinish(clCommandQueue));

		SimulationEngine::DebugHashAndParticleMap<uint32>(tempParticles, tempHashMap, maxInteractionDistance);
#endif
	}
	void SimulationEngineGPU::DebugDynamicParticleHashAndParticleMap(cl_command_queue clCommandQueue, Array<DynamicParticle>& tempParticles, Array<uint32>& tempHashMap, Array<uint32>& tempParticleMap, cl_mem particles, cl_mem hashMap, cl_mem particleMap)
	{
#ifdef DEBUG_BUFFERS_GPU
		CL_CALL(clFinish(clCommandQueue));
		CL_CALL(clEnqueueReadBuffer(clCommandQueue, hashMap, CL_FALSE, 0, sizeof(uint32) * tempHashMap.Count(), tempHashMap.Ptr(), 0, nullptr, nullptr));
		CL_CALL(clEnqueueReadBuffer(clCommandQueue, particleMap, CL_FALSE, 0, sizeof(uint32) * tempParticleMap.Count(), tempParticleMap.Ptr(), 0, nullptr, nullptr));
		CL_CALL(clEnqueueReadBuffer(clCommandQueue, particles, CL_FALSE, 0, sizeof(DynamicParticle) * tempParticles.Count(), tempParticles.Ptr(), 0, nullptr, nullptr));
		CL_CALL(clFinish(clCommandQueue));

		SimulationEngine::DebugHashAndParticleMap<uint32>(tempParticles, tempHashMap, tempParticleMap);
#endif
	}
}