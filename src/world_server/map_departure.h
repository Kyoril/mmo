// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "math/radian.h"
#include "math/vector3.h"

#include <functional>
#include <optional>

namespace mmo
{
	/// Follows a character that is about to go to another map. The realm is asked for a place there first, and the
	/// character goes on playing until it has one: once this node has let it go, nobody would take it back.
	class MapDeparture final
	{
	public:
		struct Target
		{
			uint32 map { 0 };
			Vector3 position;
			Radian facing;

			/// Whether the first landing costs no health, because the character is moved in midair.
			bool landsSafely { false };

			/// What happens to the character right before it goes. May be empty.
			std::function<void()> onDeparture;
		};

	public:
		/// The character wants to go to another map.
		/// @returns The number to ask the realm with, or nothing if it is asked for this map already.
		std::optional<uint32> Ask(Target target);

		/// The realm has answered.
		/// @param number The number it was asked with. Only the answer to the last question counts.
		/// @returns Where to go now, or nothing if the character stays.
		std::optional<Target> OnAnswer(uint32 number, bool isGranted);

		/// The character stays, whatever the realm answers.
		void Cancel() { m_target.reset(); }

		/// Whether the answer is still to come.
		[[nodiscard]] bool IsAsking() const { return m_target.has_value(); }

	private:
		uint32 m_number { 0 };
		std::optional<Target> m_target;
	};
}
