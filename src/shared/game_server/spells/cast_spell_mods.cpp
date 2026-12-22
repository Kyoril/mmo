// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "cast_spell_mods.h"

#include "game_server/objects/game_unit_s.h"
#include "game_server/spells/aura_container.h"
#include "game_server/spells/aura_effect.h"
#include "shared/proto_data/spells.pb.h"

namespace mmo
{
	namespace
	{
		/// Whether a modifier can change anything about a cast of the spell.
		bool CanHelp(const SpellModifier& mod, const proto::SpellEntry& spell, const GameTime castTime)
		{
			if ((mod.mask & spell.familyflags()) == 0)
			{
				return false;
			}

			switch (mod.op)
			{
			case spell_mod_op::Cost:
				return spell.cost() > 0;
			case spell_mod_op::CastTime:
				return castTime > 0;
			default:
				return true;
			}
		}
	}

	CastSpellMods::CastSpellMods() = default;

	CastSpellMods::~CastSpellMods() = default;

	std::shared_ptr<const CastSpellMods> CastSpellMods::Note(GameUnitS& caster, const proto::SpellEntry& spell, const GameTime castTime)
	{
		auto noted = std::make_shared<CastSpellMods>();

		caster.ForEachAura([&](AuraContainer& aura)
			{
				if (!aura.IsApplied() || !aura.HasChargedSpellMods())
				{
					return;
				}

				bool helps = false;
				std::vector<SpellModifier> mods;
				for (const auto& effect : aura.GetAuraEffects())
				{
					if (effect->IsSpellModifier())
					{
						mods.push_back(effect->GetSpellModifier());
						helps = helps || CanHelp(mods.back(), spell, castTime);
					}
				}

				if (helps)
				{
					noted->m_mods.insert(noted->m_mods.end(), mods.begin(), mods.end());
					noted->m_sources.push_back({ aura.weak_from_this(), aura.GetGrantCount() });
				}
			});

		return noted;
	}

	int32 CastSpellMods::GetTotal(const SpellModType type, const SpellModOp op, const uint64 familyFlags) const
	{
		int32 total = 0;
		for (const SpellModifier& mod : m_mods)
		{
			if (mod.type == type && mod.op == op && (mod.mask & familyFlags) != 0)
			{
				total += mod.value;
			}
		}

		return total;
	}

	void CastSpellMods::UseCharges() const
	{
		for (const Source& source : m_sources)
		{
			if (const auto aura = source.aura.lock())
			{
				aura->UseSpellModCharge(source.grantCount);
			}
		}
	}
}
