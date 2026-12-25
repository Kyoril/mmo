// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "character_writer.h"

#include "realm_link/kept_saves.h"

#include <functional>

namespace mmo
{
	/// Writes what a world node kept of a character whose own worker is lost. Nobody plays the character meanwhile, so it only goes to
	/// the database.
	class KeptSavesWriter final : public NonCopyable
	{
	public:
		explicit KeptSavesWriter(const CharacterWriter& writer, AsyncPetDatabase& pets);

	public:
		/// Writes the saves in their order, and the others also if one of them fails.
		/// @param done Called once, when nothing is on its way to the database any more.
		void Write(const KeptSaves& kept, std::function<void()> done) const;

	private:
		/// @returns false if the content makes no sense.
		[[nodiscard]] bool WriteOne(uint64 character, uint64 session, const KeptSaves::Save& save, CharacterWriter::Done done) const;

	private:
		const CharacterWriter& m_writer;
		AsyncPetDatabase& m_pets;
	};
}
