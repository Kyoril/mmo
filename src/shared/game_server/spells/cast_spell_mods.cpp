// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "cast_spell_mods.h"

#include "game_server/objects/game_unit_s.h"
#include "game_server/spells/aura_container.h"
#include "game_server/spells/aura_effect.h"
#include "proto_data/project.h"
#include "shared/proto_data/spells.pb.h"

#include <algorithm>

namespace mmo
{
	namespace
	{
		/// Whether a cast of the spell deals damage or heals, itself or through the spells it casts as a part of
		/// itself. Procs are casts of their own and do not count.
		/// @param visited Ids of the spells already looked at: spells can trigger each other in a circle.
		bool DealsDamageOrHeals(const proto::Project& project, const proto::SpellEntry& spell, std::vector<uint32>& visited)
		{
			if (std::find(visited.begin(), visited.end(), spell.id()) != visited.end())
			{
				return false;
			}
			visited.push_back(spell.id());

			for (const auto& effect : spell.effects())
			{
				bool castsTriggerSpell = false;
				switch (effect.type())
				{
				case spell_effects::SchoolDamage:
				case spell_effects::HealthLeech:
				case spell_effects::Heal:
				case spell_effects::WeaponDamageNoSchool:
				case spell_effects::WeaponPercentDamage:
				case spell_effects::WeaponDamage:
					return true;

				case spell_effects::ApplyAura:
				case spell_effects::ApplyAreaAura:
					if (effect.aura() == aura_type::PeriodicDamage || effect.aura() == aura_type::PeriodicHeal)
					{
						return true;
					}
					castsTriggerSpell = effect.aura() == aura_type::PeriodicTriggerSpell;
					break;

				case spell_effects::TriggerSpell:
				case spell_effects::PersistentAreaAura:
					castsTriggerSpell = true;
					break;

				default:
					break;
				}

				if (!castsTriggerSpell)
				{
					continue;
				}

				const auto* triggered = project.spells.getById(effect.triggerspell());
				if (triggered && DealsDamageOrHeals(project, *triggered, visited))
				{
					return true;
				}
			}

			return false;
		}

		/// Whether a modifier can change anything about a cast of the spell.
		bool CanHelp(const proto::Project& project, const SpellModifier& mod, const proto::SpellEntry& spell, const GameTime castTime)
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
			case spell_mod_op::Damage:
			case spell_mod_op::BonusDamage:
			case spell_mod_op::CritChance:
			case spell_mod_op::CritDamageBonus:
				{
					std::vector<uint32> visited;
					return DealsDamageOrHeals(project, spell, visited);
				}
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
						helps = helps || CanHelp(caster.GetProject(), mods.back(), spell, castTime);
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
