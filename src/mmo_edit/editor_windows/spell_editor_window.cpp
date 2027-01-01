// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "spell_editor_window.h"

#include <imgui.h>
#include <imgui/misc/cpp/imgui_stdlib.h>
#include <limits>
#include <map>

#include "asset_picker_widget.h"
#include "proto_entry_picker.h"
#include "game/pet_defines.h"
#include "assets/asset_registry.h"
#include "editor_imgui_helpers.h"
#include "attribute_ui.h"
#include "game/aura.h"
#include "game/id_mask.h"
#include "game/item.h"
#include "game/spell.h"
#include "game/trade_skill.h"
#include "game_server/spells/spell_cast.h"
#include "graphics/texture_mgr.h"
#include "log/default_log_levels.h"

namespace mmo
{

	extern std::vector<String> s_itemClassStrings;

	extern std::vector<String> s_itemSubclassWeaponStrings;

	extern std::vector<String> s_itemSubclassArmorStrings;

	static String s_powerTypes[] = {
		"Mana",
		"Rage",
		"Energy"
	};

	static String s_spellSchoolNames[] = {
		"Physical",
		"Holy",
		"Fire",
		"Nature",
		"Frost",
		"Shadow",
		"Arcane"
	};

	struct SpellEffectInfo
	{
		const char* name;
		const char* category;
		const char* description;
	};

	static SpellEffectInfo s_spellEffectInfo[] = {
		{ "None", "Utility", "No effect" },
		{ "Instakill", "Damage", "Instantly kills the target" },
		{ "School Damage", "Damage", "Deals damage of a specific school" },
		{ "Dummy", "Utility", "Script-handled effect" },
		{ "Portal Teleport", "Movement", "Creates a portal for teleportation" },
		{ "Teleport Units", "Movement", "Teleports units to a location" },
		{ "Apply Aura", "Buff/Debuff", "Applies an aura effect over time" },
		{ "Environmental Damage", "Damage", "Deals environmental damage" },
		{ "Power Drain", "Resource", "Drains mana/energy from target" },
		{ "Health Leech", "Damage", "Steals health from target" },
		{ "Heal", "Healing", "Restores health to target" },
		{ "Bind", "Movement", "Binds player to current location" },
		{ "Portal", "Movement", "Opens a portal" },
		{ "Quest Complete", "Utility", "Marks quest as complete" },
		{ "Weapon Damage + (noschool)", "Damage", "Weapon damage without school" },
		{ "Revive", "Healing", "Revives a dead player target with an absolute amount of health (base points)" },
		{ "Extra Attacks", "Combat", "Grants additional attacks" },
		{ "Dodge", "Combat", "Forces target to dodge" },
		{ "Evade", "Combat", "Makes target evade attacks" },
		{ "Parry", "Combat", "Forces target to parry" },
		{ "Block", "Combat", "Forces target to block" },
		{ "Create Item", "Utility", "Creates an item in inventory" },
		{ "Weapon", "Combat", "Weapon-based effect" },
		{ "Defense", "Combat", "Modifies defense" },
		{ "Persistent Area Aura", "Buff/Debuff", "Creates persistent area aura" },
		{ "Summon", "Summon", "Summons a creature" },
		{ "Leap", "Movement", "Makes unit leap to location" },
		{ "Energize", "Resource", "Restores mana/energy" },
		{ "Weapon % Dmg", "Damage", "Percentage of weapon damage" },
		{ "Trigger Missile", "Combat", "Launches a missile" },
		{ "Open Lock", "Utility", "Opens locked objects" },
		{ "Learn Spell", "Utility", "Teaches a spell" },
		{ "Spell Defense", "Combat", "Improves spell resistance" },
		{ "Dispel", "Utility", "Removes auras from target" },
		{ "Language", "Utility", "Teaches a language" },
		{ "Dual Wield", "Combat", "Enables dual wielding" },
		{ "Teleport Units Face Caster", "Movement", "Teleports target facing caster" },
		{ "Skill Step", "Utility", "Increases skill level" },
		{ "Spawn", "Summon", "Spawns an object/unit" },
		{ "Trade Skill", "Utility", "Modifies trade skill" },
		{ "Stealth", "Utility", "Puts unit in stealth" },
		{ "Detect", "Utility", "Detects stealthed units" },
		{ "Tame Creature", "Utility", "Tames a creature" },
		{ "Summon Pet", "Summon", "Summons player's pet" },
		{ "Learn Pet Spell", "Utility", "Teaches pet a spell" },
		{ "Weapon Damage +", "Damage", "Weapon damage with bonus" },
		{ "Reset Attribute Points", "Utility", "Resets character attributes" },
		{ "Heal Percentage", "Healing", "Heals by percentage of max health" },
		{ "Charge", "Movement", "Charges at target" },
		{ "Apply Area Aura", "Buff/Debuff", "Applies aura in an area" },
		{ "Interrupt Spell Cast", "Combat", "Interrupts spell casting" },
		{ "Reset Talents", "Utility", "Resets talent points" },
		{ "Proficiency", "Utility", "Grants weapon proficiency" },
		{ "Trigger Spell", "Utility", "Casts another spell, optionally on a proc chance taken from this spell's Proc Chance" },
		{ "Critical Block", "Combat", "Allows the unit to critically block (block for an increased amount)" },
		{ "Revive %", "Healing", "Revives a dead player target with a percentage of their max health (base points)" },
		{ "Change Class", "Utility", "Switches the caster's active class to the class given by Misc Value A (adds it at class level 1 if not yet known)" },
		{ "Teach Emote", "Utility", "Unlocks the emote given by Misc Value A for the player target (used by emote scroll items)" },
		{ "Summon Persistent Pet", "Summon", "Summons the caster's stored pet of PetEntry Misc Value A (0 = most recently summoned)" },
		{ "Grant Persistent Pet", "Utility", "Adds a stored persistent pet of PetEntry Misc Value A to the caster if it has none yet" },
		{ "Dismiss Pet", "Utility", "Dismisses the caster's pets of the given pet group" },
		{ "Revive Pet", "Healing", "Revives a dead stored pet at base points % health" }
	};

	static String s_spellEffectNames[] = {
		"None",
		"Instakill",
		"School Damage",
		"Dummy",
		"Portal Teleport",
		"Teleport Units",
		"Apply Aura",
		"Environmental Damage",
		"Power Drain",
		"Health Leech",
		"Heal",
		"Bind",
		"Portal",
		"Quest Complete",
		"Weapon Damage + (noschool)",
		"Revive",
		"Extra Attacks",
		"Dodge",
		"Evade",
		"Parry",
		"Block",
		"Create Item",
		"Weapon",
		"Defense",
		"Persistent Area Aura",
		"Summon",
		"Leap",
		"Energize",
		"Weapon % Dmg",
		"Trigger Missile",
		"Open Lock",
		"Learn Spell",
		"Spell Defense",
		"Dispel",
		"Language",
		"Dual Wield",
		"Teleport Units Face Caster",
		"Skill Step",
		"Spawn",
		"Trade Skill",
		"Stealth",
		"Detect",
		"Tame Creature",
		"Summon Pet",
		"Learn Pet Spell",
		"Weapon Damage +",
		"Reset Attribute Points",
		"Heal Percentage",
		"Charge",
		"Apply Area Aura",
		"Interrupt Spell Cast",
		"Reset Talents",
		"Proficiency",
		"Trigger Spell",
		"Critical Block",
		"Revive %",
		"Change Class",
		"Teach Emote",
		"Summon Persistent Pet",
		"Grant Persistent Pet",
		"Dismiss Pet",
		"Revive Pet",
		"Energize %"
	};

	static_assert(std::size(s_spellEffectNames) == spell_effects::Count_, "Each spell effect must have a string representation!");

	static String s_spellMechanicNames[] = {
		"None",
		"Charm",
		"Disorient",
		"Disarm",
		"Distract",
		"Fear",
		"Root",
		"Silence",
		"Sleep",
		"Snare",
		"Stun",
		"Freeze",
		"Knockout",
		"Bleed",
		"Polymorph",
		"Banish",
		"Shield",
		"Mount",
		"Daze"
	};

	static_assert(std::size(s_spellMechanicNames) == spell_mechanic::Count_, "Each spell mechanic must have a string representation!");

	static String s_auraTypeNames[] = {
		"None",
		"Dummy",
		"PeriodicHeal",
		"ModAttackSpeed",
		"ModDamageDone",
		"ModDamageTaken",
		"ModHealth",
		"ModMana", 
		"ModResistance",
		"PeriodicTriggerSpell",
		"PeriodicEnergize",
		"ModStat",
		"ProcTriggerSpell",
															 
		"PeriodicDamage",
		"ModIncreaseSpeed",
		"ModDecreaseSpeed",
		"ModSpeedAlways",	
		"ModSpeedNonStacking",
		"AddFlatModifier",
		"AddPctModifier",

		"ModHealingDone",
		"ModAttackPower",

		"ModHealingTaken",

		"ModDamageDonePct",
		"ModDamageTakenPct",

		"ModRoot",
		"ModSleep",
		"ModStun",
		"ModFear",

		"ModVisibility",
		"ModResistancePct",

		"ModStatPct",

		"ModSpellDamageDone",
		"ModSpellDamageDonePct",

		"ModDisorient",
		"DamageImmunity",
		"ModDodgeChance",
		"ModStealth",
		"ModHealthRegenPercent",
		"ModPowerRegenPercent",
		"ModCritChanceTaken",
		"ModCastingManaRegenPercent",
		"ModCastingSpeedPct",
		"ModHealingTakenPct",
		"ModPetStatsPct",
		"PetPassive",
		"PreventAuraApplication",
		"DrainVigor",
		"ModMeleeCritChance",
		"ModDamageDonePctAbovePower",
		"ModHealingDonePct",
		"ModCritDamageBonus",
		"ModMaxHealthPct",
		"ModRageGenerationPct",
		"ModPeriodicDamageDonePct",
		"ModMaxBreathPct",
		"WaterBreathing",
		"ModSwimSpeed"
	};

	static_assert(std::size(s_auraTypeNames) == aura_type::Count_, "Each aura type must have a string representation!");

	static String s_modifierNames[] = {
		"Damage",
		"Duration",
		"Threat",
		"Charges",
		"Range",
		"Radius",
		"CritChance",
		"AllEffects",
		"PreventSpellDelay",
		"CastTime",
		"Cooldown",
		"Cost",
		"CritDamageBonus",
		"ResistMissChance",
		"ChanceOfSuccess",
		"ActivationTime",
		"GlobalCooldown",
		"BonusDamage",
		"PeriodicBasePoints",
		"ResistDispelChance"
	};

	static_assert(std::size(s_modifierNames) == spell_mod_op::Count_, "Each spell mod operation must have a string representation!");

	static String s_resistanceNames[] = {
		"Armor",
		"Holy",
		"Fire",
		"Nature",
		"Frost",
		"Shadow",
		"Arcane"
	};

	static String s_effectTargets[] = {
		"Caster",
		"Nearby Enemy",
		"Nearby Party",
		"Nearby Ally",
		"Pet",
		"Target Enemy",
		"Source Area",
		"Target Area",
		"Home",
		"Source Area Enemy",
		"Target Area Enemy",
		"Database Location",
		"Caster Location",
		"Caster Area Party",
		"Target Ally",
		"Object Target",
		"Cone Enemy",
		"Target Any",
		"Instigator",
		"Target Secondary Enemy",
		"Line Enemy"
	};

	static_assert(std::size(s_effectTargets) == spell_effect_targets::Count_, "One string per effect target has to exist!");

	SpellEditorWindow::SpellEditorWindow(const String& name, proto::Project& project, EditorHost& host)
		: EditorEntryWindowBase(project, project.spells, name)
		, m_host(host)
	{
		EditorWindowBase::SetVisible(false);

		m_hasToolbarButton = false;
		m_toolbarButtonText = "Spells";

		std::vector<std::string> files = AssetRegistry::ListFiles();
		for(const auto& filename : files)
		{
			if (filename.ends_with(".htex") && filename.starts_with("Interface/Icon"))
			{
				m_textures.push_back(filename);
			}
		}

		// Ensure each spell has 2 attribute sets
		for (auto& spell : *m_project.spells.getTemplates().mutable_entry())
		{
			while (spell.attributes_size() < 2)
			{
				spell.add_attributes(0);
			}
		}
	}

	void SpellEditorWindow::DrawDetailsImpl(proto::SpellEntry& currentEntry)
	{
		// Top toolbar with actions
		if (DrawPrimaryButton("New Rank", ImVec2(120, 0)))
		{
			if (!currentEntry.has_baseid() || currentEntry.baseid() == 0)
			{
				currentEntry.set_baseid(currentEntry.id());
			}

			if (!currentEntry.has_rank() || currentEntry.rank() < 1)
			{
				currentEntry.set_rank(1);
			}

			proto::SpellEntry* copied = m_project.spells.add();
			const uint32 newId = copied->id();
			copied->CopyFrom(currentEntry);
			copied->set_id(newId);
			copied->set_rank(currentEntry.rank() + 1);
			copied->set_baseid(currentEntry.baseid());
		}
		ImGui::SameLine();
		DrawHelpMarker("Create a new rank of this spell with incremented rank number");

		ImGui::SameLine();

		if (DrawPrimaryButton("Duplicate Spell", ImVec2(140, 0)))
		{
			proto::SpellEntry* copied = m_project.spells.add();
			const uint32 newId = copied->id();
			copied->CopyFrom(currentEntry);
			copied->set_id(newId);
		}

		ImGui::SameLine();
		DrawHelpMarker("Create a complete copy of this spell with a new ID");

		ImGui::Separator();
		ImGui::Spacing();

#define SLIDER_UNSIGNED_PROP(name, label, datasize, min, max) \
	{ \
		const char* format = "%d"; \
		uint##datasize value = currentEntry.name(); \
		if (ImGui::InputScalar(label, ImGuiDataType_U##datasize, &value, nullptr, nullptr)) \
		{ \
			if (value >= min && value <= max) \
				currentEntry.set_##name(value); \
		} \
	}
#define CHECKBOX_BOOL_PROP(name, label) \
	{ \
		bool value = currentEntry.name(); \
		if (ImGui::Checkbox(label, &value)) \
		{ \
			currentEntry.set_##name(value); \
		} \
	}
#define CHECKBOX_FLAG_PROP(property, label, flags) \
	{ \
		bool value = (currentEntry.property() & static_cast<uint32>(flags)) != 0; \
		if (ImGui::Checkbox(label, &value)) \
		{ \
			if (value) \
				currentEntry.set_##property(currentEntry.property() | static_cast<uint32>(flags)); \
			else \
				currentEntry.set_##property(currentEntry.property() & ~static_cast<uint32>(flags)); \
		} \
	}
#define CHECKBOX_ATTR_PROP(index, label, flags) \
	{ \
		bool value = (currentEntry.attributes(index) & static_cast<uint32>(flags)) != 0; \
		if (ImGui::Checkbox(label, &value)) \
		{ \
			if (value) \
				currentEntry.mutable_attributes()->Set(index, currentEntry.attributes(index) | static_cast<uint32>(flags)); \
			else \
				currentEntry.mutable_attributes()->Set(index, currentEntry.attributes(index) & ~static_cast<uint32>(flags)); \
		} \
	}
#define SLIDER_FLOAT_PROP(name, label, min, max) \
	{ \
		const char* format = "%.2f"; \
		float value = currentEntry.name(); \
		if (ImGui::InputScalar(label, ImGuiDataType_Float, &value, nullptr, nullptr)) \
		{ \
			if (value >= min && value <= max) \
				currentEntry.set_##name(value); \
		} \
	}
#define SLIDER_UINT32_PROP(name, label, min, max) SLIDER_UNSIGNED_PROP(name, label, 32, min, max)
#define SLIDER_UINT64_PROP(name, label, min, max) SLIDER_UNSIGNED_PROP(name, label, 64, min, max)


		// Migration: Ensure spell has at least two attribute bitmaps (index 0 and 1).
		while (currentEntry.attributes_size() < 2)
		{
			currentEntry.add_attributes(0);
		}

		if (ImGui::CollapsingHeader("Basic", ImGuiTreeNodeFlags_DefaultOpen))
		{
			ImGui::Indent();
			ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8, 6));
			ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8, 8));

			DrawSectionHeader("Spell Identity");

			ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x * 0.5f);
			ImGui::InputText("##SpellName", currentEntry.mutable_name());
			ImGui::SameLine();
			ImGui::Text("Spell Name");
			ImGui::SameLine();
			DrawHelpMarker("The display name of the spell");

			ImGui::BeginDisabled(true);
			String idString = std::to_string(currentEntry.id());
			ImGui::SetNextItemWidth(100);
			ImGui::InputText("##ID", &idString);
			ImGui::SameLine();
			ImGui::Text("Spell ID");
			ImGui::EndDisabled();

			ImGui::Spacing();
			ImGui::Spacing();
			DrawSectionHeader("Spell Hierarchy");

			int32 rank = currentEntry.rank();
			ImGui::SetNextItemWidth(100);
			if (ImGui::InputInt("##Rank", &rank))
			{
				currentEntry.set_rank(rank);
			}
			ImGui::SameLine();
			ImGui::Text("Rank");
			ImGui::SameLine();
			DrawHelpMarker("Spell rank: 0 for a spell without further ranks; 1 for the first rank of a chain (Base ID = its own ID)");

			int32 baseId = currentEntry.baseid();
			ImGui::SetNextItemWidth(100);
			if (ImGui::InputInt("##BaseSpell", &baseId))
			{
				currentEntry.set_baseid(baseId);
			}
			ImGui::SameLine();
			ImGui::Text("Base Spell ID");
			ImGui::SameLine();
			DrawHelpMarker("ID of the base spell this is a rank of");

			uint64 familyFlags = currentEntry.familyflags();
			ImGui::SetNextItemWidth(200);
			if (ImGui::InputScalar("##FamilyFlags", ImGuiDataType_U64, &familyFlags, nullptr, nullptr, "0x%016X"))
			{
				currentEntry.set_familyflags(familyFlags);
			}
			ImGui::SameLine();
			ImGui::Text("Family Flags");
			ImGui::SameLine();
			DrawHelpMarker("Spell family flags for spell interactions");

			ImGui::Spacing();
			ImGui::Spacing();
			DrawSectionHeader("Descriptions");

			ImGui::Text("Description");
			ImGui::SameLine();
			DrawHelpMarker("Spell description shown to players");
			ImGui::InputTextMultiline("##Description", currentEntry.mutable_description(), ImVec2(-1, 60));

			ImGui::Spacing();
			ImGui::Text("Aura Text");
			ImGui::SameLine();
			DrawHelpMarker("Text displayed for aura effects");
			ImGui::InputTextMultiline("##AuraText", currentEntry.mutable_auratext(), ImVec2(-1, 60));

			ImGui::Spacing();
			ImGui::Spacing();
			DrawSectionHeader("Spell Classification");

			int currentSchool = currentEntry.spellschool();
			ImGui::SetNextItemWidth(200);
			if (ImGui::Combo("##SpellSchool", &currentSchool, [](void*, int idx, const char** out_text)
				{
					if (idx < 0 || idx >= IM_ARRAYSIZE(s_spellSchoolNames))
					{
						return false;
					}

					*out_text = s_spellSchoolNames[idx].c_str();
					return true;
				}, nullptr, IM_ARRAYSIZE(s_spellSchoolNames), -1))
			{
				currentEntry.set_spellschool(currentSchool);
			}
			ImGui::SameLine();
			ImGui::Text("Spell School");
			ImGui::SameLine();
			DrawHelpMarker("Damage/healing type of the spell");

			int currentMechanic = currentEntry.mechanic();
			ImGui::SetNextItemWidth(200);
			if (ImGui::Combo("##SpellMechanic", &currentMechanic, [](void*, int idx, const char** out_text)
				{
					if (idx < 0 || idx >= IM_ARRAYSIZE(s_spellMechanicNames))
					{
						return false;
					}

					*out_text = s_spellMechanicNames[idx].c_str();
					return true;
				}, nullptr, IM_ARRAYSIZE(s_spellMechanicNames), -1))
			{
				currentEntry.set_mechanic(currentMechanic);
			}
			ImGui::SameLine();
			ImGui::Text("Spell Mechanic");
			ImGui::SameLine();
			DrawHelpMarker("Special mechanic type (CC, etc.)");

			ImGui::PopStyleVar(2);
			ImGui::Unindent();
		}

		if (ImGui::CollapsingHeader("Casting", ImGuiTreeNodeFlags_None))
		{
			ImGui::Indent();
			ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8, 6));
			ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8, 8));

			DrawSectionHeader("Resource Cost");

			ImGui::SetNextItemWidth(150);
			SLIDER_UINT32_PROP(cost, "##Cost", 0, 100000);
			ImGui::SameLine();
			ImGui::Text("Cost");
			ImGui::SameLine();
			DrawHelpMarker("Resource cost to cast this spell");

			int32 powerType = currentEntry.powertype();
			ImGui::SetNextItemWidth(150);
			if (ImGui::BeginCombo("##PowerType", s_powerTypes[powerType].c_str(), ImGuiComboFlags_None))
			{
				for (int i = 0; i < 3; i++)
				{
					ImGui::PushID(i);
					const bool item_selected = powerType == i;
					const char* item_text = s_powerTypes[i].c_str();
					if (ImGui::Selectable(item_text, item_selected))
					{
						currentEntry.set_powertype(i);
					}
					if (item_selected)
					{
						ImGui::SetItemDefaultFocus();
					}
					ImGui::PopID();
				}

				ImGui::EndCombo();
			}
			ImGui::SameLine();
			ImGui::Text("Power Type");
			ImGui::SameLine();
			DrawHelpMarker("Type of resource consumed");

			ImGui::Spacing();
			ImGui::Spacing();
			DrawSectionHeader("Level Requirements");

			ImGui::SetNextItemWidth(100);
			SLIDER_UINT32_PROP(baselevel, "##BaseLevel", 0, 100);
			ImGui::SameLine();
			ImGui::Text("Base Level");
			ImGui::SameLine();
			DrawHelpMarker("Base level for spell scaling");

			ImGui::SetNextItemWidth(100);
			SLIDER_UINT32_PROP(spelllevel, "##SpellLevel", 0, 100);
			ImGui::SameLine();
			ImGui::Text("Spell Level");
			ImGui::SameLine();
			DrawHelpMarker("Required character level to learn");

			ImGui::SetNextItemWidth(100);
			SLIDER_UINT32_PROP(maxlevel, "##MaxLevel", 0, 100);
			ImGui::SameLine();
			ImGui::Text("Max Level");
			ImGui::SameLine();
			DrawHelpMarker("Maximum level for scaling (0 = no cap)");

			ImGui::Spacing();
			ImGui::Spacing();
			DrawSectionHeader("Casting Properties");

			ImGui::SetNextItemWidth(150);
			SLIDER_UINT64_PROP(cooldown, "##Cooldown", 0, 1000000);
			ImGui::SameLine();
			ImGui::Text("Cooldown (ms)");
			ImGui::SameLine();
			DrawHelpMarker("Time before spell can be cast again");

			ImGui::Spacing();
			DrawSectionHeader("Cooldown Flags");

			CHECKBOX_FLAG_PROP(cooldownflags, "Start Cooldown On Cast Start", spell_cooldown_flags::StartOnCastStart);
			ImGui::SameLine();
			DrawHelpMarker("If enabled, cooldown starts when casting starts and is rolled back when the cast fails or is interrupted.");

			CHECKBOX_FLAG_PROP(cooldownflags, "No Global Cooldown", spell_cooldown_flags::NoGlobalCooldown);
			ImGui::SameLine();
			DrawHelpMarker("By default every spell triggers and respects the global cooldown (configurable in Combat Settings). Enable this to make the spell ignore the global cooldown entirely - it will neither trigger it nor be blocked by it. The spell's 'Cooldown' value is always its own individual cooldown.");

			ImGui::SetNextItemWidth(150);
			SLIDER_UINT32_PROP(casttime, "##CastTime", 0, 100000);
			ImGui::SameLine();
			ImGui::Text("Cast Time (ms)");
			ImGui::SameLine();
			DrawHelpMarker("Time required to cast the spell");

			ImGui::SetNextItemWidth(150);
			SLIDER_FLOAT_PROP(speed, "##Speed", 0, 1000);
			ImGui::SameLine();
			ImGui::Text("Speed (m/s)");
			ImGui::SameLine();
			DrawHelpMarker("Projectile speed for missile spells");

			ImGui::SetNextItemWidth(150);
			SLIDER_UINT32_PROP(duration, "##Duration", 0, 10000000);
			ImGui::SameLine();
			ImGui::Text("Duration (ms)");
			ImGui::SameLine();
			DrawHelpMarker("How long the spell effect lasts");

			ImGui::SetNextItemWidth(100);
			SLIDER_UINT32_PROP(maxtargets, "##MaxTargets", 0, 100);
			ImGui::SameLine();
			ImGui::Text("Max Targets");
			ImGui::SameLine();
			DrawHelpMarker("Maximum number of targets affected");

			ImGui::Spacing();
			ImGui::Spacing();
			DrawSectionHeader("Range & Targeting");

			const bool hasRange = currentEntry.has_rangetype();
			const proto::RangeType* currentRange = hasRange ? m_project.ranges.getById(currentEntry.rangetype()) : nullptr;
			const String rangePreview = currentRange ? currentRange->internalname() : "<None>";

			ImGui::SetNextItemWidth(250);
			if (ImGui::BeginCombo("##Range", rangePreview.c_str(), ImGuiComboFlags_None))
			{
				ImGui::PushID(-1);
				if (ImGui::Selectable("<None>", !hasRange))
				{
					currentEntry.clear_rangetype();
				}
				if (!hasRange)
				{
					ImGui::SetItemDefaultFocus();
				}
				ImGui::PopID();

				for (const auto& range : m_project.ranges.getTemplates().entry())
				{
					ImGui::PushID(range.id());
					const bool item_selected = currentRange && currentRange->id() == range.id();
					const char* item_text = range.internalname().c_str();
					if (ImGui::Selectable(item_text, item_selected))
					{
						currentEntry.set_rangetype(range.id());
					}
					if (item_selected)
					{
						ImGui::SetItemDefaultFocus();
					}
					ImGui::PopID();
				}

				ImGui::EndCombo();
			}
			ImGui::SameLine();
			ImGui::Text("Range");
			ImGui::SameLine();
			DrawHelpMarker("Casting range configuration");

			ImGui::SameLine();

			if (DrawPrimaryButton("Edit Ranges"))
			{
				// TODO: Open popup
			}

			ImGui::SetNextItemWidth(150);
			SLIDER_FLOAT_PROP(threat_multiplier, "##ThreatMultiplier", 0.0f, 100000.0f);
			ImGui::SameLine();
			ImGui::Text("Threat Multiplier");
			ImGui::SameLine();
			DrawHelpMarker("Threat generation modifier");

			ImGui::Spacing();
			ImGui::Spacing();
			DrawSectionHeader("Facing Requirements");

			CHECKBOX_FLAG_PROP(facing, "Target Must be In Front of Caster", spell_facing_flags::TargetInFront);
			ImGui::SameLine();
			DrawHelpMarker("Spell requires target to be in front");

			CHECKBOX_FLAG_PROP(facing, "Caster Must be Behind Target", spell_facing_flags::BehindTarget);
			ImGui::SameLine();
			DrawHelpMarker("Spell requires caster behind target");

			ImGui::PopStyleVar(2);
			ImGui::Unindent();
		}

		if (ImGui::CollapsingHeader("Stacking", ImGuiTreeNodeFlags_None))
		{
			ImGui::Indent();
			ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8, 6));
			ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8, 8));

			DrawSectionHeader("Stacking Rule");

			static const char* stackingRuleItems[] = {
				"Default",
				"Unique Per Target",
				"Unique Per Caster",
				"Stackable Per Caster",
				"Single Target Per Caster",
				"Category Exclusive"
			};
			static const char* stackingRuleDescs[] = {
				"Default: Uses the legacy OnlyOneStackTotal attribute flag to determine stacking. Same caster + same spell always overwrites; different casters stack unless the attribute is set.",
				"Unique Per Target: Only one instance of this aura may exist on a target at a time, regardless of caster. Any caster applying it overwrites the existing one, unless that is a stronger aura of the same spell from another caster.",
				"Unique Per Caster: Each caster may have at most one instance of this aura on any single target. A caster recasting on the same target overwrites their own aura; multiple casters stack independently.",
				"Stackable Per Caster: Each caster maintains their own independent aura stack on the target. Multiple casters each add their own instance without interfering.",
				"Single Target Per Caster: Each caster may only have this aura active on ONE target at a time. Casting on a new target removes it from the previous target. Use for crowd-control like Sleep or Polymorph.",
				"Category Exclusive: Uses the Stacking Category field to group spells. Only one aura from the same category may be active on a target per caster. Useful when multiple spells (e.g. Sleep, Hibernate) should share a single-target limit."
			};
			int stackingRule = static_cast<int>(currentEntry.stacking_rule());
			ImGui::SetNextItemWidth(250);
			if (ImGui::Combo("##StackingRule", &stackingRule, stackingRuleItems, IM_ARRAYSIZE(stackingRuleItems)))
			{
				currentEntry.set_stacking_rule(static_cast<uint32>(stackingRule));
			}
			ImGui::SameLine();
			ImGui::Text("Stacking Rule");
			ImGui::SameLine();
			DrawHelpMarker(stackingRuleDescs[stackingRule < IM_ARRAYSIZE(stackingRuleDescs) ? stackingRule : 0]);

			ImGui::Spacing();
			DrawSectionHeader("Stacking Category");

			const bool hasStackingCategory = currentEntry.stacking_category_id() != 0;
			const proto::AuraStackingCategoryEntry* currentStackingCategory = hasStackingCategory
				? m_project.auraStackingCategories.getById(currentEntry.stacking_category_id())
				: nullptr;
			const String stackingCategoryPreview = currentStackingCategory ? currentStackingCategory->name() : "<None>";

			ImGui::SetNextItemWidth(250);
			if (ImGui::BeginCombo("##StackingCategory", stackingCategoryPreview.c_str(), ImGuiComboFlags_None))
			{
				ImGui::PushID(-1);
				if (ImGui::Selectable("<None>", !hasStackingCategory))
				{
					currentEntry.set_stacking_category_id(0);
				}
				if (!hasStackingCategory)
				{
					ImGui::SetItemDefaultFocus();
				}
				ImGui::PopID();

				for (const auto& cat : m_project.auraStackingCategories.getTemplates().entry())
				{
					ImGui::PushID(cat.id());
					const bool item_selected = currentStackingCategory && currentStackingCategory->id() == cat.id();
					const char* item_text = cat.name().c_str();
					if (ImGui::Selectable(item_text, item_selected))
					{
						currentEntry.set_stacking_category_id(cat.id());
					}
					if (item_selected)
					{
						ImGui::SetItemDefaultFocus();
					}
					ImGui::PopID();
				}

				ImGui::EndCombo();
			}
			ImGui::SameLine();
			ImGui::Text("StackingCategory");
			ImGui::SameLine();
			DrawHelpMarker("Aura stacking category used to group auras for stacking evaluation");

			ImGui::Spacing();
			DrawSectionHeader("Stack Options");

			bool extendDuration = currentEntry.extend_duration();
			if (ImGui::Checkbox("ExtendDuration", &extendDuration))
			{
				currentEntry.set_extend_duration(extendDuration);
			}
			ImGui::SameLine();
			DrawHelpMarker("When a duplicate aura is applied, extend the existing duration instead of replacing");

			ImGui::Spacing();

			static const char* stackResetPolicyItems[] = {
				"Reset on Expire",
				"Keep on Expire"
			};
			int stackResetPolicy = static_cast<int>(currentEntry.stack_reset_policy());
			ImGui::SetNextItemWidth(250);
			if (ImGui::Combo("##StackResetPolicy", &stackResetPolicy, stackResetPolicyItems, IM_ARRAYSIZE(stackResetPolicyItems)))
			{
				currentEntry.set_stack_reset_policy(static_cast<uint32>(stackResetPolicy));
			}
			ImGui::SameLine();
			ImGui::Text("StackResetPolicy");
			ImGui::SameLine();
			DrawHelpMarker("Determines what happens to stack count when the aura expires");

			ImGui::PopStyleVar(2);
			ImGui::Unindent();
		}

		if (ImGui::CollapsingHeader("Classes / Races", ImGuiTreeNodeFlags_None))
		{
			ImGui::Indent();
			ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8, 6));
			ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8, 8));

			ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.8f, 0.2f, 1.0f));
			ImGui::TextWrapped("If none are checked, all races and classes can use this spell.");
			ImGui::PopStyleColor();
			ImGui::Spacing();

			DrawSectionHeader("Required Races");

			if (ImGui::BeginTable("requiredRaces", 4, ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_RowBg))
			{
				for (uint32 i = 0; i < 32; ++i)
				{
					if (proto::RaceEntry* race = m_project.races.getById(i))
					{
						ImGui::TableNextColumn();

						bool raceIncluded = (currentEntry.racemask() & IdMaskBit(i)) != 0;
						if (ImGui::Checkbox(race->name().c_str(), &raceIncluded))
						{
							if (raceIncluded)
								currentEntry.set_racemask(currentEntry.racemask() | IdMaskBit(i));
							else
								currentEntry.set_racemask(currentEntry.racemask() & ~IdMaskBit(i));
						}
					}
				}

				ImGui::EndTable();
			}

			ImGui::Spacing();
			ImGui::Spacing();
			DrawSectionHeader("Required Classes");

			if (ImGui::BeginTable("requiredClasses", 4, ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_RowBg))
			{
				for (uint32 i = 0; i < 32; ++i)
				{
					if (proto::ClassEntry* classEntry = m_project.classes.getById(i))
					{
						ImGui::TableNextColumn();

						bool classIncluded = (currentEntry.classmask() & IdMaskBit(i)) != 0;
						if (ImGui::Checkbox(classEntry->name().c_str(), &classIncluded))
						{
							if (classIncluded)
								currentEntry.set_classmask(currentEntry.classmask() | IdMaskBit(i));
							else
								currentEntry.set_classmask(currentEntry.classmask() & ~IdMaskBit(i));
						}
					}
				}

				ImGui::EndTable();
			}

			ImGui::PopStyleVar(2);
			ImGui::Unindent();
		}

		if (ImGui::CollapsingHeader("Items", ImGuiTreeNodeFlags_None))
		{
			ImGui::Indent();
			ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8, 6));
			ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8, 8));

			DrawSectionHeader("Item Requirements");

			// Create an imgui dropdown for itemclass field
			int currentItemClass = currentEntry.itemclass();
			ImGui::SetNextItemWidth(200);
			if (ImGui::BeginCombo("##ItemClass", currentItemClass > 0 ? m_project.itemClasses.getById(currentItemClass)->name().c_str() : "None"))
			{
				// None option
				if (ImGui::Selectable("None", currentItemClass == 0))
				{
					currentEntry.set_itemclass(0);
					currentItemClass = 0;
				}

				// List all item classes from the project
				for (size_t i = 0; i < m_project.itemClasses.count(); ++i)
				{
					const auto& itemClass = m_project.itemClasses.getTemplates().entry(i);
					const bool isSelected = (currentItemClass == itemClass.id());
					if (ImGui::Selectable(itemClass.name().c_str(), isSelected))
					{
						currentEntry.set_itemclass(itemClass.id());
						currentItemClass = itemClass.id();
					}
					if (isSelected)
					{
						ImGui::SetItemDefaultFocus();
					}
				}
				ImGui::EndCombo();
			}
			ImGui::SameLine();
			ImGui::Text("Item Class");
			ImGui::SameLine();
			DrawHelpMarker("Required item class to cast this spell");

			// Subclass mask (imgui 32 bit hex edit input field for currentEntry.itemsubclassmask())
			uint32 itemSubclassMask = currentEntry.itemsubclassmask();

			ImGui::Spacing();
			ImGui::Spacing();

			// Display subclass checkboxes for the selected item class
			if (currentItemClass != 0)
			{
				DrawSectionHeader("Item Subclass Requirements");
				if (ImGui::BeginTable("itemSubclassMask", 4, ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_RowBg))
				{
					// Iterate through all subclasses and filter by the selected item class
					for (size_t i = 0; i < m_project.itemSubclasses.count(); ++i)
					{
						const auto& subclass = m_project.itemSubclasses.getTemplates().entry(i);
						if (subclass.itemclass() == currentItemClass)
						{
							ImGui::TableNextColumn();
							bool subclassIncluded = (itemSubclassMask & (1 << subclass.id())) != 0;
							if (ImGui::Checkbox(subclass.name().c_str(), &subclassIncluded))
							{
								if (subclassIncluded)
									itemSubclassMask |= (1 << subclass.id());
								else
									itemSubclassMask &= ~(1 << subclass.id());

								currentEntry.set_itemsubclassmask(itemSubclassMask);
							}
						}
					}
					ImGui::EndTable();
				}
			}

			if (ImGui::Button("Add Reagent"))
			{
				// Open a popup to select an item from the item registry
				ImGui::OpenPopup("Select Reagent Item");
			}

			// Popup for selecting a reagent item
			if (ImGui::BeginPopup("Select Reagent Item"))
			{
				// Allow item filtering by name
				static char filter[128] = "";
				ImGui::InputText("Filter", filter, sizeof(filter));
				ImGui::Separator();
				ImGui::Text("Available Items:");
				ImGui::Separator();

				// Iterate through all items in the item registry
				// and display them as selectable items
				// If the item name contains the filter string, display it
				// If the item is already in the reagents list, skip it
				for (const auto& item : m_project.items.getTemplates().entry())
				{
					if (std::string(filter).empty() || item.name().find(filter) != std::string::npos)
					{
						bool alreadyExists = false;
						for (const auto& reagent : currentEntry.reagents())
						{
							if (reagent.item() == item.id())
							{
								alreadyExists = true;
								break;
							}
						}
						if (!alreadyExists)
						{
							ImGui::PushID(item.id());
							if (ImGui::Selectable(item.name().c_str()))
							{
								auto* reagent = currentEntry.add_reagents();
								reagent->set_item(item.id());
								reagent->set_count(1); // Default count
								ImGui::CloseCurrentPopup();
							}
							ImGui::PopID();
						}
					}
				}
				ImGui::Spacing();
				if (ImGui::Button("Close", ImVec2(80, 0)))
				{
					ImGui::CloseCurrentPopup();
				}

				ImGui::SameLine();

				if (ImGui::Button("Clear Filter", ImVec2(100, 0)))
				{
					filter[0] = '\0'; // Clear the filter
				}

				ImGui::SameLine();

				if (DrawDangerButton("Reset Reagents", ImVec2(120, 0)))
				{
					currentEntry.clear_reagents();
				}

				ImGui::EndPopup();
			}

			ImGui::Spacing();

			// Add a list of required reagents (items) and count. Present as a table with two columns: Item and Count
			// Allow adding new reagents by clicking a button that opens a popup with a list of items
			if (ImGui::BeginTable("Required Reagents", 3, ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_BordersOuterV | ImGuiTableFlags_RowBg | ImGuiTableFlags_Resizable))
			{
				ImGui::TableSetupColumn("Item", ImGuiTableColumnFlags_WidthStretch);
				ImGui::TableSetupColumn("Count", ImGuiTableColumnFlags_WidthFixed, 100.0f);
				ImGui::TableSetupColumn("Actions", ImGuiTableColumnFlags_WidthFixed, 100.0f);
				ImGui::TableHeadersRow();

				for (int i = 0; i < currentEntry.reagents_size(); ++i)
				{
					ImGui::PushID(i);
					const auto& reagent = currentEntry.mutable_reagents(i);
					ImGui::TableNextRow();
					ImGui::TableSetColumnIndex(0);
					if (proto::ItemEntry* item = m_project.items.getById(reagent->item()))
					{
						ImGui::Text("%s", item->name().c_str());
					}
					else
					{
						ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(1.0f, 0.3f, 0.3f, 1.0f));
						ImGui::Text("Unknown Item (%d)", reagent->item());
						ImGui::PopStyleColor();
					}
					ImGui::TableSetColumnIndex(1);

					int count = reagent->count();
					if (ImGui::InputInt("##count", &count, 1, 100, ImGuiInputTextFlags_CharsDecimal))
					{
						reagent->set_count(count);
					}

					ImGui::TableSetColumnIndex(2);
					if (DrawDangerButton("Remove", ImVec2(-1, 0)))
					{
						currentEntry.mutable_reagents()->erase(currentEntry.mutable_reagents()->begin() + i);
						// Break the loop to avoid invalidating the iterator
						ImGui::PopID();
						break;
					}

					ImGui::PopID();
				}

				ImGui::EndTable();
			}
			else if (currentEntry.reagents_size() == 0)
			{
				ImGui::TextDisabled("No reagents required. Click 'Add Reagent' to add one.");
			}

			ImGui::PopStyleVar(2);
			ImGui::Unindent();
		}

		if (ImGui::CollapsingHeader("Profession", ImGuiTreeNodeFlags_None))
		{
			ImGui::Indent();

			// Skill (None = 0)
			const proto::SkillEntry* selectedSkill = currentEntry.skill() != 0 ? m_project.skills.getById(currentEntry.skill()) : nullptr;
			ImGui::SetNextItemWidth(250);
			if (ImGui::BeginCombo("Skill", selectedSkill ? selectedSkill->name().c_str() : "None"))
			{
				if (ImGui::Selectable("None", currentEntry.skill() == 0))
				{
					currentEntry.set_skill(0);
					currentEntry.set_craftcategory(0);
				}

				for (const auto& skill : m_project.skills.getTemplates().entry())
				{
					ImGui::PushID(static_cast<int>(skill.id()));
					const bool isSelected = currentEntry.skill() == skill.id();
					if (ImGui::Selectable(skill.name().c_str(), isSelected))
					{
						if (currentEntry.skill() != skill.id())
						{
							currentEntry.set_craftcategory(0);
						}
						currentEntry.set_skill(skill.id());
					}
					if (isSelected)
					{
						ImGui::SetItemDefaultFocus();
					}
					ImGui::PopID();
				}
				ImGui::EndCombo();
			}

			// Category within the chosen skill
			selectedSkill = currentEntry.skill() != 0 ? m_project.skills.getById(currentEntry.skill()) : nullptr;
			const proto::SkillCategory* selectedCategory = nullptr;
			if (selectedSkill)
			{
				for (const auto& category : selectedSkill->categories())
				{
					if (category.id() == currentEntry.craftcategory())
					{
						selectedCategory = &category;
						break;
					}
				}
			}

			ImGui::SetNextItemWidth(250);
			if (ImGui::BeginCombo("Category", selectedCategory ? selectedCategory->name().c_str() : "None"))
			{
				if (ImGui::Selectable("None", currentEntry.craftcategory() == 0))
				{
					currentEntry.set_craftcategory(0);
				}

				if (selectedSkill)
				{
					for (const auto& category : selectedSkill->categories())
					{
						ImGui::PushID(static_cast<int>(category.id()));
						const bool isSelected = currentEntry.craftcategory() == category.id();
						if (ImGui::Selectable(category.name().c_str(), isSelected))
						{
							currentEntry.set_craftcategory(category.id());
						}
						if (isSelected)
						{
							ImGui::SetItemDefaultFocus();
						}
						ImGui::PopID();
					}
				}
				ImGui::EndCombo();
			}

			uint32 skillRequired = currentEntry.skillrequired();
			uint32 skillYellow = currentEntry.trivialskilllow();
			uint32 skillGreen = currentEntry.skillgreen();
			uint32 skillGrey = currentEntry.trivialskillhigh();
			ImGui::SetNextItemWidth(150);
			if (ImGui::InputScalar("Required (orange)", ImGuiDataType_U32, &skillRequired))
			{
				currentEntry.set_skillrequired(skillRequired);
			}
			ImGui::SetNextItemWidth(150);
			if (ImGui::InputScalar("Yellow", ImGuiDataType_U32, &skillYellow))
			{
				currentEntry.set_trivialskilllow(skillYellow);
			}
			ImGui::SetNextItemWidth(150);
			if (ImGui::InputScalar("Green", ImGuiDataType_U32, &skillGreen))
			{
				currentEntry.set_skillgreen(skillGreen);
			}
			ImGui::SetNextItemWidth(150);
			if (ImGui::InputScalar("Grey", ImGuiDataType_U32, &skillGrey))
			{
				currentEntry.set_trivialskillhigh(skillGrey);
			}

			// Show the resulting colour bands. A grey of 0 means the recipe never turns trivial.
			if (currentEntry.skill() != 0)
			{
				const TradeSkillThresholds thresholds = TradeSkillThresholdsOf(currentEntry);
				if (thresholds.grey == std::numeric_limits<uint32>::max())
				{
					ImGui::TextDisabled("Grey is 0: the recipe is orange from Required and never turns trivial.");
				}
				else
				{
					struct Band
					{
						const char* name;
						ImVec4 color;
						TradeSkillDifficulty difficulty;
					};
					static const Band bands[] = {
						{ "Orange", ImVec4(1.0f, 0.5f, 0.1f, 1.0f), trade_skill_difficulty::Orange },
						{ "Yellow", ImVec4(1.0f, 1.0f, 0.2f, 1.0f), trade_skill_difficulty::Yellow },
						{ "Green", ImVec4(0.3f, 0.9f, 0.3f, 1.0f), trade_skill_difficulty::Green },
						{ "Grey", ImVec4(0.6f, 0.6f, 0.6f, 1.0f), trade_skill_difficulty::Grey },
					};

					for (const Band& band : bands)
					{
						// Find the first skill value (required..grey) at which this band starts.
						for (uint32 value = thresholds.required; value <= thresholds.grey; ++value)
						{
							if (GetTradeSkillDifficulty(value, thresholds) == band.difficulty)
							{
								ImGui::TextColored(band.color, "%s from skill %u", band.name, value);
								break;
							}
						}
					}
				}
			}

			ImGui::Unindent();
		}

		if (ImGui::CollapsingHeader("Spell Proc", ImGuiTreeNodeFlags_None))
		{
			ImGui::Indent();
			ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8, 6));
			ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8, 8));

			DrawSectionHeader("Proc Configuration");

			ImGui::SetNextItemWidth(100);
			SLIDER_UINT32_PROP(procchance, "##ProcChance", 0, 100);
			ImGui::SameLine();
			ImGui::Text("Proc Chance %%");
			ImGui::SameLine();
			DrawHelpMarker("Percentage chance for the spell to proc");

			ImGui::SetNextItemWidth(100);
			SLIDER_UINT32_PROP(proccharges, "##ProcCharges", 0, 255);
			ImGui::SameLine();
			ImGui::Text("Proc Charges");
			ImGui::SameLine();
			DrawHelpMarker("Number of times the spell can proc before being consumed");

			ImGui::SetNextItemWidth(150);
			SLIDER_UINT32_PROP(proccooldown, "##ProcCooldown", 0, std::numeric_limits<uint32>::max());
			ImGui::SameLine();
			ImGui::Text("Proc Cooldown (ms)");
			ImGui::SameLine();
			DrawHelpMarker("Minimum time between procs");

			uint64 procFamily = currentEntry.procfamily();
			ImGui::SetNextItemWidth(200);
			if (ImGui::InputScalar("##ProcFamily", ImGuiDataType_U64, &procFamily, nullptr, nullptr, "0x%016X"))
			{
				currentEntry.set_procfamily(procFamily);
			}
			ImGui::SameLine();
			ImGui::Text("Proc Family");
			ImGui::SameLine();
			DrawHelpMarker("Spell family mask for proc triggers");

			int currentSchool = currentEntry.procschool();
			ImGui::SetNextItemWidth(150);
			if (ImGui::Combo("##ProcSchool", &currentSchool, [](void*, int idx, const char** out_text)
				{
					if (idx < 0 || idx >= IM_ARRAYSIZE(s_spellSchoolNames))
					{
						return false;
					}

					*out_text = s_spellSchoolNames[idx].c_str();
					return true;
				}, nullptr, IM_ARRAYSIZE(s_spellSchoolNames), -1))
			{
				currentEntry.set_procschool(currentSchool);
			}
			ImGui::SameLine();
			ImGui::Text("Proc School");
			ImGui::SameLine();
			DrawHelpMarker("Spell school that triggers this proc");

			ImGui::Spacing();
			ImGui::Spacing();
			DrawSectionHeader("Proc Trigger Conditions");

			CHECKBOX_FLAG_PROP(procflags, "When Owner Was Killed", spell_proc_flags::Killed);
			CHECKBOX_FLAG_PROP(procflags, "When Owner Killed Other Unit", spell_proc_flags::Kill);
			CHECKBOX_FLAG_PROP(procflags, "On Melee Attack Swing Done", spell_proc_flags::DoneMeleeAutoAttack);
			CHECKBOX_FLAG_PROP(procflags, "On Melee Attack Swing Taken", spell_proc_flags::TakenMeleeAutoAttack);
			CHECKBOX_FLAG_PROP(procflags, "DoneSpellMeleeDmgClass", spell_proc_flags::DoneSpellMeleeDmgClass);
			CHECKBOX_FLAG_PROP(procflags, "TakenSpellMeleeDmgClass", spell_proc_flags::TakenSpellMeleeDmgClass);
			CHECKBOX_FLAG_PROP(procflags, "DoneRangedAutoAttack", spell_proc_flags::DoneRangedAutoAttack);
			CHECKBOX_FLAG_PROP(procflags, "TakenRangedAutoAttack", spell_proc_flags::TakenRangedAutoAttack);
			CHECKBOX_FLAG_PROP(procflags, "DoneSpellRangedDmgClass", spell_proc_flags::DoneSpellRangedDmgClass);
			CHECKBOX_FLAG_PROP(procflags, "TakenSpellRangedDmgClass", spell_proc_flags::TakenSpellRangedDmgClass);
			CHECKBOX_FLAG_PROP(procflags, "DoneSpellNoneDmgClassPos", spell_proc_flags::DoneSpellNoneDmgClassPos);
			CHECKBOX_FLAG_PROP(procflags, "TakenSpellNoneDmgClassPos", spell_proc_flags::TakenSpellNoneDmgClassPos);
			CHECKBOX_FLAG_PROP(procflags, "DoneSpellNoneDmgClassNeg", spell_proc_flags::DoneSpellNoneDmgClassNeg);
			CHECKBOX_FLAG_PROP(procflags, "TakenSpellNoneDmgClassNeg", spell_proc_flags::TakenSpellNoneDmgClassNeg);
			CHECKBOX_FLAG_PROP(procflags, "DoneSpellMagicDmgClassPos", spell_proc_flags::DoneSpellMagicDmgClassPos);
			CHECKBOX_FLAG_PROP(procflags, "TakenSpellMagicDmgClassPos", spell_proc_flags::TakenSpellMagicDmgClassPos);
			CHECKBOX_FLAG_PROP(procflags, "DoneSpellMagicDmgClassNeg", spell_proc_flags::DoneSpellMagicDmgClassNeg);
			CHECKBOX_FLAG_PROP(procflags, "TakenSpellMagicDmgClassNeg", spell_proc_flags::TakenSpellMagicDmgClassNeg);
			CHECKBOX_FLAG_PROP(procflags, "On Periodic Damage Done", spell_proc_flags::DonePeriodicDamage);
			CHECKBOX_FLAG_PROP(procflags, "On Periodic Damage Taken", spell_proc_flags::TakenPeriodicDamage);
			CHECKBOX_FLAG_PROP(procflags, "On Damage Taken", spell_proc_flags::TakenDamage);
			CHECKBOX_FLAG_PROP(procflags, "When Main Hand Weapon Attack Performed", spell_proc_flags::DoneMainhandAttack);
			CHECKBOX_FLAG_PROP(procflags, "When Off Hand Weapon Attack Performed", spell_proc_flags::DoneOffhandAttack);
			CHECKBOX_FLAG_PROP(procflags, "On Death", spell_proc_flags::Death);

			ImGui::Spacing();
			ImGui::Spacing();
			DrawSectionHeader("Additional Proc Conditions");

			CHECKBOX_FLAG_PROP(procexflags, "Normal Hit", spell_proc_flags_ex::NormalHit);
			CHECKBOX_FLAG_PROP(procexflags, "Critical Hit", spell_proc_flags_ex::CriticalHit);
			CHECKBOX_FLAG_PROP(procexflags, "Absorb", spell_proc_flags_ex::Absorb);
			CHECKBOX_FLAG_PROP(procexflags, "Block", spell_proc_flags_ex::Block);
			CHECKBOX_FLAG_PROP(procexflags, "Deflect", spell_proc_flags_ex::Deflect);
			CHECKBOX_FLAG_PROP(procexflags, "Dodge", spell_proc_flags_ex::Dodge);
			CHECKBOX_FLAG_PROP(procexflags, "Evade", spell_proc_flags_ex::Evade);
			CHECKBOX_FLAG_PROP(procexflags, "Immune", spell_proc_flags_ex::Immune);
			CHECKBOX_FLAG_PROP(procexflags, "Interrupt", spell_proc_flags_ex::Interrupt);
			CHECKBOX_FLAG_PROP(procexflags, "Miss", spell_proc_flags_ex::Miss);
			CHECKBOX_FLAG_PROP(procexflags, "Parry", spell_proc_flags_ex::Parry);
			CHECKBOX_FLAG_PROP(procexflags, "Reflect", spell_proc_flags_ex::Reflect);
			CHECKBOX_FLAG_PROP(procexflags, "Resist", spell_proc_flags_ex::Resist);

			ImGui::PopStyleVar(2);
			ImGui::Unindent();
		}

		if (ImGui::CollapsingHeader("Interrupt##header", ImGuiTreeNodeFlags_None))
		{
			ImGui::Indent();
			ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8, 6));
			ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8, 8));

			DrawSectionHeader("Cast Interrupt Conditions");

			CHECKBOX_FLAG_PROP(interruptflags, "Movement", spell_interrupt_flags::Movement);
			ImGui::SameLine();
			DrawHelpMarker("Spell is interrupted by movement");

			CHECKBOX_FLAG_PROP(interruptflags, "Auto Attack", spell_interrupt_flags::AutoAttack);
			ImGui::SameLine();
			DrawHelpMarker("Spell is interrupted by auto-attacking");

			CHECKBOX_FLAG_PROP(interruptflags, "Damage", spell_interrupt_flags::Damage);
			ImGui::SameLine();
			DrawHelpMarker("Spell is interrupted by taking damage");

			CHECKBOX_FLAG_PROP(interruptflags, "Push Back", spell_interrupt_flags::PushBack);
			ImGui::SameLine();
			DrawHelpMarker("Spell casting can be pushed back");

			CHECKBOX_FLAG_PROP(interruptflags, "Interrupt##flag", spell_interrupt_flags::Interrupt);
			ImGui::SameLine();
			DrawHelpMarker("Spell can be interrupted by interrupt effects");

			ImGui::PopStyleVar(2);
			ImGui::Unindent();
		}

		if (ImGui::CollapsingHeader("Aura Interrupt Flags", ImGuiTreeNodeFlags_None))
		{
			ImGui::Indent();
			ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8, 6));
			ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8, 8));

			DrawSectionHeader("Aura Removal Conditions");

			CHECKBOX_FLAG_PROP(aurainterruptflags, "When Hit By Spell", spell_aura_interrupt_flags::HitBySpell);
			CHECKBOX_FLAG_PROP(aurainterruptflags, "When Damaged By Any Damage", spell_aura_interrupt_flags::Damage);
			CHECKBOX_FLAG_PROP(aurainterruptflags, "When Crowd Controlled", spell_aura_interrupt_flags::CrowdControl);
			CHECKBOX_FLAG_PROP(aurainterruptflags, "When Moving", spell_aura_interrupt_flags::Move);
			CHECKBOX_FLAG_PROP(aurainterruptflags, "When Turning", spell_aura_interrupt_flags::Turning);
			CHECKBOX_FLAG_PROP(aurainterruptflags, "When Entering Combat", spell_aura_interrupt_flags::EnterCombat);
			CHECKBOX_FLAG_PROP(aurainterruptflags, "When Unmounted", spell_aura_interrupt_flags::NotMounted);
			CHECKBOX_FLAG_PROP(aurainterruptflags, "When Swimming", spell_aura_interrupt_flags::NotAboveWater);
			CHECKBOX_FLAG_PROP(aurainterruptflags, "When No Longer Swimming", spell_aura_interrupt_flags::NotUnderWater);
			CHECKBOX_FLAG_PROP(aurainterruptflags, "When Unsheathing", spell_aura_interrupt_flags::NotSheathed);
			CHECKBOX_FLAG_PROP(aurainterruptflags, "When Talking to an Npc", spell_aura_interrupt_flags::Talk);
			CHECKBOX_FLAG_PROP(aurainterruptflags, "When Interacting with a Game Object", spell_aura_interrupt_flags::Use);
			CHECKBOX_FLAG_PROP(aurainterruptflags, "When Auto Attacking", spell_aura_interrupt_flags::Attack);
			CHECKBOX_FLAG_PROP(aurainterruptflags, "When Spell Casting", spell_aura_interrupt_flags::Cast);
			CHECKBOX_FLAG_PROP(aurainterruptflags, "When Transforming", spell_aura_interrupt_flags::Transform);
			CHECKBOX_FLAG_PROP(aurainterruptflags, "When Mounting", spell_aura_interrupt_flags::Mount);
			CHECKBOX_FLAG_PROP(aurainterruptflags, "When Standing Up", spell_aura_interrupt_flags::NotSeated);
			CHECKBOX_FLAG_PROP(aurainterruptflags, "When Map Changed", spell_aura_interrupt_flags::ChangeMap);
			CHECKBOX_FLAG_PROP(aurainterruptflags, "When Unattackable", spell_aura_interrupt_flags::Unattackable);
			CHECKBOX_FLAG_PROP(aurainterruptflags, "When Teleported", spell_aura_interrupt_flags::Teleported);
			CHECKBOX_FLAG_PROP(aurainterruptflags, "When Flagged For PvP", spell_aura_interrupt_flags::EnterPvPCombat);
			CHECKBOX_FLAG_PROP(aurainterruptflags, "When Directly Damaged", spell_aura_interrupt_flags::DirectDamage);

			ImGui::PopStyleVar(2);
			ImGui::Unindent();
		}

		if (ImGui::CollapsingHeader("Attributes", ImGuiTreeNodeFlags_None))
		{
			ImGui::Indent();
			ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8, 6));
			ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8, 8));

			DrawSectionHeader("Spell Attributes");

			if (ImGui::BeginTable("AttributesTable", 4, ImGuiTableFlags_BordersInnerV | ImGuiTableFlags_RowBg))
			{
				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(0, "Channeled", spell_attributes::Channeled);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(0, "Ranged", spell_attributes::Ranged);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(0, "On Next Swing", spell_attributes::OnNextSwing);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(0, "Only One Stack Total", spell_attributes::OnlyOneStackTotal);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(0, "Ability", spell_attributes::Ability);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(0, "Trade Spell", spell_attributes::TradeSpell);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(0, "Passive", spell_attributes::Passive);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(0, "Hidden On Client", spell_attributes::HiddenClientSide);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(0, "Hidden Cast Time", spell_attributes::HiddenCastTime);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(0, "Target MainHand Item", spell_attributes::TargetMainhandItem);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(0, "Can Target Dead", spell_attributes::CanTargetDead);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(0, "Only Daytime", spell_attributes::DaytimeOnly);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(0, "Only Night", spell_attributes::NightOnly);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(0, "Only Indoor", spell_attributes::IndoorOnly);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(0, "Only Outdoor", spell_attributes::OutdoorOnly);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(0, "Not Shapeshifted", spell_attributes::NotShapeshifted);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(0, "Only Stealthed", spell_attributes::OnlyStealthed);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(0, "Dont Sheath", spell_attributes::DontAffectSheathState);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(0, "Level Damage Calc", spell_attributes::LevelDamageCalc);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(0, "Stop Auto Attack", spell_attributes::StopAttackTarget);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(0, "No Defense", spell_attributes::NoDefense);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(0, "Track Target", spell_attributes::CastTrackTarget);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(0, "Castable While Dead", spell_attributes::CastableWhileDead);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(0, "Castable While Mounted", spell_attributes::CastableWhileMounted);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(0, "Disabled While Active", spell_attributes::DisabledWhileActive);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(0, "Castable While Sitting", spell_attributes::CastableWhileSitting);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(0, "Negative", spell_attributes::Negative);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(0, "Not In Combat", spell_attributes::NotInCombat);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(0, "Ignore Invulnerabiltiy", spell_attributes::IgnoreInvulnerability);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(0, "Breakable By Damage", spell_attributes::BreakableByDamage);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(0, "Cant Cancel", spell_attributes::CantCancel);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(1, "Start Melee Combat", spell_attributes_b::MeleeCombatStart);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(1, "Aura is Hidden", spell_attributes_b::HiddenAura);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(1, "Is Talent", spell_attributes_b::Talent);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(1, "Auto Repeat", spell_attributes_b::AutoRepeat);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(1, "Usable While Stunned", spell_attributes_b::UsableWhileStunned);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(1, "Usable While Feared", spell_attributes_b::UsableWhileFeared);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(1, "Usable While Sleeping", spell_attributes_b::UsableWhileSleeping);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(1, "Ignore Line of Sight", spell_attributes_b::IgnoreLineOfSight);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(1, "Can Only Target Players", spell_attributes_b::CanOnlyTargetPlayers);

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(1, "Doesn't Break Auras On Cast", spell_attributes_b::NotBreakCastInterruptAuras);
				if (ImGui::IsItemHovered())
				{
					ImGui::SetTooltip("Casting this spell will not remove any of the caster's auras that are\n"
						"flagged with the 'Casting Spell' aura interrupt (e.g. Stealth). Use for utility\n"
						"spells like Sprint that should be usable without breaking such auras.");
				}

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(1, "Seats The Caster", spell_attributes_b::SitsCaster);
				if (ImGui::IsItemHovered())
				{
					ImGui::SetTooltip("A client-initiated cast of this spell seats the caster (stand state Sit)\n"
						"instead of standing them up. Used by food and drink, whose auras carry the\n"
						"'Not Seated' interrupt flag and so need a seated state to break out of.");
				}

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(1, "Cannot Be Interrupted", spell_attributes_b::CannotBeInterrupted);
				if (ImGui::IsItemHovered())
				{
					ImGui::SetTooltip("Interrupt effects (kicks) cannot stop a cast or channel of this spell.\n"
						"For boss abilities answered by positioning, such as a telegraphed cleave.");
				}

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(1, "Requires Off-Hand Weapon", spell_attributes_b::RequiresOffhandWeapon);
				if (ImGui::IsItemHovered())
				{
					ImGui::SetTooltip("The caster's off-hand slot must hold a weapon (dual wield strikes).");
				}

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(1, "Proc Once Per Cast", spell_attributes_b::ProcOncePerCast);
				if (ImGui::IsItemHovered())
				{
					ImGui::SetTooltip("A proc from this spell triggers at most once per cast,\nhowever many targets the cast hits.");
				}

				ImGui::TableNextColumn();
				CHECKBOX_ATTR_PROP(1, "Scale With Stacks", spell_attributes_b::ScaleWithStacks);
				if (ImGui::IsItemHovered())
				{
					ImGui::SetTooltip("Every effect of the aura applies its base points times the stack count,\ne.g. +5%% attack speed per stack. Without it a stacking aura keeps one stack's value.");
				}

				ImGui::EndTable();
			}

			ImGui::PopStyleVar(2);
			ImGui::Unindent();
		}

		static bool s_spellClientVisible = false;
		if (ImGui::CollapsingHeader("Client Only", ImGuiTreeNodeFlags_None))
		{
			ImGui::Indent();
			ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8, 6));
			ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8, 8));

			DrawSectionHeader("Spell Icon");
			static const auto& iconExtensions = asset_extensions::Textures;
			String iconPath = currentEntry.icon();
			if (AssetPickerWidget::Draw("Icon", iconPath, iconExtensions, nullptr, nullptr, 64.0f))
			{
				currentEntry.set_icon(iconPath);
			}

			ImGui::Spacing();
			ImGui::Spacing();
			DrawSectionHeader("Spell Visualization");
			
			// Visualization ID dropdown
			int visualizationId = currentEntry.has_visualization_id() ? static_cast<int>(currentEntry.visualization_id()) : 0;
			
			if (ImGui::BeginCombo("Spell Visualization", visualizationId > 0 ? std::to_string(visualizationId).c_str() : "None (use icon)"))
			{
				// "None" option to clear visualization
				if (ImGui::Selectable("None (use icon)", visualizationId == 0))
				{
					currentEntry.clear_visualization_id();
				}
				if (visualizationId == 0)
				{
					ImGui::SetItemDefaultFocus();
				}
				
				// List all available visualizations
				for (int i = 0; i < m_project.spellVisualizations.count(); ++i)
				{
					const auto& vis = m_project.spellVisualizations.getTemplates().entry().at(i);
					ImGui::PushID(i);
					
					char label[256];
					snprintf(label, sizeof(label), "%u: %s", vis.id(), vis.name().c_str());
					
					const bool item_selected = visualizationId == vis.id();
					if (ImGui::Selectable(label, item_selected))
					{
						currentEntry.set_visualization_id(vis.id());
					}
					if (item_selected)
					{
						ImGui::SetItemDefaultFocus();
					}
					ImGui::PopID();
				}
				
				ImGui::EndCombo();
			}
			
			if (currentEntry.has_visualization_id() && visualizationId > 0)
			{
				ImGui::SameLine();
				if (DrawDangerSmallButton("Clear"))
				{
					currentEntry.clear_visualization_id();
				}
			}

			ImGui::PopStyleVar(2);
			ImGui::Unindent();
		}

		if (ImGui::CollapsingHeader("Effects", ImGuiTreeNodeFlags_None))
		{
			ImGui::Indent();
			ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8, 6));
			ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8, 8));

			DrawSectionHeader("Spell Effects");

			ImGui::BeginChildFrame(ImGui::GetID("effectsBorder"), ImVec2(-1, 400), ImGuiWindowFlags_AlwaysUseWindowPadding);
			for (int effectIndex = 0; effectIndex < currentEntry.effects_size(); ++effectIndex)
			{
				// Effect frame
				int currentEffect = currentEntry.effects(effectIndex).type();
				ImGui::PushID(effectIndex);

				// Searchable effect dropdown
				static char effectSearchBuffer[128] = "";
				bool effectChanged = false;

				ImGui::SetNextItemWidth(300);
				if (ImGui::BeginCombo("Effect", s_spellEffectInfo[currentEffect].name, ImGuiComboFlags_HeightLarge))
				{
				// Fixed search bar at the top
				ImGui::SetNextItemWidth(-1);
				if (ImGui::InputText("##effectsearch", effectSearchBuffer, IM_ARRAYSIZE(effectSearchBuffer)))
				{
					// Auto-focus search on typing
				}
				ImGui::Separator();

				// Scrollable region for the effect list
				if (ImGui::BeginChild("##effectlist", ImVec2(0, 300), false))
				{
					// Collect items by category
					std::map<String, std::vector<int>> categorizedEffects;
					for (int idx = 0; idx < IM_ARRAYSIZE(s_spellEffectInfo); ++idx)
					{
						// Filter based on search
						if (effectSearchBuffer[0] != '\0')
						{
							String searchLower = effectSearchBuffer;
							String nameLower = s_spellEffectInfo[idx].name;
							String categoryLower = s_spellEffectInfo[idx].category;
							std::transform(searchLower.begin(), searchLower.end(), searchLower.begin(), ::tolower);
							std::transform(nameLower.begin(), nameLower.end(), nameLower.begin(), ::tolower);
							std::transform(categoryLower.begin(), categoryLower.end(), categoryLower.begin(), ::tolower);

							if (nameLower.find(searchLower) == String::npos &&
								categoryLower.find(searchLower) == String::npos)
							{
								continue;
							}
						}

						categorizedEffects[s_spellEffectInfo[idx].category].push_back(idx);
					}

					// Draw effects grouped by category
					for (auto& [category, indices] : categorizedEffects)
					{
						// When searching, expand all categories automatically
						ImGuiTreeNodeFlags treeFlags = ImGuiTreeNodeFlags_DefaultOpen;
						if (effectSearchBuffer[0] != '\0')
						{
							treeFlags |= ImGuiTreeNodeFlags_DefaultOpen;
						}

						if (ImGui::TreeNodeEx(category.c_str(), treeFlags))
						{
							for (int idx : indices)
							{
								const bool isSelected = (idx == currentEffect);
								
								if (ImGui::Selectable(s_spellEffectInfo[idx].name, isSelected))
								{
									currentEntry.mutable_effects(effectIndex)->set_type(idx);
									effectChanged = true;
									effectSearchBuffer[0] = '\0';
								}

								if (isSelected)
								{
									ImGui::SetItemDefaultFocus();
								}

								// Show description as tooltip
								if (ImGui::IsItemHovered())
								{
									ImGui::BeginTooltip();
									ImGui::PushTextWrapPos(ImGui::GetFontSize() * 35.0f);
									ImGui::TextColored(ImVec4(0.7f, 0.9f, 1.0f, 1.0f), "%s", s_spellEffectInfo[idx].name);
									ImGui::Separator();
									ImGui::TextWrapped("%s", s_spellEffectInfo[idx].description);
									ImGui::PopTextWrapPos();
									ImGui::EndTooltip();
								}
							}
							
							ImGui::TreePop();
						}
					}
				}
				ImGui::EndChild();

				ImGui::EndCombo();
			}

			// Show current effect description
			ImGui::SameLine();
			DrawHelpMarker(s_spellEffectInfo[currentEffect].description);
			ImGui::SameLine();
			if (DrawPrimaryButton("Details", ImVec2(80, 0)))
			{
				ImGui::OpenPopup("SpellEffectDetails");
			}
			ImGui::SameLine();

			if (DrawDangerButton("Remove", ImVec2(80, 0)))
			{
				currentEntry.mutable_effects()->DeleteSubrange(effectIndex, 1);
				effectIndex--;
			}
			else
			{
				DrawEffectDialog(currentEntry, *currentEntry.mutable_effects(effectIndex), effectIndex);
			}
				
				ImGui::PopID();
			}

			// Add button
			if (DrawSuccessButton("+ Add Effect", ImVec2(-1, 0)))
			{
				currentEntry.add_effects()->set_index(currentEntry.effects_size() - 1);
			}

			ImGui::EndChildFrame();

			ImGui::PopStyleVar(2);
			ImGui::Unindent();
		}
	}

	static bool IsValidTeleportLocation(uint32 target)
	{
		return target == spell_effect_targets::Home || target == spell_effect_targets::CasterLocation || target == spell_effect_targets::DatabaseLocation;

	}

	void SpellEditorWindow::DrawEffectDialog(proto::SpellEntry& currentEntry, proto::SpellEffect& effect, int32 effectIndex)
	{
		if (ImGui::BeginPopupModal("SpellEffectDetails", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoDocking))
		{
			ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(8, 6));
			ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8, 8));

			DrawSectionHeader("Effect Configuration");
			ImGui::Text("Spell: %s (Effect #%d)", currentEntry.name().c_str(), effectIndex + 1);
			ImGui::Spacing();

			int currentEffectType = effect.type();

			// Effect type info box
			ImGui::PushStyleColor(ImGuiCol_ChildBg, ImVec4(0.15f, 0.2f, 0.25f, 0.5f));
			if (ImGui::BeginChild("effectinfo", ImVec2(500, 60), true))
			{
				ImGui::PushStyleColor(ImGuiCol_Text, ImVec4(0.4f, 0.7f, 1.0f, 1.0f));
				ImGui::Text("%s", s_spellEffectInfo[currentEffectType].name);
				ImGui::PopStyleColor();

				ImGui::TextColored(ImVec4(0.7f, 0.7f, 0.7f, 1.0f), "Category: %s", s_spellEffectInfo[currentEffectType].category);
				ImGui::TextWrapped("%s", s_spellEffectInfo[currentEffectType].description);
				ImGui::EndChild();
			}
			ImGui::PopStyleColor();

			ImGui::Spacing();
			DrawSectionHeader("Core Settings");

			// Targeting
			int effectTarget = effect.targeta();
			if (ImGui::Combo("Target", &effectTarget, [](void*, int idx, const char** out_text)
				{
					if (idx < 0 || idx >= IM_ARRAYSIZE(s_effectTargets))
					{
						return false;
					}

					*out_text = s_effectTargets[idx].c_str();
					return true;
				}, nullptr, IM_ARRAYSIZE(s_effectTargets), -1))
			{
				effect.set_targeta(effectTarget);
			}

			float radius = effect.radius();
			if (ImGui::DragFloat("Radius", &radius, 0.5f, 0.0f, 1000.0f, "%.1f yards"))
			{
				effect.set_radius(radius);
			}
			ImGui::SameLine();
			DrawHelpMarker("Area of effect radius in yards");

			ImGui::Spacing();
			ImGui::Separator();
			ImGui::Spacing();

			// Conditional gating (data-driven). When set, the effect only applies
			// if the condition holds for the chosen unit; otherwise it is skipped.
			DrawSectionHeader("Conditional");
			{
				static const char* s_conditionTypes[] = {
					"None",
					"Target Has Aura From Caster",
					"Target Missing Aura From Caster"
				};
				static const char* s_conditionTargets[] = {
					"Primary Target",
					"Caster"
				};

				int conditionType = static_cast<int>(effect.conditiontype());
				if (conditionType < 0 || conditionType >= IM_ARRAYSIZE(s_conditionTypes))
				{
					conditionType = 0;
				}
				if (ImGui::Combo("Condition", &conditionType,
					[](void*, int idx, const char** out_text)
					{
						if (idx < 0 || idx >= IM_ARRAYSIZE(s_conditionTypes))
						{
							return false;
						}
						*out_text = s_conditionTypes[idx];
						return true;
					}, nullptr, IM_ARRAYSIZE(s_conditionTypes)))
				{
					effect.set_conditiontype(static_cast<uint32>(conditionType));
				}
				ImGui::SameLine();
				DrawHelpMarker("If set, this effect is only applied when the condition is satisfied. Otherwise it is skipped entirely.");

				if (conditionType != 0)
				{
					int conditionTarget = static_cast<int>(effect.conditiontarget());
					if (conditionTarget < 0 || conditionTarget >= IM_ARRAYSIZE(s_conditionTargets))
					{
						conditionTarget = 0;
					}
					if (ImGui::Combo("Condition Target", &conditionTarget,
						[](void*, int idx, const char** out_text)
						{
							if (idx < 0 || idx >= IM_ARRAYSIZE(s_conditionTargets))
							{
								return false;
							}
							*out_text = s_conditionTargets[idx];
							return true;
						}, nullptr, IM_ARRAYSIZE(s_conditionTargets)))
					{
						effect.set_conditiontarget(static_cast<uint32>(conditionTarget));
					}

					int conditionValue = static_cast<int>(effect.conditionvalue());
					if (ImGui::InputInt("Condition Aura Spell", &conditionValue))
					{
						effect.set_conditionvalue(static_cast<uint32>(std::max(0, conditionValue)));
					}
					ImGui::SameLine();
					DrawHelpMarker("Spell id of the aura to look for on the condition target.");
				}
			}

			ImGui::Spacing();
			ImGui::Separator();
			ImGui::Spacing();

			// Aura configuration
			if (currentEffectType == spell_effects::ApplyAura ||
				currentEffectType == spell_effects::ApplyAreaAura ||
				currentEffectType == spell_effects::PersistentAreaAura)
			{
				DrawSectionHeader("Aura Configuration");
				DrawSpellAuraEffectDetails(effect);
				ImGui::Spacing();
				ImGui::Separator();
				ImGui::Spacing();
			}

			// Type-specific settings
			DrawSectionHeader("Type-Specific Settings");

			// Pet settings of the pet effects
			if (currentEffectType == spell_effects::SummonPet)
			{
				static const char* const s_petLimitPolicies[] = { "Replace oldest", "Fail at cap" };
				static const char* const s_petLevelSources[] = { "Creature level", "Character level", "Class level" };

				int petGroup = static_cast<int>(effect.pet_group());
				if (ImGui::InputInt("Pet Group", &petGroup))
				{
					effect.set_pet_group(petGroup < 0 ? 0 : static_cast<uint32>(petGroup));
				}
				DrawHelpMarker("Pets summoned by effects with the same group count against the same cap.");

				int petMaxCount = static_cast<int>(effect.pet_max_count());
				if (ImGui::InputInt("Pet Max Count", &petMaxCount))
				{
					effect.set_pet_max_count(petMaxCount < 0 ? 0 : static_cast<uint32>(petMaxCount));
				}
				DrawHelpMarker("Maximum number of pets of this group at the same time. 0 means unlimited.");

				int petLimitPolicy = static_cast<int>(effect.pet_limit_policy());
				if (DrawEnumCombo("##petLimitPolicy", "Pet Limit Policy", petLimitPolicy, s_petLimitPolicies, static_cast<int>(std::size(s_petLimitPolicies)), "What happens when the cap is reached."))
				{
					effect.set_pet_limit_policy(static_cast<uint32>(petLimitPolicy));
				}

				int petLevelSource = static_cast<int>(effect.pet_level_source());
				if (DrawEnumCombo("##petLevelSource", "Pet Level Source", petLevelSource, s_petLevelSources, static_cast<int>(std::size(s_petLevelSources)), "Which level the summoned pet uses."))
				{
					effect.set_pet_level_source(static_cast<uint32>(petLevelSource));
				}
			}
			else if (currentEffectType == spell_effects::SummonPersistentPet)
			{
				int petEntry = static_cast<int>(effect.miscvaluea());
				if (DrawEntryPicker("##petEntry", "Pet Entry", petEntry, m_project.pets, "The stored pet to summon. None (0) summons the most recently summoned pet (last summoned)."))
				{
					effect.set_miscvaluea(petEntry);
				}
			}
			else if (currentEffectType == spell_effects::GrantPersistentPet)
			{
				int petEntry = static_cast<int>(effect.miscvaluea());
				if (DrawEntryPicker("##petEntry", "Pet Entry", petEntry, m_project.pets, "The pet entry added to the caster as a stored pet."))
				{
					effect.set_miscvaluea(petEntry);
				}
			}

			switch (currentEffectType)
			{
				case spell_effects::TeleportUnits:
				case spell_effects::TeleportUnitsFaceCaster:
				{
					int effectTarget = effect.targetb();
					if (ImGui::Combo("Teleport Target Location", &effectTarget, [](void*, int idx, const char** out_text)
						{
							if (idx < 0 || idx >= IM_ARRAYSIZE(s_effectTargets))
							{
								return false;
							}

							*out_text = s_effectTargets[idx].c_str();
							return true;
						}, nullptr, IM_ARRAYSIZE(s_effectTargets), -1))
					{
						if (IsValidTeleportLocation(effectTarget))
						{
							effect.set_targetb(effectTarget);
						}
					}
				}
				break;
			case spell_effects::EnvironmentalDamage:
				{
					static const char* s_envDamageTypes[] = { "Fall", "Drowning", "Lava", "Fire" };
					int envType = effect.miscvaluea();
					if (envType < 0 || envType >= IM_ARRAYSIZE(s_envDamageTypes))
					{
						envType = 0;
					}

					if (ImGui::Combo("Damage Type", &envType,
						[](void*, int idx, const char** out_text)
						{
							static const char* types[] = { "Fall", "Drowning", "Lava", "Fire" };
							if (idx < 0 || idx >= IM_ARRAYSIZE(types))
							{
								return false;
							}
							*out_text = types[idx];
							return true;
						}, nullptr, IM_ARRAYSIZE(s_envDamageTypes)))
					{
						effect.set_miscvaluea(envType);
					}

					DrawHelpMarker("The type of environmental damage. Base Points represent the damage as a percentage of max HP.");
					break;
				}
			case spell_effects::OpenLock:
				{
					const uint32 lockTypeId = effect.miscvaluea();

					const auto* lockEntry = m_project.lockTypes.getById(lockTypeId);
					const char* lockPreview = lockEntry != nullptr ? lockEntry->name().c_str() : "None";
					if (ImGui::BeginCombo("Lock Type", lockPreview, ImGuiComboFlags_None))
					{
						ImGui::PushID(0);
						const bool noneSelected = lockTypeId == 0;
						if (ImGui::Selectable("None (0)", noneSelected))
						{
							effect.set_miscvaluea(0);
						}
						if (noneSelected)
						{
							ImGui::SetItemDefaultFocus();
						}
						ImGui::PopID();

						for (int i = 0; i < m_project.lockTypes.count(); i++)
						{
							ImGui::PushID(i + 1);
							const bool item_selected = m_project.lockTypes.getTemplates().entry(i).id() == lockTypeId;
							const char* item_text = m_project.lockTypes.getTemplates().entry(i).name().c_str();
							if (ImGui::Selectable(item_text, item_selected))
							{
								effect.set_miscvaluea(m_project.lockTypes.getTemplates().entry(i).id());
							}
							if (item_selected)
							{
								ImGui::SetItemDefaultFocus();
							}
							ImGui::PopID();
						}

						ImGui::EndCombo();
					}
					break;
				}
			case spell_effects::Proficiency:
				{
					const uint32 proficiency = effect.miscvaluea();

					const auto* proficiencyEntry = m_project.proficiencies.getById(proficiency);
					if (ImGui::BeginCombo("Proficiency", proficiencyEntry != nullptr ? proficiencyEntry->name().c_str() : "None", ImGuiComboFlags_None))
					{
						for (int i = 0; i < m_project.proficiencies.count(); i++)
						{
							ImGui::PushID(i);
							const bool item_selected = m_project.proficiencies.getTemplates().entry(i).id() == proficiency;
							const char* item_text = m_project.proficiencies.getTemplates().entry(i).name().c_str();
							if (ImGui::Selectable(item_text, item_selected))
							{
								effect.set_miscvaluea(m_project.proficiencies.getTemplates().entry(i).id());
							}
							if (item_selected)
							{
								ImGui::SetItemDefaultFocus();
							}
							ImGui::PopID();
						}

						ImGui::EndCombo();
					}
					break;
				}
			case spell_effects::CreateItem:
				{
					const uint32 item = effect.itemtype();

					const auto* itemEntry = m_project.items.getById(item);
					if (ImGui::BeginCombo("Item Type", itemEntry != nullptr ? itemEntry->name().c_str() : "None", ImGuiComboFlags_None))
					{
						for (int i = 0; i < m_project.items.count(); i++)
						{
							ImGui::PushID(i);
							const bool item_selected = m_project.items.getTemplates().entry(i).id() == item;
							const char* item_text = m_project.items.getTemplates().entry(i).name().c_str();
							if (ImGui::Selectable(item_text, item_selected))
							{
								effect.set_itemtype(m_project.items.getTemplates().entry(i).id());
							}
							if (item_selected)
							{
								ImGui::SetItemDefaultFocus();
							}
							ImGui::PopID();
						}

						ImGui::EndCombo();
					}
					break;
				}
			case spell_effects::ChangeClass:
				{
					const uint32 classId = effect.miscvaluea();

					const auto* classEntry = m_project.classes.getById(classId);
					if (ImGui::BeginCombo("Target Class", classEntry != nullptr ? classEntry->name().c_str() : "None", ImGuiComboFlags_None))
					{
						for (int i = 0; i < m_project.classes.count(); i++)
						{
							ImGui::PushID(i);
							const auto& classTemplate = m_project.classes.getTemplates().entry(i);
							const bool item_selected = classTemplate.id() == classId;
							if (ImGui::Selectable(classTemplate.name().c_str(), item_selected))
							{
								effect.set_miscvaluea(static_cast<int32>(classTemplate.id()));
							}
							if (item_selected)
							{
								ImGui::SetItemDefaultFocus();
							}
							ImGui::PopID();
						}

						ImGui::EndCombo();
					}

					DrawHelpMarker("The class the caster switches to. Added at class level 1 if not yet known.");
					break;
				}
			case spell_effects::TeachEmote:
				{
					const uint32 emoteId = effect.miscvaluea();

					const auto* emoteEntry = m_project.emotes.getById(emoteId);
					if (ImGui::BeginCombo("Emote", emoteEntry != nullptr ? emoteEntry->name().c_str() : "None", ImGuiComboFlags_None))
					{
						for (int i = 0; i < m_project.emotes.count(); i++)
						{
							ImGui::PushID(i);
							const auto& emoteTemplate = m_project.emotes.getTemplates().entry(i);
							const bool item_selected = emoteTemplate.id() == emoteId;
							if (ImGui::Selectable(emoteTemplate.name().c_str(), item_selected))
							{
								effect.set_miscvaluea(static_cast<int32>(emoteTemplate.id()));
							}
							if (item_selected)
							{
								ImGui::SetItemDefaultFocus();
							}
							ImGui::PopID();
						}

						ImGui::EndCombo();
					}

					DrawHelpMarker("The emote unlocked for the player target when this effect is applied.");
					break;
				}
			case spell_effects::Energize:
			case spell_effects::EnergizePct:
			case spell_effects::ApplyAura:
			case spell_effects::ApplyAreaAura:
				if (currentEffectType == spell_effects::Energize || currentEffectType == spell_effects::EnergizePct || effect.aura() == aura_type::PeriodicEnergize)
				{
					if (ImGui::BeginCombo("Power Type", s_powerTypes[effect.miscvaluea()].c_str(), ImGuiComboFlags_None))
					{
						for (size_t i = 0; i < std::size(s_powerTypes); ++i)
						{
							if (ImGui::Selectable(s_powerTypes[i].c_str(), effect.miscvaluea() == i))
							{
								effect.set_miscvaluea(i);
							}
						}

						ImGui::EndCombo();
					}
				}
				break;
			}

			if (currentEffectType == spell_effects::LearnSpell ||
				currentEffectType == spell_effects::TriggerSpell ||
				(currentEffectType == spell_effects::ApplyAura &&
				(effect.aura() == aura_type::PeriodicTriggerSpell ||
					effect.aura() == aura_type::ProcTriggerSpell)))
			{
				static const char* s_none = "<None>";
				int spell = effect.triggerspell();
				const proto::SpellEntry* spellEntry = m_project.spells.getById(spell);
				if (ImGui::BeginCombo("Spell", spellEntry != nullptr ? spellEntry->name().c_str() : s_none, ImGuiComboFlags_None))
				{
					for (int i = 0; i < m_project.spells.count(); i++)
					{
						ImGui::PushID(i);
						const bool item_selected = m_project.spells.getTemplates().entry(i).id() == spell;
						const char* item_text = m_project.spells.getTemplates().entry(i).name().c_str();
						if (ImGui::Selectable(item_text, item_selected))
						{
							effect.set_triggerspell(m_project.spells.getTemplates().entry(i).id());
						}
						if (item_selected)
						{
							ImGui::SetItemDefaultFocus();
						}
						ImGui::PopID();
					}

					ImGui::EndCombo();
				}
			}

			if (currentEffectType == spell_effects::ApplyAura ||
				currentEffectType == spell_effects::ApplyAreaAura)
			{
				if (effect.aura() == aura_type::ProcTriggerSpell ||
					effect.aura() == aura_type::PeriodicTriggerSpell)
				{
					int effectTarget = effect.targetb();
					if (ImGui::Combo("Proc Spell Target", &effectTarget, [](void*, int idx, const char** out_text)
						{
							if (idx < 0 || idx >= IM_ARRAYSIZE(s_effectTargets))
							{
								return false;
							}

							*out_text = s_effectTargets[idx].c_str();
							return true;
						}, nullptr, IM_ARRAYSIZE(s_effectTargets), -1))
					{
						effect.set_targetb(effectTarget);
					}
				}
			}

			ImGui::Spacing();
			ImGui::Separator();
			ImGui::Spacing();
			DrawSectionHeader("Effect Power");

			if (ImGui::BeginChild("effectPoints", ImVec2(500, 280), true))
			{
				int basePoints = currentEntry.effects(effectIndex).basepoints();
				if (ImGui::InputInt("Base Points", &basePoints))
				{
					currentEntry.mutable_effects(effectIndex)->set_basepoints(basePoints);
				}

				float pointsPerLevel = currentEntry.effects(effectIndex).pointsperlevel();
				if (ImGui::InputFloat("Per Level", &pointsPerLevel))
				{
					currentEntry.mutable_effects(effectIndex)->set_pointsperlevel(pointsPerLevel);
				}

				int diceSides = currentEntry.effects(effectIndex).diesides();
				if (ImGui::InputInt("Dice Sides", &diceSides))
				{
					currentEntry.mutable_effects(effectIndex)->set_diesides(diceSides);
				}

				float dicePerLevel = currentEntry.effects(effectIndex).diceperlevel();
				if (ImGui::InputFloat("Dice per Level", &dicePerLevel))
				{
					currentEntry.mutable_effects(effectIndex)->set_diceperlevel(dicePerLevel);
				}

				float spellPowerScaling = currentEntry.effects(effectIndex).powerbonusfactor();
				if (ImGui::InputFloat("Spell Power Coefficient", &spellPowerScaling))
				{
					currentEntry.mutable_effects(effectIndex)->set_powerbonusfactor(spellPowerScaling);
				}

				ImGui::Spacing();
				ImGui::Separator();
				ImGui::Text("Power Preview");
				ImGui::Spacing();

				static int characterLevel = 1;
				ImGui::SliderInt("Character Level", &characterLevel, 1, 60);

				// Calculate level scaling
				int level = characterLevel;
				if (level > currentEntry.maxlevel() && currentEntry.maxlevel() > 0)
				{
					level = currentEntry.maxlevel();
				}
				else if (level < currentEntry.baselevel())
				{
					level = currentEntry.baselevel();
				}
				level -= currentEntry.baselevel();

				int min = basePoints + level * currentEntry.effects(effectIndex).pointsperlevel() + std::min<int>(1, diceSides + level * currentEntry.effects(effectIndex).diceperlevel());
				int max = basePoints + level * currentEntry.effects(effectIndex).pointsperlevel() + diceSides + level * currentEntry.effects(effectIndex).diceperlevel();

				ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0.2f, 0.3f, 0.25f, 0.5f));
				ImGui::BeginDisabled(true);
				ImGui::InputInt("Min Value", &min);
				ImGui::InputInt("Max Value", &max);
				ImGui::EndDisabled();
				ImGui::PopStyleColor();

				ImGui::EndChild();
			}

			ImGui::Spacing();
			ImGui::Separator();
			ImGui::Spacing();

			if (DrawPrimaryButton("Close", ImVec2(120, 0)))
			{
				ImGui::CloseCurrentPopup();
			}

			ImGui::PopStyleVar(2);
			ImGui::EndPopup();
		}
	}

	void SpellEditorWindow::DrawSpellAuraEffectDetails(proto::SpellEffect& effect)
	{
		int currentAuraType = effect.aura();
		if (ImGui::Combo("Aura", &currentAuraType,
			[](void* data, int idx, const char** out_text)
			{
				if (idx < 0 || idx >= IM_ARRAYSIZE(s_auraTypeNames))
				{
					return false;
				}

				*out_text = s_auraTypeNames[idx].c_str();
				return true;
			}, nullptr, IM_ARRAYSIZE(s_auraTypeNames)))
		{
			effect.set_aura(currentAuraType);
		}

		switch (currentAuraType)
		{
		case aura_type::PeriodicDamage:
		case aura_type::PeriodicHeal:
		case aura_type::PeriodicEnergize:
		case aura_type::PeriodicTriggerSpell:
		{
			int amplitude = effect.amplitude();
			if (ImGui::InputInt("Amplitude (ms)", &amplitude))
			{
				effect.set_amplitude(amplitude);
			}
		}
		break;
		case aura_type::ModStat:
		case aura_type::ModStatPct:
			{
				// The misc value is the attribute id (see attributes.proto)
				uint32 attributeId = static_cast<uint32>(std::max(effect.miscvaluea(), 0));
				if (DrawAttributeCombo("Attribute", m_project.attributes, attributeId))
				{
					effect.set_miscvaluea(static_cast<int32>(attributeId));
				}
			}
			break;

		case aura_type::ModResistance:
		case aura_type::ModResistancePct:
			{
			int resistanceType = effect.miscvaluea();
			if (ImGui::Combo("Resistance", &resistanceType,
				[](void* data, int idx, const char** out_text)
				{
					if (idx < 0 || idx >= IM_ARRAYSIZE(s_resistanceNames))
					{
						return false;
					}

					*out_text = s_resistanceNames[idx].c_str();
					return true;
				}, nullptr, IM_ARRAYSIZE(s_resistanceNames)))
			{
				effect.set_miscvaluea(resistanceType);
			}
			}
			break;

		case aura_type::AddFlatModifier:
		case aura_type::AddPctModifier:
		{
			int modifier = effect.miscvaluea();
			if (ImGui::Combo("Modifier", &modifier,
				[](void* data, int idx, const char** out_text)
				{
					if (idx < 0 || idx >= IM_ARRAYSIZE(s_modifierNames))
					{
						return false;
					}

					*out_text = s_modifierNames[idx].c_str();
					return true;
				}, nullptr, IM_ARRAYSIZE(s_modifierNames)))
			{
				effect.set_miscvaluea(modifier);
			}

			uint64 affectMask = effect.affectmask();
			if (ImGui::InputScalar("Affect Mask", ImGuiDataType_U64, &affectMask, nullptr, nullptr, "0x%016X"))
			{
				effect.set_affectmask(affectMask);
			}
		}
		break;

		case aura_type::DamageImmunity:
			{
				// Misc value A is a mask of damage schools; 0 falls back to the spell's own school.
				int schoolMask = effect.miscvaluea();
				if (ImGui::InputInt("School Mask", &schoolMask))
				{
					effect.set_miscvaluea(std::max(schoolMask, 0));
				}
				ImGui::TextWrapped("Grants the target immunity to damage of the schools in the mask (bit = school: 1 Physical, 2 Holy, 4 Fire, 8 Nature, 16 Frost, 32 Shadow, 64 Arcane). With 0 the spell's own Damage School is used. Immune damage is fully negated but still reported to clients as \"Immune\".");
			}
			break;
		}
	}
}
