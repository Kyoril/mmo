// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "instance_override.h"

#include "base/non_copyable.h"
#include "base/typedefs.h"
#include "game/game.h"
#include "game_protocol/game_protocol.h"
#include "math/vector3.h"

#include <functional>
#include <memory>
#include <optional>

namespace mmo
{
	class MessageBus;

	/// The change of the map a character has asked for. Placement holds a place before the world node lets the character
	/// go; without one it stays where it is and hears why.
	class MapChange final : public NonCopyable
	{
	public:
		struct Question
		{
			/// Number of the world node for this question.
			uint32 number = 0;

			MapId map = 0;
			Vector3 position;
			float facing = 0.0f;

			/// Whether the first landing costs no health, because the character is moved in midair.
			bool landsSafely = false;

			/// Language of the client, see LocaleIndex.
			uint8 locale = 0;
			bool isGameMaster = false;

			/// Instance of the player a game master follows, or nil. An override comes first.
			InstanceId followed;
		};

		/// @param refusal Why there is no place, or nothing if there is one.
		using Answered = std::function<void(const Question& question, std::optional<game::world_notice::Type> refusal)>;

	public:
		explicit MapChange(MessageBus& bus);

		/// Asks placement for a place. A place held for an older question is given back, and that one is not answered any more.
		/// @param answered Called once, maybe at once, unless the change is cancelled or asked for anew before.
		void Ask(uint64 character, uint64 session, const Question& question, Answered answered);

		/// The character does not go: it left the world, or its world node is gone. Forgets the override as well.
		void Cancel();

		/// The character is off its old map and goes to the new one now. The held place is taken by PlaceCharacter.
		/// @returns The instance it has to join, if there is an override for this map.
		std::optional<InstanceId> Finish(MapId map);

		/// The next change to the map of the override has to join its instance. Forgotten with a refusal.
		void SetOverride(const InstanceOverride& instance) { m_override = instance; }

	private:
		struct Pending
		{
			uint64 character = 0;
			uint64 session = 0;
			Question question;
			Answered answered;
		};

		/// Gives the place back that is or may be held.
		void DropPlace();

		void OnAnswer(bool isAnswered, bool isHeld);

	private:
		MessageBus& m_bus;

		/// The current question, also after it was granted. Shared so that the answer to an older one finds nothing.
		std::shared_ptr<Pending> m_pending;

		std::optional<InstanceOverride> m_override;
	};
}
