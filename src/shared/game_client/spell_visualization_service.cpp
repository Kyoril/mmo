// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "spell_visualization_service.h"
#include "game_unit_c.h"
#include "object_mgr.h"
#include "base/clock.h"
#include "sound_entry_player.h"
#include "spell_visual_rules.h"
#include "log/default_log_levels.h"
#include "scene_graph/animation_state.h"
#include "scene_graph/scene.h"
#include "scene_graph/scene_node.h"
#include "scene_graph/particle_emitter.h"
#include "scene_graph/particle_emitter_serializer.h"
#include "scene_graph/ribbon_trail.h"
#include "scene_graph/light.h"
#include "scene_graph/skeleton.h"
#include "scene_graph/tag_point.h"
#include "scene_graph/material_manager.h"
#include "assets/asset_registry.h"

#include <algorithm>

namespace mmo
{
    namespace
    {
        /// How long a zone stays on screen past its announced end when no SpellZoneEnd arrives.
        constexpr float GroundZoneGraceSeconds = 1.0f;

        /// Longest a ground effect may take to fade out before it is destroyed regardless.
        constexpr float GroundEffectMaxFadeSeconds = 4.0f;

        /// Attaches a kit effect (particles, light, ribbon) to the bone the kit names. When the
        /// model lacks that bone or has no skeleton at all, the effect goes on a child node at
        /// the height the bone would roughly have (spell_visual::MissingBoneHeightFraction)
        /// instead of the model's feet. Kits without a bone attach at the actor's origin.
        void AttachToKitBone(const proto_client::SpellKit& kit, Entity& entity, SceneNode& sceneNode,
            MovableObject& object, const String& nodeName, std::vector<SceneNode*>& effectNodes)
        {
            const bool wantsBone = kit.has_attach_bone() && !kit.attach_bone().empty();
            if (wantsBone && entity.HasSkeleton())
            {
                const auto skeleton = entity.GetSkeleton();
                if (skeleton && skeleton->HasBone(kit.attach_bone()))
                {
                    entity.AttachObjectToBone(kit.attach_bone(), object);
                    return;
                }
            }

            SceneNode* childNode = sceneNode.CreateChildSceneNode(nodeName + "_Node");
            if (wantsBone)
            {
                const AABB& bounds = entity.GetWorldBoundingBox(true);
                const float height = bounds.max.y - bounds.min.y;
                const float scaleY = sceneNode.GetDerivedScale().y;
                if (height > 0.0f && scaleY > 0.0f)
                {
                    const float targetY = bounds.min.y + height * spell_visual::MissingBoneHeightFraction(kit.attach_bone());
                    childNode->SetPosition(Vector3(0.0f, (targetY - sceneNode.GetDerivedPosition().y) / scaleY, 0.0f));
                }
            }

            childNode->AttachObject(object);
            effectNodes.push_back(childNode);
        }
    }

    SpellVisualizationService& SpellVisualizationService::Get()
    {
        static SpellVisualizationService instance;
        return instance;
    }

    void SpellVisualizationService::Initialize(const proto_client::Project& project,
                                               IAudio* audioPlayer,
                                               SoundEntryPlayer* soundEntryPlayer)
    {
        m_project = &project;
        m_audioPlayer = audioPlayer;
        m_soundEntryPlayer = soundEntryPlayer;
    }

    uint32 SpellVisualizationService::ToProtoEventValue(Event e)
    {
        switch (e)
        {
        case Event::StartCast:
        {
            return static_cast<uint32>(proto_client::START_CAST);
        }
        case Event::CancelCast:
        {
            return static_cast<uint32>(proto_client::CANCEL_CAST);
        }
        case Event::Casting:
        {
            return static_cast<uint32>(proto_client::CASTING);
        }
        case Event::CastSucceeded:
        {
            return static_cast<uint32>(proto_client::CAST_SUCCEEDED);
        }
        case Event::Impact:
        {
            return static_cast<uint32>(proto_client::IMPACT);
        }
        case Event::AuraApplied:
        {
            return static_cast<uint32>(proto_client::AURA_APPLIED);
        }
        case Event::AuraRemoved:
        {
            return static_cast<uint32>(proto_client::AURA_REMOVED);
        }
        case Event::AuraTick:
        {
            return static_cast<uint32>(proto_client::AURA_TICK);
        }
        case Event::AuraIdle:
        {
            return static_cast<uint32>(proto_client::AURA_IDLE);
        }
        case Event::Channeling:
        {
            return static_cast<uint32>(proto_client::CHANNELING);
        }
        case Event::GroundActive:
        {
            return static_cast<uint32>(proto_client::GROUND_ACTIVE);
        }
        case Event::GroundExpired:
        {
            return static_cast<uint32>(proto_client::GROUND_EXPIRED);
        }
        default:
        {
            return static_cast<uint32>(proto_client::START_CAST);
        }
        }
    }

    void SpellVisualizationService::Apply(Event event, const proto_client::SpellEntry& spell, GameUnitC* caster, const std::vector<GameUnitC*>& targets)
    {
        // If no visualization referenced we do nothing (backward compatibility).
        if (!spell.has_visualization_id())
        {
            return;
        }

        // Resolve project
        if (m_project == nullptr)
        {
            WLOG("SpellVisualizationService not initialized with a project; skipping visualization application.");
            return;
        }

        // Lookup visualization entry by id
        const auto* vis = m_project->spellVisualizations.getById(spell.visualization_id());
        if (vis == nullptr)
        {
            WLOG("SpellVisualizationService: visualization id " << spell.visualization_id() << " not found for spell " << spell.id());
            return;
        }

        ApplyVisualization(event, *vis, spell.id(), caster, targets);
    }

    void SpellVisualizationService::ApplyById(Event event, const uint32 visualizationId, GameUnitC* actor,
        const std::vector<GameUnitC*>& targets)
    {
        if (m_project == nullptr)
        {
            WLOG("SpellVisualizationService not initialized with a project; skipping visualization application.");
            return;
        }

        const auto* vis = m_project->spellVisualizations.getById(visualizationId);
        if (vis == nullptr)
        {
            WLOG("SpellVisualizationService: visualization id " << visualizationId << " not found");
            return;
        }

        // Effects are tracked per (actor, spellId), but a visualization played by id has no spell.
        // The high bit is set so the synthetic key can never collide with a real spell id, which
        // keeps a visual played this way from cancelling the effects of an actual spell on the
        // same unit.
        ApplyVisualization(event, *vis, SyntheticSpellId(visualizationId), actor, targets);
    }

    uint32 SpellVisualizationService::SyntheticSpellId(const uint32 visualizationId)
    {
        return 0x80000000u | visualizationId;
    }

    bool SpellVisualizationService::IsSyntheticSpellId(const uint32 spellId)
    {
        return (spellId & 0x80000000u) != 0;
    }

    void SpellVisualizationService::ApplyVisualization(Event event, const proto_client::SpellVisualization& visualization,
        const uint32 spellId, GameUnitC* caster, const std::vector<GameUnitC*>& targets)
    {
        const auto* vis = &visualization;

        const uint32 key = ToProtoEventValue(event);
        const auto& eventMap = vis->kits_by_event();
        const auto it = eventMap.find(key);
        
        const bool hasKits = (it != eventMap.end() && it->second.kits_size() > 0);
        const bool isTerminatingEvent = (event == Event::CancelCast || event == Event::CastSucceeded);
        
        // Handle terminating events - stop active animations and clean up
        if (caster != nullptr && isTerminatingEvent)
        {
            // While a channel runs, the loop animation and loop sound belong to it: the channel
            // spell's own SpellGo and those of the spells it triggers (every tick for Fire
            // Barrage) arrive mid-channel. EndChannel releases them.
            const bool casterChanneling = IsChanneling(caster->GetGuid());

            const uint64 casterGuid = caster->GetGuid();

            // Clear the locked loop animation (e.g. cast channel animation), but only when it
            // belongs to the spell that is ending: a proc healing its owner mid-cast raises
            // CastSucceeded on the casting unit and must not cut its casting animation.
            if (!casterChanneling && m_castLoopOwners.Release(casterGuid, spellId))
            {
                caster->SetLockedLoopAnimation(nullptr);
            }

            auto animIt = m_activeSpellAnimations.find(casterGuid);
            if (animIt != m_activeSpellAnimations.end() && animIt->second.spellId == spellId)
            {
                // Cancel the one-shot animation properly through GameUnitC
                // This ensures proper state management and prevents T-pose
                if (!hasKits)
                {
                    caster->CancelOneShotAnimation();
                }
                
                m_activeSpellAnimations.erase(animIt);
            }
            
            // Fade out any looped sound for this caster (smooth transition)
            if (!casterChanneling)
            {
                FadeOutLoopedSoundForActor(caster->GetGuid());
            }
            
            // Remove tints for this spell on the caster
            RemoveTintFromActor(*caster, spellId);

            // Clean up the cast-phase visual effects (hand glows, channel loops). Impact and
            // aura effects on the caster are left alone: a self-heal's impact lands on the
            // caster around this event, and an aura's idle loop must survive a recast.
            CleanupEffectsForActor(casterGuid, spellId, EffectPhase::Cast);
        }
        
        if (!hasKits)
        {
            // No kits to apply, we're done
            return;
        }

        const bool isInstantEvent = (event == Event::CancelCast || event == Event::CastSucceeded || event == Event::Impact || event == Event::AuraTick);
        const bool castPhase = spell_visual::IsCastPhaseEvent(key);

        const proto_client::SpellKitList& kitList = it->second;

        // Apply kits by scope
        for (const auto& kit : kitList.kits())
        {
            const proto_client::KitScope scope = kit.has_scope() ? kit.scope() : proto_client::CASTER;
            auto applyToList = [&](GameUnitC* unit)
            {
                if (!unit)
                {
                    return;
                }

                // Kits with a delay are queued and fired from Update() once their delay elapsed.
                if (kit.delay_ms() > 0)
                {
                    PendingKit pending;
                    pending.kit = kit;
                    pending.actorGuid = unit->GetGuid();
                    pending.spellId = spellId;
                    pending.visualizationId = vis->id();
                    pending.instantEvent = isInstantEvent;
                    pending.castPhase = castPhase;
                    pending.remainingSeconds = kit.delay_ms() / 1000.0f;
                    m_pendingKits.push_back(std::move(pending));
                    return;
                }

                ApplyKitToActor(*vis, kit, *unit, spellId, isInstantEvent, castPhase);
            };

            if (scope == proto_client::CASTER)
            {
                applyToList(caster);
            }
            else
            {
                for (GameUnitC* target : targets)
                {
                    applyToList(target);
                }
            }
        }

        // No legacy caster notifications - visualization is fully data-driven
    }

    void SpellVisualizationService::ApplyKitToActor(const proto_client::SpellVisualization& vis,
                                                     const proto_client::SpellKit& kit,
                                                     GameUnitC& actor,
                                                     uint32 spellId,
                                                     bool instantEvent,
                                                     bool castPhase)
    {
        // A visualization played by id (level up and friends) has no spell behind it, so nothing
        // will ever raise the lifecycle event that tears these down: a tint would stay on the
        // actor for the rest of the session, a ribbon trail would keep its effect record alive
        // for ever, and a looping sound or locked loop animation would never be released. Skip
        // them and say so, rather than leaking silently.
        const bool selfTerminatingOnly = IsSyntheticSpellId(spellId);
        const bool kitLoops = kit.has_loop() && kit.loop();

        if (selfTerminatingOnly && kitLoops)
        {
            WLOG("Spell visualization " << vis.id() << " is played by id but has a looping kit;"
                " looping kits are skipped because nothing can stop them. Use a one-shot kit.");
            return;
        }

        // Apply animation if specified
        ApplyAnimationToActor(kit, actor, spellId);

        // Catalog-backed sounds. Preferred over the legacy file-path list: SoundEntryPlayer
        // applies the entry's category, 3D distances, volume, pitch variance and shuffle-bag
        // file selection. A kit sets one or the other, never both.
        if (m_soundEntryPlayer && m_audioPlayer && kit.sound_ids_size() > 0)
        {
            const Vector3 actorPosition = actor.GetPosition();
            const bool isLooped = kit.has_loop() && kit.loop();

            for (const uint32 soundId : kit.sound_ids())
            {
                if (isLooped)
                {
                    const uint64 guid = actor.GetGuid();

                    // Only one looped sound per actor at a time, matching the legacy path.
                    FadeOutLoopedSoundForActor(guid);

                    const ChannelIndex channel = m_soundEntryPlayer->PlayEntry(soundId, actorPosition);
                    if (channel == InvalidChannel)
                    {
                        continue;
                    }

                    // Start silent so Update can fade the loop in.
                    if (IChannelInstance* channelInstance = m_audioPlayer->GetChannelInstance(channel))
                    {
                        channelInstance->SetVolume(0.0f);
                    }

                    LoopedSoundHandle loopHandle;
                    loopHandle.audioHandle = channel;
                    loopHandle.spellId = vis.id();
                    loopHandle.event = Event::Casting;
                    loopHandle.currentVolume = 0.0f;
                    loopHandle.targetVolume = m_soundEntryPlayer->GetEntryVolume(soundId);
                    loopHandle.fadeSpeed = 3.0f;
                    m_loopedSounds[guid] = loopHandle;
                }
                else
                {
                    // PlayEntry already applied the entry's volume and pitch; leave the
                    // channel alone so the authored transient survives.
                    m_soundEntryPlayer->PlayEntry(soundId, actorPosition);
                }
            }
        }
        // Play sounds using the audio interface
        else if (m_audioPlayer && kit.sounds_size() > 0)
        {
            const bool isLooped = kit.has_loop() && kit.loop();
            const Vector3 actorPosition = actor.GetPosition();
            
            for (const auto& snd : kit.sounds())
            {
                if (isLooped)
                {
                    const uint64 guid = actor.GetGuid();
                    // Fade out any existing looped sound for this actor (only one loop per actor at a time)
                    FadeOutLoopedSoundForActor(guid);
                    
                    // Create looped 3D sound
                    SoundIndex soundIdx = m_audioPlayer->FindSound(snd, SoundType::SoundLooped3D);
                    if (soundIdx == InvalidSound)
                    {
                        soundIdx = m_audioPlayer->CreateSound(snd, SoundType::SoundLooped3D);
                    }
                    
                    if (soundIdx != InvalidSound)
                    {
                        ChannelIndex channel = InvalidChannel;
                        m_audioPlayer->PlaySound3D(soundIdx, &channel, actorPosition, 10.0f, 50.0f);
                        if (channel != InvalidChannel)
                        {
                            // Start at zero volume for fade-in
                            if (IChannelInstance* channelInstance = m_audioPlayer->GetChannelInstance(channel))
                            {
                                channelInstance->SetVolume(0.0f);
                            }

                            LoopedSoundHandle loopHandle;
                            loopHandle.audioHandle = channel;
                            loopHandle.spellId = vis.id();
                            loopHandle.event = Event::Casting;
                            loopHandle.currentVolume = 0.0f;
                            loopHandle.targetVolume = 1.0f;
                            loopHandle.fadeSpeed = 3.0f; // Fade in over ~0.33 seconds
                            m_loopedSounds[guid] = loopHandle;
                        }
                    }
                }
                else
                {
                    // Create one-shot 3D sound
                    SoundIndex soundIdx = m_audioPlayer->FindSound(snd, SoundType::Sound3D);
                    if (soundIdx == InvalidSound)
                    {
                        soundIdx = m_audioPlayer->CreateSound(snd, SoundType::Sound3D);
                    }
                    if (soundIdx != InvalidSound)
                    {
                        ChannelIndex channel = InvalidChannel;
                        m_audioPlayer->PlaySound3D(soundIdx, &channel, actorPosition, 5.0f, 30.0f);
                        if (channel != InvalidChannel)
                        {
                            // Preserve the authored transient of short one-shot impacts.
                            if (IChannelInstance* channelInstance = m_audioPlayer->GetChannelInstance(channel))
                            {
                                channelInstance->SetVolume(1.0f);
                            }
                        }
                    }
                }
            }
        }

        // Apply tint to the actor. A timed tint removes itself, so it is safe even for a
        // visualization played by id.
        const bool timedTint = kit.has_tint() && kit.tint().duration_ms() > 0;
        if (selfTerminatingOnly && kit.has_tint() && !timedTint)
        {
            WLOG("Spell visualization " << vis.id() << " is played by id; its tint is skipped"
                " because nothing would ever remove it.");
        }
        else
        {
            ApplyTintToActor(kit, actor, spellId);
        }

        // Spawn particle emitters
        ApplyParticlesToActor(kit, actor, spellId, castPhase);

        // Spawn point light
        ApplyLightToActor(kit, actor, spellId, instantEvent, castPhase);

        // Spawn ribbon trail
        if (selfTerminatingOnly && kit.has_ribbon_trail())
        {
            WLOG("Spell visualization " << vis.id() << " is played by id; its ribbon trail is"
                " skipped because nothing would ever destroy it.");
        }
        else
        {
            ApplyRibbonTrailToActor(kit, actor, spellId, castPhase);
        }
    }

    void SpellVisualizationService::ApplyAnimationToActor(const proto_client::SpellKit& kit, GameUnitC& actor, uint32 spellId)
    {
        if (!kit.has_animation_name())
        {
            return;
        }

        const std::string& animName = kit.animation_name();
        if (animName.empty())
        {
            return;
        }

        // Get the animation state from the entity
        Entity* entity = actor.GetEntity();
        if (!entity)
        {
            return;
        }

        AnimationState* animState = entity->GetAnimationState(animName);
        if (!animState)
        {
            // A rig legitimately lacking a clip is not an error: the orc skeletons carry
            // none of the Use* clips the Open visualizations name, and a shared
            // visualization has to degrade quietly rather than log once per cast.
            DLOG("Animation '" << animName << "' not found on entity");
            return;
        }

        // Determine if this is a looped or one-shot animation
        const bool isLooped = kit.has_loop() && kit.loop();
        animState->SetLoop(isLooped);

        // Apply duration if specified (for one-shot animations)
        if (!isLooped && kit.has_duration_ms())
        {
            const float durationSeconds = static_cast<float>(kit.duration_ms()) / 1000.0f;
            const float animLength = animState->GetLength();
            if (animLength > 0.0f && durationSeconds > 0.0f)
            {
                // Adjust playback speed to match desired duration
                const float playRate = animLength / durationSeconds;
                animState->SetPlayRate(playRate);
            }
        }

        // Play the animation
        if (isLooped)
        {
            // For looped animations, lock as the target state so movement animations can't evict it
            actor.SetLockedLoopAnimation(animState);

            // Remember who owns the slot, so only this spell's terminating event releases it.
            m_castLoopOwners.Set(actor.GetGuid(), spellId);
        }
        else
        {
            // For one-shot animations, play as overlay and track it for potential cancellation
            actor.PlayOneShotAnimation(animState);
            
            // Track this animation so it can be canceled by subsequent events from the same spell
            const uint64 actorGuid = actor.GetGuid();
            ActiveSpellAnimation& activeAnim = m_activeSpellAnimations[actorGuid];
            activeAnim.spellId = spellId;
            activeAnim.animState = animState;
        }
    }

    void SpellVisualizationService::StopLoopedSoundForActor(const uint64 actorGuid, const uint32 visualizationId)
    {
        const auto it = m_loopedSounds.find(actorGuid);
        if (it != m_loopedSounds.end() && it->second.spellId == visualizationId)
        {
            StopLoopedSoundForActor(actorGuid);
        }
    }

    void SpellVisualizationService::StopLoopedSoundForActor(uint64 actorGuid)
    {
        auto it = m_loopedSounds.find(actorGuid);
        if (it != m_loopedSounds.end())
        {
            if (m_audioPlayer && it->second.audioHandle != InvalidChannel)
            {
                m_audioPlayer->StopSound(&it->second.audioHandle);
            }
            m_loopedSounds.erase(it);
        }
    }

    void SpellVisualizationService::Reset()
    {
        if (m_audioPlayer)
        {
            for (auto& [guid, handle] : m_loopedSounds)
            {
                if (handle.audioHandle != InvalidChannel)
                {
                    m_audioPlayer->StopSound(&handle.audioHandle);
                }
            }

            for (FadingSound& sound : m_fadingSounds)
            {
                if (sound.channel != InvalidChannel)
                {
                    m_audioPlayer->StopSound(&sound.channel);
                }
            }
        }

        m_loopedSounds.clear();
        m_fadingSounds.clear();
        m_activeSpellAnimations.clear();
        m_castLoopOwners.Clear();
        m_activeEffects.clear();
        m_fadingLights.clear();
        m_tintPulses.clear();
        m_pendingKits.clear();
        m_channels.clear();
        m_groundZones.clear();
        m_groundBursts.clear();
    }

    bool SpellVisualizationService::IsChanneling(const uint64 casterGuid)
    {
        const auto it = m_channels.find(casterGuid);
        if (it == m_channels.end())
        {
            return false;
        }

        if (GetAsyncTimeMs() > it->second.expiresAt)
        {
            EndChannel(casterGuid);
            return false;
        }

        return true;
    }

    void SpellVisualizationService::BeginChannel(const proto_client::SpellEntry& spell, GameUnitC& caster, const GameTime durationMs)
    {
        // A new channel replaces whatever the caster was channeling before.
        EndChannel(caster.GetGuid());

        if (!m_project || !spell.has_visualization_id())
        {
            return;
        }

        const auto* vis = m_project->spellVisualizations.getById(spell.visualization_id());
        if (!vis)
        {
            return;
        }

        const auto it = vis->kits_by_event().find(static_cast<uint32>(proto_client::CHANNELING));
        if (it == vis->kits_by_event().end() || it->second.kits_size() == 0)
        {
            return;
        }

        ActiveChannel& channel = m_channels[caster.GetGuid()];
        channel.spellId = spell.id();
        channel.visualizationId = vis->id();
        // Grace for latency and the end packet trailing the last tick.
        constexpr GameTime ChannelEndGraceMs = 2000;
        channel.expiresAt = GetAsyncTimeMs() + durationMs + ChannelEndGraceMs;

        // Tracked under the channel key, so neither the spell's cast-end nor its aura removal
        // touches these effects.
        ApplyVisualization(Event::Channeling, *vis, spell_visual::ChannelKey(spell.id()), &caster, {});
    }

    void SpellVisualizationService::EndChannel(const uint64 casterGuid)
    {
        const auto channelIt = m_channels.find(casterGuid);
        if (channelIt == m_channels.end())
        {
            return;
        }

        const ActiveChannel channel = channelIt->second;
        m_channels.erase(channelIt);

        const uint32 channelKey = spell_visual::ChannelKey(channel.spellId);
        m_castLoopOwners.Forget(casterGuid);

        if (const auto actor = ObjectMgr::Get<GameUnitC>(casterGuid))
        {
            actor->SetLockedLoopAnimation(nullptr);
            RemoveTintFromActor(*actor, channelKey);
        }

        // Only the channel's own loop: LoopedSoundHandle::spellId holds the visualization id.
        if (const auto soundIt = m_loopedSounds.find(casterGuid);
            soundIt != m_loopedSounds.end() && soundIt->second.spellId == channel.visualizationId)
        {
            FadeOutLoopedSoundForActor(casterGuid);
        }

        CleanupEffectsForActor(casterGuid, channelKey, EffectPhase::Any);
    }

    void SpellVisualizationService::ForgetActor(GameUnitC& actor)
    {
        const uint64 guid = actor.GetGuid();
        const auto isOfActor = [guid](const auto& entry) { return entry.actorGuid == guid; };

        FadeOutLoopedSoundForActor(guid);
        m_channels.erase(guid);
        m_castLoopOwners.Forget(guid);
        m_activeSpellAnimations.erase(guid);
        std::erase_if(m_pendingKits, isOfActor);
        std::erase_if(m_tintPulses, isOfActor);
        std::erase_if(m_fadingLights, isOfActor);

        Scene& scene = actor.GetScene();
        for (const ActiveSpellEffect& effect : m_activeEffects)
        {
            if (!isOfActor(effect))
            {
                continue;
            }

            for (ParticleSystem* emitter : effect.particles)
            {
                scene.DestroyParticleEmitter(*emitter);
            }
            for (Light* light : effect.lights)
            {
                scene.DestroyLight(*light);
            }
            for (const EffectRibbon& ribbon : effect.ribbonTrails)
            {
                scene.DestroyRibbonTrail(*ribbon.trail);
            }
            for (SceneNode* node : effect.effectNodes)
            {
                scene.DestroySceneNode(*node);
            }
        }
        std::erase_if(m_activeEffects, isOfActor);
    }

    void SpellVisualizationService::FadeOutLoopedSoundForActor(uint64 actorGuid)
    {
        auto it = m_loopedSounds.find(actorGuid);
        if (it != m_loopedSounds.end())
        {
            // Move the looped sound to the fading sounds list so it can fade out
            // while a new sound can be added for this actor
            if (it->second.audioHandle != InvalidChannel)
            {
                FadingSound fadingSound;
                fadingSound.channel = it->second.audioHandle;
                fadingSound.currentVolume = it->second.currentVolume;
                fadingSound.targetVolume = 0.0f;
                fadingSound.fadeSpeed = 2.0f; // Fade out over ~0.5 seconds
                fadingSound.markedForRemoval = false;
                m_fadingSounds.push_back(fadingSound);
            }
            
            // Remove from the looped sounds map so a new looped sound can be added
            m_loopedSounds.erase(it);
        }
    }

    void SpellVisualizationService::Update(float deltaTime)
    {
        // Fire delayed kits whose delay elapsed. Runs before the audio early-out
        // because delayed kits must work without an audio player as well.
        for (auto it = m_pendingKits.begin(); it != m_pendingKits.end(); )
        {
            it->remainingSeconds -= deltaTime;
            if (it->remainingSeconds > 0.0f)
            {
                ++it;
                continue;
            }

            if (m_project)
            {
                if (const auto* vis = m_project->spellVisualizations.getById(it->visualizationId))
                {
                    // Re-resolve the actor by guid; it may have despawned during the delay.
                    if (const auto actor = ObjectMgr::Get<GameUnitC>(it->actorGuid))
                    {
                        ApplyKitToActor(*vis, it->kit, *actor, it->spellId, it->instantEvent, it->castPhase);
                    }
                }
            }

            it = m_pendingKits.erase(it);
        }

        UpdateTintPulses(deltaTime);
        UpdateGroundZones(deltaTime);

		// One-shot impacts on targets do not receive a caster completion event.
		// Retire their finished emitters here so repeated hits cannot accumulate them.
		for (auto effectIt = m_activeEffects.begin(); effectIt != m_activeEffects.end(); )
		{
			const auto actor = ObjectMgr::Get<GameUnitC>(effectIt->actorGuid);
			if (!actor)
			{
				++effectIt;
				continue;
			}

			Scene& scene = actor->GetScene();
			for (auto particleIt = effectIt->particles.begin(); particleIt != effectIt->particles.end(); )
			{
				if ((*particleIt)->IsFinished())
				{
					auto* node = (*particleIt)->GetParentSceneNode();
					scene.DestroyParticleEmitter(**particleIt);
					particleIt = effectIt->particles.erase(particleIt);
					const auto nodeIt = std::find(effectIt->effectNodes.begin(), effectIt->effectNodes.end(), node);
					if (nodeIt != effectIt->effectNodes.end())
					{
						scene.DestroySceneNode(**nodeIt);
						effectIt->effectNodes.erase(nodeIt);
					}
				}
				else
				{
					++particleIt;
				}
			}

			// Timed ribbon trails (melee blade arcs) retire themselves: stop emitting after their
			// emit duration, destroy once their last segment has faded.
			for (auto ribbonIt = effectIt->ribbonTrails.begin(); ribbonIt != effectIt->ribbonTrails.end(); )
			{
				if (ribbonIt->emitDuration <= 0.0f)
				{
					++ribbonIt;
					continue;
				}

				ribbonIt->elapsed += deltaTime;
				const auto phase = spell_visual::TimedRibbonPhase(ribbonIt->elapsed, ribbonIt->emitDuration, ribbonIt->segmentLifetime);
				if (phase == spell_visual::RibbonPhase::Expired)
				{
					ribbonIt->trail->Stop();
					scene.DestroyRibbonTrail(*ribbonIt->trail);
					ribbonIt = effectIt->ribbonTrails.erase(ribbonIt);
					continue;
				}

				if (phase == spell_visual::RibbonPhase::Fading && ribbonIt->trail->IsPlaying())
				{
					ribbonIt->trail->Stop();
				}

				++ribbonIt;
			}

			if (effectIt->particles.empty() && effectIt->lights.empty() && effectIt->ribbonTrails.empty())
			{
				for (auto* node : effectIt->effectNodes)
				{
					scene.DestroySceneNode(*node);
				}
				effectIt = m_activeEffects.erase(effectIt);
			}
			else
			{
				++effectIt;
			}
		}

        if (!m_audioPlayer)
        {
            return;
        }

        // Update looped sounds fading
        for (auto it = m_loopedSounds.begin(); it != m_loopedSounds.end(); )
        {
            LoopedSoundHandle& handle = it->second;
            
            if (handle.audioHandle == InvalidChannel)
            {
                it = m_loopedSounds.erase(it);
                continue;
            }

            IChannelInstance* channelInstance = m_audioPlayer->GetChannelInstance(handle.audioHandle);
            if (!channelInstance)
            {
                it = m_loopedSounds.erase(it);
                continue;
            }

            // Lerp volume toward target
            if (handle.currentVolume < handle.targetVolume)
            {
                handle.currentVolume += handle.fadeSpeed * deltaTime;
                if (handle.currentVolume >= handle.targetVolume)
                {
                    handle.currentVolume = handle.targetVolume;
                }
            }
            else if (handle.currentVolume > handle.targetVolume)
            {
                handle.currentVolume -= handle.fadeSpeed * deltaTime;
                if (handle.currentVolume <= handle.targetVolume)
                {
                    handle.currentVolume = handle.targetVolume;
                }
            }

            channelInstance->SetVolume(handle.currentVolume);

            // If faded out completely, stop the sound and remove
            if (handle.currentVolume <= 0.0f && handle.targetVolume <= 0.0f)
            {
                m_audioPlayer->StopSound(&handle.audioHandle);
                it = m_loopedSounds.erase(it);
            }
            else
            {
                ++it;
            }
        }

        // Update one-shot sounds fading
        for (auto& fadingSound : m_fadingSounds)
        {
            if (fadingSound.channel == InvalidChannel)
            {
                fadingSound.markedForRemoval = true;
                continue;
            }

            IChannelInstance* channelInstance = m_audioPlayer->GetChannelInstance(fadingSound.channel);
            if (!channelInstance)
            {
                fadingSound.markedForRemoval = true;
                continue;
            }

            // Lerp volume toward target
            if (fadingSound.currentVolume < fadingSound.targetVolume)
            {
                fadingSound.currentVolume += fadingSound.fadeSpeed * deltaTime;
                if (fadingSound.currentVolume >= fadingSound.targetVolume)
                {
                    fadingSound.currentVolume = fadingSound.targetVolume;
                }
            }
            else if (fadingSound.currentVolume > fadingSound.targetVolume)
            {
                fadingSound.currentVolume -= fadingSound.fadeSpeed * deltaTime;
                if (fadingSound.currentVolume <= fadingSound.targetVolume)
                {
                    fadingSound.currentVolume = fadingSound.targetVolume;
                }
            }

            channelInstance->SetVolume(fadingSound.currentVolume);

            // If faded out completely, stop the sound and mark for removal
            if (fadingSound.currentVolume <= 0.0f && fadingSound.targetVolume <= 0.0f)
            {
                m_audioPlayer->StopSound(&fadingSound.channel);
                fadingSound.markedForRemoval = true;
            }
        }

        // Remove sounds that are done
        m_fadingSounds.erase(
            std::remove_if(m_fadingSounds.begin(), m_fadingSounds.end(),
                [](const FadingSound& fs) { return fs.markedForRemoval; }),
            m_fadingSounds.end());

        // Update fading lights
        for (auto it = m_fadingLights.begin(); it != m_fadingLights.end(); )
        {
            if (!it->light)
            {
                it = m_fadingLights.erase(it);
                continue;
            }

            if (it->fadingOut)
            {
                it->currentIntensity -= it->fadeOutSpeed * deltaTime;
                if (it->currentIntensity <= 0.0f)
                {
                    it->currentIntensity = 0.0f;
                    it->light->SetIntensity(0.0f);

                    // Find the scene via the actor and destroy the light
                    auto actor = ObjectMgr::Get<GameUnitC>(it->actorGuid);
                    if (actor)
                    {
                        Scene& scene = actor->GetScene();
                        scene.DestroyLight(*it->light);
                    }

                    // Remove from effect tracking
                    for (auto& effect : m_activeEffects)
                    {
                        for (auto litIt = effect.lights.begin(); litIt != effect.lights.end(); ++litIt)
                        {
                            if (*litIt == it->light)
                            {
                                effect.lights.erase(litIt);
                                break;
                            }
                        }
                    }

                    // Clean up empty effects (destroy remaining scene nodes)
                    for (auto effIt = m_activeEffects.begin(); effIt != m_activeEffects.end(); )
                    {
                        if (effIt->particles.empty() && effIt->lights.empty() &&
                            effIt->ribbonTrails.empty())
                        {
                            auto effActor = ObjectMgr::Get<GameUnitC>(effIt->actorGuid);
                            if (effActor)
                            {
                                Scene& effScene = effActor->GetScene();
                                for (auto* node : effIt->effectNodes)
                                {
                                    if (node)
                                    {
                                        effScene.DestroySceneNode(*node);
                                    }
                                }
                            }
                            effIt = m_activeEffects.erase(effIt);
                        }
                        else
                        {
                            ++effIt;
                        }
                    }

                    it = m_fadingLights.erase(it);
                    continue;
                }

                it->light->SetIntensity(it->currentIntensity);
            }
            else
            {
                if (it->currentIntensity < it->targetIntensity)
                {
                    it->currentIntensity += it->fadeInSpeed * deltaTime;
                    if (it->currentIntensity >= it->targetIntensity)
                    {
                        it->currentIntensity = it->targetIntensity;
                    }
                    it->light->SetIntensity(it->currentIntensity);
                }
                else if (it->autoFadeOut && it->fadeOutSpeed > 0.0f)
                {
                    // Fade-in is complete and this is an instant event — auto-trigger fade-out
                    it->fadingOut = true;
                }
            }

            ++it;
        }
    }

    void SpellVisualizationService::ApplyTintToActor(const proto_client::SpellKit& kit, GameUnitC& actor, uint32 spellId)
    {
        if (!kit.has_tint())
        {
            return;
        }

        const auto& tintProto = kit.tint();

        if (tintProto.duration_ms() > 0)
        {
            // A timed pulse: tracked under its own key and faded by UpdateTintPulses, so it
            // needs no lifecycle event to end and never disturbs a persistent tint.
            const uint64 guid = actor.GetGuid();
            const uint32 tintKey = spell_visual::TimedTintKey(spellId);

            // Re-triggering restarts the pulse rather than stacking a second one.
            std::erase_if(m_tintPulses, [guid, tintKey](const TintPulse& pulse)
            {
                return pulse.actorGuid == guid && pulse.tintKey == tintKey;
            });

            TintPulse pulse;
            pulse.actorGuid = guid;
            pulse.tintKey = tintKey;
            pulse.r = tintProto.r();
            pulse.g = tintProto.g();
            pulse.b = tintProto.b();
            pulse.a = tintProto.a();
            pulse.durationSeconds = static_cast<float>(tintProto.duration_ms()) / 1000.0f;
            m_tintPulses.push_back(pulse);

            // Start dark; the next Update ramps it in.
            actor.AddSpellTint(tintKey, Vector4(pulse.r, pulse.g, pulse.b, 0.0f));
            return;
        }

        const Vector4 tintColor(tintProto.r(), tintProto.g(), tintProto.b(), tintProto.a());

        // Delegate to GameUnitC to manage tints
        actor.AddSpellTint(spellId, tintColor);
    }

    void SpellVisualizationService::UpdateTintPulses(const float deltaTime)
    {
        for (auto it = m_tintPulses.begin(); it != m_tintPulses.end(); )
        {
            const auto actor = ObjectMgr::Get<GameUnitC>(it->actorGuid);
            if (!actor)
            {
                it = m_tintPulses.erase(it);
                continue;
            }

            it->elapsedSeconds += deltaTime;
            if (it->elapsedSeconds >= it->durationSeconds)
            {
                actor->RemoveSpellTint(it->tintKey);
                it = m_tintPulses.erase(it);
                continue;
            }

            const float strength = spell_visual::TintPulseEnvelope(it->elapsedSeconds, it->durationSeconds);
            actor->AddSpellTint(it->tintKey, Vector4(it->r, it->g, it->b, it->a * strength));
            ++it;
        }
    }

    SpellVisualizationService::ActiveSpellEffect& SpellVisualizationService::GetOrCreateEffect(const uint64 actorGuid, const uint32 spellId, const bool castPhase)
    {
        for (auto& e : m_activeEffects)
        {
            if (e.actorGuid == actorGuid && e.spellId == spellId && e.castPhase == castPhase)
            {
                return e;
            }
        }

        ActiveSpellEffect& effect = m_activeEffects.emplace_back();
        effect.spellId = spellId;
        effect.actorGuid = actorGuid;
        effect.castPhase = castPhase;
        return effect;
    }

    void SpellVisualizationService::RemoveTintFromActor(GameUnitC& actor, uint32 spellId)
    {
        // Delegate to GameUnitC to manage tints
        actor.RemoveSpellTint(spellId);
    }

    void SpellVisualizationService::ApplyParticlesToActor(const proto_client::SpellKit& kit, GameUnitC& actor, uint32 spellId, const bool castPhase)
    {
        if (kit.particles_size() == 0)
        {
            return;
        }

        Entity* entity = actor.GetEntity();
        SceneNode* sceneNode = actor.GetSceneNode();
        if (!entity || !sceneNode)
        {
            return;
        }

        Scene& scene = actor.GetScene();
        const uint64 guid = actor.GetGuid();

        ActiveSpellEffect* effect = &GetOrCreateEffect(guid, spellId, castPhase);

        for (int i = 0; i < kit.particles_size(); ++i)
        {
            const auto& particlePath = kit.particles(i);
            if (particlePath.empty())
            {
                continue;
            }

            try
            {
                const String emitterName = "SpellParticle_" + std::to_string(m_effectCounter++);
                ParticleEmitter* emitter = scene.CreateParticleEmitter(emitterName);
                if (!emitter)
                {
                    continue;
                }

                // Load the particle system (one or more emitters) from the .hpar file.
                const auto file = AssetRegistry::OpenFile(particlePath);
                if (file)
                {
                    io::StreamSource source(*file);
                    io::Reader reader(source);

                    ParticleSystemSerializer serializer;
                    ParticleSystemParameters params;
                    if (serializer.Deserialize(params, reader))
                    {
                        emitter->SetSystemParameters(params);
                    }
                }

                // Attach to the bone if specified (or to where it would be on a model without it)
                AttachToKitBone(kit, *entity, *sceneNode, *emitter, emitterName, effect->effectNodes);

                emitter->Play();
                effect->particles.push_back(emitter);
            }
            catch (const std::exception& e)
            {
                ELOG("Failed to spawn spell particle '" << particlePath << "': " << e.what());
            }
        }
    }

    void SpellVisualizationService::ApplyLightToActor(const proto_client::SpellKit& kit, GameUnitC& actor, uint32 spellId, bool instantEvent, const bool castPhase)
    {
        if (!kit.has_light())
        {
            return;
        }

        Entity* entity = actor.GetEntity();
        SceneNode* sceneNode = actor.GetSceneNode();
        if (!entity || !sceneNode)
        {
            return;
        }

        Scene& scene = actor.GetScene();
        const uint64 guid = actor.GetGuid();

        ActiveSpellEffect* effect = &GetOrCreateEffect(guid, spellId, castPhase);

        try
        {
            const auto& lightConfig = kit.light();
            const String lightName = "SpellLight_" + std::to_string(m_effectCounter++);

            const float targetIntensity = lightConfig.intensity();
            const float fadeInTime = lightConfig.has_fade_in_time() ? lightConfig.fade_in_time() : 0.3f;
            const float fadeOutTime = lightConfig.has_fade_out_time() ? lightConfig.fade_out_time() : 0.5f;

            Light& light = scene.CreateLight(lightName, LightType::Point);
            light.SetColor(Vector4(lightConfig.r(), lightConfig.g(), lightConfig.b(), 1.0f));
            light.SetRange(lightConfig.range());
            light.SetFogScattering(lightConfig.fog_scattering());

            // Start at 0 intensity if fading in, otherwise full intensity
            if (fadeInTime > 0.0f)
            {
                light.SetIntensity(0.0f);
            }
            else
            {
                light.SetIntensity(targetIntensity);
            }

            // Attach to the bone if specified (or to where it would be on a model without it)
            AttachToKitBone(kit, *entity, *sceneNode, light, lightName, effect->effectNodes);

            effect->lights.push_back(&light);

            // Track for fading
            FadingLight fl;
            fl.light = &light;
            fl.actorGuid = guid;
            fl.currentIntensity = (fadeInTime > 0.0f) ? 0.0f : targetIntensity;
            fl.targetIntensity = targetIntensity;
            fl.fadeInSpeed = (fadeInTime > 0.0f) ? (targetIntensity / fadeInTime) : 0.0f;
            fl.fadeOutSpeed = (fadeOutTime > 0.0f) ? (targetIntensity / fadeOutTime) : 0.0f;
            fl.fadingOut = false;
            fl.autoFadeOut = instantEvent;
            m_fadingLights.push_back(fl);
        }
        catch (const std::exception& e)
        {
            ELOG("Failed to spawn spell light: " << e.what());
        }
    }

    void SpellVisualizationService::ApplyRibbonTrailToActor(const proto_client::SpellKit& kit, GameUnitC& actor, uint32 spellId, const bool castPhase)
    {
        if (!kit.has_ribbon_trail())
        {
            return;
        }

        Entity* entity = actor.GetEntity();
        SceneNode* sceneNode = actor.GetSceneNode();
        if (!entity || !sceneNode)
        {
            return;
        }

        Scene& scene = actor.GetScene();
        const uint64 guid = actor.GetGuid();

        ActiveSpellEffect* effect = &GetOrCreateEffect(guid, spellId, castPhase);

        try
        {
            const auto& trailConfig = kit.ribbon_trail();
            const String trailName = "SpellRibbon_" + std::to_string(m_effectCounter++);

            RibbonTrail* trail = scene.CreateRibbonTrail(trailName);
            if (!trail)
            {
                return;
            }

            // Configure ribbon trail parameters
            RibbonTrailParameters params;
            params.initialWidth = trailConfig.initial_width();
            params.finalWidth = trailConfig.final_width();
            params.initialColor = Vector4(trailConfig.initial_r(), trailConfig.initial_g(),
                trailConfig.initial_b(), trailConfig.initial_a());
            params.finalColor = Vector4(trailConfig.final_r(), trailConfig.final_g(),
                trailConfig.final_b(), trailConfig.final_a());
            params.segmentLifetime = trailConfig.segment_lifetime();
            params.maxSegments = trailConfig.max_segments();
            params.segmentInterval = std::max(0.005f, trailConfig.segment_interval());
            trail->SetParameters(params);

            // Load material if specified
            if (trailConfig.has_material_name() && !trailConfig.material_name().empty())
            {
                auto material = MaterialManager::Get().Load(trailConfig.material_name());
                if (material)
                {
                    trail->SetMaterial(material);
                }
            }
            else
            {
                trail->SetMaterial(RibbonTrail::GetDefaultMaterial(true));
            }

            // Attach to the bone if specified (or to where it would be on a model without it)
            AttachToKitBone(kit, *entity, *sceneNode, *trail, trailName, effect->effectNodes);

            trail->Play();

            EffectRibbon ribbon;
            ribbon.trail = trail;
            ribbon.emitDuration = std::max(0.0f, trailConfig.emit_duration());
            ribbon.segmentLifetime = trailConfig.segment_lifetime();
            effect->ribbonTrails.push_back(ribbon);
        }
        catch (const std::exception& e)
        {
            ELOG("Failed to spawn spell ribbon trail: " << e.what());
        }
    }

    std::vector<ParticleSystem*> SpellVisualizationService::PlayKitAtPosition(const proto_client::SpellKit& kit, Scene& scene,
        SceneNode& node, const Vector3& position, ChannelIndex* loopChannel, std::vector<GroundLight>& lights)
    {
        const bool isLooped = kit.has_loop() && kit.loop();

        if (kit.has_light())
        {
            const auto& config = kit.light();
            Light& light = scene.CreateLight("GroundLight_" + std::to_string(m_effectCounter++), LightType::Point);
            light.SetColor(Vector4(config.r(), config.g(), config.b(), 1.0f));
            light.SetRange(config.range());
            light.SetFogScattering(config.fog_scattering());
            light.SetIntensity(0.0f);
            node.AttachObject(light);

            GroundLight groundLight;
            groundLight.light = &light;
            groundLight.target = config.intensity();
            groundLight.fadeInSpeed = config.fade_in_time() > 0.0f ? config.intensity() / config.fade_in_time() : 1000.0f;
            groundLight.fadeOutSpeed = config.fade_out_time() > 0.0f ? config.intensity() / config.fade_out_time() : 1000.0f;
            lights.push_back(groundLight);
        }

        if (m_soundEntryPlayer && m_audioPlayer)
        {
            for (const uint32 soundId : kit.sound_ids())
            {
                ChannelIndex channel = m_soundEntryPlayer->PlayEntry(soundId, position);
                if (!isLooped || !loopChannel || channel == InvalidChannel)
                {
                    continue;
                }

                // One loop per zone, like one loop per actor elsewhere in this service.
                if (*loopChannel != InvalidChannel)
                {
                    m_audioPlayer->StopSound(loopChannel);
                }
                *loopChannel = channel;
            }
        }

        std::vector<ParticleSystem*> spawned;
        for (const auto& particlePath : kit.particles())
        {
            if (particlePath.empty())
            {
                continue;
            }

            const String emitterName = "GroundParticle_" + std::to_string(m_effectCounter++);
            ParticleEmitter* emitter = scene.CreateParticleEmitter(emitterName);
            if (!emitter)
            {
                continue;
            }

            if (const auto file = AssetRegistry::OpenFile(particlePath))
            {
                io::StreamSource source(*file);
                io::Reader reader(source);

                ParticleSystemSerializer serializer;
                ParticleSystemParameters params;
                if (serializer.Deserialize(params, reader))
                {
                    emitter->SetSystemParameters(params);
                }
            }
            else
            {
                ELOG("Failed to open ground particle " << particlePath);
            }

            node.AttachObject(*emitter);
            emitter->Play();
            spawned.push_back(emitter);
        }

        return spawned;
    }

    void SpellVisualizationService::BeginGroundZone(const uint32 zoneId, const proto_client::SpellEntry& spell, Scene& scene,
        const Vector3& position, const GameTime durationMs)
    {
        if (!m_project || !spell.has_visualization_id())
        {
            return;
        }

        const auto* vis = m_project->spellVisualizations.getById(spell.visualization_id());
        if (!vis)
        {
            return;
        }

        // A zone id the server reuses replaces whatever is still shown under it.
        EndGroundZone(zoneId, false);

        GroundZone zone;
        zone.zoneId = zoneId;
        zone.visualizationId = vis->id();
        zone.scene = &scene;
        zone.position = position;
        zone.remainingSeconds = static_cast<float>(durationMs) / 1000.0f + GroundZoneGraceSeconds;
        zone.node = scene.GetRootSceneNode().CreateChildSceneNode("GroundZone_" + std::to_string(m_effectCounter++));
        zone.node->SetPosition(position);

        const auto it = vis->kits_by_event().find(static_cast<uint32>(proto_client::GROUND_ACTIVE));
        if (it != vis->kits_by_event().end())
        {
            for (const auto& kit : it->second.kits())
            {
                auto particles = PlayKitAtPosition(kit, scene, *zone.node, position, &zone.loopChannel, zone.lights);
                zone.particles.insert(zone.particles.end(), particles.begin(), particles.end());
            }
        }

        m_groundZones.push_back(zone);
    }

    void SpellVisualizationService::EndGroundZone(const uint32 zoneId, const bool expired)
    {
        const auto it = std::find_if(m_groundZones.begin(), m_groundZones.end(),
            [zoneId](const GroundZone& zone) { return zone.zoneId == zoneId && !zone.ending; });
        if (it == m_groundZones.end())
        {
            return;
        }

        if (expired && m_project)
        {
            if (const auto* vis = m_project->spellVisualizations.getById(it->visualizationId))
            {
                const auto kits = vis->kits_by_event().find(static_cast<uint32>(proto_client::GROUND_EXPIRED));
                if (kits != vis->kits_by_event().end())
                {
                    GroundBurst burst;
                    burst.scene = it->scene;
                    burst.node = it->scene->GetRootSceneNode().CreateChildSceneNode("GroundBurst_" + std::to_string(m_effectCounter++));
                    burst.node->SetPosition(it->position);
                    burst.fadeSeconds = GroundEffectMaxFadeSeconds;
                    for (const auto& kit : kits->second.kits())
                    {
                        // A detonation is a one-shot: there is no zone left to hold a loop.
                        auto particles = PlayKitAtPosition(kit, *it->scene, *burst.node, it->position, nullptr, burst.lights);
                        burst.particles.insert(burst.particles.end(), particles.begin(), particles.end());
                    }
                    m_groundBursts.push_back(burst);
                }
            }
        }

        BeginGroundZoneFade(*it);
    }

    void SpellVisualizationService::EndAllGroundZones()
    {
        for (GroundZone& zone : m_groundZones)
        {
            if (!zone.ending)
            {
                BeginGroundZoneFade(zone);
            }
        }
    }

    void SpellVisualizationService::BeginGroundZoneFade(GroundZone& zone)
    {
        zone.ending = true;
        zone.fadeSeconds = GroundEffectMaxFadeSeconds;

        // Stop spawning and let the live particles run out their lifetime: the marking fades
        // instead of vanishing in one frame.
        for (ParticleSystem* particles : zone.particles)
        {
            for (size_t i = 0; i < particles->GetEmitterCount(); ++i)
            {
                particles->GetEmitter(i)->Stop();
            }
        }

        if (m_audioPlayer && zone.loopChannel != InvalidChannel)
        {
            m_audioPlayer->StopSound(&zone.loopChannel);
        }

        for (GroundLight& light : zone.lights)
        {
            light.fadingOut = true;
        }
    }

    bool SpellVisualizationService::UpdateGroundLights(Scene& scene, std::vector<GroundLight>& lights, const float deltaTime)
    {
        for (auto it = lights.begin(); it != lights.end();)
        {
            if (it->fadingOut)
            {
                it->current -= it->fadeOutSpeed * deltaTime;
                if (it->current <= 0.0f)
                {
                    scene.DestroyLight(*it->light);
                    it = lights.erase(it);
                    continue;
                }
            }
            else
            {
                it->current = std::min(it->target, it->current + it->fadeInSpeed * deltaTime);
            }

            it->light->SetIntensity(it->current);
            ++it;
        }

        return lights.empty();
    }

    void SpellVisualizationService::UpdateGroundZones(const float deltaTime)
    {
        const auto allParticlesGone = [](const std::vector<ParticleSystem*>& systems)
        {
            for (const ParticleSystem* system : systems)
            {
                for (size_t i = 0; i < system->GetEmitterCount(); ++i)
                {
                    const EmitterInstance* emitter = system->GetEmitter(i);
                    if (emitter->GetParticleCount() > 0 || (emitter->IsEmitting() && !emitter->IsFinished()))
                    {
                        return false;
                    }
                }
            }
            return true;
        };

        const auto destroy = [](Scene& scene, SceneNode* node, std::vector<ParticleSystem*>& systems, std::vector<GroundLight>& lights)
        {
            for (ParticleSystem* system : systems)
            {
                scene.DestroyParticleEmitter(*system);
            }
            systems.clear();
            for (const GroundLight& light : lights)
            {
                scene.DestroyLight(*light.light);
            }
            lights.clear();
            if (node)
            {
                scene.DestroySceneNode(*node);
            }
        };

        for (auto it = m_groundZones.begin(); it != m_groundZones.end();)
        {
            const bool lightsGone = UpdateGroundLights(*it->scene, it->lights, deltaTime);
            if (!it->ending)
            {
                it->remainingSeconds -= deltaTime;
                if (it->remainingSeconds <= 0.0f)
                {
                    // SpellZoneEnd never came: we left sight of the zone, or it was lost.
                    BeginGroundZoneFade(*it);
                }
                ++it;
                continue;
            }

            it->fadeSeconds -= deltaTime;
            if (it->fadeSeconds <= 0.0f || (allParticlesGone(it->particles) && lightsGone))
            {
                destroy(*it->scene, it->node, it->particles, it->lights);
                it = m_groundZones.erase(it);
            }
            else
            {
                ++it;
            }
        }

        for (auto it = m_groundBursts.begin(); it != m_groundBursts.end();)
        {
            // A detonation's light is a flash: it turns around as soon as it peaked.
            for (GroundLight& light : it->lights)
            {
                if (!light.fadingOut && light.current >= light.target)
                {
                    light.fadingOut = true;
                }
            }

            const bool lightsGone = UpdateGroundLights(*it->scene, it->lights, deltaTime);
            it->fadeSeconds -= deltaTime;
            if (it->fadeSeconds <= 0.0f || (allParticlesGone(it->particles) && lightsGone))
            {
                destroy(*it->scene, it->node, it->particles, it->lights);
                it = m_groundBursts.erase(it);
            }
            else
            {
                ++it;
            }
        }
    }

    void SpellVisualizationService::CleanupEffectsForActor(const uint64 actorGuid, const uint32 spellId)
    {
        CleanupEffectsForActor(actorGuid, spellId, EffectPhase::Any);
    }

    void SpellVisualizationService::CleanupEffectsForActor(uint64 actorGuid, uint32 spellId, const EffectPhase phase)
    {
        const auto phaseMatches = [phase](const bool castPhase)
        {
            return phase == EffectPhase::Any || (phase == EffectPhase::Cast) == castPhase;
        };

        // Drop any not-yet-fired delayed kits for this actor, spell and phase
        std::erase_if(m_pendingKits, [actorGuid, spellId, &phaseMatches](const PendingKit& pending)
        {
            return pending.actorGuid == actorGuid && pending.spellId == spellId && phaseMatches(pending.castPhase);
        });

        for (auto it = m_activeEffects.begin(); it != m_activeEffects.end(); )
        {
            if (it->actorGuid == actorGuid && it->spellId == spellId && phaseMatches(it->castPhase))
            {
                // We need a Scene reference to destroy the objects.
                // Try to get it from ObjectMgr via the actor guid.
                Scene* scene = nullptr;
                auto actor = ObjectMgr::Get<GameUnitC>(actorGuid);
                if (actor)
                {
                    scene = &actor->GetScene();
                }

                if (scene)
                {
                    for (auto* emitter : it->particles)
                    {
                        if (emitter)
                        {
                            emitter->Stop();
                            scene->DestroyParticleEmitter(*emitter);
                        }
                    }

                    for (auto* light : it->lights)
                    {
                        if (light)
                        {
                            // Trigger fade-out instead of instant destroy
                            bool foundFading = false;
                            for (auto& fl : m_fadingLights)
                            {
                                if (fl.light == light)
                                {
                                    if (fl.fadeOutSpeed > 0.0f)
                                    {
                                        fl.fadingOut = true;
                                        foundFading = true;
                                    }
                                    break;
                                }
                            }

                            if (!foundFading)
                            {
                                scene->DestroyLight(*light);
                            }
                        }
                    }

                    // Clear the lights vector - fading lights are tracked in m_fadingLights
                    // For non-fading lights, they are already destroyed above
                    // For fading lights, do NOT erase from effect.lights yet (the fade loop handles it)
                    {
                        std::vector<Light*> remainingLights;
                        for (auto* light : it->lights)
                        {
                            bool isFading = false;
                            for (const auto& fl : m_fadingLights)
                            {
                                if (fl.light == light && fl.fadingOut)
                                {
                                    isFading = true;
                                    break;
                                }
                            }
                            if (isFading)
                            {
                                remainingLights.push_back(light);
                            }
                        }
                        it->lights = remainingLights;
                    }

                    for (const auto& ribbon : it->ribbonTrails)
                    {
                        if (ribbon.trail)
                        {
                            ribbon.trail->Stop();
                            scene->DestroyRibbonTrail(*ribbon.trail);
                        }
                    }

                    // Only destroy scene nodes if no lights are still fading
                    if (it->lights.empty())
                    {
                        for (auto* node : it->effectNodes)
                        {
                            if (node)
                            {
                                scene->DestroySceneNode(*node);
                            }
                        }
                        it->effectNodes.clear();
                    }
                }

                // Don't erase if there are still fading-out lights
                if (it->lights.empty())
                {
                    it = m_activeEffects.erase(it);
                }
                else
                {
                    // Keep the effect alive for fading lights, but clear everything else
                    it->particles.clear();
                    it->ribbonTrails.clear();
                    ++it;
                }
            }
            else
            {
                ++it;
            }
        }
    }

    // Free functions for aura visualization notifications
    void NotifyAuraVisualizationApplied(const proto_client::SpellEntry& spell, GameUnitC* caster, GameUnitC* target)
    {
        if (target)
        {
            std::vector<GameUnitC*> targets { target };
            SpellVisualizationService::Get().Apply(SpellVisualizationService::Event::AuraApplied, spell, caster, targets);

            // Start looping idle visualization for the aura duration
            SpellVisualizationService::Get().Apply(SpellVisualizationService::Event::AuraIdle, spell, caster, targets);
        }
    }

    void NotifyAuraVisualizationRemoved(const proto_client::SpellEntry& spell, GameUnitC* caster, GameUnitC* target)
    {
        if (target)
        {
            std::vector<GameUnitC*> targets { target };
            SpellVisualizationService::Get().Apply(SpellVisualizationService::Event::AuraRemoved, spell, caster, targets);
            // Stop this aura's looped sound -- but not the cast loop of another spell the target
            // happens to be channelling right now.
            SpellVisualizationService::Get().StopLoopedSoundForActor(target->GetGuid(), spell.visualization_id());
            // Remove tints for this spell on the target
            SpellVisualizationService::Get().RemoveTintFromActor(*target, spell.id());
            // Clean up the aura's visual effects on this target, leaving a running cast of the
            // same spell alone.
            SpellVisualizationService::Get().CleanupEffectsForActor(target->GetGuid(), spell.id(), SpellVisualizationService::EffectPhase::NonCast);
        }
    }
}
