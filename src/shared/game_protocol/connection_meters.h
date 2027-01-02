// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "network/traffic_counter.h"

#include <chrono>
#include <deque>
#include <optional>

namespace mmo
{
	namespace game
	{
		/// Measures the round trip to one server by pings. At most one ping is under way at a time.
		/// The caller passes the time, so the class has no clock of its own.
		class LatencyMeter
		{
		public:
			using TimePoint = std::chrono::steady_clock::time_point;

			/// Number of answers the average is made of.
			static constexpr size_t SampleCount = 5;

			/// A ping without an answer for this long is shown as latency itself, so that a server that
			/// hangs does not keep its last good value.
			static constexpr std::chrono::milliseconds HangTime { 1000 };

			/// A ping without an answer for this long is given up and the next one may be sent.
			static constexpr std::chrono::milliseconds GiveUpTime { 10000 };

		public:
			/// Whether it is time for the next ping.
			[[nodiscard]] bool IsPingDue(TimePoint now, std::chrono::milliseconds interval) const;

			/// To be called when a ping is sent.
			void OnPing(uint32 sequence, TimePoint now);

			/// To be called with every answer. Answers to other pings are ignored.
			void OnPong(uint32 sequence, TimePoint now);

			/// The client itself stood still, for example while it was loading. The answer to the ping
			/// that is under way says nothing about the server.
			void OnStall(TimePoint now);

			/// Forgets everything, because the server is another one now.
			void Reset();

			/// The latency in milliseconds, nothing before the first answer.
			[[nodiscard]] std::optional<float> GetLatency(TimePoint now) const;

		private:
			std::deque<float> m_samples;
			std::optional<uint32> m_pendingSequence;
			bool m_isPendingValid { false };

			/// Since when the server owes an answer.
			TimePoint m_waitingSince;
			std::optional<TimePoint> m_lastPing;
		};

		/// Turns the counted bytes of the connections into an average per second.
		class TrafficMeter
		{
		public:
			using TimePoint = std::chrono::steady_clock::time_point;

			/// Length of the time the average is made of.
			static constexpr std::chrono::milliseconds Window { 5000 };

			/// Distance between two samples.
			static constexpr std::chrono::milliseconds SampleInterval { 1000 };

		public:
			/// To be called often. Takes a sample when it is time for one.
			void Update(const TrafficCounter& counter, TimePoint now);

			/// Forgets everything.
			void Reset() { m_samples.clear(); }

			/// Bytes sent per second.
			[[nodiscard]] float GetSentPerSecond() const;

			/// Bytes received per second.
			[[nodiscard]] float GetReceivedPerSecond() const;

		private:
			struct Sample
			{
				TimePoint time;
				TrafficCounter counter;
			};

			[[nodiscard]] float GetPerSecond(uint64 TrafficCounter::* bytes) const;

			std::deque<Sample> m_samples;
		};
	}
}
