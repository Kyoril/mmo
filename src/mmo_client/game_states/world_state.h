// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include <atomic>

#include "shared/audio/audio.h"
#include "mmo_client/char_creation//char_select.h"
#include "mmo_client/data/client_cache.h"
#include "connection.h"
#include "mmo_client/data/db_cache.h"
#include "mmo_client/area_trigger_manager.h"
#include "player_controller.h"
#include "screen.h"
#include "game_states/game_state.h"

#include "base/signal.h"
#include "game/game_time_component.h"
#include "graphics/sky_component.h"
#include "scene_graph/environment_controller.h"
#include "scene_graph/wind_simulation.h"
#include "scene_graph/environment_profile_proto.h"
#include "scene_graph/environment_retarget.h"
#include "game_client/game_object_c.h"
#include "game_protocol/game_protocol.h"
#include "scene_graph/axis_display.h"
#include "ui/minimap.h"
#include "ui/world_map.h"
#include "world_ping_visualizer.h"
#include "scene_graph/scene.h"
#include "scene_graph/world_grid.h"
#include "scene_graph/animation_notify.h"
#include "game_client/projectile_manager.h"
#include "game_client/shard_crossfade.h"

#include "base/id_generator.h"
#include "base/spare_time_budget.h"
#include "world_deserializer.h"
#include "world_render_settings.h"
#include "systems/movement_client.h"
#include "systems/combat_log_client.h"
#include "client_data/project.h"
#include "client_data/zone_sounds.h"
#include "frame_ui/frame.h"
#include "game/auto_attack.h"
#include "game/cutscene.h"
#include "game/spell.h"
#include "paging/loaded_page_section.h"
#include "paging/page_loader_listener.h"
#include "paging/page_pov_partitioner.h"
#include "paging/world_page_loader.h"
#include "ui/binding.h"
#include "ui/chat_bubble_frame.h"
#include "ui/nameplate_manager.h"
#include "ui/world_text_frame.h"

#include "game_client/net_client.h"
#include "game_client/ambient_sound_emitters.h"
#include "game_client/water_ambience.h"
#include "game_client/sound_entry_player.h"
#include "game_client/combat_sound_player.h"
#include "deferred_shading/water_volume_system.h"
#include "deferred_shading/ocean_feed.h"
#include "game_common/fog_volume.h"
#include "debug_path_visualizer.h"
#include "scene_graph/foliage.h"
#include "terrain/far_terrain.h"
#include "terrain/ocean_mask.h"
#include "terrain/terrain.h"
#include "game_client/updraft_visuals.h"
#include "game_client/quest_marker_visuals.h"

#include <map>
#include <optional>
#include <tuple>
#include <vector>

namespace mmo
{
	class ConsoleVar;
}

namespace mmo
{
	class IAudio;
	class GamePlayerC;
	class DeferredRenderer;
	class PostProcessPass;
}

namespace mmo
{
	class QuestClient;
	class ActionBar;
	class VendorClient;
	class BankClient;
	class MailClient;
	class TimerQueue;

	namespace game
	{
		class IncomingPacket;
	}

	class LoginConnector;
	class RealmConnector;

	class Entity;
	class SceneNode;

	class LootClient;
	class TrainerClient;
	class PartyInfo;
	class GuildClient;
	class FriendClient;
	class ChannelClient;
	class TalentClient;
	class TradeClient;
	class Discord;
	class InventoryClient;
	class CooldownManager;
	class CutscenePlayer;
	class MaterialInterface;

	/// This class represents the initial game state where the player is asked to enter
	/// his credentials in order to authenticate.
	class WorldState final
		: public GameState,
		  public NetClient,
		  public IPageLoaderListener,
		  public IMovementClientListener,
		  public ICombatLogListener
	{
	public:
		/// @brief Creates a new instance of the WorldState class and initializes it.
		/// @param gameStateManager The game state manager that this state belongs to.
		/// @param realmConnector The connector which manages the connection to the realm server.
		/// @param project
		explicit WorldState(
			GameStateMgr &gameStateManager,
			RealmConnector &realmConnector,
			const proto_client::Project &project,
			TimerQueue &timers,
			LootClient &lootClient,
			VendorClient &vendorClient,
			ActionBar &actionBar,
			SpellCast &spellCast,
			CooldownManager &cooldownManager,
			TrainerClient &trainerClient,
			QuestClient &questClient,
			IAudio &audio,
			SoundEntryPlayer &soundEntryPlayer,
			PartyInfo &partyInfo,
			CharSelect &charSelect,
			GuildClient &guildClient,
			FriendClient &friendClient,
			ICacheProvider &cache,
			Discord &discord,
			GameTimeComponent &gameTime,
			TalentClient &talentClient,
			Minimap &minimap,
			WorldMap &worldMap,
			InventoryClient &inventoryClient,
			TradeClient &tradeClient,
			ChannelClient &channelClient,
			BankClient &bankClient,
			MailClient &mailClient);

		/// @brief Destroys the world state.
		/// @remark Declared explicitly and defined in the .cpp because this class holds a
		///			unique_ptr to TerrainWaterQuery, which is only a complete type there.
		~WorldState() override;

	public:
		/// @brief The default name of the world state
		static const std::string Name;

	public:
		/// @copydoc GameState::OnEnter
		void OnEnter() override;

		/// @copydoc GameState::OnLeave
		void OnLeave() override;

		/// @copydoc GameState::GetName
		[[nodiscard]] std::string_view GetName() const override;

	private:
		// Player Mirror Handlers (called when certain field map values of the controlled player character were changed by the server)

		void ReloadUI();

		/// Registers WorldState-specific Lua globals. Called from every ReloadUI, but the functions
		/// are only registered once per Lua state: they reach the current world state through
		/// s_luaWorldState, which this call refreshes.
		void RegisterWorldLuaFunctions();

		/// Sends a party ping for whatever is under the mouse cursor: the hovered unit, else the
		/// point of the world under it, else the player's own position.
		void SendPingFromCursor();

		/// The world state the Lua functions of RegisterWorldLuaFunctions act on, or nullptr.
		static WorldState* s_luaWorldState;

		void OnTargetSelectionChanged(uint64 monitoredGuid);

		/// @brief Applies combat camera shake for a damage event: a magnitude scaled by the
		/// fraction of max health lost when the local player is the victim, plus a short punchy
		/// kick when the local player lands a critical hit on someone else.
		/// @param victimGuid GUID of the unit that took the damage.
		/// @param attackerGuid GUID of the unit that dealt the damage.
		/// @param amount Damage amount applied.
		/// @param isCritical True if the hit was a critical strike.
		void TriggerCombatCameraShake(ObjectGuid victimGuid, ObjectGuid attackerGuid, uint32 amount, bool isCritical) override;

		/// Recomputes the low-health combat vignette intensity from the controlled player's current
		/// health, honoring the CombatVignette gameplay option.
		void UpdateCombatVignette();

		/// Raises PLAYER_HEALTH_CHANGED / PLAYER_POWER_CHANGED when the own player's predicted
		///	(regenerating) health or power reaches another whole point between server syncs.
		void UpdatePredictedResources();

		/// Advances the own player's Vigor prediction, raises PLAYER_VIGOR_CHANGED (at most 10 times
		///	per second) and closes the glider when the prediction runs empty.
		void UpdatePredictedVigor(GamePlayerC& player);

		/// Raises PLAYER_BREATH_CHANGED (at most 10 times per second) while the own player's breath changes.
		void UpdatePredictedBreath(GamePlayerC& player);

		void OnMoneyChanged(uint64 monitoredGuid);

		void OnExperiencePointsChanged(uint64 monitoredGuid);

		void OnLevelChanged(uint64 monitoredGuid);

		void OnQuestLogChanged(uint64 monitoredGuid);

		void OnPlayerPowerChanged(uint64 monitoredGuid);

		void OnPlayerHealthChanged(uint64 monitoredGuid);

		void OnPlayerAttributePointsChanged(uint64 monitoredGuid);

		void OnPlayerTalentPointsChanged(uint64 monitoredGuid);

		/// Reacts to the controlled player's active class changing (mid-game class switch): rebuilds
		/// the talent trees and shows a localized system chat notification naming the new class.
		void OnPlayerClassChanged(uint64 monitoredGuid);

		void OnPlayerStatsChanged(uint64 monitoredGuid);

		void OnDisplayIdChanged(uint64 monitoredGuid);

		void OnCombatModeChanged(uint64 monitoredGuid);

		void OnPlayerGuildChanged(uint64 monitoredGuid);

	private:
		// Selected Target Mirror Handlers (called when certain field map values of the selected target object were changed by the server)

		void OnTargetHealthChanged(uint64 monitoredGuid);

		void OnTargetPowerChanged(uint64 monitoredGuid);

		void OnTargetLevelChanged(uint64 monitoredGuid);

		void OnRenderShadowsChanged(ConsoleVar &var, const std::string &oldValue);

		/// @brief Called when the gxUnderwaterGodRays console variable changed.
		void OnUnderwaterGodRaysChanged(ConsoleVar &var, const std::string &oldValue);

		/// @brief Called when the gxWaterLens console variable changed.
		void OnWaterLensChanged(ConsoleVar &var, const std::string &oldValue);

		void OnCombatVignetteChanged(ConsoleVar &var, const std::string &oldValue);

		void OnFoliageEnabledChanged(ConsoleVar &var, const std::string &oldValue);

		void OnFoliageDensityChanged(ConsoleVar &var, const std::string &oldValue);

		void OnTerrainLodEnabledChanged(ConsoleVar& var, const std::string& oldValue);

		void OnTerrainOcclusionCullingChanged(ConsoleVar& var, const std::string& oldValue);

	private:
		// EventLoop connections

		bool OnMouseDown(MouseButton button, int32 x, int32 y);

		bool OnMouseUp(MouseButton button, int32 x, int32 y);

		bool OnMouseMove(int32 x, int32 y);

		bool OnMouseWheel(int32 delta);

		bool OnKeyDown(int32 key, bool repeat);

		bool OnKeyUp(int32 key);

		/// Builds the binding key name for a virtual key code, prefixed with the modifiers currently
		/// held (ALT-, CTRL-, SHIFT-) when that combination is actually bound or a key capture is
		/// pending. Unbound combinations keep the plain key name, so holding a modifier never swallows
		/// an existing binding.
		[[nodiscard]] String ResolveBindingKeyName(int32 key) const;

		void OnIdle(float deltaSeconds, GameTime timestamp);

		/// Called when the screen layer should be painted. Should paint the scene.
		void OnPaint();

		void CheckForZoneUpdate();

		/// @brief Gets the sound entry a zone plays at the current time of day (see ResolveZoneSound).
		/// @return The sound entry id, or 0 for none.
		[[nodiscard]] uint32 GetZoneSound(uint32 zoneId, ZoneSoundSlot slot) const;

		/// @brief Starts the ambience of the place the character is about to appear at, behind the loading
		///        screen. The regular zone update later finds it playing and carries on with it.
		void StartArrivalAmbience(const Vector3& position);

		/// @brief Starts the arrival ambience as soon as its stream is open, and ends the login music then.
		///	Called while the world loads, when the regular update does not run.
		void UpdateArrivalAudio();

		/// @brief Retargets the environment to the profile of a zone. Snaps on world enter and on
		///        teleports (a move of more than 200 m within one update), fades otherwise.
		/// @param zoneId The zone the controlled unit stands in (0 = none).
		/// @param position The controlled unit's position.
		void UpdateEnvironmentTarget(uint32 zoneId, const Vector3& position);

		/// @brief Resets environment targeting for a (re)loaded map: snaps immediately to the
		///        map's default profile (zone 0) and arms the snap-on-next-lookup flag so the
		///        first successful zone resolve after this snaps instead of fading.
		/// @remark Called from SetupWorldScene (initial world enter) and from LoadMap after
		///         g_mapId has been updated to the destination map, so a map transfer applies
		///         the new map's default profile immediately instead of keeping the old zone's look.
		void ResetEnvironmentForMap();

	private:
		// Setup stuff

		void SetupWorldScene();

		void SetupFoliage();

		/// Key identifying a distinct procedural foliage layer derived from terrain material data:
		/// the painted terrain material (base or instance), the bound layer index and the mesh asset.
		using FoliageLayerKey = std::tuple<const MaterialInterface*, uint8, String>;

		/// @brief Registers procedural foliage layers from the tile materials of a loaded terrain page.
		/// @param pageX The terrain page X index.
		/// @param pageY The terrain page Y index.
		void RegisterPageFoliage(uint32 pageX, uint32 pageY);

		/// @brief Ref-decrements (and removes when unused) the foliage layers a terrain page contributed.
		/// @param pageX The terrain page X index.
		/// @param pageY The terrain page Y index.
		void UnregisterPageFoliage(uint32 pageX, uint32 pageY);

		/// @brief Ref-decrements foliage layers and removes the ones no page uses anymore.
		/// @param keys The layers to release, one reference each.
		void ReleaseFoliageLayers(const std::vector<FoliageLayerKey>& keys);

		void SetupPacketHandler();

		void RemovePacketHandler();

	private:
		//

		void OnRealmDisconnected();

		void OnEnterWorldFailed(game::player_login_response::Type error);

		/// The world is full: the player waits on the character screen.
		void OnLoginQueueStatus(uint32 position);

		void RegisterGameplayCommands();

		void RemoveGameplayCommands();

	private:
		// Gameplay command callbacks

		void ToggleAxisVisibility() const;

		void ToggleGridVisibility() const;

		void ToggleWireframe() const;

		void WaitForWorldLoading();

		/// Loads the terrain pages and world entities around a position synchronously, presenting the
		/// loading screen while it does. The loading screen has to be shown by the caller.
		void LoadWorldAround(const Vector3& position);

	public:
		/// Whether a cutscene plays or waits to begin.
		[[nodiscard]] bool IsCutsceneActive() const;

	private:
		/// Radius in chunks grass is placed around the camera.
		static constexpr int32 FoliageLoadRadius = 3;

		/// Whether the world is loaded around a position, judged from the page streaming is centered on.
		[[nodiscard]] bool IsWorldLoadedAround(const Vector3& position) const;

		/// Whether the terrain page under a position is loaded. True for a world without terrain.
		[[nodiscard]] bool IsTerrainLoadedAt(const Vector3& position) const;

		/// Per frame: begins a pending cutscene once the world is ready, advances the playing one and
		/// puts the camera where it says.
		void UpdateCutscene(float deltaSeconds);

		/// Loads the world at the start of the pending cutscene if that is elsewhere, then plays it.
		void BeginPendingCutscene();

		/// Hands the camera of the playing cutscene to the player controller and prepares the world for
		/// the next shot at a cut.
		/// @param deltaSeconds Time since the last frame.
		void ApplyCutsceneView(float deltaSeconds);

		/// Decides how the world is streamed and drawn during a shot: from the whole path of its camera,
		/// so that nothing appears, disappears or changes its detail on the way.
		/// @return true if the world has to be loaded before the shot may be shown.
		bool EnterCutsceneShot(const proto_client::CutsceneEntry& cutscene, int32 shot);

		/// Loads everything the current shot needs synchronously, including the distant terrain.
		/// @param position Where the camera of the shot starts.
		void LoadCutsceneShot(const Vector3& position);

		/// Whether some unit around the camera is still invisible because its model is being read.
		[[nodiscard]] static bool HasPendingUnitModels();

		/// Switches the detail levels and culling that depend on the camera's distance between what is
		/// best for playing and what a cutscene needs: no visible changes while the camera moves.
		void SetCutsceneDetail(bool enabled);

		/// The cutscene player started a cutscene: takes input and ui away from the player.
		void OnCutsceneStarted(const proto_client::CutsceneEntry& cutscene);

		/// The cutscene player finished a cutscene: gives everything back.
		void OnCutsceneEnded(const proto_client::CutsceneEntry& cutscene, cutscene_end_reason::Type reason);

		/// Applies the terrain LOD and occlusion culling settings: the console variables, or full detail
		/// during a cutscene.
		void ApplyTerrainDetailSettings() const;

		/// Gives camera, input, ui, zone music and the detail settings back to the player.
		void RestoreAfterCutscene();

		/// Drops a pending or playing cutscene without a word to the server: the world is left.
		void AbortCutscene();

		PacketParseResult OnCutsceneStart(game::IncomingPacket& packet);

		PacketParseResult OnCutsceneEnd(game::IncomingPacket& packet);

		void Command_Cutscene(const std::string& cmd, const std::string& args) const;

	private:
		// Network packet handlers

		PacketParseResult OnUpdateObject(game::IncomingPacket &packet);

		PacketParseResult OnCompressedUpdateObject(game::IncomingPacket &packet);

		/// Parses an object update body (object count + update blocks) from the given reader.
		/// Shared by OnUpdateObject and OnCompressedUpdateObject (the latter after decompression).
		PacketParseResult HandleObjectUpdate(io::Reader &reader);

		PacketParseResult OnDestroyObjects(game::IncomingPacket &packet);

		/// Handles the UnitVisibilityList packet: shows or hides units the client already
		/// knows without destroying them (stealth visibility toggling).
		PacketParseResult OnUnitVisibilityList(game::IncomingPacket &packet);

		/// Handles the StealthDetected packet: a hostile creature has spotted the player
		/// while stealthed - play its alert sound.
		PacketParseResult OnStealthDetected(game::IncomingPacket &packet);

		PacketParseResult OnPlaySoundById(game::IncomingPacket &packet);

		/// Moves every unit-attached sound to its unit's current position and drops finished ones.
		void UpdateUnitAttachedSounds(float deltaSeconds);

		PacketParseResult OnPlaySpellVisual(game::IncomingPacket &packet);

		/// Shows a spell zone (PersistentAreaAura) on the ground.
		PacketParseResult OnSpellZoneStart(game::IncomingPacket &packet);

		/// Ends a spell zone shown on the ground.
		PacketParseResult OnSpellZoneEnd(game::IncomingPacket &packet);

		/// Plays a stealth alert sound (or the default sound when the file name is empty)
		/// as a 3D sound at the given world position.
		void PlayStealthAlertSound(const String &soundFile, const Vector3 &position);

		PacketParseResult OnChatMessage(game::IncomingPacket &packet);

		PacketParseResult OnNameQueryResult(game::IncomingPacket &packet);

		PacketParseResult OnCreatureQueryResult(game::IncomingPacket &packet);

		PacketParseResult OnItemQueryResult(game::IncomingPacket &packet);

		PacketParseResult OnObjectQueryResult(game::IncomingPacket &packet);

		PacketParseResult OnInitialSpells(game::IncomingPacket &packet);

		/// Handles the list of unlocked (non-default) emote ids sent after spawn.
		PacketParseResult OnInitialEmotes(game::IncomingPacket &packet);

		/// Handles the notification about a single newly unlocked emote.
		PacketParseResult OnEmoteLearned(game::IncomingPacket &packet);

		/// Handles a one-shot animated emote performed by a nearby unit.
		PacketParseResult OnEmote(game::IncomingPacket &packet);

		PacketParseResult OnKnownClasses(game::IncomingPacket &packet);

		PacketParseResult OnTradeSkills(game::IncomingPacket &packet);

		PacketParseResult OnTradeSkillUpdate(game::IncomingPacket &packet);

		PacketParseResult OnClassXpUpdate(game::IncomingPacket &packet);

		PacketParseResult OnSpellLearnedOrUnlearned(game::IncomingPacket &packet);

		PacketParseResult OnSpellStart(game::IncomingPacket &packet);

		PacketParseResult OnSpellGo(game::IncomingPacket &packet);

		PacketParseResult OnSpellCooldown(game::IncomingPacket &packet);

		PacketParseResult OnSpellFailure(game::IncomingPacket &packet);

		/// @brief Handles the ChannelStart packet from the server.
		PacketParseResult OnChannelStart(game::IncomingPacket &packet);

		/// @brief Handles the ChannelUpdate packet from the server.
		PacketParseResult OnChannelUpdate(game::IncomingPacket &packet);

		PacketParseResult OnAttackStart(game::IncomingPacket &packet);

		PacketParseResult OnAttackStop(game::IncomingPacket &packet);

		PacketParseResult OnAttackSwingError(game::IncomingPacket &packet);

		/// @brief Plays a unit's aggro or death sound when a field update moved it into combat
		///	or killed it.
		/// @param unit The unit or player whose fields were just updated.
		/// @param wasInCombat Whether the unit carried the combat flag before the update.
		/// @param wasAlive Whether the unit had health left before the update.
		void PlayUnitStateSounds(const GameObjectC& unit, bool wasInCombat, bool wasAlive);

		PacketParseResult OnLevelUp(game::IncomingPacket &packet);

		PacketParseResult OnCharacterPointsReset(game::IncomingPacket &packet);

		/// Handles the result of an instance reset request (or a notification about the group
		/// leader's) and turns it into a localized chat message.
		PacketParseResult OnInstanceResetResult(game::IncomingPacket &packet);

		PacketParseResult OnAuraUpdate(game::IncomingPacket &packet);

		PacketParseResult OnActionButtons(game::IncomingPacket &packet);

		PacketParseResult OnQuestGiverStatus(game::IncomingPacket &packet);

		PacketParseResult OnTransferPending(game::IncomingPacket &packet);

		/// The old world node has let the character go; the next one has not shown it yet.
		void OnNodeSwitched();

		/// Treats every request to the world node that has no answer yet as failed, and closes the
		/// windows that depend on it.
		void AbandonNodeRequests();

		/// Forgets everything that belongs to the character and the connection of the world being left. The
		/// systems outlive the world state, and after a lost connection no packet of the server tidies them up.
		void ResetSessionState();

		/// The next world node shows the character: it takes over the values, everything else goes.
		/// @param packet Reads the creation block of the character.
		/// @return False if the block is malformed.
		bool TakeOverCharacter(io::Reader& packet);

		/// The next world node has sent everything about the character and its surroundings.
		PacketParseResult OnShardArrived(game::IncomingPacket& packet);

		/// Shows the loading screen if a change to another shard takes too long.
		void UpdateShardChange();

		/// Shows the loading screen and drops everything that belongs to the map the player leaves.
		void LeaveCurrentWorld(uint32 newMapId);

		PacketParseResult OnNewWorld(game::IncomingPacket &packet);

		PacketParseResult OnGroupInvite(game::IncomingPacket &packet);

		/// Handles a revive offer from another player (server -> client). Prompts the dead player.
		PacketParseResult OnReviveRequest(game::IncomingPacket &packet);

		PacketParseResult OnGroupDecline(game::IncomingPacket &packet);

		PacketParseResult OnPartyCommandResult(game::IncomingPacket &packet);

		PacketParseResult OnPartyPing(game::IncomingPacket &packet);

		PacketParseResult OnRandomRollResult(game::IncomingPacket &packet);

		PacketParseResult OnItemPushResult(game::IncomingPacket &packet);

		PacketParseResult OnLogoutResponse(game::IncomingPacket &packet);

		PacketParseResult OnMessageOfTheDay(game::IncomingPacket &packet);

		PacketParseResult OnShutdownCountdown(game::IncomingPacket &packet);

		PacketParseResult OnWorldNotice(game::IncomingPacket &packet);

		PacketParseResult OnGmShardListResult(game::IncomingPacket &packet);

		PacketParseResult OnGmNodeListResult(game::IncomingPacket &packet);

		/// @brief Handles the GameTimeInfo packet.
		/// @param packet The incoming packet.
		/// @return The packet parse result.
		PacketParseResult OnGameTimeInfo(game::IncomingPacket &packet);

		PacketParseResult OnSetProficiency(game::IncomingPacket &packet);

		PacketParseResult OnSpellModChanged(game::IncomingPacket &packet);

		PacketParseResult OnTimePlayedResponse(game::IncomingPacket &packet);

		PacketParseResult OnTimeSyncRequest(game::IncomingPacket &packet);

		PacketParseResult OnDebugLineOfSightResult(game::IncomingPacket &packet);

	private:
		/// Console 'shutdown <seconds | m:ss | h:mm:ss>' / 'shutdown cancel' (operators only; the realm checks).
		void Command_Shutdown(const std::string &cmd, const std::string &args) const;

		/// Requests the list of shards; the answer is printed to the console.
		void Command_Shards(const std::string &cmd, const std::string &args) const;

		/// Moves the own character into another shard of its map.
		void Command_ShardGoto(const std::string &cmd, const std::string &args) const;

		void Command_ShardClose(const std::string &cmd, const std::string &args) const;

		void Command_ShardDrain(const std::string &cmd, const std::string &args) const;

		/// Requests the list of world nodes; the answer is printed to the console.
		void Command_Nodes(const std::string &cmd, const std::string &args) const;

		void Command_NodeRetire(const std::string &cmd, const std::string &args) const;

		void Command_NodeRetireCancel(const std::string &cmd, const std::string &args) const;

#ifdef MMO_WITH_DEV_COMMANDS
		void Command_CheckLineOfSight(const std::string &cmd, const std::string &args) const;

		void Command_LearnSpell(const std::string &cmd, const std::string &args) const;

		void Command_LearnEmote(const std::string &cmd, const std::string &args) const;

		void Command_PetAdd(const std::string &cmd, const std::string &args) const;

		void Command_PetRemove(const std::string &cmd, const std::string &args) const;

		void Command_PetTame(const std::string &cmd, const std::string &args) const;

		void Command_PetMake(const std::string &cmd, const std::string &args) const;

		void Command_CreateMonster(const std::string &cmd, const std::string &args) const;

		void Command_DestroyMonster(const std::string &cmd, const std::string &args) const;

		void Command_FaceMe(const std::string &cmd, const std::string &args) const;

		void Command_FollowMe(const std::string &cmd, const std::string &args) const;

		void Command_LevelUp(const std::string &cmd, const std::string &args) const;

		void Command_ClassLevelUp(const std::string &cmd, const std::string &args) const;

		void Command_GiveMoney(const std::string &cmd, const std::string &args) const;

		void Command_AddItem(const std::string &cmd, const std::string &args) const;

		void Command_WorldPort(const std::string &cmd, const std::string &args) const;

		void Command_Speed(const std::string &cmd, const std::string &args) const;

		/// Sets the swim speed of the own character.
		void Command_SwimSpeed(const std::string &cmd, const std::string &args) const;

		void Command_Summon(const std::string &cmd, const std::string &args) const;

		void Command_Port(const std::string &cmd, const std::string &args) const;

		void Command_Pos(const std::string &cmd, const std::string &args) const;

		void Command_TargetInfo(const std::string &cmd, const std::string &args) const;

		void Command_Morph(const std::string &cmd, const std::string &args) const;

		void Command_Kill(const std::string &cmd, const std::string &args) const;

		void Command_Revive(const std::string &cmd, const std::string &args) const;

		void Command_Godmode(const std::string &cmd, const std::string &args) const;

		void Command_Invisible(const std::string &cmd, const std::string &args) const;

		void Command_Ghost(const std::string &cmd, const std::string &args) const;

		void Command_Damage(const std::string &cmd, const std::string &args) const;

		void Command_ResetCooldowns(const std::string &cmd, const std::string &args) const;

		void Command_Heal(const std::string &cmd, const std::string &args) const;

		void Command_SetSubsystem(const std::string &cmd, const std::string &args) const;

		void Command_RestorePower(const std::string &cmd, const std::string &args) const;

		void Command_SetTime(const std::string &cmd, const std::string &args) const;
#endif

	private:
		bool LoadMap();

		void OnChatNameQueryCallback(uint64 guid, const String &name);

		void OnAttackSwingErrorTimer();

		void EnqueueNextAttackSwingTimer();

		/// Invalidates the pending attack swing error repeat timer, if any. The timer queue has no
		/// cancel, so pending events carry the generation they were queued with and drop themselves
		/// once it no longer matches.
		void CancelAttackSwingErrorTimer() { ++m_attackSwingErrorGeneration; }

		void OnItemPushCallback(const ItemInfo &itemInfo, uint64 characterGuid, bool wasLooted, bool wasCreated, uint8 bag, uint8 subslot, uint16 amount, uint16 totalCount);

	public:
		// Begin NetClient interface
		void SendAttackStart(const uint64 victim, const GameTime timestamp) override;

		void SendAttackStop(const GameTime timestamp) override;
		// End NetClient interface

	private:
		/// Adds a floating world text UI element with a duration to the world.
		void AddWorldTextFrame(const Vector3 &position, const String &text, const Color &color, float duration, WorldTextAnimation animation = WorldTextAnimation::Normal) override;

		/// Adds a speech bubble which follows the speaking unit.
		void AddChatBubble(ObjectGuid speakerGuid, ChatType chatType, const String& text);

		/// Lazily creates the chat bubble container frame under the WorldFrame so bubbles
		/// render above the 3D world but beneath the rest of the UI.
		void EnsureChatBubbleLayer();

		/// Returns whether bubbles for the supplied chat type are currently enabled.
		[[nodiscard]] bool AreChatBubblesEnabled(ChatType chatType) const;

		void OnPageAvailabilityChanged(const PageNeighborhood &page, bool isAvailable) override;

		/// @copydoc IMovementClientListener::OnCreaturePathReceived
		void OnCreaturePathReceived(uint64 guid, const std::vector<Vector3> &path) override;

		/// @copydoc IMovementClientListener::OnControlledUnitTeleported
		void OnControlledUnitTeleported(const Vector3 &previousPosition, const Vector3 &newPosition) override;

		PagePosition GetPagePositionFromCamera() const;

		/// The page the loaded square is centered on: the camera's, or the one fixed for a cutscene shot.
		PagePosition GetStreamingPage() const;

		void EnsurePageIsLoaded(PagePosition position);

		/// Frees what an unloaded terrain page left behind, one dispatcher step after the other.
		void ContinuePageUnload(PagePosition position);

		/// Creates the distant terrain for the current world's terrain (nothing if the world has none).
		void CreateFarTerrain();

		/// Applies the TerrainFarRadius cvar (camera far clip included) and updates the distant terrain.
		void UpdateFarTerrain();

	private:
		RealmConnector &m_realmConnector;
		ScreenLayerIt m_paintLayer;
		scoped_connection_container m_realmConnections;
		scoped_connection_container m_inputConnections;
		std::unique_ptr<Scene> m_scene;
		std::unique_ptr<PlayerController> m_playerController;
		std::unique_ptr<AxisDisplay> m_debugAxis;
		std::unique_ptr<WorldGrid> m_worldGrid;
		uint32 m_lastZoneId = UINT32_MAX;

		/// Whether the zone's sounds were last picked for the night.
		bool m_zoneSoundsAtNight = false;

		/// Whether the current zone is an area of a building.
		bool m_zoneInsideBuilding = false;

		/// Profile id the environment controller is currently targeting. UINT32_MAX = none yet.
		uint32 m_environmentProfileId = UINT32_MAX;

		/// True until the first zone lookup after entering a world, which snaps instead of fading.
		bool m_environmentSnapPending = true;

		/// Controlled unit position at the last environment update, for teleport detection.
		std::optional<Vector3> m_lastEnvironmentPosition;

		IdGenerator<uint64> m_objectIdGenerator{1};
		IAudio &m_audio;

		bool m_combatMode = false;

		/// Last predicted health / power the UI was told about (see UpdatePredictedResources).
		uint32 m_predictedHealth = 0;
		std::array<int32, power_type::Health> m_predictedPower{};
		SceneNode *m_worldRootNode;
		std::shared_ptr<ClientWorldInstance> m_worldInstance;

		// Game time component for day/night cycle
		GameTimeComponent &m_gameTime;

		// Sky component for day/night cycle
		std::unique_ptr<SkyComponent> m_skyComponent;

		/// Blends zone environment profiles and produces the per-frame lighting and mood.
		EnvironmentController m_environment;

		/// Time per frame for finishing streamed content, and what the last frame did with it.
		SpareTimeBudget m_streamingBudget;
		double m_streamingMilliseconds { 0.0 };
		bool m_isStreamingWorkLeft { false };

		/// Gusting wind and fog noise scroll driven by the environment's wind settings.
		WindSimulation m_wind;

		/// @brief Authored local fog volumes for the currently loaded map, read from its `.hfog` file.
		std::vector<FogVolume> m_fogVolumes;

		/// @brief Adapts the streamed client terrain to the queries WaterVolumeSystem needs.
		///	@remark Defined in the .cpp so world_state.h does not have to pull in the terrain
		///			library's headers just to hold a pointer.
		class TerrainWaterQuery;

		/// @brief Water surface source for m_waterVolume. Outlives it by declaration order.
		std::unique_ptr<TerrainWaterQuery> m_waterQuery;

		/// @brief Tracks whether the camera and the player are submerged, and drives the
		///			underwater post-process and the audio low-pass.
		std::unique_ptr<WaterVolumeSystem> m_waterVolume;

		/// Feeds the FFT ocean (sea level, ocean mask, Ocean water profile) every frame.
		OceanFeed<terrain::Terrain> m_oceanFeed { static_cast<float>(terrain::ocean_mask::TexelSize) };

		/// @brief Asset name of the caustics texture last handed to the underwater pass, so the
		///			texture is only looked up again when the liquid in front of the camera changes.
		String m_underwaterCausticsTexture;

		/// @brief The pass m_underwaterCausticsTexture was handed to. Compared, never dereferenced:
		///			a recreated world frame brings a new renderer whose pass has no texture yet.
		const PostProcessPass* m_underwaterCausticsPass{ nullptr };

		/// @brief Resolves a liquid type to its presentation settings from the water profile table.
		/// @param waterType A terrain::WaterType value.
		/// @return The settings, or an invalid WaterProfileValues when no profile is authored.
		[[nodiscard]] WaterProfileValues ResolveWaterProfile(uint32 waterType) const;

		/// @brief Recomputes submersion and pushes it to the renderer and the audio device.
		void UpdateWaterVolume(float deltaSeconds);

		/// Hands the terrain's sea to the FFT ocean renderer and applies the Ocean water profile.
		void UpdateOcean();

		/// @brief Gets the deferred renderer behind the world frame, or nullptr when the world
		///			frame or its renderer does not exist yet.
		/// @remark Quiet on failure, unlike the console-variable handlers that do the same lookup:
		///			this runs every frame, including during load when the frame legitimately is not
		///			there yet, and logging would flood.
		[[nodiscard]] DeferredRenderer* GetWorldDeferredRenderer() const;

		/// @brief Pushes the environment's exposure (times the player's gxExposure brightness) and
		///        bloom values to the deferred renderer. Called every frame.
		void ApplyEnvironmentToRenderer();

		ICacheProvider &m_cache;

		scoped_connection_container m_playerObservers;
		scoped_connection_container m_targetObservers;

		/// @brief GUID of the unit currently showing the target selection ring, so it can be
		/// cleared when the selection changes. 0 when nothing is highlighted.
		ObjectGuid m_selectionRingTargetGuid{0};

		const proto_client::Project &m_project;

		/// Runtime environment profiles converted from ClientDB on first use. Declared after
		/// m_project because it binds to m_project's table during construction.
		EnvironmentProfileCache<proto_client::EnvironmentProfileManager> m_environmentProfiles{ m_project.environmentProfiles };

		std::unique_ptr<ProjectileManager> m_projectileManager;

		TimerQueue &m_timers;
		/// The attack swing outcome the server last reported. The error message and voice line for
		/// it are repeated on a timer until a different outcome arrives -- including
		/// AttackSwingEvent::Success, which is how a swing that started landing again stops them.
		AttackSwingEvent m_lastAttackSwingEvent{AttackSwingEvent::Unknown};

		/// Generation of the repeat timer above; bumped to invalidate a pending one so at most a
		/// single repeat loop is ever alive.
		uint32 m_attackSwingErrorGeneration{0};

		Bindings m_bindings;

		/// Binding key name a held key was pressed with, by virtual key code. The key up event has to
		/// reach the same binding as the key down event even if the player let go of a modifier in
		/// between, or action buttons would stay stuck in their pushed state.
		std::map<int32, String> m_pressedKeyBindings;

		/// Virtual key code of the modifier (Shift, Ctrl) pressed during a pending key capture, or 0.
		/// It is captured as a key of its own if it is released before any other key is pressed.
		int32 m_captureModifierKey{0};

		std::vector<std::unique_ptr<WorldTextFrame>> m_worldTextFrames;

		std::vector<std::shared_ptr<ChatBubbleFrame>> m_chatBubbleFrames;

		/// Container frame parented under the WorldFrame so chat bubbles render above the
		/// 3D world but beneath the rest of the UI.
		FramePtr m_chatBubbleLayer;

		/// Monotonic counter used to give every chat bubble (and its tail) a unique frame name.
		uint32 m_chatBubbleCounter = 0;

		/// Manages the unit nameplates shown above nearby units in the 3D world.
		NameplateManager m_nameplateManager;

		std::unique_ptr<asio::io_service::work> m_work;
		asio::io_service m_workQueue;
		asio::io_service m_dispatcher;
		/// Keeps m_dispatcher from stopping when a poll finds it empty (see OnEnter).
		std::unique_ptr<asio::io_service::work> m_dispatcherWork;
		std::thread m_backgroundLoader;

		/// Bumped by OnLeave() whenever the world (and its Terrain/Page objects) is torn down.
		/// m_workQueue and m_dispatcher are stopped and reset there, not recreated, so a handler
		/// queued before the stop can still be lying in one of their queues the next time this
		/// state is entered; such a handler captures raw Page pointers that are dangling by then.
		/// Async continuations that hold a raw Page pointer across m_workQueue/m_dispatcher must
		/// capture the generation at post time and compare it here before touching that pointer.
		std::atomic<uint64> m_worldGeneration{ 0 };

		std::unique_ptr<LoadedPageSection> m_visibleSection;
		std::unique_ptr<WorldPageLoader> m_pageLoader;
		std::unique_ptr<PagePOVPartitioner> m_memoryPointOfView;
		LootClient &m_lootClient;
		VendorClient &m_vendorClient;
		BankClient &m_bankClient;
		MailClient &m_mailClient;

		std::unique_ptr<RaySceneQuery> m_rayQuery;

		RealmConnector::PacketHandlerHandleContainer m_worldPacketHandlers;

		ActionBar &m_actionBar;
		SpellCast &m_spellCast;
		CooldownManager &m_cooldownManager;
		TrainerClient &m_trainerClient;
		QuestClient &m_questClient;
		PartyInfo &m_partyInfo;

		SoundEntryPlayer &m_soundEntryPlayer;

		/// A 3D sound that follows the unit it comes from, e.g. a creature's voice line.
		struct UnitAttachedSound
		{
			ChannelIndex channel;
			uint64 unitGuid;
			/// Seconds until the sound has finished; the channel may be reused after that.
			float remainingSeconds;
		};

		/// Sounds whose 3D position is moved along with their unit every frame.
		std::vector<UnitAttachedSound> m_unitAttachedSounds;
		/// Plays auto attack audio resolved from the equipped weapon and the victim's material.
		CombatSoundPlayer m_combatSoundPlayer;
		/// Crossfading zone background music slot, driven by ZoneEntry::music_sound.
		CrossfadingSoundLoop m_zoneMusic;
		/// Crossfading zone ambience slot, driven by ZoneEntry::ambience_sound.
		CrossfadingSoundLoop m_zoneAmbience;
		/// Looping sounds of placed meshes (torches, campfires, portals) near the player.
		AmbientSoundEmitters m_ambientSounds;
		/// Water bed and swim loops driven by the terrain water around the player.
		WaterAmbience m_waterAmbience;

		CharSelect &m_charSelect;
		GuildClient &m_guildClient;
		FriendClient &m_friendClient;
		ChannelClient &m_channelClient;

		/// Console variables that configure the world's deferred renderer.
		WorldRenderSettings m_renderSettings;

		/// Handles the movement packets of all units and the controlled unit's movement states.
		MovementClient m_movementClient;

		/// Handles the combat log packets and their floating text, sounds and camera shake.
		CombatLogClient m_combatLogClient;

		scoped_connection_container m_cvarChangedSignals;
		Discord &m_discord;

		std::unique_ptr<DebugPathVisualizer> m_debugPathVisualizer;

		/// Foliage system for rendering grass and other vegetation
		std::unique_ptr<Foliage> m_foliage;

		/// Baked low-resolution stand-ins for the terrain pages beyond the streamed full-resolution ones.
		std::unique_ptr<terrain::FarTerrain> m_farTerrain;

		/// A runtime foliage layer registered from terrain material data, ref-counted by the number
		/// of loaded terrain pages whose tiles reference it.
		struct RegisteredFoliageLayer
		{
			FoliageLayerPtr layer;
			uint32 refCount = 0;
		};

		/// All currently registered material-driven foliage layers, keyed by FoliageLayerKey.
		std::map<FoliageLayerKey, RegisteredFoliageLayer> m_foliageRegistry;

		/// Per terrain page (index = x + y * 64), the set of foliage layer keys it contributed,
		/// so they can be ref-decremented when the page unloads.
		std::map<uint16, std::vector<FoliageLayerKey>> m_pageFoliageKeys;

		TalentClient &m_talentClient;

		Minimap &m_minimap;
		WorldMap &m_worldMap;

		InventoryClient &m_inventoryClient;

		TradeClient &m_tradeClient;

		bool m_worldLoaded = false;

		/// Plays the cutscenes the server announces. Lives as long as the world scene.
		std::unique_ptr<CutscenePlayer> m_cutscenePlayer;
		scoped_connection_container m_cutsceneConnections;

		/// Shot of the playing cutscene that was shown last, to notice cuts.
		int32 m_cutsceneShot = 0;

		/// The path of the camera in the current shot, while trees and distant terrain are selected for
		/// all of it. Empty if they follow the camera.
		std::vector<Vector3> m_cutsceneViewpoints;

		/// The page streaming stays on during the current shot, if its path is short enough for one.
		std::optional<PagePosition> m_cutscenePage;

		/// Whether the detail settings of a cutscene are active.
		bool m_cutsceneDetail = false;

		/// Whether the world still has to be loaded for the current shot while the picture is black.
		bool m_cutsceneLoadPending = false;

		/// Seconds the picture has been held black for the current shot, or negative if it is not.
		float m_cutsceneHoldTime = -1.0f;

		/// Whether the zone music is replaced by the music of the playing cutscene.
		bool m_cutsceneMusic = false;

		/// Whether the loading screen of the world is kept up for a cutscene that is about to begin.
		bool m_cutsceneHoldsLoadingScreen = false;

		/// Active pings received from the server, ticked down each frame.
		std::vector<Minimap::PingDot> m_activePings;

		/// 3D world ping visualizer.
		std::unique_ptr<WorldPingVisualizer> m_worldPingVisualizer;

		/// Particle columns over the current map's updrafts.
		std::unique_ptr<UpdraftVisuals> m_updraftVisuals;
		std::unique_ptr<QuestMarkerVisuals> m_questMarkerVisuals;

		/// Whether the own player glided inside an updraft last frame (updraft sound edge).
		bool m_playerGlidingInUpdraft = false;

		bool m_timeSyncResponseSent = false;

		/// True between TransferPending and NewWorld; later TransferPending packets for the same transfer are ignored.
		bool m_transferPending = false;

		/// When the old world node let the character go.
		GameTime m_shardChangeStart = 0;

		/// Exchanges what is around the character when it changes to another shard.
		ShardCrossfade m_shardCrossfade;

		/// Whether the new shard is still showing what is around the character.
		bool m_isSpawningShard = false;

		/// Whether the loading screen is shown because of a slow shard change.
		bool m_shardChangeHasLoadingScreen = false;

		AreaTriggerManager m_areaTriggerManager;

	private:
		static IInputControl *s_inputControl;
		static PlayerController *s_playerController;

	public:
		static IInputControl *GetInputControl()
		{
			return s_inputControl;
		}

		/// Returns the player controller that is active while the world state is entered, or nullptr otherwise.
		static PlayerController *GetPlayerController()
		{
			return s_playerController;
		}

		void GetPlayerName(uint64 guid, std::weak_ptr<GamePlayerC> player) override;

		void GetCreatureData(uint64 guid, std::weak_ptr<GameUnitC> creature) override;

		void GetItemData(uint64 guid, std::weak_ptr<GameItemC> item) override;

		void GetItemData(uint64 guid, std::weak_ptr<GamePlayerC> player) override;

		void OnMoveEvent(GameUnitC &unit, const MovementEvent &moveEvent) override;

		bool QueryWaterAt(float x, float z, float &outSurfaceY) const override;

		void SetSelectedTarget(uint64 guid) override;

		void OnGuildChanged(std::weak_ptr<GamePlayerC> player, uint64 guildGuid) override;

		void GetObjectData(uint64 guid, std::weak_ptr<GameWorldObjectC> object) override;
	};

}
