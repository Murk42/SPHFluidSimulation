#pragma once
#include "SPH/Core/SimulationEngine.h"
#include "SPH/Core/SceneBlueprint.h"
#include "SPH/SimulationEngines/SimulationEngineGPUKernels.h"

namespace SPH
{	
	class ParticleBufferManager;

	//TODO check CL_DEVICE_PREFERRED_INTEROP_USER_SYNC when implementing CL GL interop

	class SimulationEngineGPU : public SimulationEngine
	{
	public:
		//GPU stages of one simulation step, in execution order
		enum class MeasurementType
		{
			UpdatePressure,
			UpdateDynamics,
			ClearHashMap,
			ComputeHash,
			PartialSum,
			ComputeParticleMap,
			COUNT
		};
		//All times are in nanoseconds and summed over every profiled step/update; divide by stepCount/updateCount for averages
		struct ProfilingReport
		{
			uint64 stageTime[static_cast<uintMem>(MeasurementType::COUNT)] = { };
			//GPU time span from the start of the first stage to the end of the last stage of an update. Minus the stage times it gives idle/launch/lock overhead
			uint64 updateTime = 0;
			uintMem stepCount = 0;
			uintMem updateCount = 0;

			uint64 GetStageTime(MeasurementType type) const { return stageTime[static_cast<uintMem>(type)]; }
		};

		SimulationEngineGPU(cl_context clContext, cl_device_id clDevice, cl_command_queue clCommandQueue);
		~SimulationEngineGPU();

		void Clear() override;
		void Initialize(SceneBlueprint& scene, ParticleBufferManager& dynamicParticlesBufferManager, ParticleBufferManager& staticParticlesBufferManager) override;
		void Update(float dt, uint simulationStepCount) override;

		StringView SystemImplementationName() override { return "GPU"; };		
		ParticleBufferManager* GetDynamicParticlesBufferManager() override { return dynamicParticlesBufferManager; }
		ParticleBufferManager* GetStaticParticlesBufferManager() override { return staticParticlesBufferManager; }

		float GetSimulationTime() override { return simulationTime; }

		void StartProfiling();
		//Returns the sum of all reports since the last call and clears them
		ProfilingReport GetSummarizedProfilingReport(bool waitForQueued);
		void StopProfiling();

		uintMem GetProcessorsCount() const;
		u8String GetDeviceName() const;
	private:
		struct QueuedProfilingData;

		ParticleBufferManager* dynamicParticlesBufferManager = nullptr;
		ParticleBufferManager* staticParticlesBufferManager = nullptr;

		cl_device_id clDevice = nullptr;
		cl_context clContext = nullptr;
		cl_command_queue clCommandQueue = nullptr;				

		bool initialized = true;

		SimulationEngineGPUKernels kernels;
				
		cl_mem dynamicParticlesHashMap = nullptr;
		cl_mem particleMapBuffer = nullptr;		
		cl_mem staticParticlesHashMap = nullptr;
		cl_mem particleBehaviourParametersBuffer = nullptr;

		ParticleBehaviourParameters particleBehaviourParameters;

		cl_mem triangleHashMap = nullptr;
		uintMem triangleHashMapSize = 0;
		cl_mem triangleIndices = nullptr;
		cl_mem triangles = nullptr;
		uintMem triangleCount = 0;

		uintMem dynamicParticlesHashMapSize = 0;
		uintMem staticParticlesHashMapSize = 0;		

		uintMem staticParticlesHashMapGroupSize = 0;
		uintMem dynamicParticlesHashMapGroupSize = 0;

		float reorderElapsedTime = 0;
		float reorderTimeInterval = FLT_MAX;

		float simulationTime = 0;

		bool profiling;
		Queue<QueuedProfilingData> queuedProfilingData;
		Array<ProfilingReport> profilingReports;

#pragma region		
		Array<StaticParticle> debugStaticParticlesArray;
		Array<uint32> debugStaticHashMapArray;
		Array<DynamicParticle> debugParticlesArray;
		Array<uint32> debugHashMapArray;
		Array<uint32> debugParticleMapArray;
#pragma endregion DEBUG_BUFFERS_GPU

		bool CheckKernelFeatures();
		bool CheckDeviceExtensions();
		bool CheckCommandQueueProperties();

		bool AllocateStaticParticlesHashMap(uintMem staticParticlesCount);
		bool InitializeStaticParticlesHashMap(cl_mem staticParticles, uintMem staticParticleCount, const ArrayView<cl_event>& waitEvents, cl_event* finishedEvent);
		bool LoadStaticParticlesToGPUMemory(SceneBlueprint& scene, uintMem& staticParticlesCount, cl_mem* tempStaticParticles);
		bool ReorderStaticParticlesIntoBufferManager(uintMem staticParticlesCount, cl_mem staticParticles, const ArrayView<cl_event>& waitEvents, cl_event* finishedEvent);

		bool AllocateDynamicParticlesHashMap(uintMem dynamicParticlesCount);
		bool InitializeDynamicParticlesHashMap(cl_mem dynamicParticles, uintMem dynamicParticlesCount, const ArrayView<cl_event>& waitEvents, cl_event* finishedEvent);
		bool LoadDynamicParticlesInfoBufferManager(SceneBlueprint& scene, uintMem& dynamicParticlesCount);
		bool ReorderDynamicParticlesIntoBufferManager(cl_mem dynamicParticles, uintMem dynamicParticlesCount, const ArrayView<cl_event>& waitEvents, cl_event* finishedEvent);
		bool AllocateParticleMap(uintMem dynamicParticlesCount);

		bool InitializeParticleBehaviourParameters(SceneBlueprint& scene);
		bool InitializeStaticParticles(SceneBlueprint& scene);
		bool InitializeDynamicParticles(SceneBlueprint& scene);
		bool InitializeMesh(SceneBlueprint& scene);

		void ProcessSimulationStepProfilingData();


		void EnqueueInclusiveScanKernels(ArrayView<cl_event> waitEvents, cl_event* finishedEvent) const;
		void EnqueuePrepareStaticParticlesHashMapKernel(ArrayView<cl_event> waitEvents, cl_event* finishedEvent) const;
		void EnqueueReorderStaticParticlesAndFinishHashMapKernel(ArrayView<cl_event> waitEvents, cl_event* finishedEvent) const;
		void EnqueueComputeDynamicParticlesHashAndPrepareHashMapKernel(ArrayView<cl_event> waitEvents, cl_event* finishedEvent) const;
		void EnqueueReorderDynamicParticlesAndFinishHashMapKernel(ArrayView<cl_event> waitEvents, cl_event* finishedEvent) const;
		void EnqueueFillDynamicParticleMapAndFinishHashMapKernel(ArrayView<cl_event> waitEvents, cl_event* finishedEvent) const;
		void EnqueueUpdateParticlesPressureKernel(cl_mem inputParticles, cl_mem outputParticles, cl_mem staticParticles, const ArrayView<cl_event>& waitEvents, cl_event* finishedEvent) const;
		void EnqueueUpdateParticlesDynamicsKernel(cl_mem inputParticles, cl_mem outputParticles, cl_mem staticParticles, float deltaTime, const ArrayView<cl_event>& waitEvents, cl_event* finishedEvent) const;

		//Call this function to retrieve buffer values and break. Will work evend if DEBUG_BUFFERS_GPU isn't defined
		void InspectStaticBuffers(cl_mem particles);
#pragma region		
		static void DebugStaticParticles(cl_command_queue clCommandQueue, Array<StaticParticle>& tempBuffer, cl_mem particles, uintMem hashMapSize, float maxInteractionDistance);
		static void DebugDynamicParticles(cl_command_queue clCommandQueue, Array<DynamicParticle>& tempBuffer, cl_mem particles, uintMem hashMapSize, float maxInteractionDistance);
		static void DebugStaticParticleHashAndParticleMap(cl_command_queue clCommandQueue, Array<StaticParticle>& tempParticles, Array<uint32>& tempHashMap, cl_mem particles, cl_mem hashMap, float maxInteractionDistance);
		static void DebugDynamicParticleHashAndParticleMap(cl_command_queue clCommandQueue, Array<DynamicParticle>& tempParticles, Array<uint32>& tempHashMap, Array<uint32>& tempParticleMap, cl_mem particles, cl_mem hashMap, cl_mem particleMap);
#pragma endregion DEBUG_BUFFERS_GPU

		friend struct RenderableGPUParticleBufferSetWithGLInterop;
		friend struct RenderableGPUParticleBufferSetWithoutGLInterop;
	};
}