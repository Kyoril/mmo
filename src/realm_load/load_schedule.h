// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

#include <array>
#include <queue>
#include <random>
#include <utility>
#include <vector>

namespace mmo
{
	/// What a played client or its world node does again and again.
	enum class LoadAction : uint8
	{
		/// The node saves the character.
		Save,
		/// The node reports health and position to the group.
		GroupUpdate,
		/// Whispers to another player.
		Whisper,
		/// Writes to the group.
		GroupChat,
		/// Writes to a chat channel.
		ChannelChat,
		/// Goes to another map.
		MapChange,
		/// Disconnects and logs in again.
		Relog,

		Count_
	};

	/// Gets the name of an action for reports.
	[[nodiscard]] const char* GetName(LoadAction action);

	/// How often a player does what, in milliseconds between two times. 0 is never. The defaults are estimates of real play.
	struct LoadProfile
	{
		std::array<GameTime, static_cast<size_t>(LoadAction::Count_)> intervals { 60000, 3000, 120000, 60000, 600000, 600000, 1800000 };

		/// Share of the players that are in a group.
		uint32 groupedPercent = 60;
		/// Members of a group.
		uint32 groupSize = 5;

		/// Gets or sets how often an action happens.
		[[nodiscard]] GameTime& operator[](const LoadAction action) { return intervals[static_cast<size_t>(action)]; }
		[[nodiscard]] GameTime operator[](const LoadAction action) const { return intervals[static_cast<size_t>(action)]; }
	};

	/// Decides which client does what when.
	class LoadSchedule final
	{
	public:
		/// An action that is due.
		struct Due
		{
			uint32 client = 0;
			LoadAction action = LoadAction::Save;
			/// When it should have happened.
			GameTime time = 0;
		};

	public:
		/// @param profile How often each action happens.
		/// @param clients How many clients there are.
		/// @param seed Same seed, same schedule.
		explicit LoadSchedule(const LoadProfile& profile, uint32 clients, uint32 seed);

	public:
		/// A client starts acting. Its actions begin at a random point of their interval, so that the load is even from the start.
		void Start(uint32 client, GameTime now);

		/// A client stops acting.
		void Stop(uint32 client);

		/// Takes everything that is due. An action comes again one interval after it was due, not after it was taken, but a caller who
		/// was away for several intervals gets it only once.
		[[nodiscard]] std::vector<Due> TakeDue(GameTime now);

	private:
		struct Entry
		{
			GameTime time = 0;
			uint32 client = 0;
			uint32 generation = 0;
			LoadAction action = LoadAction::Save;

			bool operator>(const Entry& other) const { return time > other.time; }
		};

	private:
		LoadProfile m_profile;
		std::mt19937 m_random;
		std::priority_queue<Entry, std::vector<Entry>, std::greater<>> m_entries;

		/// Raised whenever a client starts or stops, which makes its earlier entries void.
		std::vector<uint32> m_generations;
	};
}
