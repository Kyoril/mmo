// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "shard_match.h"

#include "base/non_copyable.h"

#include <memory>
#include <vector>

namespace mmo
{
	/// A unit or object as the crossfade between two shards sees it.
	class ShardFadeTarget : public NonCopyable
	{
	public:
		~ShardFadeTarget() override = default;

	public:
		/// What it is and where it stands.
		[[nodiscard]] virtual ShardStandIn Describe() const = 0;

		/// Whether its model is there.
		[[nodiscard]] virtual bool IsShown() const = 0;

		/// Whether the world it belongs to has removed it.
		[[nodiscard]] virtual bool IsRemoved() const = 0;

		/// How much of it is to be seen, from 0 to 1.
		[[nodiscard]] virtual float GetOpacity() const = 0;
		virtual void SetOpacity(float opacity) = 0;

		/// Its shard is gone: it is only there to be looked at from now on.
		virtual void LeaveWorld() = 0;

		/// It is about to vanish. Nobody may stand on it any more.
		virtual void BeginFadeOut() = 0;

		/// Keeps something alive that no longer belongs to the world.
		/// @param deltaTime Seconds since the last call.
		virtual void Update(float deltaTime) = 0;
	};

	/// Exchanges the units and objects around the player when the character changes to another shard.
	/// What stands at the same place in both shards is exchanged in one frame, everything else fades.
	class ShardCrossfade final : public NonCopyable
	{
	public:
		/// How long something fades.
		static constexpr float FadeSeconds = 0.5f;

		/// How long an old unit waits for the model of its stand-in after the arrival.
		static constexpr float MaxModelSeconds = 2.0f;

	public:
		/// The character has left a shard.
		/// @param old What was around it there. It stays to be seen until the arrival.
		void Begin(std::vector<std::shared_ptr<ShardFadeTarget>> old);

		/// The new shard shows something.
		void Add(std::shared_ptr<ShardFadeTarget> target);

		/// The new shard has shown everything around the character.
		void SetArrived();

		/// To be called once per frame, before it is drawn.
		/// @param deltaTime Seconds since the last call.
		void Update(float deltaTime);

		/// Ends all fades at once.
		void Clear();

		/// Whether something is still being exchanged.
		[[nodiscard]] bool IsActive() const { return !m_leaving.empty() || !m_coming.empty(); }

	private:
		/// Something of an old shard.
		struct Leaving
		{
			std::shared_ptr<ShardFadeTarget> target;

			/// What takes its place, if anything does.
			std::shared_ptr<ShardFadeTarget> standIn;
			bool isFading { false };
		};

		static void StartFading(Leaving& leaving);

	private:
		std::vector<Leaving> m_leaving;

		/// What fades in.
		std::vector<std::shared_ptr<ShardFadeTarget>> m_coming;
		bool m_hasArrived { true };
		float m_secondsSinceArrival { 0.0f };
	};
}
