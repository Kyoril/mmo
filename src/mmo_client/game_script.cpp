// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "game_script.h"
#include "game/inventory_fields.h"
#include "base/chat_text.h"
#include "base/localization.h"
#include "client_locale.h"
#include "console/console.h"
#include "net/login_connector.h"
#include "ui/binding.h"
#include "net/realm_connector.h"
#include "game_states/game_state_mgr.h"
#include "game_states/world_state.h"
#include "game_states/login_state.h"
#include "console/console_var.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <functional>
#include <limits>
#include <optional>
#include <utility>

#include "systems/action_bar.h"
#include "systems/cooldown_manager.h"
#include "char_creation/char_create_info.h"
#include "char_creation/char_select.h"
#include "client_context.h"
#include "cursor.h"
#include "event_loop.h"
#include "graphics_presets.h"
#include "game_client/sound_entry_player.h"
#include "game_client/spell_text_formatter.h"
#include "game_client/trade_skill_list.h"
#include "loading_screen.h"
#include "systems/guild_client.h"
#include "systems/friend_client.h"
#include "systems/channel_client.h"
#include "systems/loot_client.h"
#include "luabind_lambda.h"
#include "platform.h"
#include "systems/quest_client.h"
#include "systems/ui_sounds.h"
#include "systems/unit_gossip_voice.h"
#include "systems/trainer_client.h"
#include "systems/vendor_client.h"
#include "systems/party_info.h"
#include "systems/talent_client.h"
#include "systems/trade_client.h"
#include "game/attribute_stages.h"
#include "game/aura.h"
#include "game/item.h"
#include "game/spell.h"
#include "game/spell_target_map.h"
#include "game/traversal.h"
#include "game/weapon_requirement.h"
#include "game_client/game_bag_c.h"
#include "game_client/game_item_c.h"
#include "game_client/object_mgr.h"
#include "game/emote_defs.h"
#include "game_client/game_player_c.h"
#include "game_client/game_world_object_c_base.h"
#include "game_client/item_handle.h"
#include "game_client/unit_handle.h"
#include "game/game_time_component.h"
#include "graphics/graphics_device.h"
#include "frame_ui/frame_mgr.h"
#include "player_controller.h"
#include "scene_graph/camera.h"
#include "scene_graph/entity.h"
#include "luabind/luabind.hpp"
#include "luabind/iterator_policy.hpp"
#include "luabind/out_value_policy.hpp"
#include "shared/client_data/proto_client/spells.pb.h"
#include "client_data/project.h"

namespace luabind
{
	// A little helper to combine multiple policies
	template <typename... T>
	using joined = typename luabind::meta::join<T...>::type;
}

namespace mmo
{
	Cursor g_cursor;

	extern std::string s_zoneName;
	extern std::string s_subZoneName;

	// Static script methods
	namespace
	{
		/// Whether the emote list shows an emote: a known one that can be performed. Pose variants are
		/// selected through "Change Pose" only, so an entry of their own would do nothing.
		bool IsListedEmote(const GamePlayerC& player, const proto_client::EmoteEntry& emote)
		{
			return emote.emotetype() != emote_type::PoseVariant && player.KnowsEmote(emote.id());
		}

		/// Allows executing a console command from within lua.
		void Script_RunConsoleCommand(const char *cmdLine)
		{
			ASSERT(cmdLine);
			Console::ExecuteCommand(cmdLine);
		}

		const char *Script_GetConsoleVar(const std::string &name)
		{
			ConsoleVar *cvar = ConsoleVarMgr::FindConsoleVar(name);
			if (!cvar)
			{
				return nullptr;
			}

			return cvar->GetStringValue().c_str();
		}

		void Script_SetConsoleVar(const std::string &name, const std::string &value)
		{
			ConsoleVar *cvar = ConsoleVarMgr::FindConsoleVar(name);
			if (cvar)
			{
				cvar->Set(value);
			}
			else
			{
				ConsoleVarMgr::RegisterConsoleVar(name, "", value);
			}
		}

		bool Script_ClearTarget()
		{
			// The interface takes key presses while the world is still loading (Escape ends up here),
			// before the player object has spawned: there is no target to clear yet.
			const auto player = ObjectMgr::GetActivePlayer();
			if (!player)
			{
				return false;
			}

			if (player->Get<uint64>(object_fields::TargetUnit) != 0)
			{
				player->SetTargetUnit(nullptr);
				return true;
			}

			return false;
		}

		const char *Script_GetZoneName()
		{
			return s_zoneName.c_str();
		}

		const char *Script_GetSubZoneName()
		{
			if (s_subZoneName.empty())
			{
				return nullptr;
			}

			return s_subZoneName.c_str();
		}

		void Script_Print(const std::string &text)
		{
			ILOG(text);
		}

		std::shared_ptr<GameUnitC> Script_GetUnitByName(const std::string &unitName)
		{
			if (unitName == "player")
			{
				return ObjectMgr::GetActivePlayer();
			}

			if (unitName == "target")
			{
				const auto target = ObjectMgr::GetSelectedObject();
				if (target)
				{
					return target;
				}
			}

			if (unitName == "pet")
			{
				return ObjectMgr::Get<GameUnitC>(ObjectMgr::GetActivePetGuid());
			}

			return nullptr;
		}

		/// Returns the world object the player is currently hovering, or nullptr if the hovered
		/// object is not a world object (e.g. a unit) or nothing is hovered.
		GameObjectC* Script_GetHoveredWorldObject()
		{
			const auto* controller = WorldState::GetPlayerController();
			if (!controller)
			{
				return nullptr;
			}

			const auto hovered = controller->GetHoveredObject();
			if (!hovered || !hovered->IsWorldObject())
			{
				return nullptr;
			}

			// Only treat the object as hovered (for tooltip purposes) when it is flagged as
			// interactable for the local player. Non-interactable world objects must not show a tooltip.
			const auto* worldObject = static_cast<const GameWorldObjectC*>(hovered.get());
			if (!worldObject->IsInteractable())
			{
				return nullptr;
			}

			// The raw pointer stays valid for the duration of the script call: ObjectMgr owns
			// the object and despawns are only processed between frames.
			return hovered.get();
		}

		/// Returns true if the player is currently hovering an interactable world object.
		bool Script_IsMouseoverWorldObject()
		{
			return Script_GetHoveredWorldObject() != nullptr;
		}

		/// Returns the name of the currently hovered world object, or nullptr if none is hovered.
		uint32 Script_GetMouseoverWorldObjectEntry()
		{
			if (const GameObjectC* hovered = Script_GetHoveredWorldObject())
			{
				return hovered->Get<uint32>(object_fields::Entry);
			}

			return 0;
		}

		std::string Script_GetMouseoverWorldObjectGuid()
		{
			if (const GameObjectC* hovered = Script_GetHoveredWorldObject())
			{
				return std::to_string(hovered->GetGuid());
			}

			return "0";
		}

		const char* Script_GetMouseoverWorldObjectName()
		{
			if (const GameObjectC* hovered = Script_GetHoveredWorldObject())
			{
				return hovered->GetName().c_str();
			}

			return nullptr;
		}

		/// Computes the on-screen position (in logical UI coordinates) of the currently hovered
		/// world object's top. Returns true if the object is visible on screen and the out values
		/// are valid, false otherwise.
		bool Script_GetMouseoverWorldObjectScreenPosition(float& out_x, float& out_y)
		{
			out_x = 0.0f;
			out_y = 0.0f;

			const GameObjectC* hovered = Script_GetHoveredWorldObject();
			if (!hovered)
			{
				return false;
			}

			const auto* controller = WorldState::GetPlayerController();
			if (!controller)
			{
				return false;
			}

			const Camera& camera = controller->GetCamera();

			// Use the top of the object's bounding box so the tooltip sits above it instead of
			// overlapping the mesh, matching how chat bubbles are anchored to the speaker.
			Vector3 worldPosition = hovered->GetPosition();
			if (const Entity* entity = hovered->GetEntity())
			{
				const AABB& bounds = entity->GetWorldBoundingBox(true);
				if (!bounds.IsNull())
				{
					worldPosition.y = bounds.max.y;
				}
			}

			// Reject objects behind the camera.
			const Vector3 cameraToObject = worldPosition - camera.GetDerivedPosition();
			if (cameraToObject.Dot(camera.GetDerivedDirection()) <= 0.0f)
			{
				return false;
			}

			float normalizedX = 0.0f;
			float normalizedY = 0.0f;
			camera.GetNormalizedScreenPosition(worldPosition, normalizedX, normalizedY);
			if (normalizedX < 0.0f || normalizedX > 1.0f || normalizedY < 0.0f || normalizedY > 1.0f)
			{
				return false;
			}

			int32 viewportWidth = 0;
			int32 viewportHeight = 0;
			GraphicsDevice::Get().GetViewport(nullptr, nullptr, &viewportWidth, &viewportHeight);

			// Anchor offsets are scaled per axis at layout time (x by uiScale.x,
			// y by uiScale.y), so convert each axis with its own scale.
			const Point uiScale = FrameManager::Get().GetUIScale();
			out_x = normalizedX * static_cast<float>(viewportWidth) / uiScale.x;
			out_y = normalizedY * static_cast<float>(viewportHeight) / uiScale.y;
			return true;
		}

		const proto_client::SpellEntry *Script_GetSpell(uint32 index)
		{
			const GameUnitC *player = ObjectMgr::GetActivePlayer().get();
			if (!player)
			{
				return nullptr;
			}

			return player->GetVisibleSpell(index);
		}

		/// Skill definitions used to localize profession names for Spell script methods (which cannot
		/// reach the GameScript instance). Set when the script functions are registered.
		const proto_client::SkillManager* g_scriptSkills = nullptr;

		/// Attribute definitions (ClientDB attributes) for the attribute script functions.
		const proto_client::AttributeManager* g_scriptAttributes = nullptr;

		/// Attribute gains of the most recent level up, indexed by attribute id.
		std::array<int32, MaxAttributes> g_levelUpAttributeGains{};

		/// Gets the defined attributes in display order (ascending attribute id).
		std::vector<const proto_client::AttributeEntry*> GetSortedAttributes()
		{
			std::vector<const proto_client::AttributeEntry*> result;
			if (g_scriptAttributes == nullptr)
			{
				return result;
			}

			for (const auto& entry : g_scriptAttributes->getTemplates().entry())
			{
				if (entry.id() < MaxAttributes)
				{
					result.push_back(&entry);
				}
			}

			std::sort(result.begin(), result.end(), [](const auto* a, const auto* b) { return a->id() < b->id(); });
			return result;
		}

		/// GetNumAttributes() -> number of defined attributes.
		int32 Script_GetNumAttributes()
		{
			return static_cast<int32>(GetSortedAttributes().size());
		}

		/// GetAttributeInfo(index) -> id, name, description of the attribute at the 0-based display
		/// index (-1, "", "" if out of range). Name and description are localized.
		void Script_GetAttributeInfo(const int32 index, int32& outId, std::string& outName, std::string& outDescription)
		{
			outId = -1;
			outName.clear();
			outDescription.clear();

			const auto attributes = GetSortedAttributes();
			if (index < 0 || index >= static_cast<int32>(attributes.size()))
			{
				return;
			}

			const auto& attribute = *attributes[index];
			outId = static_cast<int32>(attribute.id());
			outName = GetLocalizedString(attribute.name(), attribute.name_loc(), GetClientLocale());
			outDescription = GetLocalizedString(attribute.description(), attribute.description_loc(), GetClientLocale());
		}

		/// GetAttributeName(id) -> localized name of the attribute with that id ("" if undefined).
		std::string Script_GetAttributeName(const int32 attributeId)
		{
			if (g_scriptAttributes == nullptr || attributeId < 0)
			{
				return {};
			}

			const auto* attribute = g_scriptAttributes->getById(static_cast<uint32>(attributeId));
			return attribute ? GetLocalizedString(attribute->name(), attribute->name_loc(), GetClientLocale()) : std::string();
		}

		/// GetAttributeLevelUpText(id) -> localized level up chat line (with %d) of the attribute ("" if none).
		std::string Script_GetAttributeLevelUpText(const int32 attributeId)
		{
			if (g_scriptAttributes == nullptr || attributeId < 0)
			{
				return {};
			}

			const auto* attribute = g_scriptAttributes->getById(static_cast<uint32>(attributeId));
			return attribute ? GetLocalizedString(attribute->leveluptext(), attribute->leveluptext_loc(), GetClientLocale()) : std::string();
		}

		/// GetAttributeStageInfo(id, stage) -> assigned points needed for the stage (1 and up), id of the
		/// spell it grants to the player's class. The threshold is 0 if there is no such stage.
		void Script_GetAttributeStageInfo(const int32 attributeId, const int32 stage, int32& outThreshold, int32& outSpellId)
		{
			outThreshold = 0;
			outSpellId = 0;

			if (g_scriptAttributes == nullptr || attributeId < 0 || stage < 1)
			{
				return;
			}

			const auto* attribute = g_scriptAttributes->getById(static_cast<uint32>(attributeId));
			if (attribute == nullptr)
			{
				return;
			}

			outThreshold = static_cast<int32>(GetAttributeStageThreshold(*attribute, static_cast<uint32>(stage)));

			const auto player = ObjectMgr::GetActivePlayer();
			const proto_client::ClassEntry* classEntry = player ? player->GetClass() : nullptr;
			if (outThreshold > 0 && classEntry != nullptr)
			{
				outSpellId = static_cast<int32>(GetAttributeStageSpell(*attribute, *classEntry, static_cast<uint32>(stage)));
			}
		}

		/// GetLevelUpAttributeGain(id) -> amount the attribute increased by with the most recent level up.
		int32 Script_GetLevelUpAttributeGain(const int32 attributeId)
		{
			if (attributeId < 0 || attributeId >= static_cast<int32>(MaxAttributes))
			{
				return 0;
			}

			return g_levelUpAttributeGains[attributeId];
		}

		/// Spell:GetCreatedItem() -> itemId, count (0, 0 if the spell creates no item).
		void Script_GetSpellCreatedItem(const proto_client::SpellEntry* spell, int32& outItemId, int32& outCount)
		{
			outItemId = 0;
			outCount = 0;
			uint32 itemId = 0;
			if (spell != nullptr && GetSpellCreatedItem(*spell, itemId, outCount))
			{
				outItemId = static_cast<int32>(itemId);
			}
		}

		/// Spell:GetNumReagents()
		int32 Script_GetSpellNumReagents(const proto_client::SpellEntry* spell)
		{
			return spell != nullptr ? spell->reagents_size() : 0;
		}

		/// Spell:GetReagent(index) -> itemId, count with a 0-based index (0, 0 if out of range).
		void Script_GetSpellReagent(const proto_client::SpellEntry* spell, int32 index, int32& outItemId, int32& outCount)
		{
			outItemId = 0;
			outCount = 0;
			if (spell == nullptr || index < 0 || index >= spell->reagents_size())
			{
				return;
			}

			outItemId = static_cast<int32>(spell->reagents(index).item());
			outCount = static_cast<int32>(spell->reagents(index).count());
		}

		/// Spell:GetRequiredSkill() -> skillId, value, localized skill name (0, 0, "" if the spell
		/// requires no profession skill, i.e. is not a TradeSpell).
		void Script_GetSpellRequiredSkill(const proto_client::SpellEntry* spell, int32& outSkillId, int32& outValue, std::string& outName)
		{
			outSkillId = 0;
			outValue = 0;
			outName.clear();
			if (spell == nullptr || spell->skill() == 0 || spell->attributes_size() == 0 || (spell->attributes(0) & spell_attributes::TradeSpell) == 0)
			{
				return;
			}

			outSkillId = static_cast<int32>(spell->skill());
			outValue = static_cast<int32>(spell->skillrequired());
			if (g_scriptSkills != nullptr)
			{
				if (const auto* skill = g_scriptSkills->getById(spell->skill()))
				{
					outName = GetLocalizedString(skill->name(), skill->name_loc(), GetClientLocale());
				}
			}
		}

		bool Script_IsSpellAbility(const proto_client::SpellEntry* spell)
		{
			if (!spell || spell->attributes_size() == 0)
			{
				return false;
			}

			return (spell->attributes(0) & spell_attributes::Ability) != 0;
		}

		bool Script_IsSpellSkill(const proto_client::SpellEntry* spell)
		{
			if (!spell)
			{
				return false;
			}

			for (int i = 0; i < spell->effects_size(); ++i)
			{
				if (spell->effects(i).type() == spell_effects::Proficiency)
				{
					return true;
				}
			}

			return false;
		}

		bool Script_UnitExists(const std::string &unitName)
		{
			if (auto unit = Script_GetUnitByName(unitName))
			{
				return true;
			}

			return false;
		}

		int32 Script_UnitAttributeCost(const std::string &unitName, uint32 attribute)
		{
			if (const auto unit = Script_GetUnitByName(unitName))
			{
				if (const auto player = std::dynamic_pointer_cast<GamePlayerC>(unit))
				{
					return player->GetAttributeCost(attribute);
				}
			}

			return 0;
		}

		int32 Script_UnitDisplayId(const std::string &unitName)
		{
			if (auto unit = Script_GetUnitByName(unitName))
			{
				return unit->Get<uint32>(object_fields::DisplayId);
			}

			return -1;
		}

		int32 Script_GetBackpackSlot(int32 slotId)
		{
			// Invalid backpack slot
			if (slotId < 0 || slotId >= player_inventory_pack_slots::End - player_inventory_pack_slots::Start)
			{
				return -1;
			}

			return (static_cast<uint16>(player_inventory_slots::Bag_0) << 8) | static_cast<uint16>(player_inventory_pack_slots::Start + slotId);
		}

		bool Script_IsBackpackSlot(int32 slotId)
		{
			return static_cast<uint16>(slotId >> 8) == player_inventory_slots::Bag_0 &&
				   static_cast<uint16>(slotId & 0xFF) >= player_inventory_pack_slots::Start &&
				   static_cast<uint16>(slotId & 0xFF) <= player_inventory_pack_slots::End;
		}

		int32 Script_GetBagSlot(int32 bagIndex, int32 slotId)
		{
			// Only 4 bags are supported
			if (bagIndex < 1 || bagIndex >= player_inventory_slots::End - player_inventory_slots::Start)
			{
				return -1;
			}

			// Maximum number of slots per bag is 36
			if (slotId < 0 || slotId >= 36)
			{
				return -1;
			}

			// Bag index starts at 1, so we need to subtract 1
			return (static_cast<uint16>(player_inventory_slots::Start + bagIndex - 1) << 8) | static_cast<uint16>(slotId);
		}

		std::shared_ptr<GameItemC> GetItemFromSlot(const char *unitName, uint32 slotId)
		{
			if (const auto unit = Script_GetUnitByName(unitName))
			{
				if (unit->GetTypeId() != ObjectTypeId::Player)
				{
					return nullptr;
				}

				// Backpack?
				uint64 itemGuid = 0;
				if ((static_cast<uint16>(slotId) >> 8) == player_inventory_slots::Bag_0 &&
					(slotId & 0xFF) >= player_inventory_pack_slots::Start &&
					(slotId & 0xFF) < player_inventory_pack_slots::End)
				{
					const uint8 slotFieldOffset = (static_cast<uint8>(slotId & 0xFF) - player_inventory_slots::End) * 2;
					itemGuid = unit->Get<uint64>(object_fields::PackSlot_1 + slotFieldOffset);
				}
				else if ((static_cast<uint16>(slotId) >> 8) == player_inventory_slots::Bag_0 &&
						 IsGliderSlot(static_cast<uint8>(slotId & 0xFF)))
				{
					itemGuid = unit->Get<uint64>(GetInventorySlotField(static_cast<uint8>(slotId & 0xFF)));
				}
				else if ((static_cast<uint16>(slotId) >> 8) == player_inventory_slots::Bag_0 &&
						 (slotId & 0xFF) >= player_equipment_slots::Start &&
						 (slotId & 0xFF) < player_equipment_slots::End)
				{
					const uint8 slotFieldOffset = static_cast<uint8>(slotId & 0xFF) * 2;
					itemGuid = unit->Get<uint64>(object_fields::InvSlotHead + slotFieldOffset);
				}
				else if ((static_cast<uint16>(slotId) >> 8) == player_inventory_slots::Bag_0 &&
						 (slotId & 0xFF) >= player_inventory_slots::Start &&
						 (slotId & 0xFF) < player_inventory_slots::End)
				{
					const uint8 slotFieldOffset = static_cast<uint8>(slotId & 0xFF) * 2;
					itemGuid = unit->Get<uint64>(object_fields::InvSlotHead + slotFieldOffset);
				}
				else if ((static_cast<uint16>(slotId) >> 8) == player_inventory_slots::Bag_0 &&
						 (slotId & 0xFF) >= player_bank_item_slots::Start &&
						 (slotId & 0xFF) < player_bank_bag_slots::End)
				{
					// Bank item and bank bag slots share the contiguous player item field range
					const uint8 slotFieldOffset = static_cast<uint8>(slotId & 0xFF) * 2;
					itemGuid = unit->Get<uint64>(object_fields::InvSlotHead + slotFieldOffset);
				}
				else if ((static_cast<uint16>(slotId) >> 8 >= player_inventory_slots::Start &&
						  static_cast<uint16>(slotId) >> 8 < player_inventory_slots::End) ||
						 (static_cast<uint16>(slotId) >> 8 >= player_bank_bag_slots::Start &&
						  static_cast<uint16>(slotId) >> 8 < player_bank_bag_slots::End))
				{
					// Bag slots (equipped bags and bank bags), get bag item first
					const uint8 slotFieldOffset = (static_cast<uint16>(slotId) >> 8) * 2;
					itemGuid = unit->Get<uint64>(object_fields::InvSlotHead + slotFieldOffset);

					if (itemGuid == 0)
					{
						return nullptr;
					}

					// The actual bag item
					std::shared_ptr<GameBagC> bag = ObjectMgr::Get<GameBagC>(itemGuid);
					if (!bag)
					{
						return nullptr;
					}

					// Out of bag bounds?
					if ((slotId & 0xFF) >= bag->Get<uint32>(object_fields::NumSlots))
					{
						return nullptr;
					}

					itemGuid = bag->Get<uint64>(object_fields::Slot_1 + (slotId & 0xFF) * 2);
					if (itemGuid == 0)
					{
						return nullptr;
					}

					return ObjectMgr::Get<GameItemC>(itemGuid);
				}

				if (itemGuid == 0)
				{
					return nullptr;
				}

				// Get item at the specified slot
				return ObjectMgr::Get<GameItemC>(itemGuid);
			}

			return nullptr;
		}

		/// Empties the cursor if the picked up item is no longer in the slot it was taken from, which
		/// happens when the server moves items (sorting) while one is held.
		/// @returns true if the cursor was cleared.
		bool ClearStaleCursorItem()
		{
			if (g_cursor.GetItemType() != CursorItemType::Item || g_cursor.GetItemGuid() == 0)
			{
				return false;
			}

			const std::shared_ptr<GameItemC> item = GetItemFromSlot("player", g_cursor.GetCursorItem());
			if (item && item->GetGuid() == g_cursor.GetItemGuid())
			{
				return false;
			}

			g_cursor.Clear();
			return true;
		}

		int32 Script_PlayerXp()
		{
			if (auto unit = Script_GetUnitByName("player"))
			{
				return unit->Get<int32>(object_fields::Xp);
			}

			return 0;
		}

		void Script_UnitAura(const std::string &unitName, uint32 id, const proto_client::SpellEntry *&out_spell, int32 &out_duration)
		{
			out_duration = -1;
			out_spell = nullptr;

			std::shared_ptr<GameUnitC> unit = Script_GetUnitByName(unitName);
			if (!unit)
			{
				return;
			}

			// TODO: Check unit auras
		}

		void Script_UnitStat(const std::string &unitName, uint32 statId, int32 &out_base, int32 &out_modifier)
		{
			out_base = -1;
			out_modifier = -1;

			if (statId >= MaxAttributes)
			{
				return;
			}

			if (auto unit = Script_GetUnitByName(unitName))
			{
				const int32 bonus = unit->Get<int32>(object_fields::PosStat + statId) - unit->Get<int32>(object_fields::NegStat + statId);
				out_base = unit->Get<int32>(object_fields::Stat + statId) - bonus;
				out_modifier = bonus;
			}
		}

		void Script_UnitArmor(const std::string &unitName, int32 &out_base, int32 &out_modifier)
		{
			out_base = -1;
			out_modifier = -1;

			if (auto unit = Script_GetUnitByName(unitName))
			{
				const int32 bonus = unit->Get<int32>(object_fields::PosStatArmor) - unit->Get<int32>(object_fields::NegStatArmor);
				out_base = unit->Get<int32>(object_fields::Armor) - bonus;
				out_modifier = bonus;
			}
		}

		int32 Script_UnitMoney(const std::string &unitName)
		{
			if (std::shared_ptr<GameUnitC> unit = nullptr; (unit = Script_GetUnitByName(unitName)) != nullptr && unit->GetTypeId() == ObjectTypeId::Player)
			{
				return unit->Get<int32>(object_fields::Money);
			}

			return 0;
		}

		/// Vigor is only known for the own character: the prediction between the server's writes.
		float Script_UnitVigor(const std::string &unitName)
		{
			const std::shared_ptr<GamePlayerC> player = ObjectMgr::GetActivePlayer();
			if (!player || Script_GetUnitByName(unitName) != player)
			{
				return 0.0f;
			}

			return player->GetPredictedVigor();
		}

		/// Maximum Vigor of the own character, 0 while it knows no traversal ability.
		float Script_UnitVigorMax(const std::string &unitName)
		{
			const std::shared_ptr<GamePlayerC> player = ObjectMgr::GetActivePlayer();
			if (!player || Script_GetUnitByName(unitName) != player)
			{
				return 0.0f;
			}

			return player->GetMaxVigor();
		}

		/// Seconds of breath the own character has left. Unknown for others.
		float Script_UnitBreath(const std::string &unitName)
		{
			const std::shared_ptr<GamePlayerC> player = ObjectMgr::GetActivePlayer();
			if (!player || Script_GetUnitByName(unitName) != player)
			{
				return 0.0f;
			}

			return player->GetBreathPredictor().GetCurrent(GetAsyncTimeMs());
		}

		/// Seconds the own character can hold its breath, 0 while it does not need to breathe.
		float Script_UnitBreathMax(const std::string &unitName)
		{
			const std::shared_ptr<GamePlayerC> player = ObjectMgr::GetActivePlayer();
			if (!player || Script_GetUnitByName(unitName) != player)
			{
				return 0.0f;
			}

			return player->GetBreathPredictor().GetMax();
		}

		int32 Script_PlayerNextLevelXp()
		{
			if (auto unit = Script_GetUnitByName("player"))
			{
				if (unit->Get<int32>(object_fields::Level) >= unit->Get<int32>(object_fields::MaxLevel))
				{
					return 0;
				}

				return unit->Get<int32>(object_fields::NextLevelXp);
			}

			return 0;
		}

		void Script_ToggleAutoRun()
		{
			if (!WorldState::GetInputControl())
				return;
			WorldState::GetInputControl()->ToggleControlBit(ControlFlags::Autorun);
		}

		void Script_ToggleWalkRun()
		{
			if (!WorldState::GetInputControl())
				return;
			WorldState::GetInputControl()->ToggleWalkMode();
		}

		void Script_MoveForwardStart()
		{
			if (!WorldState::GetInputControl())
				return;
			WorldState::GetInputControl()->SetControlBit(ControlFlags::MoveForwardKey, true);
		}

		void Script_MoveForwardStop()
		{
			if (!WorldState::GetInputControl())
				return;
			WorldState::GetInputControl()->SetControlBit(ControlFlags::MoveForwardKey, false);
		}

		void Script_MoveBackwardStart()
		{
			if (!WorldState::GetInputControl())
				return;
			WorldState::GetInputControl()->SetControlBit(ControlFlags::MoveBackwardKey, true);
		}

		void Script_MoveBackwardStop()
		{
			if (!WorldState::GetInputControl())
				return;
			WorldState::GetInputControl()->SetControlBit(ControlFlags::MoveBackwardKey, false);
		}

		void Script_TurnLeftStart()
		{
			if (!WorldState::GetInputControl())
				return;
			WorldState::GetInputControl()->SetControlBit(ControlFlags::TurnLeftKey, true);
		}

		void Script_TurnLeftStop()
		{
			if (!WorldState::GetInputControl())
				return;
			WorldState::GetInputControl()->SetControlBit(ControlFlags::TurnLeftKey, false);
		}

		void Script_TurnRightStart()
		{
			if (!WorldState::GetInputControl())
				return;
			WorldState::GetInputControl()->SetControlBit(ControlFlags::TurnRightKey, true);
		}

		void Script_TurnRightStop()
		{
			if (!WorldState::GetInputControl())
				return;
			WorldState::GetInputControl()->SetControlBit(ControlFlags::TurnRightKey, false);
		}

		void Script_StrafeLeftStart()
		{
			if (!WorldState::GetInputControl())
				return;
			WorldState::GetInputControl()->SetControlBit(ControlFlags::StrafeLeftKey, true);
		}

		void Script_StrafeLeftStop()
		{
			if (!WorldState::GetInputControl())
				return;
			WorldState::GetInputControl()->SetControlBit(ControlFlags::StrafeLeftKey, false);
		}

		void Script_StrafeRightStart()
		{
			if (!WorldState::GetInputControl())
				return;
			WorldState::GetInputControl()->SetControlBit(ControlFlags::StrafeRightKey, true);
		}

		void Script_StrafeRightStop()
		{
			if (!WorldState::GetInputControl())
				return;
			WorldState::GetInputControl()->SetControlBit(ControlFlags::StrafeRightKey, false);
		}

		void Script_Jump()
		{
			if (!WorldState::GetInputControl())
				return;
			WorldState::GetInputControl()->Jump();
		}

		void Script_StopJump()
		{
			if (!WorldState::GetInputControl())
				return;
			WorldState::GetInputControl()->StopJump();
		}

		/// Replaces the description placeholders of a spell, see FormatSpellText in
		/// game_client/spell_text_formatter.h for the token list.
		std::string FormatClientSpellText(const std::string &text, const proto_client::SpellEntry &spell, const proto_client::Project &project)
		{
			// The active player can be null here: a spell tooltip can fire from an action button
			// hover while the world is still loading (e.g. re-entering the world right after a
			// logout), before the player object has spawned. Fall back to level 1 in that case,
			// which the formatter clamps to the spell's base level.
			const std::shared_ptr<GameUnitC> player = ObjectMgr::GetActivePlayer();

			SpellTextContext context;
			context.level = player ? player->GetLevel() : 1;
			context.locale = GetClientLocale();
			context.findSpell = [&project](const uint32 spellId)
			{
				return project.spells.getById(spellId);
			};
			context.findDurationFormat = [](const std::string &formatKey)
			{
				return FrameManager::Get().GetLocalization().FindStringById(formatKey);
			};
			if (player)
			{
				context.getDuration = [&player](const proto_client::SpellEntry &modded)
				{
					const int32 duration = player->ApplySpellModForFlags(static_cast<uint8>(spell_mod_op::Duration), modded.duration(), modded.familyflags());
					return std::max(0, duration);
				};
			}

			return FormatSpellText(text, spell, context);
		}

		/// Returns the spell's name localized to the client's locale (English fallback). Used as the
		/// Lua "Spell.name" property so all UI reads the translated name.
		std::string Script_GetSpellName(const proto_client::SpellEntry& spell)
		{
			return GetLocalizedString(spell.name(), spell.name_loc(), GetClientLocale());
		}

		std::string Script_GetSpellAuraText(const proto_client::Project &project, const proto_client::SpellEntry *spell)
		{
			if (spell == nullptr)
			{
				return "<NULL>";
			}

			return FormatClientSpellText(GetLocalizedString(spell->auratext(), spell->auratext_loc(), GetClientLocale()), *spell, project);
		}

		std::string Script_GetSpellDescription(const proto_client::Project &project, const proto_client::SpellEntry *spell)
		{
			if (spell == nullptr)
			{
				return "<NULL>";
			}

			return FormatClientSpellText(GetLocalizedString(spell->description(), spell->description_loc(), GetClientLocale()), *spell, project);
		}

		bool Script_IsPassiveSpell(const proto_client::SpellEntry *spell)
		{
			return (spell->attributes(0) & spell_attributes::Passive) != 0;
		}

		/// Channeled spells take effect while the caster channels; their cast time is the channel's
		/// duration, so the tooltip labels it as such instead of as a cast time.
		bool Script_IsChanneledSpell(const proto_client::SpellEntry *spell)
		{
			return spell != nullptr && (spell->attributes(0) & spell_attributes::Channeled) != 0;
		}

		/// Racial abilities are restricted to one or more races instead of a class (racemask set,
		/// classmask 0), so the tooltip can label them as such.
		bool Script_IsRacialSpell(const proto_client::SpellEntry *spell)
		{
			return spell != nullptr && spell->racemask() != 0 && spell->classmask() == 0;
		}

		void Script_Quit()
		{
			EventLoop::Terminate(0);
		}
	}

	GameScript::GameScript(LoginConnector &loginConnector, RealmConnector &realmConnector, LootClient &lootClient, VendorClient &vendorClient, std::shared_ptr<LoginState> loginState, const proto_client::Project &project, ActionBar &actionBar, SpellCast &spellCast, CooldownManager &cooldownManager, TrainerClient &trainerClient, QuestClient &questClient, IAudio &audio, PartyInfo &partyInfo, CharCreateInfo &charCreateInfo, CharSelect &charSelect, GuildClient &guildClient, FriendClient &friendClient, GameTimeComponent &gameTime,
						   TalentClient &talentClient, ICacheProvider &cacheProvider, TradeClient &tradeClient, ChannelClient &channelClient)
		: m_loginConnector(loginConnector), m_realmConnector(realmConnector), m_lootClient(lootClient), m_vendorClient(vendorClient), m_loginState(std::move(loginState)), m_project(project), m_actionBar(actionBar), m_spellCast(spellCast), m_cooldownManager(cooldownManager), m_trainerClient(trainerClient), m_questClient(questClient), m_audio(audio), m_partyInfo(partyInfo), m_charCreateInfo(charCreateInfo), m_charSelect(charSelect), m_guildClient(guildClient), m_friendClient(friendClient), m_channelClient(channelClient), m_gameTime(gameTime), m_talentClient(talentClient), m_cacheProvider(cacheProvider), m_tradeClient(tradeClient)
	{
		// Initialize the cursor with project data for icon resolution
		g_cursor.Initialize(m_project);

		// Initialize the lua state instance
		m_luaState = LuaStatePtr(luaL_newstate());

		luaL_openlibs(m_luaState.get());

		// Initialize luabind
		luabind::open(m_luaState.get());

		// Register custom global functions to the lua state instance
		RegisterGlobalFunctions();
	}

	void GameScript::GetVendorItemInfo(int32 slot, const ItemInfo *&outItem, String &outIcon, int32 &outPrice, int32 &outQuantity, int32 &outNumAvailable, bool &outUsable) const
	{
		const auto &vendorItems = m_vendorClient.GetVendorItems();
		// An item whose info has not arrived yet counts as an empty slot; the frame refreshes on VENDOR_SHOW.
		if (slot < 0 || slot >= vendorItems.size() || vendorItems[slot].itemData == nullptr)
		{
			outItem = nullptr;
			outIcon.clear();
			outPrice = 0;
			outQuantity = 0;
			outNumAvailable = 0;
			outUsable = false;
			return;
		}

		outItem = vendorItems[slot].itemData;

		const auto *displayData = m_project.itemDisplays.getById(vendorItems[slot].displayId);
		if (displayData)
		{
			outIcon = displayData->icon().c_str();
		}
		outPrice = vendorItems[slot].buyPrice + vendorItems[slot].extendedCost;
		outQuantity = vendorItems[slot].buyCount;
		outNumAvailable = vendorItems[slot].maxCount;
		outUsable = false;
	}

	void GameScript::GetVendorBuybackItemInfo(int32 slot, const ItemInfo *&outItem, String &outIcon, int32 &outPrice, int32 &outQuantity) const
	{
		const auto &buyBackItems = m_vendorClient.GetBuyBackItems();
		if (slot < 0 || slot >= buyBackItems.size() || buyBackItems[slot].itemData == nullptr)
		{
			outItem = nullptr;
			outIcon.clear();
			outPrice = 0;
			outQuantity = 0;
			return;
		}

		outItem = buyBackItems[slot].itemData;

		const auto *displayData = m_project.itemDisplays.getById(buyBackItems[slot].displayId);
		if (displayData)
		{
			outIcon = displayData->icon().c_str();
		}
		outPrice = buyBackItems[slot].price;
		outQuantity = buyBackItems[slot].stackCount;
	}

	void GameScript::GetTrainerSpellInfo(int32 slot, int32 &outSpellId, String &outName, String &outIcon, int32 &outPrice, bool &outKnown) const
	{
		const auto &trainerSpells = m_trainerClient.GetTrainerSpells();
		if (slot < 0 || slot >= trainerSpells.size())
		{
			outSpellId = -1;
			outName.clear();
			outIcon.clear();
			outPrice = 0;
			outKnown = false;
			return;
		}

		ASSERT(trainerSpells[slot].spell);
		outSpellId = trainerSpells[slot].spell->id();
		outName = GetLocalizedString(trainerSpells[slot].spell->name(), trainerSpells[slot].spell->name_loc(), GetClientLocale());
		outIcon = trainerSpells[slot].spell->icon();
		outPrice = trainerSpells[slot].cost;
		outKnown = trainerSpells[slot].isKnown;
	}

	bool GameScript::GetSpellWeaponRequirement(const uint32 spellId, const char *&outTextKey) const
	{
		outTextKey = nullptr;

		const proto_client::SpellEntry *spell = m_project.spells.getById(spellId);
		if (!spell)
		{
			return true;
		}

		const WeaponRequirement requirement = GetWeaponRequirement(*spell);
		outTextKey = GetWeaponRequirementTextKey(requirement);
		if (!requirement.IsSet())
		{
			return true;
		}

		const auto player = ObjectMgr::GetActivePlayer();
		if (!player)
		{
			return true;
		}

		// The usable item in an equipment slot: a broken item counts as not equipped, like on the server.
		auto usableWeapon = [&player](const uint8 equipmentSlot) -> std::optional<EquippedWeapon>
		{
			const uint64 itemGuid = player->Get<uint64>(object_fields::InvSlotHead + equipmentSlot * 2);
			if (itemGuid == 0)
			{
				return std::nullopt;
			}

			const std::shared_ptr<GameItemC> item = ObjectMgr::Get<GameItemC>(itemGuid);
			if (!item || !item->GetEntry())
			{
				return std::nullopt;
			}

			const ItemInfo &info = *item->GetEntry();
			if (info.maxdurability > 0 && item->Get<uint32>(object_fields::Durability) == 0)
			{
				return std::nullopt;
			}

			return EquippedWeapon{ info.itemClass, info.itemSubclass };
		};

		const std::optional<EquippedWeapon> mainHand = usableWeapon(player_equipment_slots::Mainhand);
		const std::optional<EquippedWeapon> offHand = usableWeapon(player_equipment_slots::Offhand);
		return MeetsWeaponRequirement(requirement, mainHand ? &*mainHand : nullptr, offHand ? &*offHand : nullptr);
	}

	void GameScript::RegisterGlobalFunctions()
	{
		// Check for double initialization
		ASSERT(!m_globalFunctionsRegistered);

		// Register common functions
		LUABIND_MODULE(m_luaState.get(),
					   luabind::scope(
						   luabind::class_<mmo::RealmData>("RealmData")
							   .def_readonly("id", &mmo::RealmData::id)
							   .def_readonly("name", &mmo::RealmData::name)
							   .def_readonly("population", &mmo::RealmData::population)
							   .def_readonly("playerCount", &mmo::RealmData::playerCount)),

					   luabind::scope(
						   luabind::class_<mmo::CharacterView>("CharacterView")
							   .def_readonly("guid", &mmo::CharacterView::GetGuid)
							   .def_readonly("name", &mmo::CharacterView::GetName)
							   .def_readonly("level", &mmo::CharacterView::GetLevel)
							   .def_readonly("dead", &mmo::CharacterView::IsDead)
							   .def_readonly("raceId", &mmo::CharacterView::GetRaceId)
							   .def_readonly("classId", &mmo::CharacterView::GetClassId)
							   .def_readonly("map", &mmo::CharacterView::GetMapId)),

					   luabind::scope(
						   luabind::class_<LoginConnector>("LoginConnector")
							   .def("GetRealms", &LoginConnector::GetRealms, luabind::return_stl_iterator())
							   .def("IsConnected", &LoginConnector::IsConnected)
							   .def("CancelConnect", &LoginConnector::CancelConnect)),

					   luabind::scope(
						   luabind::class_<proto_client::Project>("Project")
							   .def_readonly("spells", &mmo::proto_client::Project::spells)
							   .def_readonly("models", &mmo::proto_client::Project::models)
							   .def_readonly("proficiencies", &mmo::proto_client::Project::proficiencies)
							   .def_readonly("itemClasses", &mmo::proto_client::Project::itemClasses)
							   .def_readonly("itemSubclasses", &mmo::proto_client::Project::itemSubclasses)),

					   luabind::scope(
						   luabind::class_<proto_client::SpellManager>("SpellManager")
							   .def_const<const proto_client::SpellEntry *, proto_client::SpellManager, uint32>("GetById", &mmo::proto_client::SpellManager::getById)),

					   luabind::scope(
						   luabind::class_<proto_client::ProficiencyManager>("ProficiencyManager")
							   .def_const<const proto_client::ProficiencyEntry *, proto_client::ProficiencyManager, uint32>("GetById", &mmo::proto_client::ProficiencyManager::getById)),

					   luabind::scope(
						   luabind::class_<proto_client::ItemClassManager>("ItemClassManager")
							   .def_const<const proto_client::ItemClassEntry *, proto_client::ItemClassManager, uint32>("GetById", &mmo::proto_client::ItemClassManager::getById)),

					   luabind::scope(
						   luabind::class_<proto_client::ItemSubclassManager>("ItemSubclassManager")
							   .def_const<const proto_client::ItemSubclassEntry *, proto_client::ItemSubclassManager, uint32>("GetById", &mmo::proto_client::ItemSubclassManager::getById)),

					   luabind::scope(
						   luabind::class_<proto_client::ProficiencyEntry>("Proficiency")
							   .def_readonly("id", &proto_client::ProficiencyEntry::id)
							   .def_readonly("name", &proto_client::ProficiencyEntry::name)),

					   luabind::scope(
						   luabind::class_<proto_client::ItemClassEntry>("ItemClass")
							   .def_readonly("id", &proto_client::ItemClassEntry::id)
							   .def_readonly("name", &proto_client::ItemClassEntry::name)),

					   luabind::scope(
						   luabind::class_<proto_client::ItemSubclassEntry>("ItemSubclass")
							   .def_readonly("id", &proto_client::ItemSubclassEntry::id)
							   .def_readonly("name", &proto_client::ItemSubclassEntry::name)
							   .def_readonly("itemclass", &proto_client::ItemSubclassEntry::itemclass)
							   .def_readonly("requiredproficiency", &proto_client::ItemSubclassEntry::requiredproficiency)),

					   luabind::scope(
						   luabind::class_<RealmConnector>("RealmConnector")
							   .def("ConnectToRealm", &RealmConnector::ConnectToRealm)
							   .def("IsConnected", &RealmConnector::IsConnected)
							   .def("GetRealmName", &RealmConnector::GetRealmName)
							   .def("DeleteCharacter", &RealmConnector::DeleteCharacter)
							   .def("CancelConnect", &RealmConnector::CancelConnect)
							   .def("LeaveLoginQueue", &RealmConnector::LeaveLoginQueue)),

					   luabind::scope(
						   luabind::class_<ItemInfo>("Item")
							   .def_readonly("id", &ItemInfo::id)
							   .def_readonly("name", &ItemInfo::name)
							   .def_readonly("description", &ItemInfo::description)
							   .def_readonly("quality", &ItemInfo::quality)
							   .def_readonly("armor", &ItemInfo::armor)
							   .def_readonly("block", &ItemInfo::block)
							   .def_readonly("minDamage", &ItemInfo::GetMinDamage)
							   .def_readonly("maxDamage", &ItemInfo::GetMaxDamage)
							   .def_readonly("dps", &ItemInfo::GetDps)
							   .def_readonly("attackTime", &ItemInfo::attackTime)
							   .def_readonly("bagSlots", &ItemInfo::containerslots)
							   .def_readonly("maxDurability", &ItemInfo::maxdurability)
							   .def_readonly("class", &ItemInfo::GetItemClassName)
							   .def_readonly("subClass", &ItemInfo::GetItemSubClassName)
							   .def_readonly("classId", &ItemInfo::itemClass)
							   .def_readonly("subClassId", &ItemInfo::itemSubclass)
							   .def_readonly("proficiency", &ItemInfo::GetProficiency)
							   .def_readonly("inventoryType", &ItemInfo::GetItemInventoryTypeName)
							   .def<std::function<const char *(const ItemInfo *)>>("GetIcon", [this](const ItemInfo *self) -> const char *
																				   { return this->m_project.itemDisplays.getById(self->displayId)->icon().c_str(); })
							   .def_readonly("sellPrice", &ItemInfo::sellPrice)
							   .def_readonly("startQuestId", &ItemInfo::startquestid)
							   .def_readonly("attackSpeed", &ItemInfo::GetAttackSpeed)
							   .def("GetStatType", &ItemInfo::GetStatType)
							   .def("GetStatAttribute", &ItemInfo::GetStatAttribute)
							   .def("GetStatValue", &ItemInfo::GetStatValue)
							   .def("GetSpellId", &ItemInfo::GetSpellId)
							   .def("GetSpellTriggerType", &ItemInfo::GetSpellTriggerType)),

					   luabind::scope(
						   luabind::class_<UnitHandle>("UnitHandle")
								.def("GetGuid", &UnitHandle::GetGuid)
								.def("GetEntry", &UnitHandle::GetEntry)
								.def("GetGuidString", &UnitHandle::GetGuidString)
							   .def("GetHealth", &UnitHandle::GetHealth)
							   .def("GetMaxHealth", &UnitHandle::GetMaxHealth)
							   .def("GetPower", &UnitHandle::GetPower)
							   .def("GetMaxPower", &UnitHandle::GetMaxPower)
							   .def("GetLevel", &UnitHandle::GetLevel)
							   .def("GetClass", &UnitHandle::GetClass)
							   .def("GetKnownClassCount", &UnitHandle::GetKnownClassCount)
							   .def("GetKnownClassName", &UnitHandle::GetKnownClassName)
							   .def("GetKnownClassLevel", &UnitHandle::GetKnownClassLevel)
							   .def("GetKnownClassMaxLevel", &UnitHandle::GetKnownClassMaxLevel)
							   .def("GetKnownClassXp", &UnitHandle::GetKnownClassXp)
							   .def("GetKnownClassXpToNextLevel", &UnitHandle::GetKnownClassXpToNextLevel)
							   .def("IsKnownClassUnlocked", &UnitHandle::IsKnownClassUnlocked)
							   .def("IsKnownClassActive", &UnitHandle::IsKnownClassActive)
							   .def("GetKnownClassChangeSpell", &UnitHandle::GetKnownClassChangeSpell)
						   .def("GetActiveClassLevel", &UnitHandle::GetActiveClassLevel)
							   .def("GetGuildName", &UnitHandle::GetGuildName)
							   .def("GetAuraCount", &UnitHandle::GetAuraCount)
							   .def("GetAura", &UnitHandle::GetAura)
							   .def("GetName", &UnitHandle::GetName)
							   .def("GetSubtitle", &UnitHandle::GetSubtitle)
							   .def("GetPowerType", &UnitHandle::GetPowerType)
							   .def("GetCastSpellName", &UnitHandle::GetCastSpellName)
							   .def("GetCastProgress", &UnitHandle::GetCastProgress)
							   .def("IsCastInterrupted", &UnitHandle::IsCastInterrupted)
							   .def("GetMinDamage", &UnitHandle::GetMinDamage)
							   .def("GetMaxDamage", &UnitHandle::GetMaxDamage)
							   .def("GetAttackTime", &UnitHandle::GetAttackTime)
							   .def("GetAttackPower", &UnitHandle::GetAttackPower)
							   .def("GetSpellDamage", &UnitHandle::GetSpellDamage)
							   .def("GetSpellHealing", &UnitHandle::GetSpellHealing)
							   .def("GetSpellCritChance", &UnitHandle::GetSpellCritChance)
							   .def("GetMeleeCritChance", &UnitHandle::GetMeleeCritChance)
							   .def("GetManaRegen", &UnitHandle::GetManaRegen)
							   .def("GetManaRegenCasting", &UnitHandle::GetManaRegenCasting)
							   .def("GetArmor", &UnitHandle::GetArmor)
							   .def("GetTalentPoints", &UnitHandle::GetTalentPoints)
							   .def("GetAvailableAttributePoints", &UnitHandle::GetAvailableAttributePoints)
							   .def("GetArmorReductionFactor", &UnitHandle::GetArmorReductionFactor)
							   .def("GetStat", &UnitHandle::GetStat)
							   .def("GetPosStat", &UnitHandle::GetPosStat)
							   .def("GetNegStat", &UnitHandle::GetNegStat)
							   .def("IsAlive", &UnitHandle::IsAlive)
							   .def("IsInCutscene", &UnitHandle::IsInCutscene)
							   .def("GetType", &UnitHandle::GetType)
							   .def("IsFriendly", &UnitHandle::IsFriendly)
							   .def("IsHostile", &UnitHandle::IsHostile)
							   .def("IsElite", &UnitHandle::IsElite)
							   .def("GetAttributeEffect", &UnitHandle::GetAttributeEffect)
							   .def("GetAttributeCost", &UnitHandle::GetAttributeCost)
							   .def("GetAssignedAttributePoints", &UnitHandle::GetAssignedAttributePoints)
							   .def("HasProficiency", &UnitHandle::HasProficiency)
								.def("__eq", &UnitHandle::operator==)),

					   luabind::scope(
						   luabind::class_<AuraHandle>("AuraHandle")
							   .def("IsExpired", &AuraHandle::IsExpired)
							   .def("CanExpire", &AuraHandle::CanExpire)
							   .def("GetDuration", &AuraHandle::GetDuration)
						   .def("GetSpell", &AuraHandle::GetSpell)
						   .def("IsNegative", &AuraHandle::IsNegative)
					   .def("GetStackCount", &AuraHandle::GetStackCount)
					   .def("GetCasterId", &AuraHandle::GetCasterId)),

				   luabind::scope(
					   luabind::class_<ItemHandle>("ItemHandle")
						   .def("GetId", &ItemHandle::GetId)
						   .def("GetName", &ItemHandle::GetName)
							   .def("GetMaxDamage", &ItemHandle::GetMaxDamage)
							   .def("GetAttackSpeed", &ItemHandle::GetAttackSpeed)
							   .def("GetDps", &ItemHandle::GetDps)
							   .def("GetQuality", &ItemHandle::GetQuality)
							   .def("GetArmor", &ItemHandle::GetArmor)
							   .def("GetBlock", &ItemHandle::GetBlock)
							   .def("GetDurability", &ItemHandle::GetDurability)
							   .def("GetMaxDurability", &ItemHandle::GetMaxDurability)
					   		   .def("GetStackCount", &ItemHandle::GetStackCount)
							   .def("GetClass", &ItemHandle::GetItemClass)
							   .def("GetSubClass", &ItemHandle::GetItemSubClass)
							   .def("GetClassId", &ItemHandle::GetClassId)
							   .def("GetSubClassId", &ItemHandle::GetSubClassId)
							   .def("GetInventoryType", &ItemHandle::GetInventoryType)
							   .def("GetSellPrice", &ItemHandle::GetSellPrice)
							   .def("GetIcon", &ItemHandle::GetIcon)
							   .def("GetEntry", &ItemHandle::GetEntry)
							   .def("GetSpell", &ItemHandle::GetSpell)
							   .def("GetSpellTriggerType", &ItemHandle::GetSpellTriggerType)
							   .def("GetStatType", &ItemHandle::GetStatType)
							   .def("GetStatAttribute", &ItemHandle::GetStatAttribute)
								.def("GetBagSlots", &ItemHandle::GetBagSlots)
							   .def("GetDescription", &ItemHandle::GetDescription)
							   .def("GetMinDamage", &ItemHandle::GetMinDamage)
							   .def("GetProficiency", &ItemHandle::GetProficiency)
							   .def("GetStatValue", &ItemHandle::GetStatValue)
							   .def("GetBonding", &ItemHandle::GetBonding)
							   .def("GetStartQuestId", &ItemHandle::GetStartQuestId)
							   .def("IsBound", &ItemHandle::IsBound)
							   .def("IsUsable", &ItemHandle::IsUsable)
							   .def("IsSameItem", &ItemHandle::IsSameItem)
							   .def("GetRequiredLevel", &ItemHandle::GetRequiredLevel)),

						   luabind::scope(
							   luabind::class_<proto_client::SpellEntry>("Spell")
							   .def_readonly("id", &proto_client::SpellEntry::id)
							   .property("name", &Script_GetSpellName)
							   .def_readonly("rank", &proto_client::SpellEntry::rank)
							   .def_readonly("cost", &proto_client::SpellEntry::cost)
							   .def_readonly("cooldown", &proto_client::SpellEntry::cooldown)
							   .def_readonly("powertype", &proto_client::SpellEntry::powertype)
							   .def_readonly("level", &proto_client::SpellEntry::spelllevel)
							   .def_readonly("casttime", &proto_client::SpellEntry::casttime)
							   .def_readonly("icon", &proto_client::SpellEntry::icon)
							   .def("IsAbility", &Script_IsSpellAbility)
							   .def("IsSkill", &Script_IsSpellSkill)
							   .def("GetCreatedItem", &Script_GetSpellCreatedItem, luabind::joined<luabind::pure_out_value<2>, luabind::pure_out_value<3>>())
							   .def("GetNumReagents", &Script_GetSpellNumReagents)
							   .def("GetReagent", &Script_GetSpellReagent, luabind::joined<luabind::pure_out_value<3>, luabind::pure_out_value<4>>())
							   .def("GetRequiredSkill", &Script_GetSpellRequiredSkill, luabind::joined<luabind::pure_out_value<2>, luabind::pure_out_value<3>, luabind::pure_out_value<4>>())),

					   luabind::def("Quit", &Script_Quit),
					   luabind::def<std::function<void()>>("Logout", [this]()
														   { OnLogout(); }),

					   luabind::def("GetUnit", &ObjectMgr::GetUnitHandleByName),
					   luabind::def<std::function<bool(int32)>>("HasPartyMember", [this](const int32 index)
																{ return m_partyInfo.GetMemberGuid(index - 1) != 0; }),
					   luabind::def<std::function<int32()>>("GetPartySize", [this]()
															{ return m_partyInfo.GetMemberCount(); }),

					   luabind::def<std::function<void()>>("TargetNearestEnemy", [this]()
														   { TargetNearestEnemy(); }),

					   luabind::def("RunConsoleCommand", &Script_RunConsoleCommand),
					   luabind::def("GetCVar", &Script_GetConsoleVar),
					   luabind::def("SetCVar", &Script_SetConsoleVar),

					   // Returns the player's professions as an array of { skillId, name, icon, value, max },
					   // sorted by name. Empty if there is no active player or no profession is known.
					   luabind::def<std::function<luabind::object()>>("GetProfessions", [this]() -> luabind::object
					   {
						   luabind::object result = luabind::newtable(m_luaState.get());

						   const auto player = ObjectMgr::GetActivePlayer();
						   if (!player)
						   {
							   return result;
						   }

						   int i = 1;
						   for (const ProfessionInfo& profession : BuildProfessionList(player->GetSpells(), m_project.skills, player->GetTradeSkills()))
						   {
							   const auto* skill = m_project.skills.getById(profession.skillId);
							   luabind::object entry = luabind::newtable(m_luaState.get());
							   entry["skillId"] = profession.skillId;
							   entry["name"] = GetLocalizedString(skill->name(), skill->name_loc(), GetClientLocale());
							   entry["icon"] = profession.unlockSpell->icon();
							   entry["value"] = static_cast<int>(profession.value);
							   entry["max"] = static_cast<int>(profession.max);
							   result[i++] = entry;
						   }

						   return result;
					   }),

					   // Returns the recipe categories of a profession as an array of { id, name }, sorted by sortorder.
					   luabind::def<std::function<luabind::object(int)>>("GetProfessionCategories", [this](const int skillId) -> luabind::object
					   {
						   luabind::object result = luabind::newtable(m_luaState.get());

						   const auto* skill = m_project.skills.getById(static_cast<uint32>(std::max(0, skillId)));
						   if (skill == nullptr)
						   {
							   return result;
						   }

						   std::vector<const proto_client::SkillCategory*> categories;
						   for (const auto& category : skill->categories())
						   {
							   categories.push_back(&category);
						   }
						   std::stable_sort(categories.begin(), categories.end(), [](const auto* a, const auto* b)
						   {
							   return a->sortorder() < b->sortorder();
						   });

						   int i = 1;
						   for (const auto* category : categories)
						   {
							   luabind::object entry = luabind::newtable(m_luaState.get());
							   entry["id"] = category->id();
							   entry["name"] = GetLocalizedString(category->name(), category->name_loc(), GetClientLocale());
							   result[i++] = entry;
						   }

						   return result;
					   }),

					   // Returns the known recipes of a profession as an array of { spellId, name, icon, category,
					   // difficulty ("orange"|"yellow"|"green"|"grey"|"impossible"), resultItemId, resultCount,
					   // reagents = { { itemId, count }, ... } }, ordered by category, then name.
					   luabind::def<std::function<luabind::object(int)>>("GetRecipes", [this](const int skillId) -> luabind::object
					   {
						   luabind::object result = luabind::newtable(m_luaState.get());

						   const auto player = ObjectMgr::GetActivePlayer();
						   const auto* skill = m_project.skills.getById(static_cast<uint32>(std::max(0, skillId)));
						   if (!player || skill == nullptr)
						   {
							   return result;
						   }

						   uint32 skillValue = 0;
						   const auto& tradeSkills = player->GetTradeSkills();
						   if (const auto it = tradeSkills.find(skill->id()); it != tradeSkills.end())
						   {
							   skillValue = it->second.value;
						   }

						   int i = 1;
						   for (const RecipeInfo& recipe : BuildRecipeList(skill->id(), player->GetSpells(), *skill, skillValue))
						   {
							   const char* difficulty = "grey";
							   switch (recipe.difficulty)
							   {
							   case trade_skill_difficulty::Impossible: difficulty = "impossible"; break;
							   case trade_skill_difficulty::Orange: difficulty = "orange"; break;
							   case trade_skill_difficulty::Yellow: difficulty = "yellow"; break;
							   case trade_skill_difficulty::Green: difficulty = "green"; break;
							   default: break;
							   }

							   luabind::object entry = luabind::newtable(m_luaState.get());
							   entry["spellId"] = recipe.spell->id();
							   entry["name"] = Script_GetSpellName(*recipe.spell);
							   entry["icon"] = recipe.spell->icon();
							   entry["category"] = recipe.category;
							   entry["difficulty"] = std::string(difficulty);
							   entry["resultItemId"] = recipe.resultItemId;
							   entry["resultCount"] = recipe.resultCount;

							   luabind::object reagents = luabind::newtable(m_luaState.get());
							   int r = 1;
							   for (const auto& reagent : recipe.spell->reagents())
							   {
								   luabind::object reagentEntry = luabind::newtable(m_luaState.get());
								   reagentEntry["itemId"] = reagent.item();
								   reagentEntry["count"] = reagent.count();
								   reagents[r++] = reagentEntry;
							   }
							   entry["reagents"] = reagents;

							   result[i++] = entry;
						   }

						   return result;
					   }),

					   // Returns whether the player knows at least one profession.
					   luabind::def<std::function<bool()>>("HasProfessions", [this]() -> bool
					   {
						   const auto player = ObjectMgr::GetActivePlayer();
						   return player && !BuildProfessionList(player->GetSpells(), m_project.skills, player->GetTradeSkills()).empty();
					   }),

					   // Returns the current value and cap of a profession skill, or 0, 0 if it is unknown.
					   luabind::def<std::function<void(int, int &, int &)>>("GetTradeSkillValue", [](const int skillId, int &out_value, int &out_max)
					   {
						   out_value = 0;
						   out_max = 0;

						   const auto player = ObjectMgr::GetActivePlayer();
						   if (!player)
						   {
							   return;
						   }

						   const auto& tradeSkills = player->GetTradeSkills();
						   if (const auto it = tradeSkills.find(static_cast<uint32>(std::max(0, skillId))); it != tradeSkills.end())
						   {
							   out_value = it->second.value;
							   out_max = it->second.max;
						   }
					   }, luabind::joined<luabind::pure_out_value<2>, luabind::pure_out_value<3>>()),

					   // Returns the window resolutions available on a monitor (0-based index as in
					   // GetDisplayMonitors), each entry being a table with { width, height, label = "WxH" },
					   // sorted ascending.
					   luabind::def<std::function<luabind::object(int)>>("GetScreenResolutions", [this](const int monitorIndex) -> luabind::object
					   {
						   luabind::object result = luabind::newtable(m_luaState.get());

						   const auto resolutions = GraphicsDevice::Get().GetMonitorResolutions(static_cast<uint32>(std::max(0, monitorIndex)));
						   int i = 1;
						   for (const auto& res : resolutions)
						   {
							   luabind::object entry = luabind::newtable(m_luaState.get());
							   entry["width"] = static_cast<int>(res.first);
							   entry["height"] = static_cast<int>(res.second);
							   entry["label"] = std::to_string(res.first) + "x" + std::to_string(res.second);
							   result[i++] = entry;
						   }

						   return result;
					   }),

					   // Returns the desktop's monitors, the primary one first; the position in the array minus
					   // one is the value of the gxMonitor cvar. Each entry is a table with
					   // { name, width, height, primary }; name may be empty.
					   luabind::def<std::function<luabind::object()>>("GetDisplayMonitors", [this]() -> luabind::object
					   {
						   luabind::object result = luabind::newtable(m_luaState.get());

						   int i = 1;
						   for (const DisplayMonitor& monitor : GraphicsDevice::Get().GetDisplayMonitors())
						   {
							   luabind::object entry = luabind::newtable(m_luaState.get());
							   entry["name"] = monitor.name;
							   entry["width"] = static_cast<int>(monitor.width);
							   entry["height"] = static_cast<int>(monitor.height);
							   entry["primary"] = monitor.primary;
							   result[i++] = entry;
						   }

						   return result;
					   }),

					   // Describes the graphics hardware for the options screen: { gpu, videoMemoryMB,
					   // integrated, recommendedQuality }, the latter being a gxQuality preset index.
					   luabind::def<std::function<luabind::object()>>("GetGraphicsHardwareInfo", [this]() -> luabind::object
					   {
						   const GpuInfo gpu = GraphicsDevice::Get().GetGpuInfo();

						   luabind::object result = luabind::newtable(m_luaState.get());
						   result["gpu"] = gpu.name;
						   result["videoMemoryMB"] = static_cast<int>(gpu.dedicatedVideoMemory / (1024 * 1024));
						   result["integrated"] = gpu.integrated;
						   result["recommendedQuality"] = GraphicsPresets::GetRecommendedPreset();
						   return result;
					   }),

					   // Returns the settings of a gxQuality preset (0 = Low ... 3 = Ultra) as a table
					   // mapping cvar names to their values.
					   luabind::def<std::function<luabind::object(int)>>("GetGraphicsPresetValues", [this](const int preset) -> luabind::object
					   {
						   luabind::object result = luabind::newtable(m_luaState.get());
						   for (const auto& [name, value] : GraphicsPresets::GetPresetValues(preset))
						   {
							   result[name] = value;
						   }

						   return result;
					   }),

					   // Key bindings API
					   luabind::def<std::function<luabind::object()>>("GetBindings", [this]() -> luabind::object
					   {
						   Bindings* b = Bindings::GetCurrent();
						   if (!b)
						   {
							   return luabind::object();
						   }

						   luabind::object result = luabind::newtable(m_luaState.get());
						   int i = 1;
						   for (const auto& pair : b->GetAllBindings())
						   {
							   luabind::object entry = luabind::newtable(m_luaState.get());
							   entry["name"] = pair.second.name;
							   entry["description"] = pair.second.description;
							   entry["category"] = pair.second.category;
							   result[i++] = entry;
						   }
						   return result;
					   }),

					   luabind::def<std::function<luabind::object()>>("GetKeyBindings", [this]() -> luabind::object
					   {
						   Bindings* b = Bindings::GetCurrent();
						   if (!b)
						   {
							   return luabind::object();
						   }

						   luabind::object result = luabind::newtable(m_luaState.get());
						   for (const auto& pair : b->GetAllKeyBindings())
						   {
							   result[pair.first] = pair.second;
						   }
						   return result;
					   }),

					   luabind::def<std::function<luabind::object(const std::string&)>>("GetKeysForBinding", [this](const std::string& actionName) -> luabind::object
					   {
						   Bindings* b = Bindings::GetCurrent();
						   if (!b)
						   {
							   return luabind::object();
						   }

						   luabind::object result = luabind::newtable(m_luaState.get());
						   auto keys = b->GetKeysForAction(actionName);
						   for (size_t i = 0; i < keys.size(); ++i)
						   {
							   result[static_cast<int>(i + 1)] = keys[i];
						   }
						   return result;
					   }),

					   luabind::def<std::function<const char*(const std::string&)>>("GetBindingForKey", [](const std::string& keyName) -> const char*
					   {
						   Bindings* b = Bindings::GetCurrent();
						   if (!b)
						   {
							   return nullptr;
						   }

						   const auto& keyBindings = b->GetAllKeyBindings();
						   const auto it = keyBindings.find(keyName);
						   return (it != keyBindings.end()) ? it->second.c_str() : nullptr;
					   }),

					   luabind::def<std::function<const char*(const std::string&, const std::string&)>>("SetBinding", [](const std::string& keyName, const std::string& actionName) -> const char*
					   {
						   Bindings* b = Bindings::GetCurrent();
						   if (!b)
						   {
							   return nullptr;
						   }

						   // Return the previous action bound to this key so Lua can refresh that row.
						   static String s_prevAction;
						   const auto& kb = b->GetAllKeyBindings();
						   const auto it = kb.find(keyName);
						   s_prevAction = (it != kb.end()) ? it->second : String{};

						   b->Bind(keyName, actionName);
						   return s_prevAction.empty() ? nullptr : s_prevAction.c_str();
					   }),

					   luabind::def<std::function<void(const std::string&)>>("UnbindKey", [](const std::string& keyName)
					   {
						   Bindings* b = Bindings::GetCurrent();
						   if (b)
						   {
							   b->UnbindKey(keyName);
						   }
					   }),

					   luabind::def<std::function<void(const std::string&, const std::string&, const std::string&, luabind::object, const std::string&)>>("RegisterBinding",
						   [](const std::string& name, const std::string& description, const std::string& category, luabind::object handler, const std::string& defaultKey)
					   {
						   if (luabind::type(handler) != LUA_TFUNCTION)
						   {
							   ELOG("RegisterBinding('" << name << "'): the handler must be a function");
							   return;
						   }

						   Binding binding;
						   binding.name = name;
						   binding.description = description;
						   binding.category = category;
						   binding.script = handler;
						   Bindings::RegisterRuntimeBinding(binding, defaultKey);
					   }),

					   luabind::def<std::function<void()>>("SaveBindings", []()
					   {
						   Bindings* b = Bindings::GetCurrent();
						   if (b)
						   {
							   b->SaveBindings();
						   }
					   }),

					   luabind::def<std::function<void(luabind::object)>>("StartKeyCapture", [](luabind::object callback)
					   {
						   Bindings* b = Bindings::GetCurrent();
						   if (!b)
						   {
							   return;
						   }

						   b->StartKeyCapture([callback](const String& keyName) mutable
						   {
							   try
							   {
								   callback(keyName);
							   }
							   catch (const luabind::error& e)
							   {
								   ELOG("StartKeyCapture callback error: " << e.what());
							   }
						   });
					   }),

					   luabind::def<std::function<void()>>("StopKeyCapture", []()
					   {
						   Bindings* b = Bindings::GetCurrent();
						   if (b)
						   {
							   b->StopKeyCapture();
						   }
					   }),

					   luabind::def<std::function<void()>>("EnterWorld", [this]
														   {
				// Ensure loading screen is visible before doing anything heavy
				LoadingScreen::LoadingScreenShown.connect([]()
				{
					// Switch game state now
					GameStateMgr::Get().SetGameState(WorldState::Name);
				});

				const CharacterView* character = m_charSelect.GetCharacterView(m_charSelect.GetSelectedCharacter());
				LoadingScreen::SetEnteringCharacterLevel(character ? character->GetLevel() : 0);
				LoadingScreen::Show(); }),

					   luabind::def("print", &Script_Print),

					   luabind::def("IsShiftKeyDown", Platform::IsShiftKeyDown),
					   luabind::def("IsAltKeyDown", Platform::IsAltKeyDown),

					   luabind::def("UnitExists", &Script_UnitExists),
					   luabind::def("IsMouseoverWorldObject", &Script_IsMouseoverWorldObject),
					   luabind::def("GetMouseoverWorldObjectName", &Script_GetMouseoverWorldObjectName),
					   luabind::def("GetMouseoverWorldObjectEntry", &Script_GetMouseoverWorldObjectEntry),
					   luabind::def("GetMouseoverWorldObjectGuid", &Script_GetMouseoverWorldObjectGuid),
					   luabind::def("GetMouseoverWorldObjectScreenPosition", &Script_GetMouseoverWorldObjectScreenPosition, luabind::joined<luabind::pure_out_value<1>, luabind::pure_out_value<2>>()),
					   luabind::def("UnitAttributeCost", &Script_UnitAttributeCost),
					   luabind::def("UnitStat", &Script_UnitStat, luabind::joined<luabind::pure_out_value<3>, luabind::pure_out_value<4>>()),
					   luabind::def("GetNumAttributes", &Script_GetNumAttributes),
					   luabind::def("GetAttributeInfo", &Script_GetAttributeInfo, luabind::joined<luabind::pure_out_value<2>, luabind::pure_out_value<3>, luabind::pure_out_value<4>>()),
					   luabind::def("GetAttributeName", &Script_GetAttributeName),
					   luabind::def("GetAttributeLevelUpText", &Script_GetAttributeLevelUpText),
					   luabind::def("GetAttributeStageInfo", &Script_GetAttributeStageInfo, luabind::joined<luabind::pure_out_value<3>, luabind::pure_out_value<4>>()),
					   luabind::def("GetLevelUpAttributeGain", &Script_GetLevelUpAttributeGain),
					   luabind::def("UnitArmor", &Script_UnitArmor, luabind::joined<luabind::pure_out_value<2>, luabind::pure_out_value<3>>()),
					   luabind::def("UnitMoney", &Script_UnitMoney),
					   luabind::def("UnitDisplayId", &Script_UnitDisplayId),
					   luabind::def("PlayerXp", &Script_PlayerXp),
					   luabind::def("PlayerNextLevelXp", &Script_PlayerNextLevelXp),
					   luabind::def("UnitVigor", &Script_UnitVigor),
					   luabind::def("UnitVigorMax", &Script_UnitVigorMax),
					   luabind::def("UnitBreath", &Script_UnitBreath),
					   luabind::def("UnitBreathMax", &Script_UnitBreathMax),
					   luabind::def<std::function<void()>>("ToggleDash", [this]()
														   {
				// Dash is a toggle: a second press ends the aura instead of casting again.
				const std::shared_ptr<GamePlayerC> player = ObjectMgr::GetActivePlayer();
				if (!player)
				{
					return;
				}

				if (player->HasAura(traversal_spells::Dash))
				{
					m_realmConnector.CancelAura(traversal_spells::Dash);
				}
				else
				{
					m_spellCast.CastSpell(traversal_spells::Dash);
				} }),
					   luabind::def<std::function<void(const char *)>>("TargetUnit", [this](const char *unitName)
																	   { this->TargetUnit(unitName); }),

					   luabind::def("GetSpell", &Script_GetSpell),
					   luabind::def<std::function<void(int32)>>("CastSpell", [this](int32 spellIndex)
																{ if (const auto* spell = Script_GetSpell(spellIndex)) m_spellCast.CastSpell(spell->id()); }),
					   luabind::def<std::function<void(uint32)>>("CastSpellById", [this](uint32 spellId)
																{ m_spellCast.CastSpell(spellId); }),
					   luabind::def<std::function<bool()>>("SpellStopCasting", [this]() -> bool
														   { return m_spellCast.CancelCast(); }),

					   luabind::def("UnitAura", &Script_UnitAura, luabind::joined<luabind::pure_out_value<3>, luabind::pure_out_value<4>>()),

					   luabind::def<std::function<void(uint32)>>("CancelAura", [this](uint32 spellId)
															{ m_realmConnector.CancelAura(spellId); }),
					   luabind::def<std::function<std::string(const proto_client::SpellEntry*)>>("GetSpellDescription", [this](const proto_client::SpellEntry* spell)
																			   { return Script_GetSpellDescription(m_project, spell); }),
					   luabind::def<std::function<std::string(const proto_client::SpellEntry*)>>("GetSpellAuraText", [this](const proto_client::SpellEntry* spell)
																			   { return Script_GetSpellAuraText(m_project, spell); }),
					   luabind::def("IsPassiveSpell", &Script_IsPassiveSpell),
					   luabind::def("IsChanneledSpell", &Script_IsChanneledSpell),
					   luabind::def("IsRacialSpell", &Script_IsRacialSpell),

					   luabind::def("MoveForwardStart", &Script_MoveForwardStart),
					   luabind::def("MoveForwardStop", &Script_MoveForwardStop),
					   luabind::def("MoveBackwardStart", &Script_MoveBackwardStart),
					   luabind::def("MoveBackwardStop", &Script_MoveBackwardStop),
					   luabind::def("TurnLeftStart", &Script_TurnLeftStart),
					   luabind::def("TurnLeftStop", &Script_TurnLeftStop),
					   luabind::def("TurnRightStart", &Script_TurnRightStart),
					   luabind::def("TurnRightStop", &Script_TurnRightStop),
					   luabind::def("StrafeLeftStart", &Script_StrafeLeftStart),
					   luabind::def("StrafeLeftStop", &Script_StrafeLeftStop),
					   luabind::def("StrafeRightStart", &Script_StrafeRightStart),
					   luabind::def("StrafeRightStop", &Script_StrafeRightStop),
					   luabind::def("ToggleAutoRun", &Script_ToggleAutoRun),
				   luabind::def("ToggleWalkRun", &Script_ToggleWalkRun),

					   luabind::def("Jump", &Script_Jump),
					   luabind::def("StopJump", &Script_StopJump),

					   luabind::def("GetZoneText", &Script_GetZoneName),
					   luabind::def("GetSubZoneText", &Script_GetSubZoneName),

					   luabind::def("ClearTarget", &Script_ClearTarget),

					   luabind::def("GetBackpackSlot", &Script_GetBackpackSlot),
					   luabind::def("IsBackpackSlot", &Script_IsBackpackSlot),
					   luabind::def("GetBagSlot", &Script_GetBagSlot),

					   luabind::def<std::function<std::shared_ptr<ItemHandle>(const char *, int32)>>("GetInventorySlotItem", [this](const char *unitName, int32 slotId)
																									 {
				const std::shared_ptr<GameItemC> item = GetItemFromSlot(unitName, slotId);
				if (!item)
				{
					return std::shared_ptr<ItemHandle>();
				}

				return std::make_shared<ItemHandle>(*item, m_project); }),

					   // Inventory slot id of an equipment slot an item of the given inventory type is compared
					   // against (rings, trinkets and one-handed weapons have two, index 0 and 1), or -1.
					   luabind::def<std::function<int32(const char *, uint32)>>("GetComparisonInventorySlot", [](const char *inventoryType, uint32 index)
																			   {
				const int32 equipmentSlot = GetComparisonEquipmentSlot(GetInventoryTypeByName(inventoryType), index);
				if (equipmentSlot < 0)
				{
					return -1;
				}

				return static_cast<int32>((player_inventory_slots::Bag_0 << 8) | equipmentSlot); }),

					   luabind::def("GetTime", &GetAsyncTimeMs),

					   // Spellbook
					   luabind::def<std::function<void(uint32)>>("PickupSpell", [this](uint32 spell)
																 { g_cursor.SetSpell(spell); }),

					   // Emote list
					   luabind::def<std::function<void(uint32)>>("PickupEmote", [this](uint32 emote)
																 { g_cursor.SetEmote(emote); }),

					   // ActionBar
					   luabind::def<std::function<void(int32)>>("UseActionButton", [this](int32 slot)
																{ this->m_actionBar.UseActionButton(slot); }),
					   luabind::def<std::function<void(int32)>>("PickupActionButton", [this](int32 slot)
																{ this->m_actionBar.PickupActionButton(slot); }),
					   luabind::def<std::function<bool(int32)>>("IsActionButtonUsable", [this](int32 slot)
																{ return this->m_actionBar.IsActionButtonUsable(slot); }),
					   luabind::def<std::function<bool(int32)>>("IsActionButtonItem", [this](int32 slot)
																{ return this->m_actionBar.IsActionButtonItem(slot); }),
					   luabind::def<std::function<bool(int32)>>("IsActionButtonSpell", [this](int32 slot)
																{ return this->m_actionBar.IsActionButtonSpell(slot); }),
					   luabind::def<std::function<bool(int32)>>("IsActionButtonActive", [this](int32 slot)
																{ return this->m_actionBar.IsActionButtonActive(slot); }),
					   luabind::def<std::function<const proto_client::SpellEntry *(int32)>>("GetActionButtonSpell", [this](int32 slot)
																							{ return this->m_actionBar.GetActionButtonSpell(slot); }),
					   luabind::def<std::function<const ItemInfo *(int32)>>("GetActionButtonItem", [this](int32 slot)
																			{ return this->m_actionBar.GetActionButtonItem(slot); }),
					   luabind::def<std::function<bool(int32)>>("IsActionButtonEmote", [this](int32 slot)
																{ return this->m_actionBar.IsActionButtonEmote(slot); }),
					   luabind::def<std::function<luabind::object(int32)>>("GetActionButtonEmote", [this](int32 slot) -> luabind::object
						   {
							   const auto* emote = this->m_actionBar.GetActionButtonEmote(slot);
							   if (!emote)
							   {
								   return luabind::object();
							   }

							   luabind::object result = luabind::newtable(m_luaState.get());
							   result["id"] = emote->id();
							   result["name"] = emote->name();
							   result["command"] = emote->aliases_size() > 0 ? emote->aliases(0) : "";
							   result["icon"] = emote->icon();
							   return result;
						   }),

					   // Cooldowns
					   luabind::def<std::function<float(uint32)>>("GetSpellCooldownProgress", [this](uint32 spellId)
																  { return this->m_cooldownManager.GetCooldownProgress(spellId); }),
					   luabind::def<std::function<float(uint32)>>("GetSpellCooldownRemaining", [this](uint32 spellId)
																  { return this->m_cooldownManager.GetCooldownRemaining(spellId); }),
					   luabind::def<std::function<bool(uint32)>>("IsSpellOnCooldown", [this](uint32 spellId)
																 { return this->m_cooldownManager.IsOnCooldown(spellId); }),

				   // Spell modifier queries — allow Lua tooltips to reflect server-side spell mods.
				   // GetSpellModFlat/Pct take spellId and modOp; they look up the spell's familyflags
				   // and sum across all matching effect-index bit positions, mirroring the server.
				   luabind::def<std::function<int32(uint32, uint32)>>("GetSpellModFlat", [this](uint32 spellId, uint32 modOp) -> int32
				   {
					   const auto* spell = m_project.spells.getById(spellId);
					   if (!spell) { return 0; }
					   const auto player = ObjectMgr::GetActivePlayer();
					   if (!player) { return 0; }
					   return player->GetSpellModFlatForFlags(static_cast<uint8>(modOp), spell->familyflags());
				   }),
				   luabind::def<std::function<int32(uint32, uint32)>>("GetSpellModPct", [this](uint32 spellId, uint32 modOp) -> int32
				   {
					   const auto* spell = m_project.spells.getById(spellId);
					   if (!spell) { return 0; }
					   const auto player = ObjectMgr::GetActivePlayer();
					   if (!player) { return 0; }
					   return player->GetSpellModPctForFlags(static_cast<uint8>(modOp), spell->familyflags());
				   }),
				   /// Returns the effective (mod-adjusted) cost for a spell.
				   luabind::def<std::function<int32(uint32)>>("GetSpellEffectiveCost", [this](uint32 spellId) -> int32
				   {
					   const auto* spell = m_project.spells.getById(spellId);
					   if (!spell) { return 0; }
					   const auto player = ObjectMgr::GetActivePlayer();
					   if (!player) { return spell->cost(); }
					   int32 cost = spell->cost();
					   cost = player->ApplySpellModForFlags(static_cast<uint8>(spell_mod_op::Cost), cost, spell->familyflags());
					   return std::max(0, cost);
				   }),
				   /// Returns the effective (mod-adjusted) cast time for a spell in milliseconds.
				   luabind::def<std::function<int32(uint32)>>("GetSpellEffectiveCastTime", [this](uint32 spellId) -> int32
				   {
					   const auto* spell = m_project.spells.getById(spellId);
					   if (!spell) { return 0; }
					   const auto player = ObjectMgr::GetActivePlayer();
					   if (!player) { return spell->casttime(); }
					   int32 castTime = spell->casttime();
					   castTime = player->ApplySpellModForFlags(static_cast<uint8>(spell_mod_op::CastTime), castTime, spell->familyflags());
					   return std::max(0, castTime);
				   }),
				   /// Returns the effective (mod-adjusted) cooldown for a spell in milliseconds.
				   luabind::def<std::function<int32(uint32)>>("GetSpellEffectiveCooldown", [this](uint32 spellId) -> int32
				   {
					   const auto* spell = m_project.spells.getById(spellId);
					   if (!spell) { return 0; }
					   const auto player = ObjectMgr::GetActivePlayer();
					   if (!player) { return spell->cooldown(); }
					   int32 cooldown = spell->cooldown();
					   if (cooldown == 0) { return 0; }
					   cooldown = player->ApplySpellModForFlags(static_cast<uint8>(spell_mod_op::Cooldown), cooldown, spell->familyflags());
					   return std::max(0, cooldown);
				   }),
				   /// Returns the effective (mod-adjusted) duration for a spell in milliseconds.
				   luabind::def<std::function<int32(uint32)>>("GetSpellEffectiveDuration", [this](uint32 spellId) -> int32
				   {
					   const auto* spell = m_project.spells.getById(spellId);
					   if (!spell) { return 0; }
					   const auto player = ObjectMgr::GetActivePlayer();
					   if (!player) { return spell->duration(); }
					   int32 duration = spell->duration();
					   if (duration == 0) { return 0; }
					   duration = player->ApplySpellModForFlags(static_cast<uint8>(spell_mod_op::Duration), duration, spell->familyflags());
					   return std::max(0, duration);
				   }),

					   luabind::def<std::function<void(int32, const ItemInfo *&, String &, int32 &, int32 &, int32 &, bool &)>>("GetVendorItemInfo", [this](int32 slot, const ItemInfo *&out_item, String &out_icon, int32 &out_price, int32 &out_quantity, int32 &out_numAvailable, bool &out_usable)
																																{ return this->GetVendorItemInfo(slot, out_item, out_icon, out_price, out_quantity, out_numAvailable, out_usable); }, luabind::joined<luabind::pure_out_value<2>, luabind::pure_out_value<3>, luabind::pure_out_value<4>, luabind::pure_out_value<5>, luabind::pure_out_value<6>, luabind::pure_out_value<7>>()),
					   luabind::def<std::function<void(int32, const ItemInfo *&, String &, int32 &, int32 &)>>("GetVendorBuybackItemInfo", [this](int32 slot, const ItemInfo *&out_item, String &out_icon, int32 &out_price, int32 &out_quantity)
																																{ return this->GetVendorBuybackItemInfo(slot, out_item, out_icon, out_price, out_quantity); }, luabind::joined<luabind::pure_out_value<2>, luabind::pure_out_value<3>, luabind::pure_out_value<4>, luabind::pure_out_value<5>>()),
					   luabind::def_lambda("BuyVendorItem", [this](uint32 slot)
										   { this->BuyVendorItem(slot, 1); }),

					   // Trainer
					   luabind::def<std::function<uint32()>>("GetNumTrainerSpells", [this]()
															 { return this->m_trainerClient.GetNumTrainerSpells(); }),
					   luabind::def<std::function<void(int32, int32 &, String &, String &, int32 &, bool &)>>("GetTrainerSpellInfo", [this](int32 slot, int32 &out_spellId, String &out_name, String &out_icon, int32 &out_price, bool &out_known)
																											  { return this->GetTrainerSpellInfo(slot, out_spellId, out_name, out_icon, out_price, out_known); }, luabind::joined<luabind::pure_out_value<2>, luabind::pure_out_value<3>, luabind::pure_out_value<4>, luabind::pure_out_value<5>, luabind::pure_out_value<6>>()),
					   luabind::def<std::function<void(uint32)>>("BuyTrainerSpell", [this](uint32 slot)
																 { this->m_trainerClient.BuySpell(slot); }),
					   luabind::def<std::function<void()>>("CloseTrainer", [this]()
														   { this->m_trainerClient.CloseTrainer(); }),
					   luabind::def<std::function<String()>>("GetTrainerTitle", [this]()
														   { return this->m_trainerClient.GetTrainerTitle(); }),
					   luabind::def<std::function<bool()>>("IsTrainerClassTrainer", [this]()
														   { return this->m_trainerClient.IsClassTrainer(); }),
					   luabind::def<std::function<int32(int32)>>("GetTrainerSpellReqLevel", [this](int32 slot) -> int32
														   {
															   const auto& trainerSpells = this->m_trainerClient.GetTrainerSpells();
															   if (slot < 0 || slot >= static_cast<int32>(trainerSpells.size()))
															   {
																   return 0;
															   }
															   return static_cast<int32>(trainerSpells[slot].requiredLevel);
														   }),
					   // Returns skillId, value, localized skill name required by a trainer entry (0, 0, "" if none).
					   luabind::def<std::function<void(int32, int32 &, int32 &, String &)>>("GetTrainerSpellReqSkill", [this](int32 slot, int32 &out_skillId, int32 &out_value, String &out_name)
														   {
															   out_skillId = 0;
															   out_value = 0;
															   out_name.clear();
															   const auto& trainerSpells = this->m_trainerClient.GetTrainerSpells();
															   if (slot < 0 || slot >= static_cast<int32>(trainerSpells.size()) || trainerSpells[slot].skill == 0)
															   {
																   return;
															   }

															   out_skillId = static_cast<int32>(trainerSpells[slot].skill);
															   out_value = static_cast<int32>(trainerSpells[slot].skillValue);
															   if (const auto* skill = this->m_project.skills.getById(trainerSpells[slot].skill))
															   {
																   out_name = GetLocalizedString(skill->name(), skill->name_loc(), GetClientLocale());
															   }
														   }, luabind::joined<luabind::pure_out_value<2>, luabind::pure_out_value<3>, luabind::pure_out_value<4>>()),
					   luabind::def<std::function<void(int32, String &, bool &)>>("GetTrainerSpellRequiredTalent", [this](int32 slot, String &out_name, bool &out_learned)
														   {
															   out_name.clear();
															   out_learned = true;
															   if (slot < 0 || slot >= static_cast<int32>(this->m_trainerClient.GetNumTrainerSpells()))
															   {
																   return;
															   }

															   const auto* talent = this->m_trainerClient.GetRequiredTalent(static_cast<uint32>(slot));
															   if (talent == nullptr || talent->ranks_size() == 0)
															   {
																   return;
															   }

															   if (const auto* rankSpell = this->m_project.spells.getById(talent->ranks(0)))
															   {
																   out_name = GetLocalizedString(rankSpell->name(), rankSpell->name_loc(), GetClientLocale());
															   }
															   out_learned = this->m_trainerClient.HasRequiredTalent(static_cast<uint32>(slot));
														   }, luabind::joined<luabind::pure_out_value<2>, luabind::pure_out_value<3>>()),

					   luabind::def<std::function<const char *(const ItemInfo *, int32)>>("GetItemSpellTriggerType", [this](const ItemInfo *item, int32 index)
																						  { return this->GetItemSpellTriggerType(item, index); }),
					   luabind::def<std::function<const proto_client::SpellEntry *(const ItemInfo *, int32)>>("GetItemSpell", [this](const ItemInfo *item, int32 index)
																											  { return this->GetItemSpell(item, index); }),

					   luabind::def<std::function<void(uint32)>>("AddAttributePoint", [this](uint32 attributeId)
																 { return this->AddAttributePoint(attributeId); }),
					   luabind::def<std::function<uint32(int32)>>("GetContainerNumSlots", [this](int32 slot)
																  { return this->GetContainerNumSlots(slot); }),
					   luabind::def<std::function<uint32(int32)>>("GetBankBagNumSlots", [this](int32 slot)
																  { return this->GetBankBagNumSlots(slot); }),
					   luabind::def<std::function<void(uint32)>>("PickupContainerItem", [this](uint32 slot)
																 { this->PickupContainerItem(slot); }),
					   luabind::def<std::function<void(uint32, uint32, uint32)>>("SplitContainerItem", [this](uint32 slot, uint32 count, uint32 destSlot)
																 { this->SplitContainerItem(slot, count, destSlot); }),
					   luabind::def<std::function<void()>>("SortInventory", [this]()
																 { this->m_realmConnector.SortInventory(); }),

					   luabind::def<std::function<void(uint32)>>("UseContainerItem", [this](uint32 slot)
																 { this->UseContainerItem(slot); }),
					   luabind::def<std::function<int32(uint32)>>("GetItemCount", [this](const uint32 id) -> int32
						   { return ObjectMgr::GetItemCount(id); }),

					   luabind::def<std::function<int32()>>("GetNumLootItems", [this]()
						   { return this->GetNumLootItems(); }),

				   
				   luabind::def<std::function<void(uint32, uint32)>>("DestroyItem", [this](uint32 slot, uint32 count)
											 { 
												 uint8 bag = (slot >> 8) & 0xFF;
												 uint8 bagSlot = slot & 0xFF;
												 this->m_realmConnector.DestroyItem(bag, bagSlot, static_cast<uint8>(count)); 
											 }),
				   
				   // Cursor management functions
				   luabind::def<std::function<bool()>>("CursorHasItem", []() -> bool
											 { return g_cursor.GetCursorItem() != static_cast<uint32>(-1); }),
				   luabind::def<std::function<uint32()>>("GetCursorItemSlot", []() -> uint32
											 {
												 // Never hand out a slot that holds something else by now: it decides which item gets destroyed.
												 ClearStaleCursorItem();
												 return g_cursor.GetCursorItem();
											 }),
				   luabind::def<std::function<void()>>("ClearCursorItem", []()
											 { g_cursor.Clear(); }),
				   luabind::def<std::function<void(uint32)>>("SetCursorItem", [](uint32 slot)
											 { g_cursor.SetItem(slot); }),
				   
					   luabind::def<std::function<void(int32, bool)>>("LootSlot", [this](int32 slot, bool force)
																	  { this->LootSlot(slot, force); }),
					   luabind::def<std::function<bool(int32)>>("LootSlotIsCoin", [this](int32 slot)
																{ return this->LootSlotIsCoin(slot); }),
					   luabind::def<std::function<bool(int32)>>("LootSlotIsItem", [this](int32 slot)
																{ return this->LootSlotIsItem(slot); }),
					   luabind::def<std::function<int32(int32)>>("GetLootSlotType", [this](int32 slot)
											{ return this->GetLootSlotType(slot); }),
					   luabind::def<std::function<const ItemInfo *(int32)>>("GetLootSlotItem", [this](int32 slot)
																			{ return this->GetLootSlotItem(slot); }),
					   luabind::def<std::function<void(int32, int32)>>("ConfirmLootRoll", [this](int32 rollId, int32 vote)
											{ m_lootClient.SendLootRollByRollId(static_cast<uint32>(rollId), static_cast<uint8>(vote)); }),
					   luabind::def<std::function<const char*(int32)>>("GetItemDisplayIcon", [this](int32 displayId) -> const char*
											{
												const auto* displayData = this->m_project.itemDisplays.getById(displayId);
												if (displayData)
												{
													return displayData->icon().c_str();
												}
												return "";
											}),
					   luabind::def<std::function<const ItemInfo*(int32)>>("GetCachedItemInfo", [this](int32 itemId) -> const ItemInfo*
											{
												return this->m_lootClient.GetItemCache().Get(static_cast<uint64>(itemId));
											}),
					   luabind::def<std::function<void()>>("CloseLoot", [this]()
														   { this->CloseLoot(); }),
					   luabind::def<std::function<void(int32, String &, String &, int32 &)>>("GetLootSlotInfo", [this](int32 slot, String &out_icon, String &out_text, int32 &out_count)
																							 { return this->GetLootSlotInfo(slot, out_icon, out_text, out_count); }, luabind::joined<luabind::pure_out_value<2>, luabind::pure_out_value<3>, luabind::pure_out_value<4>>()),

					   luabind::def<std::function<void(int32 &, int32 &)>>("GetGameTime", [this](int32 &out_hour, int32 &out_minute)
																		   {
																			   // The authoritative time, like GAME_TIME_UPDATED: clocks and chat timestamps
																			   // show the real time of day, only the sky blends over during a transition.
																			   const GameTime time = m_gameTime.GetTargetTime();
																			   out_hour = static_cast<int32>(time / constants::OneHour);
																			   out_minute = static_cast<int32>((time / constants::OneMinute) % 60);
																		   }, luabind::joined<luabind::pure_out_value<1>, luabind::pure_out_value<2>>()),

					   luabind::def<std::function<void()>>("ReviveMe", [this]()
														   { m_realmConnector.SendReviveRequest(); }),

					   luabind::def<std::function<void()>>("AcceptRevive", [this]()
														   { m_realmConnector.SendReviveResponse(true); }),

					   luabind::def<std::function<void()>>("DeclineRevive", [this]()
														   { m_realmConnector.SendReviveResponse(false); }),

					   luabind::def<std::function<void(const char *)>>("PlaySound", [this](const char *sound)
																	   { PlaySound(sound); }),

					   luabind::def<std::function<void(const char *)>>("PlayUISound", [](const char *name)
																	   { if (name) { UiSounds::Get().Play(name); } }),

					   luabind::def<std::function<void(uint32)>>("PlaySoundEntry", [](uint32 soundId)
																 {
																	 if (const auto& player = GetClientContext().soundEntryPlayer; player && player->PlayEntry(soundId) != InvalidChannel)
																	 {
																		 UnitGossipVoice::Get().HoldGoodbye(player->GetEntryLength(soundId));
																	 }
																 }),

					   luabind::def<std::function<void(int32, int32)>>("RandomRoll", [this](int32 min, int32 max)
																	   { m_realmConnector.RandomRoll(min, max); }),
					   luabind::def<std::function<int32()>>("GetPartyLeaderIndex", [this]()
															{ return m_partyInfo.GetLeaderIndex(); }),
					   luabind::def<std::function<bool()>>("IsPartyLeader", [this]()
														   { return m_partyInfo.GetLeaderGuid() == ObjectMgr::GetActivePlayerGuid(); }),

				   luabind::def<std::function<void()>>("ResetInstances", [this]()
														{ m_realmConnector.ResetInstances(); }),

				   luabind::def<std::function<int32()>>("GetLootMethod", [this]()
														{ return static_cast<int32>(m_partyInfo.GetLootMethod()); }),

				   luabind::def<std::function<int32()>>("GetLootThreshold", [this]()
														{ return static_cast<int32>(m_partyInfo.GetLootThreshold()); }),

				   luabind::def<std::function<void(int32, const String&)>>("SetLootMethod",
					   [this](const int32 method, const String& /*masterName*/)
					   {
						   // MasterLoot: GUID 0 is a sentinel — the server-side OnSetLootMethod()
						   // handler defaults lootMasterGuid to the leader's characterId when
						   // lootMethod==MasterLoot && lootMasterGuid==0.
						   const uint64 masterGuid = 0;
						   m_realmConnector.SetGroupLootMethod(static_cast<uint8>(method), masterGuid, m_partyInfo.GetLootThreshold());
					   }),

				   // SetLootSettings(method, masterName, threshold) — full control in one call.
				   // masterName is matched against current party members to resolve the GUID.
				   luabind::def<std::function<void(int32, const String&, int32)>>("SetLootSettings",
					   [this](const int32 method, const String& masterName, const int32 threshold)
					   {
						   uint64 masterGuid = 0;
						   for (int32 i = 0; i < static_cast<int32>(m_partyInfo.GetMemberCount()); ++i)
						   {
							   const auto* member = m_partyInfo.GetMember(i);
							   if (member && member->name == masterName)
							   {
								   masterGuid = member->guid;
								   break;
							   }
						   }
						   m_realmConnector.SetGroupLootMethod(static_cast<uint8>(method), masterGuid, static_cast<uint8>(threshold));
					   }),

				   luabind::def<std::function<std::string(int32)>>("GetPartyMemberName",
					   [this](const int32 index) -> std::string
					   {
						   const auto* member = m_partyInfo.GetMember(index - 1);
						   return member ? member->name : std::string{};
					   }),

				   luabind::def<std::function<int32()>>("GetLootMasterIndex",
					   [this]() -> int32
					   {
						   const uint64 guid = m_partyInfo.GetLootMasterGuid();
						   if (guid == 0) { return -1; }
						   const int32 idx = m_partyInfo.GetMemberIndexByGuid(guid);
						   return idx >= 0 ? idx + 1 : -1;
					   }),

				   // True if the local player hands out the party's master loot.
				   luabind::def<std::function<bool()>>("IsLootMaster",
					   [this]() -> bool
					   {
						   return m_partyInfo.GetMemberCount() > 0 &&
							   m_partyInfo.GetLootMethod() == loot_method::MasterLoot &&
							   m_partyInfo.GetLootMasterGuid() == ObjectMgr::GetActivePlayerGuid();
					   }),

				   // GiveMasterLoot(lootSlot, candidate) hands a master loot item to a party member:
				   // candidate 0 is the local player, 1..GetPartySize() the party members.
				   luabind::def<std::function<void(int32, int32)>>("GiveMasterLoot",
					   [this](const int32 slot, const int32 candidate)
					   {
						   uint64 targetGuid = 0;
						   if (candidate == 0)
						   {
							   targetGuid = ObjectMgr::GetActivePlayerGuid();
						   }
						   else if (const auto* member = m_partyInfo.GetMember(candidate - 1))
						   {
							   targetGuid = member->guid;
						   }

						   const int32 serverSlot = MapUISlotToServerSlot(slot);
						   if (targetGuid == 0 || serverSlot < 0)
						   {
							   return;
						   }

						   m_lootClient.SendMasterLootItem(static_cast<uint8>(serverSlot), targetGuid);
					   }),

					   luabind::def<std::function<void(const char *, const char *)>>("SendChatMessage", [this](const char *message, const char *type)
																					 { SendChatMessage(message, type, nullptr); }),
					   luabind::def<std::function<void(const char *, const char *, const char *)>>("SendChatMessage", [this](const char *message, const char *type, const char *target)
																								   { SendChatMessage(message, type, target); }),

					   luabind::def<std::function<void(uint32)>>("DoEmote", [this](const uint32 emoteId)
																 { DoEmote(emoteId); }),
					   luabind::def<std::function<void()>>("CyclePose", [this]()
														   { m_realmConnector.SendCyclePose(); }),
					   luabind::def<std::function<uint32(const char *)>>("GetEmoteFromCommand", [this](const char *command) -> uint32
																		 { return GetEmoteFromCommand(command); }),
					   luabind::def<std::function<bool(uint32)>>("HasEmote", [](const uint32 emoteId) -> bool
						   {
							   const auto player = ObjectMgr::GetActivePlayer();
							   return player && player->KnowsEmote(emoteId);
						   }),
					   luabind::def<std::function<int32()>>("GetNumEmotes", [this]() -> int32
						   {
							   const auto player = ObjectMgr::GetActivePlayer();
							   if (!player)
							   {
								   return 0;
							   }

							   int32 count = 0;
							   for (const auto &entry : m_project.emotes.getTemplates().entry())
							   {
								   if (IsListedEmote(*player, entry))
								   {
									   ++count;
								   }
							   }
							   return count;
						   }),
					   luabind::def<std::function<luabind::object(int32)>>("GetEmoteInfo", [this](const int32 index) -> luabind::object
						   {
							   const auto player = ObjectMgr::GetActivePlayer();
							   if (!player)
							   {
								   return luabind::object();
							   }

							   // 1-based index over the listed emotes in catalog order.
							   int32 count = 0;
							   for (const auto &entry : m_project.emotes.getTemplates().entry())
							   {
								   if (!IsListedEmote(*player, entry))
								   {
									   continue;
								   }

								   if (++count == index)
								   {
									   luabind::object result = luabind::newtable(m_luaState.get());
									   result["id"] = entry.id();
									   result["name"] = entry.name();
									   result["command"] = entry.aliases_size() > 0 ? entry.aliases(0) : "";
									   result["icon"] = entry.icon();
									   return result;
								   }
							   }

							   return luabind::object();
						   }),

					   luabind::def<std::function<void()>>("AcceptGroup", [this]()
														   { m_realmConnector.AcceptGroup(); }),
					   luabind::def<std::function<void()>>("DeclineGroup", [this]()
														   { m_realmConnector.DeclineGroup(); }),
					   luabind::def<std::function<void(const String &)>>("InviteByName", [this](const String &playerName)
																		 { m_realmConnector.InviteByName(playerName); }),
					   luabind::def<std::function<void(const String &)>>("UninviteByName", [this](const String &playerName)
																		 { m_realmConnector.UninviteByName(playerName); }),
					   luabind::def<std::function<void()>>("LeaveParty", [this]()
														   {
															   m_realmConnector.LeaveGroup();
														   }),
					   luabind::def<std::function<void()>>("DisbandParty", [this]()
						   {
							   m_realmConnector.DisbandGroup();
						   }),

					   luabind::def<std::function<void()>>("RequestTimePlayed", [this]()
														   { m_realmConnector.SendTimePlayedRequest(); }),

					   luabind::def<std::function<luabind::object()>>("GetKnownPlayerNames", [this]() -> luabind::object
					   {
						   luabind::object result = luabind::newtable(m_luaState.get());
						   int index = 1;
						   m_cacheProvider.GetNameCache().ForEachCachedName([&](const String& name)
						   {
							   result[index++] = name;
						   });
						   return result;
					   }));

		m_charSelect.RegisterScriptFunctions(m_luaState.get());
		m_charCreateInfo.RegisterScriptFunctions(m_luaState.get());
		m_vendorClient.RegisterScriptFunctions(m_luaState.get());
		m_guildClient.RegisterScriptFunctions(m_luaState.get());
		m_friendClient.RegisterScriptFunctions(m_luaState.get());
		m_channelClient.RegisterScriptFunctions(m_luaState.get());
		m_questClient.RegisterScriptFunctions(m_luaState.get());
		m_talentClient.RegisterScriptFunctions(m_luaState.get());
		m_tradeClient.RegisterScriptFunctions(m_luaState.get());

		// GetSpellWeaponRequirement(spellId) returns (text or nil, met): the localized requirement
		// line ("Requires: Spear") and whether the equipped weapons meet it. Two return values, one
		// of them possibly nil, so it is a plain Lua C closure carrying this script as upvalue.
		lua_pushlightuserdata(m_luaState.get(), this);
		lua_pushcclosure(m_luaState.get(), [](lua_State *state) -> int
		{
			const auto *self = static_cast<const GameScript*>(lua_touserdata(state, lua_upvalueindex(1)));
			const auto spellId = static_cast<uint32>(luaL_checkinteger(state, 1));

			const char *textKey = nullptr;
			const bool met = self->GetSpellWeaponRequirement(spellId, textKey);
			if (textKey)
			{
				// Like Localize(): a key missing from the locale is shown as is.
				const std::string *text = FrameManager::Get().GetLocalization().FindStringById(textKey);
				lua_pushstring(state, text ? text->c_str() : textKey);
			}
			else
			{
				lua_pushnil(state);
			}
			lua_pushboolean(state, met ? 1 : 0);
			return 2;
		}, 1);
		lua_setglobal(m_luaState.get(), "GetSpellWeaponRequirement");

		luabind::globals(m_luaState.get())["loginConnector"] = &m_loginConnector;
		luabind::globals(m_luaState.get())["realmConnector"] = &m_realmConnector;
		luabind::globals(m_luaState.get())["gameData"] = &m_project;
		g_scriptSkills = &m_project.skills;
		g_scriptAttributes = &m_project.attributes;

		// Functions now registered
		m_globalFunctionsRegistered = true;
	}

	void GameScript::DoEmote(const uint32 emoteId) const
	{
		const auto player = ObjectMgr::GetActivePlayer();
		if (!player)
		{
			return;
		}

		// The current selection (if any) is the emote target, used for the chat line only.
		uint64 targetGuid = 0;
		if (const auto target = ObjectMgr::GetSelectedObject())
		{
			targetGuid = target->GetGuid();
		}

		m_realmConnector.SendEmote(emoteId, targetGuid);
	}

	uint32 GameScript::GetEmoteFromCommand(const char *command) const
	{
		if (!command || !*command)
		{
			return 0;
		}

		// Strip a leading slash so both "/wave" and "wave" resolve.
		String token = command;
		if (!token.empty() && token[0] == '/')
		{
			token.erase(token.begin());
		}

		std::transform(token.begin(), token.end(), token.begin(),
			[](const unsigned char c) { return static_cast<char>(std::tolower(c)); });
		if (token.empty())
		{
			return 0;
		}

		for (const auto &entry : m_project.emotes.getTemplates().entry())
		{
			for (const auto &alias : entry.aliases())
			{
				if (alias.size() != token.size())
				{
					continue;
				}

				if (std::equal(alias.begin(), alias.end(), token.begin(),
					[](const char a, const char b) { return std::tolower(static_cast<unsigned char>(a)) == b; }))
				{
					return entry.id();
				}
			}
		}

		return 0;
	}

	void GameScript::SendChatMessage(const char *message, const char *type, const char *target) const
	{
		static const String s_emptyTarget;

		if (!message || !*message)
		{
			ELOG("No message given to SendChatMessage function!");
			return;
		}

		if (!type || !*type)
		{
			ELOG("No type given to SendChatMessage function!");
			return;
		}

		struct ChatMessageTypeString
		{
			std::string typeString;
			ChatType type;
		};

		static const ChatMessageTypeString s_typeStrings[] = {
			{"WHISPER", ChatType::Whisper},
			{"SAY", ChatType::Say},
			{"YELL", ChatType::Yell},
			{"PARTY", ChatType::Group},
			{"WHISPER", ChatType::Whisper},
			{"GUILD", ChatType::Guild},
			{"CHANNEL", ChatType::Channel},
			{"EMOTE", ChatType::Emote},
			{"RAID", ChatType::Raid}};

		const String typeString = type;
		ChatType chatType = ChatType::Unknown;
		for (const auto &element : s_typeStrings)
		{
			if (element.typeString == typeString)
			{
				chatType = element.type;
				break;
			}
		}

		if (chatType == ChatType::Unknown)
		{
			ELOG("Unknown chat type '" << typeString << "'!");
			return;
		}

		if (chatType == ChatType::Whisper && (!target || !*target))
		{
			ELOG("No target given to whisper message!");
			return;
		}

		if (chatType == ChatType::Channel && (!target || !*target))
		{
			ELOG("No channel given to channel message!");
			return;
		}

		// A message of only blanks or leftovers of deleted input would show up as an empty line
		// (and an empty chat bubble) for everyone, so it is not sent at all. The realm cleans
		// the text the same way, this just saves the round trip.
		const String text = SanitizeChatText(message);
		if (text.empty())
		{
			return;
		}

		m_realmConnector.SendChatMessage(text, chatType, target ? target : s_emptyTarget);

		if (chatType == ChatType::Whisper)
		{
			FrameManager::Get().TriggerLuaEvent("CHAT_MSG_WHISPER_INFORM",
				std::string(target ? target : ""),
				text);
		}
	}

	void GameScript::TargetNearestEnemy()
	{
		// Bound to a key, so it can be called while the world is still loading: other units may have
		// spawned already, but not the player object.
		auto player = ObjectMgr::GetActivePlayer();
		if (!player)
		{
			return;
		}

		std::vector<std::shared_ptr<GameUnitC>> units;

		ObjectMgr::ForEachUnit([&units, &player](GameUnitC &unit)
							   {
				if (!unit.IsAlive())
				{
					return;
				}

				if (unit.GetGuid() == ObjectMgr::GetActivePlayerGuid())
				{
					return;
				}

				if (player->IsFriendlyTo(unit))
				{
					return;
				}

				units.push_back(std::static_pointer_cast<GameUnitC>(unit.shared_from_this())); });

		if (units.empty())
		{
			return;
		}

		const Vector3 playerPos = player->GetPosition();
		std::sort(units.begin(), units.end(),
				  [&](const std::shared_ptr<GameUnitC> &a, const std::shared_ptr<GameUnitC> &b)
				  {
					  return (a->GetPosition().GetSquaredDistanceTo(playerPos) < b->GetPosition().GetSquaredDistanceTo(playerPos));
				  });

		int currentIndex = -1;
		for (int i = 0; i < units.size(); ++i)
		{
			if (units[i]->GetGuid() == ObjectMgr::GetSelectedObjectGuid())
			{
				currentIndex = i;
				break;
			}
		}

		int nextIndex = 0; // default if current target isn't found
		if (currentIndex >= 0)
		{
			nextIndex = (currentIndex + 1) % units.size();
		}

		ObjectMgr::SetSelectedObjectGuid(units[nextIndex]->GetGuid());
		player->SetTargetUnit(units[nextIndex]);
		m_realmConnector.SetSelection(units[nextIndex]->GetGuid());
	}

	void GameScript::OnLogout()
	{
		if (ObjectMgr::GetActivePlayer())
		{
			ILOG("Requesting logout from the server...");
			m_realmConnector.Logout();
		}
		else
		{
			ELOG("No active player character, can't logout!");
		}
	}

	void GameScript::SplitContainerItem(uint32 slot, uint32 count, uint32 destSlot) const
	{
		const std::shared_ptr<GameItemC> item = GetItemFromSlot("player", slot);
		if (!item || GetItemFromSlot("player", destSlot))
		{
			return;
		}

		// The packet carries the count as uint8: a larger one must not wrap around.
		if (count == 0 || count > std::numeric_limits<uint8>::max() || count >= item->Get<uint32>(object_fields::StackCount))
		{
			return;
		}

		m_realmConnector.SplitItem((slot >> 8) & 0xFF, slot & 0xFF, (destSlot >> 8) & 0xFF, destSlot & 0xFF, static_cast<uint8>(count));
	}

	void GameScript::PickupContainerItem(uint32 slot) const
	{
		if (ClearStaleCursorItem())
		{
			return;
		}

		// Check if the cursor has an item
		if (g_cursor.GetCursorItem() != static_cast<uint32>(-1))
		{
			// We already have an item picked up, so swap items in slots
			if (slot != g_cursor.GetCursorItem())
			{
				// Check if its a bag or the player inventory
				if ((g_cursor.GetCursorItem() >> 8) == player_inventory_slots::Bag_0 &&
					(slot >> 8) == player_inventory_slots::Bag_0)
				{
					// Same bag
					m_realmConnector.SwapInvItem(g_cursor.GetCursorItem() & 0xFF, slot & 0xFF);
				}
				else
				{
					// Different bag
					m_realmConnector.SwapItem(g_cursor.GetCursorItem() >> 8, g_cursor.GetCursorItem() & 0xFF, slot >> 8, slot & 0xFF);
				}
			}

			g_cursor.Clear();
		}
		else
		{
			// Empty slots must not start a drag operation
			const std::shared_ptr<GameItemC> item = GetItemFromSlot("player", slot);
			if (!item)
			{
				return;
			}

			// Pick up the item from the slot
			g_cursor.SetItem(slot, item->GetGuid());

			// Lock the old item slot
		}
	}

	void GameScript::UseContainerItem(uint32 slot) const
	{
		// Get item at slot
		std::shared_ptr<GameItemC> item = GetItemFromSlot("player", slot);
		if (!item)
		{
			return;
		}

		if (m_vendorClient.HasVendor())
		{
			m_vendorClient.SellItem(item->GetGuid());
			return;
		}

		// Check if item has any usable spells
		const auto *entry = item->GetEntry();
		if (!entry)
		{
			ELOG("Unknown item entry!");
			return;
		}

		if (entry->inventoryType != inventory_type::NonEquip)
		{
			m_realmConnector.AutoEquipItem((slot >> 8) & 0xff, slot & 0xff);
			return;
		}

		// Quest-starting items are usable without an on-use spell: the server responds with the
		// quest offer instead of casting anything.
		if (entry->startquestid != 0)
		{
			m_realmConnector.UseItem((slot >> 8) & 0xFF, slot & 0xFF, item->GetGuid(), SpellTargetMap());
			return;
		}

		const proto_client::SpellEntry *spellToCheck = nullptr;

		bool isUsable = false;
		for (const ItemSpell &spell : entry->spells)
		{
			if (spell.triggertype == item_spell_trigger::OnUse)
			{
				spellToCheck = m_project.spells.getById(spell.spellId);
				if (spellToCheck)
				{
					isUsable = true;
					break;
				}
			}
		}

		if (!isUsable)
		{
			ELOG("Item is not usable");
			return;
		}

		SpellTargetMap targetMap;
		if (!m_spellCast.SetSpellTargetMap(targetMap, *spellToCheck))
		{
			ELOG("Unable to set spell target map for item " << item->GetGuid());
			return;
		}

		m_realmConnector.UseItem((slot >> 8) & 0xFF, slot & 0xFF, item->GetGuid(), targetMap);
	}

	void GameScript::TargetUnit(const char *name) const
	{
		if (!name || !*name)
		{
			ELOG("No unit name given to TargetUnit function!");
			return;
		}

		auto player = ObjectMgr::GetActivePlayer();
		if (!player)
		{
			return;
		}

		const auto targetHandle = ObjectMgr::GetUnitHandleByName(name);
		if (!targetHandle)
		{
			ELOG("Unable to find target unit " << name);
			return;
		}

		player->SetTargetUnit(ObjectMgr::Get<GameUnitC>(targetHandle->GetGuid()));
	}

	void GameScript::LootSlot(int32 slot, bool force) const
	{
		if (slot < 1 || slot > GetNumLootItems())
		{
			ELOG("Unable to loot: Invalid slot " << slot);
			return;
		}

		if (m_lootClient.HasMoney() && slot == 1)
		{
			m_realmConnector.LootMoney();
		}
		else
		{
			// Map UI slot to server slot
			int32 serverSlot = MapUISlotToServerSlot(slot);
			if (serverSlot < 0)
			{
				ELOG("Unable to loot: Invalid server slot mapping for UI slot " << slot);
				return;
			}

			const LootClient::LootItem* item = m_lootClient.GetLootItem(serverSlot);
			if (!item || item->count == 0)
			{
				ELOG("Unable to loot: Missing loot item for server slot " << serverSlot);
				return;
			}

			if (item->lootType != loot_slot_type::AllowLoot && item->lootType != loot_slot_type::Owner)
			{
				FrameManager::Get().TriggerLuaEvent("GAME_ERROR", "EQUIP_ERR_LOOT_CANT_LOOT_THAT_NOW");
				return;
			}

			// Loot item from server slot
			m_realmConnector.AutoStoreLootItem(serverSlot);
		}

		// TODO
	}

	int32 GameScript::GetNumLootItems() const
	{
		// Count money slot if present
		int32 count = 0;
		if (m_lootClient.HasMoney())
		{
			count = 1;
		}

		// Count non-looted items
		for (uint32 i = 0; i < m_lootClient.GetNumLootItems(); ++i)
		{
			const LootClient::LootItem *item = m_lootClient.GetLootItem(i);
			if (item && item->itemInfo && item->count > 0) // Non-looted item
			{
				count++;
			}
		}

		return count;
	}

	bool GameScript::LootSlotIsItem(const uint32 slot) const
	{
		if (slot < 1)
		{
			return false;
		}

		if (m_lootClient.HasMoney())
		{
			if (slot == 1)
			{
				return false;
			}

			// Check if there's a valid (non-looted) item at this slot
			return GetLootSlotItem(slot) != nullptr;
		}

		// Check if there's a valid (non-looted) item at this slot
		return GetLootSlotItem(slot) != nullptr;
	}

	bool GameScript::LootSlotIsCoin(const uint32 slot) const
	{
		if (slot < 1)
		{
			return false;
		}

		if (!m_lootClient.HasMoney() || slot != 1)
		{
			return false;
		}

		return true;
	}

	int32 GameScript::GetLootSlotType(const uint32 slot) const
	{
		if (slot < 1)
		{
			return loot_slot_type::Locked;
		}

		if (m_lootClient.HasMoney() && slot == 1)
		{
			return loot_slot_type::AllowLoot;
		}

		const int32 serverSlot = MapUISlotToServerSlot(static_cast<int32>(slot));
		if (serverSlot < 0)
		{
			return loot_slot_type::Locked;
		}

		const LootClient::LootItem* item = m_lootClient.GetLootItem(serverSlot);
		if (!item || item->count == 0)
		{
			return loot_slot_type::Locked;
		}

		return item->lootType;
	}

	void GameScript::GetLootSlotInfo(uint32 slot, String &out_icon, String &out_text, int32 &out_count) const
	{
		if (slot < 1 || static_cast<int32>(slot) > GetNumLootItems())
		{
			out_icon = "";
			out_text = "";
			out_count = 0;
			return;
		}

		if (m_lootClient.HasMoney() && slot == 1)
		{
			out_icon = "Interface/Icons/Items/Tex_spare_parts_11_b.htex";
			out_text = m_lootClient.GetLootMoneyString();
			out_count = 1;
			return;
		}

		// Map UI slot to server slot
		int32 serverSlot = MapUISlotToServerSlot(slot);
		if (serverSlot < 0)
		{
			out_icon = "";
			out_text = "";
			out_count = 0;
			return;
		}

		LootClient::LootItem *item = m_lootClient.GetLootItem(serverSlot);
		if (!item || !item->itemInfo || item->count == 0)
		{
			out_icon = "";
			out_text = "";
			out_count = 0;
			return;
		}

		if (const auto *displayData = m_project.itemDisplays.getById(item->itemInfo->displayId))
		{
			out_icon = displayData->icon();
		}
		else
		{
			out_icon = "";
		}

		out_text = item->itemInfo->name;
		out_count = item->count;
	}

	const ItemInfo *GameScript::GetLootSlotItem(uint32 slot) const
	{
		if (slot < 1 || static_cast<int32>(slot) > GetNumLootItems())
		{
			return nullptr;
		}

		if (m_lootClient.HasMoney() && slot == 1)
		{
			return nullptr;
		}

		// Map UI slot to server slot
		int32 serverSlot = MapUISlotToServerSlot(slot);
		if (serverSlot < 0)
		{
			return nullptr;
		}

		LootClient::LootItem *item = m_lootClient.GetLootItem(serverSlot);
		if (!item || !item->itemInfo || item->count == 0)
		{
			return nullptr;
		}

		return item->itemInfo;
	}

	void GameScript::CloseLoot() const
	{
		m_lootClient.CloseLoot();
	}

	int32 GameScript::GetContainerNumSlots(int32 container) const
	{
		if (container < 0 || container >= player_inventory_slots::End - player_inventory_slots::Start)
		{
			return 0;
		}

		// Check if the container is a bag
		uint16 slotId = (static_cast<uint16>(player_inventory_slots::Bag_0) << 8) | static_cast<uint16>(container + player_inventory_slots::Start);
		std::shared_ptr<GameItemC> item = GetItemFromSlot("player", slotId);
		if (!item)
		{
			return 0;
		}

		std::shared_ptr<GameBagC> bag = std::dynamic_pointer_cast<GameBagC>(item);
		if (!bag)
		{
			return 0;
		}

		return bag->Get<uint32>(object_fields::NumSlots);
	}

	int32 GameScript::GetBankBagNumSlots(int32 container) const
	{
		if (container < 0 || container >= player_bank_bag_slots::End - player_bank_bag_slots::Start)
		{
			return 0;
		}

		// Check if the container is a bag
		const uint16 slotId = (static_cast<uint16>(player_inventory_slots::Bag_0) << 8) | static_cast<uint16>(container + player_bank_bag_slots::Start);
		const std::shared_ptr<GameItemC> item = GetItemFromSlot("player", slotId);
		if (!item)
		{
			return 0;
		}

		const std::shared_ptr<GameBagC> bag = std::dynamic_pointer_cast<GameBagC>(item);
		if (!bag)
		{
			return 0;
		}

		return bag->Get<uint32>(object_fields::NumSlots);
	}

	void GameScript::BuyVendorItem(uint32 slot, uint8 count) const
	{
		m_vendorClient.BuyItem(slot, count);
	}

	void GameScript::AddAttributePoint(uint32 attribute) const
	{
		if (attribute >= MaxAttributes || !m_project.attributes.getById(attribute))
		{
			ELOG("AddAttributePoint: Unknown attribute id " << attribute);
			return;
		}

		m_realmConnector.AddAttributePoint(attribute);
	}

	void GameScript::SetLevelUpAttributeGains(const std::array<int32, MaxAttributes>& gains)
	{
		g_levelUpAttributeGains = gains;
	}

	const char *GameScript::GetItemSpellTriggerType(const ItemInfo *item, int32 index)
	{
		if (item == nullptr || index < 0 || index >= std::size(item->spells))
		{
			return nullptr;
		}

		static const char *s_triggerTypeNames[] = {
			"ON_USE",
			"ON_EQUIP",
			"HIT_CHANCE"};

		if (item->spells[index].triggertype > std::size(s_triggerTypeNames))
		{
			return nullptr;
		}

		return s_triggerTypeNames[item->spells[index].triggertype];
	}

	const proto_client::SpellEntry *GameScript::GetItemSpell(const ItemInfo *item, int32 index)
	{
		if (item == nullptr || index < 0 || index >= std::size(item->spells))
		{
			return nullptr;
		}

		return m_project.spells.getById(item->spells[index].spellId);
	}

	void GameScript::PlaySound(const char *sound) const
	{
		if (!sound || !*sound)
		{
			ELOG("Usage: PlaySound(\"soundFile\")");
			return;
		}

		if (const SoundIndex index = m_audio.CreateSound(sound, SoundType::Sound2D); index != InvalidSound)
		{
			ChannelIndex channel = InvalidChannel;
			m_audio.PlaySound(index, &channel, 1.0f, SoundCategory::Interface);
		}
	}

	void GameScript::Script_ReviveMe() const
	{
		m_realmConnector.SendReviveRequest();
	}

	// Helper function to map from UI slot (compact, 1-based) to server item slot (0-based with gaps)
	int32 GameScript::MapUISlotToServerSlot(int32 uiSlot) const
	{
		// Account for money slot
		if (m_lootClient.HasMoney())
		{
			if (uiSlot == 1)
			{
				return -1; // Money slot, not an item
			}
			uiSlot--; // Remove money slot offset
		}

		// Now find the uiSlot-th non-looted item
		int32 nonLootedCount = 0;
		for (uint32 serverSlot = 0; serverSlot < m_lootClient.GetNumLootItems(); ++serverSlot)
		{
			const LootClient::LootItem *item = m_lootClient.GetLootItem(serverSlot);
			if (item && item->itemInfo && item->count > 0) // Non-looted item
			{
				nonLootedCount++;
				if (nonLootedCount == uiSlot)
				{
					return static_cast<int32>(serverSlot);
				}
			}
		}

		return -1; // Slot not found
	}
}
