// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/non_copyable.h"
#include "base/typedefs.h"
#include "game/spell.h"

#include <memory>
#include <vector>

namespace mmo
{
	class AuraContainer;
	class GameUnitS;

	namespace proto
	{
		class SpellEntry;
	}

	namespace spell_mod_type
	{
		enum Type
		{
			/// Equals aura_type::AddFlatModifier
			Flat,

			/// Equals aura_type::AddPctModifier
			Pct
		};
	}

	typedef spell_mod_type::Type SpellModType;

	/// Represents a spell modifier which is used to modify spells for a GameCharacter.
	/// This is only(?) used by talents, and is thus only available for characters.
	struct SpellModifier final
	{
		/// The spell modifier operation (what should be changed?)
		SpellModOp op;

		/// The modifier type (flag or percentage)
		SpellModType type;

		/// Whether the modifier belongs to an aura with charges ("your next N casts ..."). A cast only
		/// profits from those it noted when it started, see CastSpellMods.
		bool charged;

		/// The modifier value.
		int32 value;

		/// Mask to determine which spells are modified.
		uint64 mask;

		/// Affected spell index.
		uint32 spellId;

		/// Index of the affected spell index.
		uint8 effectId;
	};

	/// The charged spell modifiers ("your next spell ...") one cast profits from.
	///
	/// A cast notes them when it starts and is calculated with exactly these: a buff gained during the cast
	/// neither helps it nor is used up by it, and one that runs out meanwhile still counts. The values are
	/// copied, so everything the cast does later (all of its targets, projectiles, triggered spells and channel
	/// ticks) profits, although one charge was used when the cast went off.
	class CastSpellMods final : public NonCopyable
	{
	public:
		/// Notes the charged modifiers on the caster that can help a cast of this spell.
		/// @param caster The casting unit.
		/// @param spell The spell which is about to be cast.
		/// @param castTime The unmodified cast time in milliseconds. Cast time modifiers can not help an instant.
		/// @return The modifiers, never null. Empty if none apply.
		static std::shared_ptr<const CastSpellMods> Note(GameUnitS& caster, const proto::SpellEntry& spell, GameTime castTime);

		CastSpellMods();
		~CastSpellMods() override;

	public:
		/// Gets the sum of the noted modifiers of one kind.
		/// @param type Flat or percentage modifiers.
		/// @param op What the modifiers change.
		/// @param familyFlags Family flags of the affected spell.
		/// @return The sum of the values.
		int32 GetTotal(SpellModType type, SpellModOp op, uint64 familyFlags) const;

		/// Uses one charge of every noted aura which is still there. To be called once, when the cast goes off.
		void UseCharges() const;

	private:
		/// An aura the modifiers came from.
		struct Source
		{
			std::weak_ptr<AuraContainer> aura;
			/// AuraContainer::GetGrantCount when the cast started.
			uint32 grantCount;
		};

		std::vector<SpellModifier> m_mods;
		std::vector<Source> m_sources;
	};

	/// Where a triggered cast comes from, if it is a part of another cast.
	struct SubSpellOrigin
	{
		/// Charged modifiers of the cast it belongs to. Null if it is a proc of its own, which neither
		/// profits from charged modifiers nor uses them.
		std::shared_ptr<const CastSpellMods> mods;

		/// Whether this is the tick of a channel, a periodic aura or a spell zone. Its damage is periodic damage.
		bool periodicTick = false;
	};
}
