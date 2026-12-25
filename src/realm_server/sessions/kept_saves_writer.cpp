// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "kept_saves_writer.h"

#include "auth_protocol/auth_protocol.h"
#include "base/utilities.h"
#include "binary_io/memory_source.h"
#include "game_server/pets/persistent_pet.h"
#include "log/default_log_levels.h"

#include <memory>
#include <utility>

namespace mmo
{
	KeptSavesWriter::KeptSavesWriter(const CharacterWriter& writer, AsyncPetDatabase& pets)
		: m_writer(writer)
		, m_pets(pets)
	{
	}

	void KeptSavesWriter::Write(const KeptSaves& kept, std::function<void()> done) const
	{
		const uint64 character = kept.of.character;

		// One more than there are, so that it is not done before all of them are on their way.
		const auto finishOne = [remaining = std::make_shared<size_t>(kept.saves.size() + 1), done = std::move(done)]()
		{
			if (--*remaining == 0)
			{
				done();
			}
		};
		for (const KeptSaves::Save& save : kept.saves)
		{
			const auto written = [character, opCode = save.opCode, finishOne](const SaveResult result)
			{
				if (result != SaveResult::Written)
				{
					ELOG("A kept save (packet " << static_cast<uint32>(opCode) << ") of character " << log_hex_digit(character) << " is lost, result " << static_cast<uint32>(result));
				}
				finishOne();
			};
			if (!WriteOne(character, kept.session, save, written))
			{
				ELOG("A kept save (packet " << static_cast<uint32>(save.opCode) << ") of character " << log_hex_digit(character) << " cannot be read");
				finishOne();
			}
		}
		finishOne();
	}

	bool KeptSavesWriter::WriteOne(const uint64 character, const uint64 session, const KeptSaves::Save& save, CharacterWriter::Done done) const
	{
		io::MemorySource source(save.content);
		io::Reader content(source);
		switch (save.opCode)
		{
		case auth::world_realm_packet::CharacterData:
			return m_writer.WriteCharacter(character, session, content, std::move(done));
		case auth::world_realm_packet::QuestData:
			return m_writer.WriteQuest(character, session, content, std::move(done));
		case auth::world_realm_packet::SaveInventoryItems:
			return m_writer.WriteInventory(character, session, content, std::move(done));
		case auth::world_realm_packet::DeleteInventoryItems:
			return m_writer.WriteInventoryRemoval(character, session, content, std::move(done));
		case auth::world_realm_packet::PetData:
		{
			std::vector<PersistentPetData> pets;
			if (!ReadPersistentPets(content, pets))
			{
				return false;
			}

			// Nobody here knows which pets are gone, but the node always sends all there are.
			const auto failed = [done]() { done(SaveResult::Failed); };
			m_pets.asyncRequestKeyedOrFail(character, std::move(done), failed, &IPetDatabase::SaveCharacterPets, character, session, std::move(pets), std::vector<uint64>(), true);
			return true;
		}
		default:
			return false;
		}
	}
}
