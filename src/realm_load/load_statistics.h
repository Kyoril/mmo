// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "load_schedule.h"

#include <array>
#include <map>
#include <vector>

namespace mmo
{
	/// What a worker asks the hub.
	enum class HubRequest : uint8
	{
		/// Answered by the login server.
		Verify,
		OpenSession,
		/// These two wait for the database.
		Claim,
		OpenFriends,
		OpenGroup,
		Place,
		Hold,
		Find,

		Count_
	};

	/// Gets the name of a request for reports.
	[[nodiscard]] const char* GetName(HubRequest request);

	/// Collects durations and tells how they are distributed.
	class LatencyStatistics final
	{
	public:
		/// Adds one duration.
		void Add(GameTime milliseconds);

		/// Gets the number of durations.
		[[nodiscard]] size_t GetCount() const { return m_values.size(); }

		/// Gets the smallest duration that the given share of all does not exceed, 0 without any.
		/// @param percent From 0 to 100.
		[[nodiscard]] GameTime GetPercentile(double percent) const;

		/// Gets the longest duration, 0 without any.
		[[nodiscard]] GameTime GetMaximum() const;

	private:
		mutable std::vector<GameTime> m_values;
		mutable bool m_isSorted { true };
	};

	/// What a run did and how the realm answered.
	struct LoadReport
	{
		/// Clients that should have been in the world.
		uint32 clients = 0;
		/// The fewest that were in the world during the measurement, not counting those that log in again on purpose.
		uint32 fewestInWorld = 0;
		/// Different clients whose connection was lost during the measurement, even if they came back.
		uint32 lostClients = 0;
		/// Clients that should have been in a group when the measurement began, but were not.
		uint32 withoutGroup = 0;
		/// How long was measured, 0 if it never came to that.
		GameTime duration = 0;
		/// Logins per second reached while everybody logged in.
		double loginsPerSecond = 0.0;

		/// How often each action was carried out.
		std::array<uint64, static_cast<size_t>(LoadAction::Count_)> actions {};
		/// What went wrong, and how often.
		std::map<String, uint64> failures;
		/// Whispers nobody received within LoadReport::AnswerLimit.
		uint64 lostWhispers = 0;
		/// Saves the realm did not confirm within LoadReport::AnswerLimit.
		uint64 lostSaves = 0;

		/// Saves of all kinds the nodes still keep at the end, because the realm did not say that they are written.
		uint64 unwrittenSaves = 0;
		/// Saves the realm answered with an error.
		uint64 failedSaves = 0;
		/// Actions that were due but not possible, for example because the other client was away.
		uint64 skippedActions = 0;

		LatencyStatistics whisper;
		LatencyStatistics save;
		LatencyStatistics enterWorld;
		LatencyStatistics mapChange;
		/// How late the tool itself was.
		LatencyStatistics scheduleDelay;

		/// 99 % of the tool's actions have to start within this time after they were due.
		GameTime maxScheduleDelay = 100;

		using RequestLatencies = std::array<LatencyStatistics, static_cast<size_t>(HubRequest::Count_)>;

		/// How long the hub took to answer played workers during the measurement, and while everybody logged in.
		RequestLatencies requests;
		RequestLatencies loginRequests;
		/// Requests of played workers the hub did not answer.
		uint64 unansweredRequests = 0;

		static constexpr GameTime AnswerLimit = 5000;
	};

	/// How the login server let players in who came with a password.
	struct LoginReport
	{
		uint32 loginsPerSecond = 0;
		GameTime duration = 0;
		uint64 started = 0;

		/// From the moment a login was due until the list of realms had arrived.
		LatencyStatistics login;

		/// What went wrong, and how often.
		std::map<String, uint64> failures;

		/// How late the tool itself was.
		LatencyStatistics scheduleDelay;

		/// 99 % of the logins have to begin within this time after they were due.
		static constexpr GameTime MaxScheduleDelay = 50;
	};

	/// Whether the numbers of a run mean anything.
	/// @param report The run.
	/// @param reason Receives why not.
	[[nodiscard]] bool IsValid(const LoadReport& report, String& reason);

	/// Writes a run as JSON.
	[[nodiscard]] String ToJson(const LoadReport& report);

	[[nodiscard]] bool IsValid(const LoginReport& report, String& reason);
	[[nodiscard]] String ToJson(const LoginReport& report);

	/// Prints a run, and says so if it does not count.
	/// @param fileName File to write it to as well, or empty.
	/// @returns Whether the run counts.
	bool Publish(const LoadReport& report, const String& fileName);
	bool Publish(const LoginReport& report, const String& fileName);
}
