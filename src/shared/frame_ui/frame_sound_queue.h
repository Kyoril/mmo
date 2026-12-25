// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "frame_sound.h"

#include "base/typedefs.h"

#include <functional>
#include <map>
#include <vector>

namespace mmo
{
	/// Collects the interface sounds of one rendered frame and decides which of them are heard.
	///
	/// One action often causes several events at once: a click on a bag button is a click and an opening
	/// window, moving from one button to the next ends one hover and starts another. Playing all of them
	/// sounds like clutter, so only the most telling one stays. Repeated sounds also keep a minimum gap.
	class FrameSoundQueue final
	{
	public:
		/// Decides by its name whether a sound exists.
		typedef std::function<bool(const String& name)> KnownFilter;

	public:
		/// @param isKnown Sounds this returns false for are ignored, so that a window without a sound of
		///                its own does not swallow the click that opened it. If empty, every name counts.
		explicit FrameSoundQueue(KnownFilter isKnown = {});

		/// Adds an event reported by a frame.
		/// @param soundSet The "SoundSet" of the frame. Case does not matter.
		void Push(const String& soundSet, FrameSoundEvent event);

		/// Adds a sound that is asked for by its name, e.g. "FRIEND_ONLINE". Case does not matter.
		void PushNamed(const String& name);

		/// Forgets everything that was collected.
		void Clear();

		/// Decides what is heard and empties the queue.
		/// @param now Current time in milliseconds, for the minimum gap between repeated sounds.
		/// @return Names of the sounds to play, e.g. "BUTTON_HOVER", in the order they came in.
		std::vector<String> Flush(GameTime now);

	private:
		enum class Kind : uint8
		{
			Hover,
			HoverEnd,
			Click,
			Show,
			Hide,
			Named
		};

		struct Entry
		{
			String name;
			Kind kind;
		};

	private:
		void Add(String name, Kind kind);

		[[nodiscard]] bool Contains(Kind kind) const;

		[[nodiscard]] bool Contains(const String& name) const;

		/// Whether something else in the queue makes this entry redundant.
		[[nodiscard]] bool IsRedundant(const Entry& entry) const;

	private:
		KnownFilter m_isKnown;

		std::vector<Entry> m_entries;

		/// When each sound was last played, for the minimum gap.
		std::map<String, GameTime> m_lastPlayed;
	};
}
