// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "unwritten_saves.h"

#include <algorithm>
#include <ranges>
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
			case auth::world_realm_packet::MailDraft:
				return false;
			default:
				return older.opCode == opCode;
			}
		}
	}

	const UnwrittenSaves::Save& UnwrittenSaves::Add(const uint64 character, const WorkerId worker, const CharacterStay& stay, const uint8 opCode, const uint32 quest,
		std::vector<char> content)
	{
		StaySaves& kept = m_characters[character][stay];
		kept.worker = worker;
		m_count -= std::erase_if(kept.saves, [opCode, quest](const Save& older) { return Replaces(opCode, quest, older); });
		++m_count;
		return kept.saves.emplace_back(Save{ m_nextNumber++, opCode, quest, std::move(content) });
	}

	std::optional<uint8> UnwrittenSaves::Remove(const uint64 character, const uint64 number)
	{
		const auto it = m_characters.find(character);
		if (it == m_characters.end())
		{
			return std::nullopt;
		}

		for (auto& [stay, kept] : it->second)
		{
			const auto save = std::ranges::find(kept.saves, number, &Save::number);
			if (save == kept.saves.end())
			{
				continue;
			}

			const uint8 opCode = save->opCode;
			kept.saves.erase(save);
			--m_count;
			if (kept.saves.empty())
			{
				Forget(character, CharacterStay(stay));
			}
			return opCode;
		}
		return std::nullopt;
	}

	std::vector<UnwrittenSaves::Save> UnwrittenSaves::Get(const uint64 character, const CharacterStay& stay) const
	{
		const auto it = m_characters.find(character);
		if (it == m_characters.end())
		{
			return {};
		}
		const auto kept = it->second.find(stay);
		return kept != it->second.end() ? kept->second.saves : std::vector<Save>();
	}

	std::vector<std::pair<uint64, CharacterStay>> UnwrittenSaves::GetStaysOf(const WorkerId worker) const
	{
		std::vector<std::pair<uint64, CharacterStay>> found;
		for (const auto& [character, stays] : m_characters)
		{
			for (const auto& [stay, kept] : stays)
			{
				if (kept.worker == worker)
				{
					found.emplace_back(character, stay);
				}
			}
		}
		return found;
	}

	void UnwrittenSaves::SetLeft(const WorkerId worker)
	{
		for (auto& [character, stays] : m_characters)
		{
			for (auto& [stay, kept] : stays)
			{
				kept.isLeft |= kept.worker == worker;
			}
		}
	}

	std::vector<std::pair<uint64, CharacterStay>> UnwrittenSaves::GetLeft() const
	{
		std::vector<std::pair<uint64, CharacterStay>> found;
		for (const auto& [character, stays] : m_characters)
		{
			for (const auto& [stay, kept] : stays | std::views::reverse)
			{
				if (kept.isLeft)
				{
					found.emplace_back(character, stay);
				}
			}
		}
		return found;
	}

	std::vector<NodeReport::Character> UnwrittenSaves::GetUnconfirmed() const
	{
		std::vector<NodeReport::Character> found;
		for (const auto& [character, stays] : m_characters)
		{
			for (const auto& [stay, kept] : stays | std::views::reverse)
			{
				if (!kept.isLeft)
				{
					found.push_back({ character, kept.worker, stay });
					break;
				}
			}
		}
		return found;
	}

	void UnwrittenSaves::Forget(const uint64 character, const CharacterStay& stay)
	{
		const auto it = m_characters.find(character);
		if (it == m_characters.end())
		{
			return;
		}

		if (const auto kept = it->second.find(stay); kept != it->second.end())
		{
			m_count -= kept->second.saves.size();
			it->second.erase(kept);
		}
		if (it->second.empty())
		{
			m_characters.erase(it);
		}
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
