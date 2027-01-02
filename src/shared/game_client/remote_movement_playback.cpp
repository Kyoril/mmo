// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "remote_movement_playback.h"

#include "math/quaternion.h"

#include <algorithm>
#include <cmath>

namespace mmo
{
	namespace
	{
		/// Limits of the delay in milliseconds, and what is added to the measured irregularity.
		constexpr double MinDelay = 200.0;
		constexpr double MaxDelay = 1000.0;
		constexpr double DelayReserve = 120.0;

		/// Number of packets the irregularity is measured over.
		constexpr size_t MaxTransits = 20;

		/// A transit that differs by more than this is a new time line (the clocks were adjusted).
		constexpr double NewTimeLineMs = 3000.0;

		/// How much faster or slower the playback may run to get to the wanted delay.
		constexpr double MaxRateChange = 0.1;

		/// A play position this far off is not reached by running faster.
		constexpr double MaxCatchUpMs = 2000.0;

		/// The last report is continued for this long, after that the player stands.
		constexpr float MaxGuessSeconds = 1.5f;
		constexpr float MaxGlideGuessSeconds = 10.0f;

		/// Half-life of a difference between what was shown and what turned out to be right.
		constexpr float DifferenceHalfLife = 0.12f;

		/// A difference larger than this fades around obstacles, for so long. After that it goes through: the
		/// world can look different here (a door that is open for one client only).
		constexpr float NoticeableDifference = 0.05f;
		constexpr float MaxObstructedSeconds = 1.0f;

		/// Further than this is a teleport.
		constexpr float TeleportDistance = 8.0f;

		/// Time a standing player takes to get to a slightly different position or facing.
		constexpr float SettleSeconds = 0.15f;

		/// The scaled gravity of UnitMovement.
		constexpr float Gravity = -9.8f * 2.0f;
		constexpr float GlideStepSeconds = 1.0f / 60.0f;

		constexpr float Pi = 3.14159265f;

		float shortestTurn(const Radian& from, const Radian& to)
		{
			return std::remainder(to.GetValueRadians() - from.GetValueRadians(), 2.0f * Pi);
		}

		bool isOnGround(const RemoteMovementState& state)
		{
			return !state.isFalling && (state.movementFlags & movement_flags::Swimming) == 0;
		}

		float getHorizontalDistance(const Vector3& a, const Vector3& b)
		{
			return std::hypot(a.x - b.x, a.z - b.z);
		}

		/// How much of a change that only happens at the end of an interval is done.
		float getSettleProgress(const float seconds, const float duration)
		{
			const float settle = std::min(duration, SettleSeconds);
			return settle > 0.0f ? std::clamp((seconds - (duration - settle)) / settle, 0.0f, 1.0f) : 1.0f;
		}

		/// Turn rate the movement flags stand for.
		float getTurnRate(const uint32 flags, const RemoteMovementSpeeds& speeds)
		{
			float rate = 0.0f;
			if (flags & movement_flags::TurnLeft)
			{
				rate += speeds.turn;
			}
			if (flags & movement_flags::TurnRight)
			{
				rate -= speeds.turn;
			}
			return rate;
		}

		/// Velocity the movement flags stand for, without gravity. Mirrors the input code of the player's own client.
		Vector3 getFlagVelocity(const MovementInfo& info, const RemoteMovementSpeeds& speeds)
		{
			const uint32 flags = info.movementFlags;
			const Quaternion orientation(info.facing, Vector3::UnitY);
			const Vector3 forward = orientation * Vector3::UnitX;
			const Vector3 right = orientation * Vector3::UnitZ;

			Vector3 direction = Vector3::Zero;
			if (flags & movement_flags::Forward)
			{
				direction += forward;
			}
			if (flags & movement_flags::Backward)
			{
				direction -= forward;
			}
			if (flags & movement_flags::StrafeLeft)
			{
				direction -= right;
			}
			if (flags & movement_flags::StrafeRight)
			{
				direction += right;
			}

			const bool swimming = info.IsSwimming();
			if (swimming && (flags & (movement_flags::Forward | movement_flags::Backward)))
			{
				direction = Quaternion(info.pitch, right) * direction;
			}
			if (swimming && (flags & movement_flags::Ascending))
			{
				direction += Vector3::UnitY;
			}

			// Diagonal movement is not faster.
			const float length = direction.GetLength();
			if (length < 0.001f)
			{
				return Vector3::Zero;
			}

			// Walk mode does not change the speed of walking backwards.
			const bool backwards = (flags & movement_flags::Backward) && !(flags & movement_flags::Forward);
			float speed = (flags & movement_flags::WalkMode) ? speeds.walk : speeds.run;
			if (swimming)
			{
				speed = backwards ? speeds.swimBackwards : speeds.swim;
			}
			else if (backwards)
			{
				speed = speeds.backwards;
			}

			return direction * (speed / length);
		}

		/// Share of its speed a player made between two reports with the same movement. Somebody who runs
		/// against a wall stays there, which the flags do not tell.
		float measureSpeedFactor(const MovementInfo& from, const MovementInfo& to, const float seconds, const RemoteMovementSpeeds& speeds)
		{
			constexpr float shortestInterval = 0.2f;
			constexpr float longestInterval = 1.5f;
			constexpr float sameDirection = 0.3f;
			if (from.movementFlags != to.movementFlags || from.IsFalling() || from.IsTurning() ||
				seconds < shortestInterval || seconds > longestInterval ||
				std::abs(shortestTurn(from.facing, to.facing)) > sameDirection)
			{
				return 1.0f;
			}

			const float expected = getFlagVelocity(from, speeds).GetLength() * seconds;
			if (expected < 0.1f)
			{
				return 1.0f;
			}

			constexpr float fullSpeed = 0.9f;
			const float made = (to.position - from.position).GetLength() / expected;
			return made > fullSpeed ? 1.0f : made;
		}
	}

	void RemoteMovementPlayback::Start(const MovementInfo& info)
	{
		Reset();

		Snapshot snapshot;
		snapshot.time = m_playTime;
		snapshot.info = info;
		m_snapshots.push_back(snapshot);
	}

	void RemoteMovementPlayback::Add(const MovementInfo& info)
	{
		m_pending.push_back(info);
	}

	void RemoteMovementPlayback::Reset()
	{
		m_snapshots.clear();
		m_pending.clear();
		m_transits.clear();
		m_hasShownPosition = false;
		m_lastState = RemoteMovementState();
		m_difference = Vector3::Zero;
		m_differenceSeconds = 0.0f;
	}

	bool RemoteMovementPlayback::Sample(const float deltaTime, const RemoteMovementSpeeds& speeds, RemoteMovementState& outState)
	{
		// The packets of this frame came in at some point during it. Counting them as arrived at its end makes
		// the length of the frames a part of the measured irregularity.
		const double milliseconds = static_cast<double>(deltaTime) * 1000.0;
		m_clock += milliseconds;

		const bool changed = AcceptPending(speeds);
		if (m_snapshots.empty())
		{
			return false;
		}

		if (changed && m_hasShownPosition)
		{
			// The new reports can tell another way than the one shown so far. Go on from there.
			Prune();
			const RemoteMovementState state = Evaluate(speeds);
			m_difference = m_shownPosition - state.position;
			if (isOnGround(state))
			{
				m_difference.y = 0.0f;
			}
			if (m_difference.GetLength() > TeleportDistance)
			{
				m_difference = Vector3::Zero;
			}
		}

		Advance(milliseconds);
		Prune();

		m_difference *= std::exp2(-deltaTime / DifferenceHalfLife);
		if (m_difference.GetLength() < 0.001f)
		{
			m_difference = Vector3::Zero;
		}

		m_lastState = Evaluate(speeds);
		m_lastState.position += m_difference;
		const float difference = m_difference.GetLength();
		m_lastState.groundRange += difference;
		m_differenceSeconds = difference > NoticeableDifference && !m_lastState.isGuess ? m_differenceSeconds + deltaTime : 0.0f;
		if (m_differenceSeconds > 0.0f && m_differenceSeconds < MaxObstructedSeconds)
		{
			m_lastState.isGuess = true;
		}
		outState = m_lastState;
		return true;
	}

	void RemoteMovementPlayback::SetShownPosition(const Vector3& position)
	{
		// Something was in the way of a guess: that is where the difference starts from.
		if (m_hasShownPosition && m_lastState.isGuess)
		{
			Vector3 blocked = position - m_lastState.position;
			if (isOnGround(m_lastState))
			{
				blocked.y = 0.0f;
			}
			m_difference += blocked;
		}

		m_shownPosition = position;
		m_hasShownPosition = true;
	}

	bool RemoteMovementPlayback::AcceptPending(const RemoteMovementSpeeds& speeds)
	{
		if (m_pending.empty())
		{
			return false;
		}

		for (const MovementInfo& info : m_pending)
		{
			const double timestamp = static_cast<double>(info.timestamp);
			const double transit = m_clock - timestamp;
			if (m_transits.empty() || std::abs(transit - m_transits.back()) > NewTimeLineMs)
			{
				StartTimeLine(timestamp);
			}
			MeasureTransit(transit);

			Snapshot snapshot;
			snapshot.time = timestamp;
			snapshot.info = info;
			if (!m_snapshots.empty())
			{
				// The connection keeps the order, only the clocks are adjusted now and then.
				const Snapshot& last = m_snapshots.back();
				snapshot.time = std::max(snapshot.time, last.time);
				snapshot.speedFactor = measureSpeedFactor(last.info, info,
					static_cast<float>((snapshot.time - last.time) / 1000.0), speeds);
			}
			m_snapshots.push_back(snapshot);
		}

		m_pending.clear();
		return true;
	}

	void RemoteMovementPlayback::StartTimeLine(const double timestamp)
	{
		m_transits.clear();

		const double playTime = m_snapshots.empty() ? timestamp : timestamp - m_delay;
		for (Snapshot& snapshot : m_snapshots)
		{
			snapshot.time += playTime - m_playTime;
		}
		m_playTime = playTime;
	}

	void RemoteMovementPlayback::MeasureTransit(const double transit)
	{
		m_transits.push_back(transit);
		if (m_transits.size() > MaxTransits)
		{
			m_transits.pop_front();
		}

		// One late packet alone, like after a single long frame, is no reason to show everything later.
		double slowest = m_transits.front();
		double secondSlowest = m_transits.front();
		m_fastestTransit = m_transits.front();
		for (size_t i = 1; i < m_transits.size(); ++i)
		{
			const double value = m_transits[i];
			m_fastestTransit = std::min(m_fastestTransit, value);
			if (value > slowest)
			{
				secondSlowest = slowest;
				slowest = value;
			}
			else if (i == 1 || value > secondSlowest)
			{
				secondSlowest = value;
			}
		}

		m_delay = std::clamp(DelayReserve + secondSlowest - m_fastestTransit, MinDelay, MaxDelay);
	}

	void RemoteMovementPlayback::Advance(const double milliseconds)
	{
		m_playTime += milliseconds;
		if (m_transits.empty())
		{
			return;
		}

		const double wanted = m_clock - m_fastestTransit - m_delay;
		const double earliest = m_snapshots.front().time;
		const MovementInfo& playing = m_snapshots.front().info;
		const bool stands = m_snapshots.size() == 1 && !playing.IsChangingPosition() && !playing.IsTurning();
		const double error = wanted - m_playTime;
		if (stands || std::abs(error) > MaxCatchUpMs)
		{
			// Nobody sees the time jump while nothing moves.
			m_playTime = std::max(wanted, earliest);
			return;
		}

		const double change = milliseconds * MaxRateChange;
		m_playTime += std::clamp(error, -change, change);
	}

	void RemoteMovementPlayback::Prune()
	{
		while (m_snapshots.size() > 1 && m_snapshots[1].time <= m_playTime)
		{
			m_snapshots.pop_front();
		}
	}

	RemoteMovementState RemoteMovementPlayback::Evaluate(const RemoteMovementSpeeds& speeds) const
	{
		const Snapshot& from = m_snapshots.front();
		const bool moving = from.info.IsChangingPosition();
		const float seconds = static_cast<float>(std::max(0.0, m_playTime - from.time) / 1000.0);

		RemoteMovementState state;
		state.movementFlags = from.info.movementFlags;
		state.pitch = from.info.pitch;
		state.isFalling = from.info.IsFalling();
		state.groundRange = 0.3f;

		if (m_snapshots.size() > 1)
		{
			const Snapshot& to = m_snapshots[1];
			const float duration = static_cast<float>((to.time - from.time) / 1000.0);
			const Pose end = Continue(from, duration, speeds);
			const Vector3 error = to.info.position - end.position;
			if (duration > 0.0f && error.GetLength() < TeleportDistance + (end.position - from.info.position).GetLength())
			{
				// Continue the report so that it ends at the next one. For a straight way that is the
				// line between the two, for a jump or a curve it keeps the shape.
				const float progress = std::clamp(seconds / duration, 0.0f, 1.0f);
				const float settled = getSettleProgress(seconds, duration);
				const Pose pose = Continue(from, std::min(seconds, duration), speeds);
				state.position = pose.position + error * (moving ? progress : settled);
				state.facing = Radian(pose.facing.GetValueRadians() +
					shortestTurn(end.facing, to.info.facing) * (from.info.IsTurning() ? progress : settled));
				state.pitch = Radian(from.info.pitch.GetValueRadians() +
					shortestTurn(from.info.pitch, to.info.pitch) * (to.info.IsSwimming() ? progress : 0.0f));
				state.velocity = pose.velocity;

				// Between two reports the ground can rise and fall again as steeply as one can walk.
				constexpr float steepestGround = 1.2f;
				state.groundRange += steepestGround * std::min(
					getHorizontalDistance(state.position, from.info.position),
					getHorizontalDistance(state.position, to.info.position));
				return state;
			}
		}

		const float maxSeconds = from.info.IsGliding() ? MaxGlideGuessSeconds : MaxGuessSeconds;
		const Pose pose = Continue(from, std::min(seconds, maxSeconds), speeds);
		state.position = pose.position;
		state.facing = pose.facing;
		state.velocity = pose.velocity;
		state.isGuess = moving;
		if (moving && seconds > maxSeconds)
		{
			// Nothing was heard for too long.
			state.movementFlags &= ~(movement_flags::PositionChanging | movement_flags::Turning);
			state.velocity = Vector3::Zero;
			state.isFalling = false;
		}

		return state;
	}

	RemoteMovementPlayback::Pose RemoteMovementPlayback::Continue(const Snapshot& snapshot, const float seconds, const RemoteMovementSpeeds& speeds) const
	{
		const MovementInfo& info = snapshot.info;
		const float turnRate = getTurnRate(info.movementFlags, speeds);
		Vector3 velocity = getFlagVelocity(info, speeds) * snapshot.speedFactor;

		Pose pose;
		pose.position = info.position;
		pose.facing = Radian(info.facing.GetValueRadians() + turnRate * seconds);

		if (info.IsFalling() && info.IsGliding())
		{
			// The glide model of the player's own client. The jump velocity of a glider is its velocity.
			Vector3 glide = info.jumpVelocity;
			for (float remaining = seconds; remaining > 0.0f; remaining -= GlideStepSeconds)
			{
				const float step = std::min(remaining, GlideStepSeconds);
				const float updraft = m_updraftProvider ? m_updraftProvider(pose.position) : 0.0f;
				glide = StepGlideVelocity(glide, velocity, updraft, m_traversalSettings, step);
				pose.position += glide * step;
			}
			pose.velocity = glide;
			return pose;
		}

		if (info.IsFalling())
		{
			// Without input the character keeps the speed it jumped with.
			if (velocity.IsZero())
			{
				velocity = Vector3(info.jumpVelocity.x, 0.0f, info.jumpVelocity.z);
			}
			velocity.y = info.jumpVelocity.y + Gravity * static_cast<float>(info.fallTime) / 1000.0f;
		}

		if (std::abs(turnRate) > 0.001f)
		{
			// Running while turning is an arc.
			const float angle = turnRate * seconds;
			const float sine = std::sin(angle);
			const float cosine = std::cos(angle);
			pose.position.x += (velocity.x * sine + velocity.z * (1.0f - cosine)) / turnRate;
			pose.position.z += (velocity.z * sine - velocity.x * (1.0f - cosine)) / turnRate;
			pose.position.y += velocity.y * seconds;
			velocity = Vector3(velocity.x * cosine + velocity.z * sine, velocity.y, velocity.z * cosine - velocity.x * sine);
		}
		else
		{
			pose.position += velocity * seconds;
		}

		if (info.IsFalling())
		{
			pose.position.y += 0.5f * Gravity * seconds * seconds;
			velocity.y += Gravity * seconds;
		}

		pose.velocity = velocity;
		return pose;
	}
}
