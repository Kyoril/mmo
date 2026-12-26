// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

/**
 * @file zone_sounds.h
 *
 * @brief Which music and ambience a zone plays by day and by night.
 */

#pragma once

#include "base/typedefs.h"

namespace mmo
{
	/// @brief The looping sounds of a zone.
	enum class ZoneSoundSlot : uint8
	{
		/// ZoneEntry::music_sound and night_music_sound.
		Music,
		/// ZoneEntry::ambience_sound and night_ambience_sound.
		Ambience
	};

	/// @brief Resolves the sound entry a zone plays.
	/// @details At night a zone's night sound counts, or its day sound if it has none. A zone with
	///          neither takes the sound of its parent zone, unless it opts out (inherit_parent_audio).
	///          A sub zone with a day sound of its own is therefore never drowned out by the night
	///          sound of its parent.
	/// @tparam TZones A ZoneManager (proto or proto_client).
	/// @tparam TZoneEntry A ZoneEntry of the same package.
	/// @param zones The zone manager used to look up parent zones.
	/// @param zone The zone, or nullptr for none.
	/// @param slot Which of the zone's sounds to resolve.
	/// @param night Whether it is night (see IsNight in game/time_of_day.h).
	/// @return The sound entry id, or 0 for silence.
	template <typename TZones, typename TZoneEntry>
	[[nodiscard]] uint32 ResolveZoneSound(const TZones& zones, const TZoneEntry* zone, const ZoneSoundSlot slot, const bool night)
	{
		// Depth guard against parent zone cycles in broken data
		for (int depth = 0; zone && depth < 8; ++depth)
		{
			const bool music = slot == ZoneSoundSlot::Music;
			if (night)
			{
				if (const uint32 soundId = music ? zone->night_music_sound() : zone->night_ambience_sound(); soundId != 0)
				{
					return soundId;
				}
			}

			if (const uint32 soundId = music ? zone->music_sound() : zone->ambience_sound(); soundId != 0)
			{
				return soundId;
			}

			if (!zone->inherit_parent_audio() || zone->parentzone() == 0)
			{
				return 0;
			}

			zone = zones.getById(zone->parentzone());
		}

		return 0;
	}
}
