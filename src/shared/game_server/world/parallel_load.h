// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

#include <algorithm>
#include <atomic>
#include <thread>
#include <vector>

namespace mmo
{
	/// Threads that read the files of one map at the same time. After a fresh start of the machine almost all of the
	/// time goes into opening thousands of small files that are in no cache yet, so this is more than a small server
	/// has cores.
	constexpr size_t MapLoadThreads = 8;

	/// @brief Calls a function for every index in [0, count), spread over a few short-lived threads, and waits for all.
	/// @details For reading files: the function may use the asset registry and the log, but nothing else that is shared.
	/// It must only write to what belongs to its index.
	/// @param stop Ends the work early once it is true. The remaining indices are skipped. May be null.
	template <class Function>
	void ParallelLoad(const size_t count, const std::atomic<bool>* stop, const Function& function)
	{
		std::atomic<size_t> next{ 0 };
		const auto work = [&]()
		{
			for (size_t index = next++; index < count && !(stop && *stop); index = next++)
			{
				function(index);
			}
		};

		std::vector<std::thread> threads;
		for (size_t i = 1; i < std::min(count, MapLoadThreads); ++i)
		{
			threads.emplace_back(work);
		}

		work();
		for (std::thread& thread : threads)
		{
			thread.join();
		}
	}
}
