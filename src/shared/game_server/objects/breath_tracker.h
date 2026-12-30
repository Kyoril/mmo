// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/non_copyable.h"
#include "base/typedefs.h"

namespace mmo
{
	/// Tuning values for breath. They come from the game data (proto::CombatSettings).
	struct BreathSettings
	{
		/// Seconds a character can hold its breath without any aura.
		float durationSeconds = 30.0f;

		/// Seconds it takes to get from no breath to full breath.
		float refillSeconds = 10.0f;

		/// Time between two hits while drowning, also between running out of breath and the first one.
		GameTime drownIntervalMs = 2000;

		/// Water above the feet from which on a character is under water.
		float submergeDepth = 2.0f;

		/// Water above the feet from which on a character under water can breathe again.
		float surfaceDepth = 1.8f;
	};

	/// Decides whether a character is under water. Two limits keep a character at the border from flickering.
	/// @param depth Water above the feet. Below 0 if there is none.
	/// @param wasUnderWater The answer for the position before.
	/// @param settings The tuning values.
	[[nodiscard]] bool IsUnderWater(float depth, bool wasUnderWater, const BreathSettings& settings);

	/// Server-side breath of one character, in seconds. Breath changes at a constant rate between transitions
	/// (diving, surfacing, an aura), so the tracker settles at those and computes everything in between from the
	/// time passed. It does not own a timer: its owner arms one at GetNextEventTime.
	class BreathTracker final : public NonCopyable
	{
	public:
		/// Replaces the tuning values and starts over.
		void Configure(GameTime now, const BreathSettings& settings);

		/// Starts over at full breath. Whether the character is under water and what auras do stays.
		void Reset(GameTime now);

		/// Changes the current breath, limited to the maximum.
		void SetCurrent(GameTime now, float seconds);

		/// Tells whether the character is under water.
		void SetSubmerged(GameTime now, bool submerged);

		/// Changes the maximum in percent of the configured duration. The filled share stays the same, so nobody
		/// drowns at once because a buff ended. The maximum never gets below a tenth of the duration.
		/// @param percent The change (100 = twice as long, -50 = half as long).
		void SetMaxPercent(GameTime now, float percent);

		/// Switches breath off (water breathing, godmode, death). It is full while it is off.
		void SetDisabled(GameTime now, bool disabled);

		/// Takes the hits by drowning which were due up to now.
		/// @return Their number.
		[[nodiscard]] uint32 ConsumeDrowningHits(GameTime now);

		/// @return Seconds of breath left at the given time, assuming nothing changes until then.
		[[nodiscard]] float GetCurrent(GameTime now) const;

		/// @return The maximum in seconds.
		[[nodiscard]] float GetMax() const { return m_max; }

		/// @return Change per second at the given time: negative under water, 0 if nothing changes.
		[[nodiscard]] float GetRate(GameTime now) const;

		/// @return When something happens next (breath runs out, a hit is due, breath is full), or 0 for never.
		[[nodiscard]] GameTime GetNextEventTime(GameTime now) const;

		/// @return Whether the character is under water.
		[[nodiscard]] bool IsSubmerged() const { return m_submerged; }

		/// @return Whether breath is switched off.
		[[nodiscard]] bool IsDisabled() const { return m_disabled; }

		/// @return The tuning values.
		[[nodiscard]] const BreathSettings& GetSettings() const { return m_settings; }

	private:
		void Settle(GameTime now);

		[[nodiscard]] float GetRefillRate() const;

	private:
		BreathSettings m_settings;
		float m_current = 30.0f;
		float m_max = 30.0f;
		float m_percent = 0.0f;
		bool m_submerged = false;
		bool m_disabled = false;
		GameTime m_lastSettle = 0;

		/// When the next hit by drowning is due, 0 while there is breath left.
		GameTime m_nextHit = 0;
	};
}
