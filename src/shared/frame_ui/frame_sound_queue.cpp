// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "frame_sound_queue.h"

#include <algorithm>
#include <cctype>

namespace mmo
{
	namespace
	{
		/// Gap for sounds that have no gap of their own: hides doubles, but not a fast double click.
		constexpr GameTime DefaultGap = 30;

		/// Sweeping over a row of buttons stays a series of single ticks.
		constexpr GameTime HoverGap = 40;

		/// Gaps of sounds that come in bursts: auto loot, a held key, a friend who is also a guild member.
		const std::map<String, GameTime> s_namedGaps = {
			{ "LOOT_ITEM", 90 },
			{ "LOOT_ITEM_RARE", 90 },
			{ "ERROR", 400 },
			{ "FRIEND_ONLINE", 1000 },
			{ "FRIEND_OFFLINE", 1000 }
		};

		String toUpper(String text)
		{
			std::transform(text.begin(), text.end(), text.begin(), [](const unsigned char c)
				{
					return static_cast<char>(std::toupper(c));
				});
			return text;
		}
	}

	FrameSoundQueue::FrameSoundQueue(KnownFilter isKnown)
		: m_isKnown(std::move(isKnown))
	{
	}

	void FrameSoundQueue::Push(const String& soundSet, const FrameSoundEvent event)
	{
		const String set = toUpper(soundSet);
		switch (event)
		{
		case frame_sound_event::Hover:
			Add(set + "_HOVER", Kind::Hover);
			break;
		case frame_sound_event::HoverEnd:
			Add(set + "_HOVEREND", Kind::HoverEnd);
			break;
		case frame_sound_event::Click:
			Add(set + "_CLICK", Kind::Click);
			break;
		case frame_sound_event::Show:
			Add(set + "_SHOW", Kind::Show);
			break;
		case frame_sound_event::Hide:
			Add(set + "_HIDE", Kind::Hide);
			break;
		}
	}

	void FrameSoundQueue::PushNamed(const String& name)
	{
		Add(toUpper(name), Kind::Named);
	}

	void FrameSoundQueue::Clear()
	{
		m_entries.clear();
	}

	std::vector<String> FrameSoundQueue::Flush(const GameTime now)
	{
		std::vector<String> result;
		for (const Entry& entry : m_entries)
		{
			if (IsRedundant(entry))
			{
				continue;
			}

			GameTime gap = entry.kind == Kind::Hover || entry.kind == Kind::HoverEnd ? HoverGap : DefaultGap;
			if (const auto it = s_namedGaps.find(entry.name); it != s_namedGaps.end())
			{
				gap = it->second;
			}

			if (const auto last = m_lastPlayed.find(entry.name); last != m_lastPlayed.end() && now < last->second + gap)
			{
				continue;
			}

			m_lastPlayed[entry.name] = now;
			result.push_back(entry.name);
		}

		m_entries.clear();
		return result;
	}

	void FrameSoundQueue::Add(String name, const Kind kind)
	{
		if (!Contains(name) && (!m_isKnown || m_isKnown(name)))
		{
			m_entries.push_back({ std::move(name), kind });
		}
	}

	bool FrameSoundQueue::Contains(const Kind kind) const
	{
		return std::any_of(m_entries.begin(), m_entries.end(), [kind](const Entry& entry)
			{
				return entry.kind == kind;
			});
	}

	bool FrameSoundQueue::Contains(const String& name) const
	{
		return std::any_of(m_entries.begin(), m_entries.end(), [&name](const Entry& entry)
			{
				return entry.name == name;
			});
	}

	bool FrameSoundQueue::IsRedundant(const Entry& entry) const
	{
		switch (entry.kind)
		{
		case Kind::HoverEnd:
			return Contains(Kind::Hover);
		case Kind::Click:
			return Contains(Kind::Show) || Contains(Kind::Hide) || Contains(Kind::Named);
		case Kind::Show:
			// The invitation asks its question in a dialog.
			return entry.name == "DIALOG_SHOW" && Contains("INVITE");
		case Kind::Hide:
			return Contains(Kind::Show);
		case Kind::Named:
			// Swapping leaves the other item on the cursor: put down and picked up at once.
			return (entry.name == "ITEM_PICKUP" || entry.name == "SPELL_PICKUP")
				&& (Contains("ITEM_DROP") || Contains("SPELL_DROP"));
		default:
			return false;
		}
	}
}
