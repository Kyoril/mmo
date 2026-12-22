// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "shard_crossfade.h"

namespace mmo
{
	class GameObjectC;

	/// Lets a unit or world object fade while the character changes to another shard.
	class GameObjectFadeTarget final : public ShardFadeTarget
	{
	public:
		explicit GameObjectFadeTarget(std::shared_ptr<GameObjectC> object);

	public:
		/// @copydoc ShardFadeTarget::Describe
		[[nodiscard]] ShardStandIn Describe() const override;

		/// @copydoc ShardFadeTarget::IsShown
		[[nodiscard]] bool IsShown() const override;

		/// @copydoc ShardFadeTarget::IsRemoved
		[[nodiscard]] bool IsRemoved() const override;

		/// @copydoc ShardFadeTarget::GetOpacity
		[[nodiscard]] float GetOpacity() const override { return m_opacity; }

		/// @copydoc ShardFadeTarget::SetOpacity
		void SetOpacity(float opacity) override;

		/// @copydoc ShardFadeTarget::LeaveWorld
		void LeaveWorld() override;

		/// @copydoc ShardFadeTarget::BeginFadeOut
		void BeginFadeOut() override;

		/// @copydoc ShardFadeTarget::Update
		void Update(float deltaTime) override;

	private:
		std::shared_ptr<GameObjectC> m_object;
		float m_opacity { 1.0f };
	};
}
