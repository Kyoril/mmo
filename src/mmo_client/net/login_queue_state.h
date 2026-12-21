// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"

#include <utility>

namespace mmo
{
	/// What the client knows about its place in the login queue. It belongs to the connection to the
	/// realm and not to a screen, because the answers of the realm arrive while the client changes from
	/// the world screen back to the character screen.
	class LoginQueueState final
	{
	public:
		/// A character was sent into the world. Whatever was known before no longer counts.
		void OnEnterWorld(const uint64 characterGuid)
		{
			Clear();
			m_character = characterGuid;
		}

		/// The world is full and the character waits, or it moved up.
		/// @returns false if the player left the queue in the meantime.
		bool OnStatus(const uint32 position)
		{
			if (m_character == 0)
			{
				return false;
			}

			m_position = position;
			m_placeReady = false;
			return true;
		}

		/// A place is held for the character.
		/// @returns false if the player left the queue in the meantime.
		bool OnPlaceReady()
		{
			m_placeReady = m_character != 0;
			return m_placeReady;
		}

		/// The player left the queue or the connection is gone.
		void Clear()
		{
			m_character = 0;
			m_position = 0;
			m_placeReady = false;
		}

		/// The waiting ends, because the client is about to use the place.
		/// @returns The character the place is held for.
		uint64 TakePlace()
		{
			const uint64 characterGuid = m_character;
			Clear();
			return characterGuid;
		}

		/// Gets the position, starting at 1, or 0 if no character waits.
		[[nodiscard]] uint32 GetPosition() const { return m_position; }

		[[nodiscard]] bool IsPlaceReady() const { return m_placeReady; }

	private:
		/// The character last sent into the world.
		uint64 m_character = 0;

		uint32 m_position = 0;

		bool m_placeReady = false;
	};
}
