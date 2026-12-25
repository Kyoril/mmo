// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "unwritten_saves.h"

#include <algorithm>
#include <utility>

namespace mmo
{
	namespace
	{
		/// Whether a save contains everything an older one of the same stay does.
		bool Replaces(const uint8 opCode, const uint32 quest, const UnwrittenSaves::Save& older)
		{
			switch (opCode)
			{
			case auth::world_realm_packet::QuestData:
				return older.opCode == opCode && older.quest == quest;
			case auth::world_realm_packet::SaveInventoryItems:
				return older.opCode == opCode || older.opCode == auth::world_realm_packet::DeleteInventoryItems;
			case auth::world_realm_packet::DeleteInventoryItems:
				return false;
			default:
				return older.opCode == opCode;
			}
		}
	}

	const UnwrittenSaves::Save& UnwrittenSaves::Add(const uint64 character, const WorkerId worker, const uint32 stay, const uint8 opCode, const uint32 quest,
		std::vector<char> content)
	{
		std::vector<Save>& saves = m_characters[character][{ worker, stay }];
		m_count -= std::erase_if(saves, [opCode, quest](const Save& older) { return Replaces(opCode, quest, older); });
		++m_count;
		return saves.emplace_back(Save{ m_nextNumber++, opCode, quest, std::move(content) });
	}

	std::optional<uint8> UnwrittenSaves::Remove(const uint64 character, const uint64 number)
	{
		const auto it = m_characters.find(character);
		if (it == m_characters.end())
		{
			return std::nullopt;
		}

		for (auto stay = it->second.begin(); stay != it->second.end(); ++stay)
		{
			std::vector<Save>& saves = stay->second;
			const auto save = std::ranges::find(saves, number, &Save::number);
			if (save == saves.end())
			{
				continue;
			}

			const uint8 opCode = save->opCode;
			saves.erase(save);
			--m_count;
			if (saves.empty())
			{
				it->second.erase(stay);
			}
			if (it->second.empty())
			{
				m_characters.erase(it);
			}
			return opCode;
		}
		return std::nullopt;
	}

	std::vector<UnwrittenSaves::Save> UnwrittenSaves::Get(const uint64 character, const WorkerId worker, const uint32 stay) const
	{
		const auto it = m_characters.find(character);
		if (it == m_characters.end())
		{
			return {};
		}
		const auto saves = it->second.find({ worker, stay });
		return saves != it->second.end() ? saves->second : std::vector<Save>();
	}

	void UnwrittenSaves::Write(auth::OutgoingPacket& packet, const uint64 character, const Save& save)
	{
		packet.Start(save.opCode);
		packet << io::write<uint64>(save.number) << io::write<uint64>(character) << io::write_range(save.content);
		packet.Finish();
	}

	void UnwrittenSaves::Clear()
	{
		m_characters.clear();
		m_count = 0;
	}
}
