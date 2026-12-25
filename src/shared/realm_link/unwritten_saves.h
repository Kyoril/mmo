// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "worker_id.h"

#include "auth_protocol/auth_protocol.h"
#include "base/typedefs.h"

#include <map>
#include <optional>
#include <unordered_map>
#include <vector>

namespace mmo
{
	/// What a world node has saved but the realm has not confirmed yet. If the worker of a character is lost, somebody else can still
	/// write it. Only what is still needed is kept: a newer save replaces those it contains.
	class UnwrittenSaves final
	{
	public:
		struct Save
		{
			/// Rises with every save of this node.
			uint64 number = 0;

			/// What kind of save it is, see auth::realm_world_packet::SaveDone.
			uint8 opCode = 0;

			/// The quest, if it is about one.
			uint32 quest = 0;

			/// The packet from behind the character.
			std::vector<char> content;
		};

	public:
		/// Keeps a save.
		/// @param worker,stay The worker that sent the character, and the number it gave to this stay on the node.
		/// @returns It, valid until the next call.
		const Save& Add(uint64 character, WorkerId worker, uint32 stay, uint8 opCode, uint32 quest, std::vector<char> content);

		/// The realm is done with a save, whether it is written or not.
		/// @returns What kind it was, or nothing if a newer one has replaced it.
		std::optional<uint8> Remove(uint64 character, uint64 number);

		/// Gets what is kept of a stay, the oldest first.
		[[nodiscard]] std::vector<Save> Get(uint64 character, WorkerId worker, uint32 stay) const;

		/// Gets the number of saves.
		[[nodiscard]] size_t GetCount() const { return m_count; }

		void Clear();

		/// Writes the packet of a save.
		static void Write(auth::OutgoingPacket& packet, uint64 character, const Save& save);

	private:
		/// The stays of two workers can have the same number.
		using Stay = std::pair<WorkerId, uint32>;

		uint64 m_nextNumber = 1;
		size_t m_count = 0;

		/// By character. Nothing in it is empty.
		std::unordered_map<uint64, std::map<Stay, std::vector<Save>>> m_characters;
	};
}
