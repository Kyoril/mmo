// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "binary_io/reader.h"
#include "binary_io/writer.h"

#include <vector>

namespace mmo
{
	namespace game
	{
		/// The highest id a tutorial lesson can have. The realm does not know the lessons (the client's
		/// UI scripts define them), so this is what bounds the number of rows an account can store.
		constexpr uint16 MaxTutorialLessonId = 1023;

		/// The quest the guided start of the tutorial leads through ("The Boar Problem").
		constexpr uint32 TutorialIntroQuestId = 1;

		/// What an account has learned from the tutorial, as sent to its client once per login.
		struct TutorialState
		{
			/// Whether hints are shown at all.
			bool enabled = true;

			/// Whether the character that entered the world was already rewarded for the intro quest. The
			/// client only knows the quests in its log.
			bool introQuestRewarded = false;

			/// The ids of the lessons the account has completed.
			std::vector<uint16> completedLessons;
		};

		/// Writes a tutorial state to a packet.
		inline io::Writer& operator<<(io::Writer& writer, const TutorialState& state)
		{
			writer
				<< io::write<uint8>(state.enabled ? 1 : 0)
				<< io::write<uint8>(state.introQuestRewarded ? 1 : 0)
				<< io::write<uint16>(static_cast<uint16>(state.completedLessons.size()));
			for (const uint16 lessonId : state.completedLessons)
			{
				writer << io::write<uint16>(lessonId);
			}

			return writer;
		}

		/// Reads a tutorial state from a packet. The reader fails if the packet ends early.
		inline io::Reader& operator>>(io::Reader& reader, TutorialState& state)
		{
			uint8 enabled = 0;
			uint8 introQuestRewarded = 0;
			uint16 count = 0;
			if (!(reader
				>> io::read<uint8>(enabled)
				>> io::read<uint8>(introQuestRewarded)
				>> io::read<uint16>(count)))
			{
				return reader;
			}

			state.enabled = enabled != 0;
			state.introQuestRewarded = introQuestRewarded != 0;
			state.completedLessons.clear();
			for (uint16 i = 0; i < count; ++i)
			{
				uint16 lessonId = 0;
				if (!(reader >> io::read<uint16>(lessonId)))
				{
					return reader;
				}

				state.completedLessons.push_back(lessonId);
			}

			return reader;
		}
	}
}
