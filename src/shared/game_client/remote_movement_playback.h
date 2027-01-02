// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "game/movement_info.h"
#include "game/traversal.h"
#include "math/radian.h"
#include "math/vector3.h"

#include <deque>
#include <functional>
#include <vector>

namespace mmo
{
	/// @brief Movement speeds of a remote player, in units (radians for turn) per second.
	struct RemoteMovementSpeeds
	{
		float run = 0.0f;
		float backwards = 0.0f;
		float walk = 0.0f;
		float swim = 0.0f;
		float swimBackwards = 0.0f;
		float turn = 0.0f;
	};

	/// @brief Where and how a remote player is to be shown in this frame.
	struct RemoteMovementState
	{
		Vector3 position;				///< Where to show it. While it is on the ground, y is only close to the ground.
		Radian facing;
		Radian pitch;
		uint32 movementFlags = 0;
		Vector3 velocity;
		bool isFalling = false;

		/// Whether the way to position is a guess and not what the player's client reported. Guesses have
		/// to be swept against the world.
		bool isGuess = false;

		/// How far above or below position.y the ground can be.
		float groundRange = 0.0f;
	};

	/// @brief Plays back the movement packets of a remote player with a short delay.
	/// @details The client of a player reports every change of its movement at once and its position every
	/// 500 ms. Showing the player a moment late means that most of the time the next report is already here,
	/// so the way between two reports is known and nothing has to be corrected afterwards. That holds for any
	/// frame rate: where the player is depends on the time alone, not on the previous frame.
	///
	/// The delay follows how irregularly packets come in, which includes the time they wait for a slow frame.
	/// Only when no later report has come in yet is the last one continued. If that turns out wrong, the
	/// difference fades out.
	///
	/// Time is only what Sample is told, so this works without a clock. Main thread only.
	class RemoteMovementPlayback
	{
	public:
		/// @brief Forgets everything and starts from a state whose timestamp means nothing to this client,
		/// like the one an object is spawned with.
		void Start(const MovementInfo& info);

		/// @brief Adds a movement packet. Its timestamp has to be on this client's clock.
		void Add(const MovementInfo& info);

		/// @brief Forgets everything. Sample returns false until something is added.
		void Reset();

		/// @brief Advances the playback by one frame.
		/// @param deltaTime Seconds since the previous call.
		/// @param speeds Current speeds of the player.
		/// @param outState Receives what to show.
		/// @return False if nothing is known about the player yet.
		bool Sample(float deltaTime, const RemoteMovementSpeeds& speeds, RemoteMovementState& outState);

		/// @brief Tells where the player ended up being shown. Call after every successful Sample.
		void SetShownPosition(const Vector3& position);

		/// @brief How late the player is shown, in milliseconds.
		[[nodiscard]] float GetDelay() const { return static_cast<float>(m_delay); }

		/// @brief Sets the function that returns the updraft strength at a position (0 or less for none).
		void SetUpdraftProvider(std::function<float(const Vector3&)> provider) { m_updraftProvider = std::move(provider); }

		/// @brief Sets the glide settings of the player's glider.
		void SetTraversalSettings(const TraversalSettings& settings) { m_traversalSettings = settings; }

	private:
		/// A reported state.
		struct Snapshot
		{
			double time = 0.0;			///< Milliseconds, on the clock of the timestamps.
			MovementInfo info;
			float speedFactor = 1.0f;	///< Share of its speed the player made just before (a wall slows it down).
		};

		/// A state in between.
		struct Pose
		{
			Vector3 position;
			Radian facing;
			Vector3 velocity;
		};

		/// Takes in the packets that were added since the last frame. Returns whether there were any.
		bool AcceptPending(const RemoteMovementSpeeds& speeds);

		/// Starts a new time line that reaches the given timestamp after the current delay.
		void StartTimeLine(double timestamp);

		/// Measures how irregularly packets come in and derives the delay from it.
		void MeasureTransit(double transit);

		/// Moves the play position on by the given milliseconds and steers it towards the wanted delay.
		void Advance(double milliseconds);

		/// Drops the snapshots that are over.
		void Prune();

		/// The state at the play position, without the fading difference.
		RemoteMovementState Evaluate(const RemoteMovementSpeeds& speeds) const;

		/// Continues a snapshot for some seconds.
		Pose Continue(const Snapshot& snapshot, float seconds, const RemoteMovementSpeeds& speeds) const;

	private:
		/// The snapshot that is playing and those after it.
		std::deque<Snapshot> m_snapshots;
		std::vector<MovementInfo> m_pending;

		double m_clock = 0.0;		///< Time passed on this client.
		double m_playTime = 0.0;	///< Play position, on the clock of the timestamps.
		double m_delay = 200.0;

		/// Arrival minus timestamp of the latest packets. Only differences between them mean something.
		std::deque<double> m_transits;
		double m_fastestTransit = 0.0;

		bool m_hasShownPosition = false;
		Vector3 m_shownPosition;
		RemoteMovementState m_lastState;	///< What Sample returned last.
		Vector3 m_difference;				///< What is shown minus what should be. Fades out.
		float m_differenceSeconds = 0.0f;	///< How long there has been a noticeable one on a known way.

		std::function<float(const Vector3&)> m_updraftProvider;
		TraversalSettings m_traversalSettings;
	};
}
