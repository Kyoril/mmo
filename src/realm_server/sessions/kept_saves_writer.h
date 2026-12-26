// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "character_writer.h"

#include "realm_link/kept_saves.h"

#include <functional>
#include <memory>
#include <set>
#include <vector>

namespace mmo
{
	/// Writes what a world node kept of a character whose own worker is lost. Nobody plays the character meanwhile, so it only goes to
	/// the database.
	class KeptSavesWriter final : public NonCopyable
	{
	public:
		/// @param notifyMail Tells a character that it has got a mail.
		explicit KeptSavesWriter(const CharacterWriter& writer, AsyncPetDatabase& pets, AsyncMailDatabase& mails, std::function<void(uint64 character)> notifyMail);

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

			/// Who has got a mail. They are told at the end, because every attempt finds them again.
			std::set<uint64> mailRecipients;
		};

		void Start(const std::shared_ptr<Order>& order);
		void FinishOne(const std::shared_ptr<Order>& order);

		/// @returns false if the content makes no sense.
		[[nodiscard]] bool WriteOne(const std::shared_ptr<Order>& order, const KeptSaves::Save& save, CharacterWriter::Done done) const;

		/// Writes a mail, or gives it back to its sender if there is no recipient: nobody is there who could be asked.
		void WriteMail(const std::shared_ptr<Order>& order, MailDraft draft, CharacterWriter::Done done) const;

	private:
		const CharacterWriter& m_writer;
		AsyncPetDatabase& m_pets;
		AsyncMailDatabase& m_mails;
		std::function<void(uint64)> m_notifyMail;
		std::vector<std::shared_ptr<Order>> m_failed;
	};
}
