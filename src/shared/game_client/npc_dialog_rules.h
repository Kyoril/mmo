// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

namespace mmo::npc_dialog_rules
{
	/// \brief What decides whether an open npc dialog (gossip, quest, vendor, trainer, bank) may stay open.
	struct DialogState
	{
		/// Whether the player is alive.
		bool playerAlive = false;
		/// Whether the client still knows the npc. An npc that despawned or left the view is not known anymore.
		bool npcPresent = false;
		/// Whether the npc is within the distance at which the player can talk to it.
		bool npcInRange = false;
		/// Whether the npc is alive.
		bool npcAlive = false;
		/// Whether the npc is in combat.
		bool npcInCombat = false;
		/// Whether the player and the npc are enemies.
		bool npcHostile = false;
	};

	/// \brief Whether an open npc dialog has to close because the npc would not talk to the player anymore.
	///
	/// These are the conditions under which the server refuses to open a dialog (GameUnitS::IsInteractable),
	/// so every button of a dialog that violates one of them would do nothing.
	/// \param state The current state of the player and the npc.
	inline bool MustClose(const DialogState& state)
	{
		return !state.playerAlive || !state.npcPresent || !state.npcInRange ||
			!state.npcAlive || state.npcInCombat || state.npcHostile;
	}
}
