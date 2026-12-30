// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "game_player_c.h"

#include "game/glide_stats.h"
#include "glider_display.h"

#include "floor_surface_query.h"
#include "footstep_audio.h"
#include "net_client.h"
#include "object_mgr.h"
#include "sound_entry_player.h"
#include "unit_movement.h"
#include "base/clock.h"
#include "client_data/project.h"
#include "game/emote_defs.h"
#include "game/inventory_fields.h"
#include "game/item.h"
#include "game/guild_info.h"
#include "game/spell.h"
#include "log/default_log_levels.h"
#include "audio/audio.h"
#include "scene_graph/material_manager.h"
#include "scene_graph/scene.h"
#include "scene_graph/tag_point.h"
#include "scene_graph/entity.h"
#include "scene_graph/skeleton.h"
#include "scene_graph/animation.h"
#include "scene_graph/animation_notify.h"
#include "scene_graph/animation_state.h"
#include "shared/client_data/proto_client/item_display.pb.h"

#include <random>

namespace mmo
{
	GamePlayerC::~GamePlayerC()
	{
		ClearAllAttachments();
	}

	void GamePlayerC::Deserialize(io::Reader& reader, bool complete)
	{
		GameUnitC::Deserialize(reader, complete);

		if (complete)
		{
			if (!(reader >> m_configuration))
			{
				ELOG("Failed to read player configuration");
			}

			// Also puts on the equipment, as soon as the model is there.
			RequestDisplayUpdate();

			// The visible items, not the inventory slots: the server keeps those of other players private.
			m_equipmentChangedHandler = RegisterMirrorHandler(object_fields::VisibleItem1_CREATOR, VisibleItemFieldStride * player_equipment_slots::Count_, *this, &GamePlayerC::OnEquipmentChanged);

			m_gliderChangedHandler = RegisterMirrorHandler(object_fields::VisibleGlider_0, 1, *this, &GamePlayerC::OnGliderChanged);
			OnGliderChanged(GetGuid());

			m_guildChangedHandler = RegisterMirrorHandler(object_fields::Guild, 2, *this, &GamePlayerC::OnGuildChanged);
			OnGuildChanged(GetGuid());

			m_unitFlagsChangedHandler = RegisterMirrorHandler(object_fields::Flags, 1, *this, &GamePlayerC::OnUnitFlagsChanged);
		}

		m_netDriver.GetPlayerName(GetGuid(), std::static_pointer_cast<GamePlayerC>(shared_from_this()));
	}

	void GamePlayerC::TakeOver(io::Reader& reader)
	{
		GameUnitC::TakeOver(reader);

		// The looks chosen at creation never change, so the model stays as it is.
		if (!(reader >> m_configuration))
		{
			ELOG("Failed to read player configuration");
		}
	}

	void GamePlayerC::Update(const float deltaTime)
	{
		GameUnitC::Update(deltaTime);
	}

	void GamePlayerC::OnFieldsApplied()
	{
		GameUnitC::OnFieldsApplied();

		if (!PredictsRegeneration())
		{
			return;
		}

		// The server writes Vigor only on transitions; each write is the new anchor. This runs
		// before the fieldsChanged handlers, so nothing reads a stale prediction in between.
		if (WasChanged(object_fields::Vigor) || WasChanged(object_fields::MaxVigor))
		{
			m_vigorPredictor.Anchor(Get<float>(object_fields::Vigor), Get<float>(object_fields::MaxVigor), GetAsyncTimeMs());
		}

		if (WasChanged(object_fields::Breath) || WasChanged(object_fields::MaxBreath) || WasChanged(object_fields::BreathRate))
		{
			AnchorBreath();
		}
	}

	void GamePlayerC::AnchorBreath()
	{
		m_breathPredictor.Anchor(Get<float>(object_fields::Breath), Get<float>(object_fields::MaxBreath),
			Get<float>(object_fields::BreathRate), GetAsyncTimeMs());
	}

	void GamePlayerC::InitializeFieldMap()
	{
		m_fieldMap.Initialize(object_fields::PlayerFieldCount);
	}

	const String& GamePlayerC::GetName() const
	{
		if (m_name.empty())
		{
			return GameObjectC::GetName();
		}

		return m_name;
	}

	void GamePlayerC::SetName(const String& name)
	{
		m_name = name;
		RefreshUnitName();
	}

	uint8 GamePlayerC::GetAttributeCost(const uint32 attribute) const
	{
		return GetAttributeByte(object_fields::AttributePointCost, attribute);
	}

	uint8 GamePlayerC::GetAssignedAttributePoints(const uint32 attribute) const
	{
		return GetAttributeByte(object_fields::AttributePointsAssigned, attribute);
	}

	uint8 GamePlayerC::GetAttributeByte(const uint32 firstField, const uint32 attribute) const
	{
		if (attribute >= MaxAttributes)
		{
			return 0;
		}

		// Four 8-bit values per 32 bit field
		const uint32 packed = Get<uint32>(firstField + attribute / 4);
		return (packed >> ((attribute % 4) * 8)) & 0xFF;
	}

	void GamePlayerC::NotifyItemData(const ItemInfo& data)
	{
		// The glider is drawn by the glider visual, not as a worn item.
		if (data.inventoryType == inventory_type::Glider)
		{
			if (data.id == Get<uint32>(object_fields::VisibleGlider_0))
			{
				const proto_client::ItemDisplayEntry* display = m_project.itemDisplays.getById(data.displayId);
				SetGliderAttachment(display
					? ResolveGliderAttachment(*display, Get<uint32>(object_fields::DisplayId), &ResolveModelMeshFile)
					: std::nullopt);

				// The glider's glide stats, as the server applies them (see GamePlayerS::ApplyItemStats).
				ApplyGliderTraversalSettings(ApplyGlideModifiers(TraversalSettings(), GetGlideModifiers(data)));
			}
			return;
		}

		if (data.displayId == 0)
		{
			return;
		}

		// Check the equipped entry, since the shirt's item data can arrive before the armor's.
		const uint32 chestEntry = Get<uint32>(GetVisibleItemField(player_equipment_slots::Chest));
		const auto displaysItem = [this, chestEntry, itemId = static_cast<uint32>(data.id)](uint8 slot)
		{
			return ShouldShowEquipmentSlot(slot, chestEntry != 0) && Get<uint32>(GetVisibleItemField(slot)) == itemId;
		};

		// Guard against stale async callbacks: if this item is no longer in any visible
		// equipment slot, a previous OnEquipmentChanged cycle already replaced the slot
		// contents. Applying its display effects now would corrupt the current entity state
		// (e.g. hiding hair sub-entities that were restored by a later Apply call).
		{
			bool isEquipped = false;
			for (uint8 i = 0; i < player_equipment_slots::Count_; ++i)
			{
				if (displaysItem(i))
				{
					// Remember the resolved display id per slot so UI model frames can mirror the
					// character's appearance without going through the item cache themselves.
					m_equipmentDisplayIds[i] = data.displayId;
					isEquipped = true;
				}
			}
			if (!isEquipped)
			{
				return;
			}
		}

		// If this item occupies the main-hand slot, derive the auto attack animation from its
		// weapon subclass. Non-weapon subclasses simply have no attack animation, which makes
		// the unit fall back to the unarmed attack.
		{
			if (displaysItem(player_equipment_slots::Mainhand))
			{
				std::vector<String> attackAnimations;
				String readyAnimation;
				if (const auto* subclass = m_project.itemSubclasses.getById(data.itemSubclass))
				{
					attackAnimations.assign(subclass->attackanimation().begin(), subclass->attackanimation().end());
					readyAnimation = subclass->readyanimation();
				}
				SetWeaponAttackAnimations(attackAnimations);
				SetWeaponReadyAnimation(readyAnimation);

				// Remember the subclass itself: the auto attack sound resolution needs it
				// on every swing, not just when the equipment changes.
				m_mainHandSubclass = data.itemSubclass;

				// Classify the main-hand weapon so the animation controller can pick
				// weapon-specific combat idle override sets from the animation profile.
				m_weaponClass = data.inventoryType == inventory_type::TwoHandedWeapon
					? anim_weapon_class::TwoHanded : anim_weapon_class::OneHanded;
			}

			// If this item occupies the off-hand slot, derive the dedicated off-hand auto attack
			// animations from its weapon subclass (used for dual-wield off-hand swings).
			if (displaysItem(player_equipment_slots::Offhand))
			{
				std::vector<String> offhandAttackAnimations;
				if (const auto* subclass = m_project.itemSubclasses.getById(data.itemSubclass))
				{
					offhandAttackAnimations.assign(subclass->offhand_attackanimation().begin(), subclass->offhand_attackanimation().end());
				}
				SetOffhandWeaponAttackAnimations(offhandAttackAnimations);
				m_offHandSubclass = data.itemSubclass;
			}

			// The chest slot decides what the wearer sounds like when struck.
			if (chestEntry == static_cast<uint32>(data.id))
			{
				m_chestSubclass = data.itemSubclass;
			}
		}

		const auto* displayData = m_project.itemDisplays.getById(data.displayId);
		if (!displayData || !m_entity)
		{
			return;
		}

		// The same weapon can be worn in both hands, so apply the display once per slot it occupies.
		for (uint8 i = 0; i < player_equipment_slots::Count_; ++i)
		{
			if (displaysItem(i))
			{
				ApplyItemDisplay(m_scene, *m_entity, Get<uint32>(object_fields::DisplayId), data.displayId, *displayData, IsWeaponDrawn(), GetItemHandForSlot(i), m_itemAttachments);
			}
		}

		equipmentVisualsChanged();
	}

	void GamePlayerC::NotifyGuildInfo(const GuildInfo* guild)
	{
		if (guild == m_guild)
		{
			return;
		}

		m_guild = guild;
		RefreshUnitName();
	}

	const String& GamePlayerC::GetGuildName() const
	{
		static const String s_emptyGuildName;
		return m_guild ? m_guild->name : s_emptyGuildName;
	}

	const proto_client::ClassEntry* GamePlayerC::GetClass() const
	{
		const uint32 classId = Get<uint32>(object_fields::Class); // Ensure
		return m_project.classes.getById(classId);
	}

	const proto_client::RaceEntry* GamePlayerC::GetRace() const
	{
		return m_project.races.getById(Get<uint32>(object_fields::Race));
	}

	const proto_client::ClassEntry* GamePlayerC::GetKnownClassEntry(const size_t index) const
	{
		if (index >= m_knownClasses.size())
		{
			return nullptr;
		}

		return m_project.classes.getById(m_knownClasses[index].classId);
	}

	bool GamePlayerC::KnowsEmote(const uint32 emoteId) const
	{
		const proto_client::EmoteEntry* emote = m_project.emotes.getById(emoteId);
		if (!emote)
		{
			return false;
		}

		if ((emote->flags() & emote_flags::DefaultKnown) != 0)
		{
			return true;
		}

		return m_knownEmoteIds.contains(emoteId);
	}

	void GamePlayerC::SetupSceneObjects()
	{
		GameUnitC::SetupSceneObjects();

		// Register footstep handlers for animations (no-op while a deferred model is still being read)
		RegisterFootstepHandlers();

		// Refresh collider
		UpdateCollider();
	}

	void GamePlayerC::OnDisplayIdChanged()
	{
		// Worn items hang off the bones of the previous model, which do not survive a mesh change.
		ClearAllAttachments();

		GameUnitC::OnDisplayIdChanged();

		// We need to ensure our footstep handlers are registered for the new model
		RegisterFootstepHandlers();

		// The new model starts undressed.
		OnEquipmentChanged(GetGuid());
	}

	void GamePlayerC::OnDeferredDisplayApplied()
	{
		// The collider was set up against no model while it was read.
		UpdateCollider();
	}

	void GamePlayerC::RefreshDisplay()
	{
	}

	void GamePlayerC::OnGuildChanged(uint64)
	{
		const uint64 guildId = Get<uint64>(object_fields::Guild);
		if (guildId != 0)
		{
			const auto strong = std::static_pointer_cast<GamePlayerC>(shared_from_this());
			m_netDriver.OnGuildChanged(strong, guildId);
		}
		else if (m_guild)
		{
			m_guild = nullptr;
			RefreshUnitName();
		}
	}

	void GamePlayerC::RefreshUnitName()
	{
		if (!m_nameComponent)
		{
			return;
		}

		std::ostringstream strm;
		strm << GetName();
		if (m_guild && !m_guild->name.empty())
		{
			strm << "\n<" << m_guild->name << ">";
		}

		m_nameComponent->SetText(strm.str());
	}

	void GamePlayerC::ClearAllAttachments()
	{
		if (!m_entity)
		{
			m_itemAttachments.clear();
			return;
		}

		ClearItemDisplayAttachments(m_scene, *m_entity, m_itemAttachments);
	}

	void GamePlayerC::OnUnitFlagsChanged(uint64)
	{
		const bool drawn = IsWeaponDrawn();
		if (drawn == m_weaponsDrawn)
		{
			return;
		}

		m_weaponsDrawn = drawn;
		RefreshWeaponAttachmentBones();
	}

	void GamePlayerC::RefreshWeaponAttachmentBones()
	{
		if (!m_entity)
		{
			return;
		}

		RefreshItemDisplayAttachmentBones(*m_entity, m_itemAttachments, m_weaponsDrawn);
	}

	void GamePlayerC::ApplyGliderTraversalSettings(const TraversalSettings& settings)
	{
		SetTraversalSettings(settings);
		m_vigorPredictor.SetSettings(settings);
	}

	void GamePlayerC::OnGliderChanged(uint64)
	{
		// Base settings until the new glider's item data arrives, so no previous glider's stats linger.
		ApplyGliderTraversalSettings(TraversalSettings());

		const uint32 gliderEntry = Get<uint32>(object_fields::VisibleGlider_0);
		if (gliderEntry == 0)
		{
			SetGliderAttachment(std::nullopt);
			return;
		}

		// NotifyItemData resolves the look once the item data is known.
		m_netDriver.GetItemData(gliderEntry, std::static_pointer_cast<GamePlayerC>(shared_from_this()));
	}

	void GamePlayerC::OnEquipmentChanged(uint64)
	{
		// First ensure customization options are applied to properly display the character
		if (!m_customizationDefinition)
		{
			return;
		}

		// Reset entity to default configuration
		m_entity->ResetSubEntities();

		ClearAllAttachments();
		m_equipmentDisplayIds.fill(0);

		// Capture the current draw state as the baseline; attachments are (re)created against it as
		// their item data arrives, so a later flag flip is detected correctly.
		m_weaponsDrawn = IsWeaponDrawn();

		// Reset to unarmed; the main-hand and off-hand weapons (if any) re-apply their attack and
		// ready animations once their item data arrives via NotifyItemData.
		SetWeaponAttackAnimations({});
		SetOffhandWeaponAttackAnimations({});
		m_mainHandSubclass = 0;
		m_offHandSubclass = 0;
		m_chestSubclass = 0;
		SetWeaponReadyAnimation(String());
		m_weaponClass = anim_weapon_class::Unarmed;

		m_configuration.Apply(*this, *m_customizationDefinition);

		// Now apply each visible item slot
		size_t pendingItems = 0, totalItems = 0;

		static constexpr size_t visibleItemFields = object_fields::VisibleItem2_CREATOR - object_fields::VisibleItem1_CREATOR;

		for (uint16 i = 0; i < player_equipment_slots::Count_; ++i)
		{
			const uint32 itemEntry = Get<uint32>(object_fields::VisibleItem1_0 + i * visibleItemFields);
			if (itemEntry == 0)
			{
				continue;
			}

			m_netDriver.GetItemData(itemEntry, std::static_pointer_cast<GamePlayerC>(shared_from_this()));
		}

		// Notify listeners about the (now empty) equipment visuals; each item re-applies and
		// notifies again once its display data arrives.
		equipmentVisualsChanged();

		// A new model may pick another variant of the glider's display.
		OnGliderChanged(GetGuid());
	}

	void GamePlayerC::RegisterFootstepHandlers()
	{
		if (!m_entity || !m_entity->HasSkeleton())
		{
			return;
		}

		AnimationStateSet* animStateSet = m_entity->GetAllAnimationStates();
		if (!animStateSet)
		{
			return;
		}

		// Subscribe to notify signals from all animation states
		auto* skeleton = m_entity->GetSkeleton().get();
		if (!skeleton)
		{
			return;
		}
		
		// Reset notification connections
		m_animNotifyConnections.disconnect();

		const uint16 numAnims = skeleton->GetNumAnimations();
		for (uint16 i = 0; i < numAnims; ++i)
		{
			Animation* anim = skeleton->GetAnimation(i);
			if (!anim)
			{
				continue;
			}
			
			AnimationState* animState = animStateSet->GetAnimationState(anim->GetName());
			if (!animState)
			{
				continue;
			}

			// Capture weak_ptr to prevent circular reference
			std::weak_ptr weakSelf = std::static_pointer_cast<GamePlayerC>(shared_from_this());
			
			// Subscribe to the signal - filter footstep notifies in the callback
			m_animNotifyConnections += animState->notifyTriggered.connect([weakSelf](const AnimationNotify& notify, const String& animName, const AnimationState& state)
			{
				if (const auto self = weakSelf.lock())
				{
					// Only handle footstep notifies from animations with sufficient weight
					if (notify.GetType() == AnimationNotifyType::Footstep && state.GetWeight() >= 0.35f)
					{
						self->OnFootstep(notify);
					}
				}
			});
		}
	}

	void GamePlayerC::OnFootstep(const AnimationNotify& notify)
	{
		const Vector3 soundPosition = GetFootstepSoundPosition(GetPosition(),
			m_unitMovement ? m_unitMovement->GetVelocity() : Vector3::Zero, IsControlledByLocalPlayer());

		// Resolve the surface type of the floor under the player and play its assigned
		// footstep sound entry. Anything unresolved falls back to the legacy sounds so
		// footsteps keep working while content is not authored yet.
		uint32 footstepSoundId = 0;

		const uint32 surfaceTypeId = ResolveFloorSurfaceType(m_scene, GetPosition(), m_entity);
		if (surfaceTypeId != 0)
		{
			if (const auto* surfaceType = m_project.surfaceTypes.getById(surfaceTypeId))
			{
				footstepSoundId = surfaceType->footstep_sound();
			}
		}

		if (footstepSoundId != 0 && m_soundEntryPlayer)
		{
			const ChannelIndex channel = m_soundEntryPlayer->PlayEntry(footstepSoundId, soundPosition);
			if (m_audio)
			{
				ConfigureFootstepChannel(*m_audio, channel, soundPosition - GetPosition(), IsControlledByLocalPlayer());
			}
			return;
		}

		PlayLegacyFootstepSound(soundPosition);
	}

	void GamePlayerC::PlayLegacyFootstepSound(const Vector3& soundPosition)
	{
		if (!m_audio)
		{
			return;
		}

		// Prepare list of available grass footstep sounds (6 variants)
		static const std::array<String, 6> footstepSounds = {
			"Sound/Character/Footsteps/ground_1.WAV",
			"Sound/Character/Footsteps/ground_2.WAV",
			"Sound/Character/Footsteps/ground_3.WAV",
			"Sound/Character/Footsteps/ground_4.WAV",
			"Sound/Character/Footsteps/ground_5.WAV",
			"Sound/Character/Footsteps/ground_6.WAV"
		};

		// Pick a random sound
		static std::random_device rd;
		static std::mt19937 gen(rd());
		std::uniform_int_distribution<> dis(0, static_cast<int>(footstepSounds.size()) - 1);
		const int randomIndex = dis(gen);

		// Find or create the sound
		const String& soundPath = footstepSounds[randomIndex];
		SoundIndex soundIndex = m_audio->FindSound(soundPath, SoundType::Sound3D);
		
		if (soundIndex == InvalidSound)
		{
			soundIndex = m_audio->CreateSound(soundPath, SoundType::Sound3D);
		}

		if (soundIndex != InvalidSound)
		{
			// Play the sound at the player's position; footsteps further away than the max
			// distance are culled entirely so distant units don't produce audible noise.
			ChannelIndex channelIndex = InvalidChannel;
			m_audio->PlaySound3D(soundIndex, &channelIndex, soundPosition, 1.0f, 12.0f, 0.8f);
			IChannelInstance* channel = m_audio->GetChannelInstance(channelIndex);
			if (channel)
			{
				std::uniform_real_distribution pitchDistribution(0.7f, 1.3f);
				channel->SetPitch(pitchDistribution(gen));
				channel->SetVolume(0.35f);
				ConfigureFootstepChannel(*m_audio, channelIndex, soundPosition - GetPosition(), IsControlledByLocalPlayer());
			}
		}
	}
}
