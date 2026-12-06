#pragma once

namespace SPH
{

	struct Measurement
	{
		String name;
		uint64 queuedTime;
		uint64 submitTime;
		uint64 startTime;
		uint64 endTime;
	};
	struct PendingMeasurement
	{
		String name;
		cl::Event event;
	};

	template<uintMem MaxMeasurements>
	class PerformanceProfile
	{
	public:
		PerformanceProfile();

		void AddPendingMeasurement(StringView name, cl_event event);

		Array<Measurement> GetMeasurements();
	private:
		PendingMeasurement pendingMeasurements[MaxMeasurements];
		uint pendingMeasurmentsCount;
	};

	template<uintMem MaxMeasurements>
	inline PerformanceProfile<MaxMeasurements>::PerformanceProfile()
		: pendingMeasurements{}, pendingMeasurmentsCount(0)
	{

	}

	template<uintMem MaxMeasurements>
	inline void PerformanceProfile<MaxMeasurements>::AddPendingMeasurement(StringView name, cl_event event)
	{
		if (pendingMeasurmentsCount == MaxMeasurements)
		{
			Debug::Logger::LogWarning("SPH Library", "All measuring slots taken!");
			return;
		}

		pendingMeasurements[pendingMeasurmentsCount++] = { name, cl::Event(event, true) };
	}

	template<uintMem MaxMeasurements>
	inline auto PerformanceProfile<MaxMeasurements>::GetMeasurements() -> Array<Measurement>
	{
		Array<Measurement> measurements(pendingMeasurmentsCount);

		for (uintMem i = 0; i < pendingMeasurmentsCount; ++i)
		{
			measurements[i].name = std::move(pendingMeasurements[i].name);

			pendingMeasurements[i].event.wait();

			CL_CHECK_RET_VALUE(pendingMeasurements[i].event.getProfilingInfo(CL_PROFILING_COMMAND_QUEUED, &measurements[i].queuedTime));
			CL_CHECK_RET_VALUE(pendingMeasurements[i].event.getProfilingInfo(CL_PROFILING_COMMAND_SUBMIT, &measurements[i].submitTime));
			CL_CHECK_RET_VALUE(pendingMeasurements[i].event.getProfilingInfo(CL_PROFILING_COMMAND_START, &measurements[i].startTime));
			CL_CHECK_RET_VALUE(pendingMeasurements[i].event.getProfilingInfo(CL_PROFILING_COMMAND_END, &measurements[i].endTime));
		}

		pendingMeasurmentsCount = 0;

		return measurements;
	}

}