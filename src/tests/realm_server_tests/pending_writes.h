// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "realm_server/sessions/after_writes.h"

#include <functional>
#include <utility>
#include <vector>

namespace mmo
{
	/// Stands for the database: remembers who waits for the writes of a key until the test writes them.
	struct PendingWrites
	{
		/// Whether WriteUnlessHeld does nothing.
		bool isHeld = false;
		std::vector<std::pair<uint64, std::function<void()>>> waiting;

		[[nodiscard]] AfterWrites GetAfterWrites()
		{
			return [this](const uint64 key, std::function<void()> done) { waiting.emplace_back(key, std::move(done)); };
		}

		[[nodiscard]] std::vector<uint64> GetKeys() const
		{
			std::vector<uint64> keys;
			for (const auto& [key, done] : waiting)
			{
				keys.push_back(key);
			}
			return keys;
		}

		void Write()
		{
			for (const auto& [key, done] : std::exchange(waiting, {}))
			{
				done();
			}
		}

		/// @returns Whether somebody waited.
		bool WriteUnlessHeld()
		{
			const bool hasWork = !isHeld && !waiting.empty();
			if (hasWork)
			{
				Write();
			}
			return hasWork;
		}
	};
}
