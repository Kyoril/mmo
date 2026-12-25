// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "character_writer.h"

#include "realm_link/kept_saves.h"

#include <functional>
#include <memory>
#include <vector>

namespace mmo
{
	/// Writes what a world node kept of a character whose own worker is lost. Nobody plays the character meanwhile, so it only goes to
	/// the database.
	class KeptSavesWriter final : public NonCopyable
	{
	public:
		explicit KeptSavesWriter(const CharacterWriter& writer, AsyncPetDatabase& pets);

	public:
		/// How often it is tried, once a second. After that the saves are lost, because until then nobody can play the character.
		static constexpr uint32 MaxAttempts = 30;

		/// Writes the saves in their order. If the database fails, all of them are written again with the next Update.
		/// @param done Called once, when nothing is on its way to the database any more.
		void Write(KeptSaves kept, std::function<void()> done);

		/// Tries again what has failed. To be called once a second.
		void Update();

	private:
		struct Order
		{
			KeptSaves kept;
			std::function<void()> done;
			uint32 attempts = 0;

			/// How many saves of this attempt are not answered yet.
			size_t remaining = 0;
			bool hasFailed = false;
		};

		void Start(const std::shared_ptr<Order>& order);
		void FinishOne(const std::shared_ptr<Order>& order);

		/// @returns false if the content makes no sense.
		[[nodiscard]] bool WriteOne(uint64 character, uint64 session, const KeptSaves::Save& save, CharacterWriter::Done done) const;

	private:
		const CharacterWriter& m_writer;
		AsyncPetDatabase& m_pets;
		std::vector<std::shared_ptr<Order>> m_failed;
	};
}
