// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "character_order_journal.h"
#include "node_id.h"
#include "character_claims.h"

#include "base/non_copyable.h"
#include "game/game.h"

#include <map>
#include <memory>

namespace mmo
{
	class World;

	/// Knows the world nodes this worker has a link to.
	///
	/// **Threading:** single-threaded, exactly as PlayerManager -- see the note there before
	/// changing the realm server's thread count.
	class WorldManager final : public NonCopyable
	{
	public:
		/// @param storeNode See CharacterClaims.
		explicit WorldManager(MessageBus& bus, AfterWrites afterWrites, CharacterClaims::StoreNode storeNode);

		~WorldManager() override;

	public:
		/// Knows which characters this worker may use, and which world node simulates them.
		CharacterClaims& GetCharacterClaims() { return m_characterClaims; }

		/// Knows what world nodes were told about characters they are giving away.
		CharacterOrderJournal& GetOrderJournal() { return m_orderJournal; }

		/// Adds a node.
		void AddWorld(const std::shared_ptr<World>& added);

		/// Forgets a node that is lost.
		void RemoveWorld(const World& world);

		/// Gets a world node.
		/// @returns nullptr if the node is gone.
		std::shared_ptr<World> GetWorldById(NodeId nodeId) const;

		/// Gets a world node by the name it is registered with.
		/// @returns nullptr if there is none.
		std::shared_ptr<World> GetWorldByName(const String& name) const;

	private:
		CharacterClaims m_characterClaims;
		CharacterOrderJournal m_orderJournal;
		std::map<NodeId, std::shared_ptr<World>> m_worlds;
	};
}
