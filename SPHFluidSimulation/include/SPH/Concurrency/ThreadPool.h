#pragma once
#include <BlazeEngine/Core/Concurrency/Thread.h>

namespace SPH
{
	class ThreadPool
	{
	public:
		ThreadPool();

		void AllocateThreads(uintMem threads);

		/*
			Runs on each thred in thread pool
		*/
		template<typename ... Args, ThreadGenericFunction<uintMem, uintMem, Args...> F>
		void RunTask(F&& task, Args&& ... args);

		bool IsAnyRunning();
		uintMem WaitForAll(float timeout);

		inline uintMem ThreadCount() const { return threads.Count(); }
	private:
		Array<Blaze::Thread> threads;
	};

	template<typename ...Args, ThreadGenericFunction<uintMem, uintMem, Args...> F>
	inline void ThreadPool::RunTask(F&& task, Args && ...args)
	{
		if (threads.Empty())
			task(0, 1, std::forward<Args>(args)...);
		else
			for (uintMem i = 0; i < threads.Count(); ++i)
				threads[i].Run(task, i, threads.Count(), std::forward<Args>(args)...);
	}
}
