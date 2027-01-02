#pragma once

#include <functional>
#include <map>
#include <optional>
#include <memory>
#include <queue>
#include <set>
#include <unordered_map>
#include <vector>

#include "game_object_c.h"
#include "game_aura_c.h"
#include "item_display_applier.h"
#include "world_text_component.h"
#include "game/movement_info.h"
#include "game/creature_data.h"
#include "game/quest.h"
#include "game/character_customization/customizable_avatar_definition.h"
#include "math/capsule.h"
#include "camera_proximity_fade.h"

#include "unit_movement.h"
#include "movement_event.h"
#include "remote_movement_playback.h"
#include "game/traversal.h"
#include "glider_visual.h"
#include "glider_sound_cues.h"
#include "glider_usability.h"
#include "interaction_sparkles.h"
#include "shared/audio/audio.h"
#include "animation/animation_context.h"
#include "unit_cast_info.h"
#include "base/clock.h"

namespace mmo
{
	class AnimationController;
	class AnimationNotify;
	class AnimationState;
	class GameWorldObjectC;
	class ManualRenderObject;
	class NetClient;
	class ParticleSystem;
	class SceneNode;

	namespace proto_client
	{
		class EmoteEntry;
		class ModelDataEntry;
		class UnitTransitionEffect;
		class FactionEntry;
		class FactionTemplateEntry;
		class SpellEntry;
	}

	class GameItemC;
	class GameUnitC;
	class GamePlayerC;
	class SoundEntryPlayer;

	/// @brief Base class for a unit in the game client. A unit is a living object in the game world which can be interacted with,
	///	       participate in combat and more. All player characters are also units.
	class GameUnitC : public GameObjectC, public CustomizationPropertyGroupApplier
	{
	public:
		/// @brief Signal emitted when movement ends.
		signal<void(GameUnitC &, const MovementInfo &)> movementEnded;

		/// @brief Signal emitted when an animation notify is triggered on this unit.
		signal<void(GameUnitC&, const AnimationNotify&, const String&, const AnimationState&)> animationNotifyTriggered;

	public:
		/// @brief Creates a instance of the GameUnitC class.
		explicit GameUnitC(Scene &scene, NetClient &netDriver, const proto_client::Project &project, uint32 map);

		/// @brief Destroys the instance of the GameUnitC class.
		virtual ~GameUnitC() override;

		/// @brief Sets the sound entry player used to play PlaySound animation notifies on all units (nullptr disables them).
		static void SetSoundEntryPlayer(SoundEntryPlayer* player);

		/// Reads the given files on a streaming thread, then calls onReady on the main thread.
		using ModelFilePrefetcher = std::function<void(std::vector<String> files, std::function<void()> onReady)>;

		/// @brief Sets how unit model files are read ahead of use.
		/// @details With a prefetcher set, a unit whose model was never loaded before gets its model a few
		///	frames late: its files are read off the main thread first, instead of being opened inside the
		///	frame that spawned it. The active player always loads at once. An empty prefetcher (the default)
		///	loads every model synchronously.
		static void SetModelFilePrefetcher(ModelFilePrefetcher prefetcher);

	public:
		virtual ObjectTypeId GetTypeId() const override
		{
			return ObjectTypeId::Unit;
		}

		bool IsRooted() const { return (m_movementInfo.movementFlags & movement_flags::Rooted) != 0; }

		/// Adds to the input vector which will be consumed the next time input is processed.
		/// @param worldSpaceAcceleration The acceleration to add in world space.
		void AddInputVector(const Vector3 &worldSpaceAcceleration)
		{
			m_inputVector += worldSpaceAcceleration;
		}

		/// Consumes the input vector, resetting it to zero. The input vector can also be accessed via GetInputVector() if needed.
		/// @returns The input vector that was consumed.
		Vector3 ConsumeInputVector()
		{
			m_lastInputVector = m_inputVector;
			m_inputVector = Vector3::Zero;
			return m_lastInputVector;
		}

		Radian ConsumeRotation()
		{
			const Radian result = m_yawInput;
			m_yawInput = Radian(0.0f);
			return result;
		}

		/// @brief Queue a movement event
		/// @param eventType The type of event to queue
		/// @param timestamp The timestamp of the event
		/// @param movementInfo The movement info at the time of the event
		void QueueMovementEvent(MovementEventType eventType, GameTime timestamp, const MovementInfo &movementInfo);

		const Vector3 &GetInputVector() const { return m_inputVector; }

		const Vector3 &GetLastInputVector() const { return m_lastInputVector; }

		void AddYawInput(const Radian &value);

		void OnMovementModeChanged(MovementMode previousMovementMode, MovementMode newMovementMode);

		Vector3 GetForwardVector() const;

		Vector3 GetRightVector() const;

		Vector3 GetUpVector() const;

		/// @brief Deserializes the unit from the given reader.
		virtual void Deserialize(io::Reader &reader, bool complete) override;

		/// @brief Updates the unit. Should be called once per frame per unit.
		virtual void Update(float deltaTime) override;

		/// @brief Updates quest giver icon and unit name visuals
		void UpdateQuestGiverAndNameVisuals(const float deltaTime);

		/// @brief Updates normal movement (not animation-based)
		void UpdateNormalMovement(const float deltaTime, bool isDead);

		/// @brief Makes NPCs face their targets
		void UpdateTargetTracking() const;

		/// @brief Returns the current walk/run mode replicated from the server.
		[[nodiscard]] UnitMovementMode GetMovementMode() const { return GetUnitMovementModeFromFlags(m_movementInfo.movementFlags); }

		/// @brief Returns true if walk mode is currently enabled.
		[[nodiscard]] bool IsWalkModeEnabled() const { return GetMovementMode() == unit_movement_mode::Walk; }

		/// @brief Builds the per-frame animation input snapshot and runs the animation controller.
		void UpdateAnimation(float deltaTime, bool isDead);

		/// @brief Advances the time position of all active animation clips. Runs after
		///	Update() for all units, on a worker thread with notify deferral active
		///	(see ObjectMgr::UpdateObjects) — must stay free of signal/Lua/render work.
		void AdvanceAnimationTimes(float deltaTime);

		/// @brief Emits the animation notifies collected while AdvanceAnimationTimes ran
		///	with notify deferral active. Main thread only.
		void FlushDeferredAnimationNotifies() const;

		virtual void ApplyMovementInfo(const MovementInfo &movementInfo);

		/// @brief Adds a movement packet of a remote player to its playback (see RemoteMovementPlayback).
		/// This should be called instead of ApplyMovementInfo for non-local players.
		/// @param movementInfo The movement info from the network packet.
		void EnqueueRemoteMovement(const MovementInfo &movementInfo);

		/// @brief Plays back the movement packets of a remote player and puts the unit where it belongs.
		/// Called every frame for remote players.
		/// @param deltaTime The time elapsed since the last frame.
		void UpdateRemoteMovement(float deltaTime);

		/// @copydoc GameObjectC::InitializeFieldMap
		virtual void InitializeFieldMap() override;

		bool OnAuraUpdate(io::Reader &reader);

		/// The same character, sent complete by the world node of another shard. Takes over all values, but
		/// keeps position, movement and animation. Auras that are still there do not play their effects
		/// again: until EndTakeOver, aura updates are only stored.
		/// @param reader Reads what Deserialize reads for a new object. Check it for errors afterwards.
		virtual void TakeOver(io::Reader& reader);

		/// Everything about the character has arrived. Shows which auras came or went.
		void EndTakeOver();

		void SetQuestGiverStatus(QuestgiverStatus status);
		QuestgiverStatus GetQuestGiverStatus() const { return m_questGiverStatus; }

		/// @brief Hides or shows the unit's visuals without destroying the object. Used for
		/// units that are stealthed and currently undetected: the object stays in memory so
		/// the server doesn't have to resend spawn packets when visibility flips.
		/// @param hidden True to hide the unit's visuals, false to show them again.
		void SetStealthHidden(bool hidden);

		/// @brief Returns whether the unit's visuals are currently hidden due to stealth.
		[[nodiscard]] bool IsStealthHidden() const noexcept { return m_stealthHidden; }

		bool IsBeingMoved() const { return !m_movementPath.empty() && !m_pathCompleted; }

		const proto_client::ModelDataEntry *GetDisplayModel() const;

		const AvatarConfiguration &GetAvatarConfiguration() const { return m_configuration; }

		const std::shared_ptr<CustomizableAvatarDefinition> &GetAvatarDefinition() const { return m_customizationDefinition; }

		unit_stand_state::Type GetStandState() const { return static_cast<unit_stand_state::Type>(Get<int32>(object_fields::StandState)); }

		const proto_client::SpellEntry *GetOpenSpell(const GameWorldObjectC* target) const;

		void OnLanded();

		void OnStartFalling();

		/// @brief Called when the unit starts swimming. Sets the Swimming movement flag and,
		/// for the locally controlled player, emits a StartSwim movement event (network packet).
		void OnStartSwimming();

		/// @brief Called when the unit stops swimming. Clears the Swimming movement flag and,
		/// for the locally controlled player, emits a StopSwim movement event (network packet).
		void OnStopSwimming();

		/// @brief Whether the unit glides (the Gliding movement flag is set).
		[[nodiscard]] bool IsGliding() const { return m_movementInfo.IsGliding(); }

		/// @brief Whether this unit could open its glider right now: it knows the Glider spell, has
		///	Vigor left, is alive, not rooted (stuns root the client too) and not moved by the server.
		///	Does not check whether the unit is in the air (TryToggleGlide does).
		/// @brief Whether a glider is equipped. Only players have a glider slot (GamePlayerC).
		[[nodiscard]] virtual bool HasGliderEquipped() const { return false; }

		/// @brief Whether the glider can be opened now, and if not, whether the player is told why.
		[[nodiscard]] glider_usability::Type GetGliderUsability() const;

		[[nodiscard]] virtual bool IsGliderUsable() const;

		/// @brief The Vigor the client assumes this unit has right now. The only place that decides
		///	which Vigor value the glider checks; units without a Vigor pool have none.
		[[nodiscard]] virtual float GetPredictedVigor() const { return 0.0f; }

		/// @brief The jump key while airborne: closes an open glider, or opens it while falling
		///	(not swimming) if the glider is usable.
		/// @return True if the glider was opened or closed.
		bool TryToggleGlide();

		/// @brief Opens the glider: sets the Gliding flag and raises the StartGlide movement event.
		///	The unit must be falling. Does nothing while already gliding.
		void StartGlide();

		/// @brief Closes the glider while still in the air: clears the Gliding flag and raises the
		///	StopGlide movement event.
		/// @return True if the unit was gliding (and the event was raised).
		bool StopGlide();

		/// @brief Clears the Gliding flag without a movement event. Used where the server ends the
		///	glide itself (landing, entering water, teleports).
		void ClearGliding() { m_movementInfo.movementFlags &= ~movement_flags::Gliding; }

		/// @brief Sets the function that returns the updraft strength at a position (0 for none).
		///	Used by the glide physics of the own unit and the remote simulation alike.
		void SetUpdraftProvider(std::function<float(const Vector3&)> provider);

		/// @brief Sets the glide settings of this unit (the base settings with the equipped glider's
		///	glide stats). Used by the own unit's glide physics and the remote simulation alike.
		void SetTraversalSettings(const TraversalSettings& settings);

		/// @brief Gets the glide settings of this unit (see SetTraversalSettings).
		[[nodiscard]] const TraversalSettings& GetTraversalSettings() const { return m_traversalSettings; }

		/// @brief Visually pitches the character mesh by the current swim pitch while actively
		/// swimming forward/backward, and smoothly returns it to level (0 pitch) when idle or out of
		/// water. The control pitch itself is preserved; only the displayed mesh tilt is gated on
		/// movement. Lets the player aim a dive while stationary and only tilt once they move.
		/// @param deltaTime Frame time in seconds, used to interpolate the displayed pitch.
		void UpdateSwimMeshPitch(float deltaTime);

		/// @brief Queries the water surface height at the given world XZ position via the net driver.
		/// @param x World X coordinate.
		/// @param z World Z coordinate.
		/// @param outSurfaceY Receives the water surface height (Y) when water is present.
		/// @return True if there is water at the given position, false otherwise.
		bool QueryWaterAt(float x, float z, float& outSurfaceY) const;

		/// @brief Sets the visibility of the collision capsule debug visualization. Creates it on demand.
		/// @param show True to show, false to hide.
		void SetCollisionVisibility(bool show);

	public:
		/// @brief Marks this unit as the player's current selection target, drawing a bold
		/// reaction-colored ground ring beneath it. The ring follows the unit automatically.
		/// @param isTarget True if this unit is the current selection target.
		void SetSelectionHighlight(bool isTarget);

		/// @brief Marks this unit as hovered, drawing a subtle ground ring. The hover ring is
		/// suppressed while the unit is also the current selection target.
		/// @param isHovered True if the mouse is currently hovering this unit.
		void SetHoverHighlight(bool isHovered);

	protected:
		/// @brief Rebuilds or removes the ground selection/hover ring to match the current
		/// target/hover state. Cheap no-op when the effective ring style is unchanged.
		void RefreshSelectionRing();

		/// @brief Manual render object for the ground selection/hover ring.
		ManualRenderObject *m_selectionRing{nullptr};

		/// @brief Currently built ring style, used to avoid rebuilding identical geometry.
		/// -1 = none, 0 = hover, 1 = target.
		int8 m_selectionRingStyle{-1};

		/// @brief True while this unit is the player's current selection target.
		bool m_isSelectionTarget{false};

		/// @brief True while the mouse is hovering this unit.
		bool m_isSelectionHovered{false};

	protected:
		/// @brief Manual render object for capsule visualization
		ManualRenderObject *m_capsuleDebugObject{nullptr};

		/// @brief Create and setup capsule debug visualization (if not already created)
		void CreateCapsuleDebugVisualization();

		/// @brief Remove capsule debug visualization
		void DestroyCapsuleDebugVisualization();

	protected:
		virtual void SetupSceneObjects() override;

		/// @brief Creates or destroys the spark particle emitter based on the lootable flag.
		/// @param active If true, creates and plays the emitter; if false, destroys it.
		void UpdateSparkEmitter(bool active);

		/// @brief Creates the looping effects authored on the current mesh.
		void AttachMeshParticles();

		/// @brief Releases the effects before replacing the skeleton or removing the unit.
		void ClearMeshParticles();

		/// @brief Shows, unfolds and folds the glider while the unit glides (see GliderVisual).
		void UpdateGliderVisual(float deltaTime, bool isDead);

	public:
		/// @brief Sets how the unit's glider looks (from its equipped glider item), or nothing if it
		///	has none. A glider shown at the moment is rebuilt with the new look.
		void SetGliderAttachment(std::optional<GliderAttachment> attachment);

	protected:
		void OnEntryChanged();

		void OnScaleChanged() const;

		void OnFactionTemplateChanged();

		void SetQuestGiverMesh(const String &meshName);

		virtual void RefreshUnitName();

		/// @brief Connects to animation notify signals on all animations for this unit.
		void ConnectAnimationNotifySignals();

	public:
		/// @brief Locks the current position as the synced position.
		/// Called after sending a movement-stopping packet to ensure the next start packet uses the same position.
		void LockPositionForSync();

		/// @brief Gets the synced position for the next movement packet.
		/// If position is locked, returns the locked position and unlocks it.
		/// Otherwise returns the current position.
		/// @param outPosition The position to use for the movement packet.
		void GetSyncedPositionForPacket(Vector3& outPosition);

		/// @brief Returns true if position is currently locked for sync.
		bool IsPositionLocked() const { return m_positionLocked; }

	public:
		/// @brief Puts the unit under (or releases it from) server controlled movement, e.g. while
		/// a charge effect moves the character along a server defined path. While active, the unit
		/// stops sending movement packets and ignores local movement input. Enabling this clears
		/// all active movement flags without sending packets (the ack packet carries the state).
		void SetServerControlledMovement(bool controlled);

		/// @brief Returns true while the unit's movement is controlled by the server (e.g. charge).
		bool IsMovementControlledByServer() const { return m_serverControlledMovement; }

		/// @brief Stops or resumes the movement simulation of this unit (gravity, collision, input).
		///	A suspended unit stays exactly where it is. Used for the player's own character while a
		///	cutscene shows another part of the world: the ground under the character is unloaded then,
		///	and a simulated character would fall through it.
		void SetMovementSuspended(const bool suspended) { m_movementSuspended = suspended; }

		/// @brief Whether the movement simulation of this unit is suspended (see SetMovementSuspended).
		bool IsMovementSuspended() const { return m_movementSuspended; }

	public:
		/// @brief Starts moving the unit forward or backward.
		void StartMove(bool forward);

		/// @brief Starts strafing the unit to the left or right.
		void StartStrafe(bool left);

		/// @brief Stops moving the unit.
		void StopMove();

		/// @brief Stops strafing the unit.
		void StopStrafe();

		/// @brief Toggles between walk and run mode, queuing the appropriate movement event.
		void ToggleWalkMode();

		/// @brief Starts turning the unit to the left or right.
		void StartTurn(bool left);

		/// @brief Stops the unit from turning.
		void StopTurn();

		/// @brief Rotates the unit to face the specified direction.
		void SetFacing(const Radian &facing);

		/// Updates internal facing state and scene node orientation without queuing a
		/// network packet. Use this for per-frame visual updates when the authoritative
		/// network event will be sent at a lower rate (e.g. the 10/s SetFacing throttle).
		void SetFacingLocal(const Radian &facing);

		void Jump();

		void StopJumping();

		void ClearJumpInput(float deltaTime);

		virtual void OnJumped();

		void CheckJumpInput();

		bool CanJump() const;

		bool JumpIsAllowed() const;

		void ResetJumpState();

		int32 GetJumpCurrentCountPreJump() const { return m_jumpCurrentCountPreJump; }

		float GetJumpMaxHoldTime() const { return m_jumpMaxHoldTime; }

		float GetJumpForceTimeRemaining() const { return m_jumpForceTimeRemaining; }

		void SetJumpForceTimeRemining(float remaining) { m_jumpForceTimeRemaining = remaining; }

		/// @brief Makes the unit follow a given path of points.
		void SetMovementPath(const std::vector<Vector3> &points, GameTime moveTime, const std::optional<Radian> &targetRotation, UnitMovementMode movementMode);

		void SetSpeed(const movement_type::Type type, float speed) { m_unitSpeed[type] = speed; }

		virtual void SetQueryMask(uint32 mask);

		bool CanBeLooted() const override;

		void NotifySpellCastStarted();

		void NotifySpellCastCancelled();

		void NotifySpellCastSucceeded();

		bool IsFriendly() const;

		bool IsHostile() const;

	public:
		/// @brief Returns the current health of this unit. For a unit with regeneration prediction
		///	(the own player) this extrapolates the last synced value with the replicated rate.
		uint32 GetHealth() const;

		/// @brief Enables extrapolating health and power between server syncs with the replicated
		///	regeneration rates (HealthRegen / PowerRegen fields). Only the own player predicts.
		/// @param enabled Whether to predict.
		void SetRegenerationPrediction(bool enabled);

		/// @brief Whether health and power are extrapolated between server syncs.
		[[nodiscard]] bool PredictsRegeneration() const { return m_predictRegeneration; }

	protected:
		/// Re-anchors the regeneration prediction when a synced value or rate arrived.
		void OnFieldsApplied() override;

	public:

		/// @brief Gets the maximum health of this unit.
		uint32 GetMaxHealth() const { return Get<uint32>(object_fields::MaxHealth); }

		///
		uint32 GetLevel() const { return Get<uint32>(object_fields::Level); }

	public:
		/// @brief Applies a tint color from a spell effect.
		/// @param spellId The spell ID applying the tint.
		/// @param tintColor The tint color (RGBA).
		void AddSpellTint(uint32 spellId, const Vector4& tintColor);

		/// @brief Removes a spell tint.
		/// @param spellId The spell ID to remove the tint for.
		void RemoveSpellTint(uint32 spellId);

		/// @brief Gets the current blended tint color.
		/// @return The blended tint color from all active spell tints.
		Vector4 GetBlendedTint() const;

	private:
		/// @brief Recalculates the blended tint and updates all SubEntity materials.
		void UpdateTintOnMaterials();

		/// @brief Ensures MaterialInstances exist for all visible SubEntities when tinting.
		void EnsureMaterialInstances();

		/// @brief Restores original shared materials when no tints are active.
		void RestoreOriginalMaterials();

	public:
		///
		uint32 GetMaxLevel() const { return Get<uint32>(object_fields::MaxLevel); }

		///
		uint32 GetXp() const { return Get<uint32>(object_fields::Xp); }

		///
		uint32 GetNextLevelXp() const { return Get<uint32>(object_fields::NextLevelXp); }

		///
		virtual uint32 GetAvailableAttributePoints() const
		{
			return 0;
		}

		virtual uint32 GetTalentPoints() const
		{
			return 0;
		}

		int32 GetPower(int32 powerType) const;

		int32 GetMaxPower(int32 powerType) const;

		uint32 GetAuraCount() const { return m_auras.size(); }

		int32 GetPowerType() const { return Get<int32>(object_fields::PowerType); }

		float GetAttackPower() const { return Get<float>(object_fields::AttackPower); }

		float GetMinDamage() const { return Get<float>(object_fields::MinDamage); }

		float GetMaxDamage() const { return Get<float>(object_fields::MaxDamage); }

		uint32 GetAttackTime() const { return Get<uint32>(object_fields::BaseAttackTime); }

		/// Gets the attack speed multiplier from attack speed effects (1.3 = swings 30% faster).
		float GetAttackSpeedMultiplier() const { return Get<float>(object_fields::AttackSpeedMultiplier); }

		/// Gets the flat spell power that is added to damaging spell effects.
		float GetSpellDamage() const { return Get<float>(object_fields::SpellDamage); }

		/// Gets the flat healing power that is added to healing spell effects.
		float GetSpellHealing() const { return Get<float>(object_fields::SpellHealing); }

		/// Gets the chance in percent for a spell to critically hit.
		float GetSpellCritChance() const { return Get<float>(object_fields::SpellCritChance); }

		/// Gets the chance in percent for a melee attack to critically hit.
		float GetMeleeCritChance() const { return Get<float>(object_fields::MeleeCritChance); }

		/// Gets the amount of mana restored every five seconds while regenerating.
		float GetManaRegen() const { return Get<float>(object_fields::ManaRegen); }

		/// Gets the amount of mana restored every five seconds while casting (within five seconds
		///	after mana was spent).
		float GetManaRegenCasting() const { return Get<float>(object_fields::ManaRegenCasting); }

		int32 GetStat(int32 statId) const;

		int32 GetPosStat(int32 statId) const;

		int32 GetNegStat(int32 statId) const;

		/// Gets the armor value of the unit.
		int32 GetArmor() const { return Get<int32>(object_fields::Armor); }

		/// This function is only used for UI display. All calculation is done on the server!
		float GetArmorReductionFactor() const;

		/// Gets what an attribute currently adds to one of the values it feeds, for UI display.
		/// @param attributeId Id of the attribute.
		/// @param effect Name of the effect, see mmo::GetAttributeEffect.
		/// @returns The contribution, 0 if the unit is no player or its class has no such source.
		float GetAttributeEffect(uint32 attributeId, const std::string& effect) const;

		virtual uint8 GetAttributeCost(uint32 attribute) const;

		/// Gets the points the player assigned to an attribute, which decide its stage.
		/// @param attribute Id of the attribute.
		/// @returns The assigned points, 0 for units that are no players.
		virtual uint8 GetAssignedAttributePoints(uint32 attribute) const;

		GameAuraC *GetAura(uint32 index) const;

		/// @brief Checks whether this unit currently has an (unexpired) aura from a given spell.
		/// @param spellId Id of the spell whose aura to look for.
		/// @return True if a matching, non-expired aura is present.
		bool HasAura(uint32 spellId) const;

		/// @brief Returns whether the unit is currently alive.
		bool IsAlive() const { return GetHealth() > 0; }

		void SetTargetUnit(const std::shared_ptr<GameUnitC> &targetUnit);

	public:
		/// @brief Initializes the list of learned spells at once without notification for each single spell.
		void SetInitialSpells(const std::vector<const proto_client::SpellEntry *> &spellIds);

		/// @brief Adds a spell to the list of learned spells. Does nothing if this spell is already known.
		void LearnSpell(const proto_client::SpellEntry *spell);

		/// @brief Removes a spell from the list of learned spells. Does nothing if the spell is not known.
		void UnlearnSpell(uint32 spellId);

		/// @brief Returns whether this unit knows any spells at all.
		bool HasSpells() const { return !m_spells.empty(); }

		bool HasSpell(uint32 spellId) const;

		/// @brief Returns the spell at the specified index of learned spells of this unit. Returns nullptr if index is out of bounds.
		const proto_client::SpellEntry *GetSpell(uint32 index) const;

		/// @brief Returns the spell at the specified index of learned spells of this unit. Returns nullptr if index is out of bounds.
		const proto_client::SpellEntry *GetVisibleSpell(uint32 index) const;

		/// @brief Returns all known spells of this unit, including those hidden from the spellbook (e.g. recipes).
		const std::vector<const proto_client::SpellEntry *> &GetSpells() const { return m_spells; }

		/// @brief Returns the number of known spells of this unit.
		uint32 GetSpellCount() const { return static_cast<uint32>(m_spells.size()); }

		/// @brief Returns whether the unit is currently casting any spell.
		bool IsCastingSpell() const { return false; }

	public:
		/// @brief Sets the total spell modifier value for a given type, effect index, and operation.
		/// Called when the server notifies us of a spell mod change.
		/// @param type 0 = Flat, 1 = Pct
		/// @param effectIndex Spell effect bitmask index (0-63) — a bit position in the spell familyflags mask
		/// @param op Spell modifier operation (see spell_mod_op)
		/// @param value Total modifier value for this bit position
		void SetSpellMod(uint8 type, uint8 effectIndex, uint8 op, int32 value);

		/// @brief Returns the total flat spell modifier for a given operation, summed across all effect
		/// bit positions that are set in familyFlags. Mirrors server GetTotalSpellMods logic.
		int32 GetSpellModFlatForFlags(uint8 op, uint64 familyFlags) const;

		/// @brief Returns the total percentage spell modifier for a given operation, summed across all
		/// effect bit positions that are set in familyFlags. Mirrors server GetTotalSpellMods logic.
		int32 GetSpellModPctForFlags(uint8 op, uint64 familyFlags) const;

		/// @brief Applies accumulated spell mods to a value (flat + pct), using the spell's familyflags
		/// to select which stored effect-index totals apply.
		template<typename T>
		T ApplySpellModForFlags(uint8 op, T value, uint64 familyFlags) const
		{
			const int32 flatMod = GetSpellModFlatForFlags(op, familyFlags);
			const int32 pctMod = GetSpellModPctForFlags(op, familyFlags);
			T result = value + static_cast<T>(flatMod);
			result = static_cast<T>(result * (1.0f + static_cast<float>(pctMod) * 0.01f));
			return result;
		}

	public:
		/// @brief Returns whether the unit is currently attacking any unit.
		bool IsAttacking() const { return m_victim != 0; }

		/// @brief Returns whether the unit is currently attacking the specified unit.
		bool IsAttacking(const GameUnitC &victim) const { return victim.GetGuid() == m_victim; }

		/// @brief Returns whether the unit can attack right now at all.
		bool CanAttack() const { return false; }

		/// @brief Starts auto attacking the specified unit.
		void Attack(GameUnitC &victim);

		/// @brief Stops auto attacking.
		void StopAttack();

		void NotifyAttackStopped();

		/// Whether the server classifies the creature as elite or a boss.
		[[nodiscard]] bool IsElite() const
		{
			return (Get<uint32>(object_fields::Flags) & unit_flags::Elite) != 0;
		}

		bool IsInCombat() const { return (Get<uint32>(object_fields::Flags) & unit_flags::InCombat) != 0; }

		/// @brief Returns true while the player behind this unit watches a cutscene: the character
		///	stands where it is and cannot be harmed.
		bool IsInCutscene() const { return (Get<uint32>(object_fields::Flags) & unit_flags::InCutscene) != 0; }

		/// @brief Returns true while the unit holds its weapon(s) drawn (combat-ready stance). This
		///	mirrors the flag that drives the combat-ready animation, so the drawn weapon model and
		///	the ready pose stay in sync.
		bool IsWeaponDrawn() const { return (Get<uint32>(object_fields::Flags) & unit_flags::Attacking) != 0; }

		float GetSpeed(const movement_type::Type type) const { return m_unitSpeed[type]; }

		void SetCreatureInfo(const CreatureInfo &creatureInfo);

		const String &GetName() const override;

		/// @brief The subtitle line of this unit's creature entry, as in "<General Goods>".
		/// @return The bracketed subname, or an empty string when the unit has no subname.
		String GetSubtitle() const { return m_creatureInfo.GetSubtitle(); }

		/// @brief Plays a one-shot animation.
		/// @param animState The animation state to play.
		/// @param suppressIfBusy When true and another one-shot is still in its first half, the
		///        new animation is silently dropped. Use for off-hand swings which are cosmetically
		///        redundant when the main-hand animation is still fresh.
		///        When false (default) the new animation is queued to play immediately after the
		///        current one finishes (if still in its first half), replacing any prior pending.
		/// @return True if a new one-shot animation was actually started (including eviction of a
		///         past-halfway animation). False if the request was suppressed or queued as pending.
		bool PlayOneShotAnimation(AnimationState *animState, bool suppressIfBusy = false);

		void SetLockedLoopAnimation(AnimationState* state);

		/// @brief Cancel the currently playing one-shot animation and refresh movement state
		void CancelOneShotAnimation();

		/// @brief Starts the despawn effect of the unit's display model (ModelDataEntry::despawn_effect):
		///        the unit stops moving, can no longer be picked, hides its name and selection ring,
		///        plays the effect's clip and sound, and dissolves over the effect's duration. The
		///        caller keeps the unit alive (outside ObjectMgr's object list) until UpdateDespawnEffect
		///        reports the effect finished.
		/// @return False if the model has no despawn effect or the unit has no entity yet; the caller
		///         removes the unit at once then.
		bool BeginDespawnEffect();

		/// @brief Advances a running despawn effect: animation, dissolve parameter, notifies.
		/// @return True once the effect has finished and the unit can be destroyed.
		bool UpdateDespawnEffect(float deltaTime);

		/// @brief Returns true while the unit plays its despawn effect.
		[[nodiscard]] bool IsDespawning() const { return m_transition == TransitionState::Despawning; }

		/// @brief Returns true while the unit plays its spawn effect.
		[[nodiscard]] bool IsPlayingSpawnEffect() const { return m_transition == TransitionState::Spawning; }

	private:
		/// @brief Starts a spawn or despawn effect: clip, sound, and per-sub-mesh material instances
		///        whose dissolve parameter UpdateTransitionEffect drives.
		/// @param startValue Dissolve value the effect starts at (0 = solid, 1 = gone).
		void StartTransitionEffect(const proto_client::UnitTransitionEffect& effect, bool spawning, float startValue);

		/// @brief Advances the running transition effect and returns its dissolve value (0..1).
		float UpdateTransitionEffect(float deltaTime);

		/// @brief Starts the model's spawn effect if the server announced this unit as just spawned.
		void StartPendingSpawnEffect();

		/// @brief Ends a running spawn effect at once and gives every sub mesh its own material back.
		void EndSpawnEffect();

	public:

		/// @brief Returns true if a one-shot animation is currently playing.
		bool IsPlayingOneShotAnimation() const;

		/// @brief Plays a one-shot animated emote on this unit (e.g. /wave). Resolves the emote's
		///	animation clip from the client emote catalog; silently does nothing when the clip is
		///	missing on the current mesh or while a pose stand state (sit, sleep, kneel) owns the
		///	body animation - the emote's chat line is unaffected either way.
		/// @param emoteId Id of the emote entry to play.
		void PlayEmote(uint32 emoteId);

		/// @brief Applies the looping pose animation matching the replicated stand state (sit,
		///	sleep, ...) using the unit's selected pose variant, or returns to movement-based
		///	animation when standing. Called when StandState or a pose-variant field changes.
		/// @param withTransition When true, entering a pose plays the emote's start clip and a
		///	voluntary stand-up (while stationary) plays its end clip. Pass false when re-applying
		///	the pose on spawn or after a mesh swap, where the unit must snap into the loop.
		void RefreshPoseAnimation(bool withTransition = true);

		/// @brief Applies (or clears) the face pose layered animation from the replicated
		///	MoodEmote field. The mood clip only drives bones whose names start with "face_";
		///	it silently no-ops when the clip or face bones are missing.
		void RefreshMoodAnimation();

		/// @brief Plays an auto-attack swing animation.
		///	@param offhand When true, an off-hand (dual wield) swing animation is chosen. Falls back to
		///	the main-hand list and then the unarmed attack when no off-hand animations are available.
		/// @return True if a new animation was actually started, false if suppressed or deferred.
		bool NotifyAttackSwingEvent(bool offhand = false);

		void NotifyHitEvent();

		/// Starts tracking a regular cast on this unit (SpellStart with castTime > 0).
		/// @param spellId Id of the spell being cast, passed alongside spell because this
		///        header only forward-declares proto_client::SpellEntry and cannot call spell.id().
		void NotifyCastStarted(const proto_client::SpellEntry& spell, const uint32 spellId, const GameTime castTimeMs)
		{
			m_castInfo.BeginCast(spell, spellId, GetAsyncTimeMs(), castTimeMs);
		}

		/// Starts tracking a channeled cast on this unit (ChannelStart with duration > 0).
		/// @param spellId Id of the spell being channeled; see NotifyCastStarted for why it's a parameter.
		void NotifyChannelStarted(const proto_client::SpellEntry& spell, const uint32 spellId, const GameTime durationMs)
		{
			m_castInfo.BeginChannel(spell, spellId, GetAsyncTimeMs(), durationMs);
		}

		/// Applies a channel pushback / end signal (ChannelUpdate).
		void NotifyChannelUpdate(const GameTime timeLeftMs)
		{
			m_castInfo.UpdateChannel(GetAsyncTimeMs(), timeLeftMs);
		}

		/// Ends the tracked cast successfully (SpellGo). No-op unless this is the
		/// tracked, non-channeling cast: SpellGo also fires at channel start (the
		/// channel itself only ends via NotifyChannelUpdate(0)) and for unrelated
		/// instant/proc casts by the same unit.
		void NotifyCastSucceeded(const uint32 spellId)
		{
			m_castInfo.FinishSucceeded(spellId);
		}

		/// Ends the tracked cast as failed/interrupted (SpellFailure), triggering the
		/// nameplate "Interrupted" flash. No-op unless spellId matches the tracked cast.
		void NotifyCastFailed(const uint32 spellId)
		{
			m_castInfo.FinishFailed(GetAsyncTimeMs(), spellId);
		}

		/// Gets this unit's current cast state (read by the nameplate cast bar).
		[[nodiscard]] const UnitCastInfo& GetCastInfo() const
		{
			return m_castInfo;
		}

		/// @brief Queues a callback to run when the current attack animation reaches its SwingHit
		///        notify, or at the end of the animation if no such notify exists.
		///        If no one-shot is currently playing the callback fires immediately.
		void QueueSwingHitCallback(std::function<void()> callback);

		/// @brief Gets the item subclass id of the weapon in the given hand, used to resolve
		///	auto attack sounds. Units without equipment (creatures) report 0, which makes the
		///	sound resolution fall back to the unit model's natural weapon.
		/// @param offhand True for the off-hand slot, false for the main hand.
		[[nodiscard]] virtual uint32 GetWeaponItemSubclass(bool offhand) const { return 0; }

		/// @brief Gets the item subclass id of the equipped chest armor, which decides what
		///	this unit sounds like when struck. 0 = fall back to the model's body material.
		[[nodiscard]] virtual uint32 GetChestItemSubclass() const { return 0; }

		/// @brief Sets the animation states used for main-hand auto attacks based on the equipped weapon.
		///	@param animNames Names of the skeleton animation states to choose from. One is picked at
		///	random per swing. Names not present on the current mesh are ignored; when none remain,
		///	auto attacks fall back to the unarmed attack animation.
		void SetWeaponAttackAnimations(const std::vector<String>& animNames);

		/// @brief Sets the animation states used for off-hand (dual wield) auto attacks based on the
		///	equipped off-hand weapon.
		///	@param animNames Names of the skeleton animation states to choose from. One is picked at
		///	random per off-hand swing. Names not present on the current mesh are ignored; when none
		///	remain, off-hand swings fall back to the main-hand attack animations, then the unarmed attack.
		void SetOffhandWeaponAttackAnimations(const std::vector<String>& animNames);

		/// @brief Sets the combat-ready (attack idle) stance based on the equipped weapon.
		///	@param animName Name of the skeleton animation state to hold while in combat. When empty
		///	or not present on the current mesh, the unarmed ready animation is used instead.
		void SetWeaponReadyAnimation(const String& animName);

		/// Adds a proficiency by ID.
		void AddProficiency(uint32 proficiencyId);

		/// Removes a proficiency by ID.
		void RemoveProficiency(uint32 proficiencyId);

		/// Checks if the unit has a specific proficiency.
		bool HasProficiency(uint32 proficiencyId) const;

		/// @brief Get the maximum step-up height for this unit
		/// @return Maximum step-up height in world units
		float GetMaxStepUpHeight() const
		{
			return m_maxStepUpHeight;
		}

		/// @brief Set the maximum step-up height for this unit
		/// @param height Maximum step-up height in world units
		void SetMaxStepUpHeight(const float height)
		{
			m_maxStepUpHeight = height;
		}

		/// @brief Returns the default walkable slope angle for this unit.
		[[nodiscard]] Radian GetWalkableSlope() const
		{
			// Default walkable slope angle
			return Radian(Degree(55.0f));
		}

		ManualRenderObject *GetNormalDebugObject() const
		{
			return m_normalDebugObject;
		}

	public:
		/// @brief Returns the current movement information of this unit.
		[[nodiscard]] const MovementInfo &GetMovementInfo() const { return m_movementInfo; }

		/// @brief Sets the unit's pitch value (used for swimming up/down). The pitch is serialized
		/// in movement packets while the unit is swimming or flying.
		void SetMovementPitch(const Radian &pitch) { m_movementInfo.pitch = pitch; }

		/// @brief Sets or clears the Ascending movement flag (used to swim straight up while
		/// holding the jump key under water).
		void SetSwimAscending(const bool ascending)
		{
			if (ascending)
			{
				m_movementInfo.movementFlags |= movement_flags::Ascending;
			}
			else
			{
				m_movementInfo.movementFlags &= ~movement_flags::Ascending;
			}
		}

		const Capsule &GetCollider() const { return m_collider; }

		/// @brief Fades the figure out while the camera is close enough to look into its mesh.
		///	Call once per frame after the unit and the camera have moved.
		/// @param cameraPosition World position of the camera, or nullptr to show the figure at any distance.
		/// @param deltaTime Seconds since the last call.
		void UpdateCameraFade(const Vector3 *cameraPosition, float deltaTime);

		/// @brief Whether the figure is not drawn at the moment because the camera is too close.
		[[nodiscard]] bool IsHiddenByCamera() const { return m_cameraFade.GetOpacity() <= 0.0f; }

		const proto_client::FactionEntry *GetFaction() const { return m_faction; }

		const proto_client::FactionTemplateEntry *GetFactionTemplate() const { return m_factionTemplate; }

		/// @brief Checks whether this unit is friendly to another unit. Both units are first resolved to
		///	the top of their owner chain (object_fields::Owner, see owner_chain::ResolveTopOwner): units with
		///	the same top owner are friendly, otherwise the top owners' factions decide.
		bool IsFriendlyTo(const GameUnitC &other) const;

		/// @brief Checks whether this unit is hostile to another unit, resolving owners like IsFriendlyTo.
		bool IsHostileTo(const GameUnitC &other) const;

		/// @brief Gets the unit at the top of this unit's owner chain, as far as it is known to the client.
		/// @return The top owner, or this unit if it has no owner in sight.
		const GameUnitC &GetTopOwner() const;

		/// @brief Checks whether this unit is controlled by a player through its owner chain (a player's
		///	pet or a summon of it). Units owned by creatures (boss adds, NPC swarms) are not, see
		///	owner_chain::IsOwnedByPlayer.
		bool IsOwnedByPlayer() const;

		/// @brief Sets the name of a persistent pet (from PetNameQueryResult). A non-empty pet name
		///	replaces the creature entry's name.
		/// @param name The pet's name, empty to use the creature entry's name again.
		void SetPetName(const String &name);

	protected:
		virtual void OnDisplayIdChanged();

		/// @brief Applies the display id now if its model was loaded before, otherwise reads the model's files
		///	ahead (see SetModelFilePrefetcher) and applies the then current display id once they are read.
		void RequestDisplayUpdate();

	public:
		/// @brief Whether the unit is still invisible because the files of its model are being read.
		[[nodiscard]] bool IsDisplayPending() const { return m_pendingDisplayRequest != 0; }

	protected:

		/// @brief Called after a model whose loading was deferred has been applied.
		virtual void OnDeferredDisplayApplied() {}

		/// Applies the item displays of the unit's model data entry (the outfit an NPC model
		/// wears) to the entity. The first weapon among them gives the unit its fighting stance and
		/// its swings. Players are skipped: their look comes from their equipment.
		/// @param model The model data entry the entity was just set up from.
		void ApplyModelItemDisplays(const proto_client::ModelDataEntry& model);

		/// Moves the weapons of the model's outfit into the hands when the unit starts to attack and
		/// back to where they are carried when it stops, like GamePlayerC does for equipped weapons.
		void UpdateModelWeaponDrawState();

		/// Destroys every mesh attached by ApplyModelItemDisplays.
		void ClearModelItemAttachments();

		/// @brief Returns true when the unit currently has an unexpired stealth aura
		/// (an aura with the ModStealth effect). Drives the stealth animation override set.
		[[nodiscard]] bool HasStealthAura() const;

		/// @brief Pushes the special idle clip name resolved from the IdlePoseEmote field
		/// into the animation controller.
		void UpdateSpecialIdleClip();

		/// Resolves the animation state of an emote entry on the current mesh. Returns nullptr
		/// when the emote is unknown, has no animation or the clip is missing on the mesh.
		[[nodiscard]] AnimationState* ResolveEmoteAnimation(uint32 emoteId) const;

		/// Resolves the emote entry that drives the pose animation for a stand state: the
		/// selected pose variant if set and its loop clip exists on the current mesh, otherwise
		/// the Pose catalog entry matching the stand state. Returns nullptr when neither
		/// resolves (callers fall back to the conventional clip names "Sit"/"Sleep"/"Kneel").
		[[nodiscard]] const proto_client::EmoteEntry* ResolvePoseEmoteEntry(unit_stand_state::Type standState) const;

		/// Resolves an emote's pose transition clip (enter clip when @p exit is false, exit
		/// clip when true) on the current mesh. Returns nullptr when the emote declares no
		/// such clip or the mesh does not have it.
		[[nodiscard]] AnimationState* ResolvePoseTransitionClip(const proto_client::EmoteEntry& entry, bool exit) const;

		void UpdateCollider();

		Vector3 GetDefaultQuestGiverOffset();

		void UpdateMovementInfo();

		/// Reacts to the fields that are marked as changed.
		void ApplyFieldChanges();

		void ReadSpeeds(io::Reader& reader);

		/// Caster by spell id.
		using AuraCasters = std::unordered_map<uint32, uint64>;

		[[nodiscard]] AuraCasters GetAuraCasters() const;

		/// Plays the effects of auras that came or went.
		void NotifyAuraChanges(const AuraCasters& oldAuraCasterIds, const AuraCasters& newAuraCasterIds);

	public:
		void Apply(const VisibilitySetPropertyGroup &group, const AvatarConfiguration &configuration) override;
		void Apply(const MaterialOverridePropertyGroup &group, const AvatarConfiguration &configuration) override;
		void Apply(const ScalarParameterPropertyGroup &group, const AvatarConfiguration &configuration) override;

		void SetUnitNameVisible(bool show);

		/// Whether the unit's name text (shown while it is selected) should currently be displayed.
		[[nodiscard]] bool IsUnitNameVisible() const;

		/// The unit's name text, one line per entry (name, then subtitle or guild).
		[[nodiscard]] const String &GetUnitNameText() const;

		/// The reaction color of the unit's name text.
		[[nodiscard]] Color GetUnitNameColor() const;

		/// Gets the world position the bottom of the name text is anchored at (above the head).
		/// @returns false if the unit has no name anchor (no scene objects).
		bool GetUnitNameWorldPosition(Vector3 &position) const;

		UnitMovement *GetUnitMovement() const
		{
			ASSERT(m_unitMovement);
			return m_unitMovement.get();
		}

	private:
		/// Updates path-based movement towards the next waypoint
		void UpdatePathMovement(const float deltaTime);

		/// Completes the current movement path: clears path state and movement flags, resets
		/// the animation state, and hands movement control back to the local player if it was
		/// server controlled (notifying the server through the movementEnded signal when the
		/// destination was actually reached).
		/// @param reachedDestination True if the unit arrived at the path destination, false
		/// if the path ended for another reason (e.g. a stop packet interrupted it).
		void CompleteMovementPath(bool reachedDestination);

		/// Applies the facing a movement path ends with. A creature that turned without going
		/// anywhere turns visibly, everything else faces there at once.
		void ApplyPathFacing(const Radian& facing);

		/// Advances a running turn on the spot, see ApplyPathFacing.
		void UpdateTurnInPlace(float deltaTime);

		/// Returns true if the unit is currently following a movement path
		bool IsFollowingPath() const { return !m_movementPath.empty() && !m_pathCompleted; }

		/// Calculates position along the path based on distance traveled
		/// Applies easing at waypoint turns for smooth transitions
		Vector3 CalculatePositionAlongPath(float distance);

	public:
		/// Returns true if this unit is controlled by the local player
		virtual bool IsControlledByLocalPlayer() const;

	protected:
		NetClient &m_netDriver;
		MovementInfo m_movementInfo;

		float m_movementAnimationTime = 0.0f;
		Vector3 m_movementStart;
		Quaternion m_movementStartRot;
		Vector3 m_movementEnd;

		// Path-based movement system (replaces animation-based movement)
		std::vector<Vector3> m_movementPath;
		Vector3 m_pathStartPosition; // Where the unit was when path started
		size_t m_currentPathIndex = 0;
		std::optional<Radian> m_targetRotation;
		/// Facing a creature is turning to on the spot, empty while it is not turning.
		std::optional<Radian> m_turnInPlaceTarget;
		bool m_pathCompleted = false;
		GameTime m_pathStartTime = 0;			 // When the path movement started

		/// Whether movement is currently controlled by the server (charge effect). While set,
		/// no movement packets are sent and local movement input is suppressed.
		bool m_serverControlledMovement = false;

		/// See SetMovementSuspended.
		bool m_movementSuspended = false;
		/// When server controlled movement began; used as a failsafe to release control if the
		/// expected movement path never arrives.
		GameTime m_serverControlStartTime = 0;
		float m_pathTotalLength = 0.0f;			 // Total length of all path segments
		float m_pathMoveSpeed = 0.0f;			 // Movement speed derived from server path duration
		std::vector<float> m_pathSegmentLengths; // Length of each segment for time calculation

		// Path gravity simulation
		float m_pathVerticalVelocity = 0.0f; // Current vertical velocity for gravity
		bool m_pathOnGround = true;			 // Whether unit is on ground during path movement

		std::vector<const proto_client::SpellEntry *> m_spells;
		std::vector<const proto_client::SpellEntry *> m_spellBookSpells;

		/// Client-side cast state driving the nameplate cast bar.
		UnitCastInfo m_castInfo;

		uint64 m_victim = 0;

		std::weak_ptr<GameUnitC> m_targetUnit;

		float m_unitSpeed[movement_type::Count];

		CreatureInfo m_creatureInfo;

		/// The name of a persistent pet, which replaces the creature entry's name when set.
		String m_petName;

		SceneNode *m_nameComponentNode{nullptr};
		std::unique_ptr<WorldTextComponent> m_nameComponent;

		Capsule m_collider;

		/// @brief Hides the figure while the camera is too close to it.
		CameraProximityFade m_cameraFade;
		const proto_client::FactionEntry *m_faction = nullptr;

		const proto_client::FactionTemplateEntry *m_factionTemplate = nullptr;

		std::vector<std::unique_ptr<GameAuraC>> m_auras;

		std::shared_ptr<CustomizableAvatarDefinition> m_customizationDefinition;

		std::set<uint32> m_proficiencies;  ///< Set of proficiency IDs the unit has

	protected:
		/// @brief Layered animation controller owning all animation state selection and weights.
		std::unique_ptr<AnimationController> m_animationController;

		/// The visible glider while the unit glides or folds it; null otherwise.
		std::unique_ptr<GliderVisual> m_gliderVisual;
		std::vector<ParticleSystem*> m_meshParticles;

		/// Look of the equipped glider; without one no glider is drawn (sounds still play).
		std::optional<GliderAttachment> m_gliderAttachment;

		/// When the glider's open/close sounds and wind loop play.
		GliderSoundCues m_gliderSoundCues;

		/// Channel of the glider's wind loop while it plays.
		ChannelIndex m_gliderWindChannel = InvalidChannel;

		/// @brief Weapon category of the equipped main-hand item, fed into the animation
		/// controller to select weapon-specific combat idle override sets.
		anim_weapon_class::Type m_weaponClass{anim_weapon_class::Unarmed};

		/// Emote entry the active pose animation came from; its end clip plays on stand-up.
		uint32 m_activePoseEmoteId{0};
		/// Stand state the active pose was entered with (Stand = not posing). Distinguishes
		/// entering a new pose (plays the start clip) from variant swaps within the same pose.
		unit_stand_state::Type m_poseStandState{unit_stand_state::Stand};

		SceneNode *m_questGiverNode = nullptr;
		Entity *m_questGiverEntity = nullptr;
		QuestgiverStatus m_questGiverStatus = questgiver_status::None;

		/// @brief Whether the unit's visuals are currently hidden due to stealth.
		bool m_stealthHidden = false;

		AvatarConfiguration m_configuration;

		/// Meshes attached to the entity by the model's own item displays (NPC outfits).
		ItemDisplayAttachmentMap m_modelItemAttachments;

		/// Whether the weapons in m_modelItemAttachments are attached to their drawn bones.
		bool m_modelWeaponsDrawn = false;

		Vector3 m_questOffset = Vector3::Zero;

		float m_maxStepUpHeight = 0.35f;

		ManualRenderObject *m_normalDebugObject = nullptr;

		Vector3 m_velocity;

		Vector3 m_acceleration;

		Vector3 m_inputVector{0.0f, 0.0f, 0.0f};

		Vector3 m_lastInputVector{0.0f, 0.0f, 0.0f};

		std::unique_ptr<UnitMovement> m_unitMovement;

		bool m_pressedJump : 1 = false;

		bool m_wasJumping : 1 = false;

		float m_jumpKeyHoldTime = 0.0f;

		float m_jumpForceTimeRemaining = 0.0f;

		int32 m_jumpCurrentCount = 0;

		int32 m_jumpCurrentCountPreJump = 0;

		int32 m_jumpMaxCount = 1;

		float m_jumpMaxHoldTime = 0.0f;

		Radian m_yawInput{0.0f};

		std::queue<MovementEvent> m_movementEventQueue;

		/// @brief Buffered movement queue for remote players.
		RemoteMovementPlayback m_remoteMovement;

		/// Where the ground was searched last for a remote player, what came out and how long ago that was.
		Vector3 m_remoteGroundTarget;
		Vector3 m_remoteGroundPosition;
		float m_remoteGroundSeconds = 1.0f;

		/// @brief Glide settings of this unit (see SetTraversalSettings).
		TraversalSettings m_traversalSettings;

		GameTime m_lastHeartbeat = 0;

		/// @brief Whether the position is currently locked due to a stop packet being sent.
		/// When true, the next movement-starting packet must use m_syncedPosition.
		bool m_positionLocked = false;

		/// @brief The last position that was sent to the server.
		/// Used to ensure position consistency between stop and start packets.
		Vector3 m_syncedPosition;

		/// @brief The last position the server placed this unit at (spawn, teleport, end of a path).
		/// Its height lets the idle ground correction find a floor that streamed in after the unit.
		std::optional<Vector3> m_serverGroundPosition;

		/// @brief Map of active spell tints (spellId -> tint color).
		std::map<uint32, Vector4> m_spellTints;

		/// @brief Struct to track original materials and instances per SubEntity.
		struct SubEntityMaterialState
		{
			std::shared_ptr<class MaterialInterface> originalMaterial; // Shared material before tinting
			std::shared_ptr<class MaterialInstance> tintInstance; // Per-unit MaterialInstance for tinting
		};

		/// @brief Map of SubEntity -> material state (only populated when tinting is active).
		std::map<class SubEntity*, SubEntityMaterialState> m_tintMaterialStates;

		/// @brief Which transition effect (ModelDataEntry spawn_effect / despawn_effect) plays.
		enum class TransitionState : uint8
		{
			None,
			Spawning,
			Despawning
		};

		TransitionState m_transition = TransitionState::None;

		/// @brief The server created this unit with object_update_flags::Spawned; its spawn effect
		///        starts once its model is set up.
		bool m_spawnEffectPending = false;

		/// @brief Seconds the transition effect has been playing (may start past 0, see StartTransitionEffect).
		float m_transitionElapsed = 0.0f;

		/// @brief Total seconds the transition effect lasts.
		float m_transitionDuration = 0.0f;

		/// @brief Name of the scalar material parameter the transition effect drives.
		String m_transitionParameter;

		/// @brief Per-unit material instances exposing m_transitionParameter.
		std::vector<std::shared_ptr<class MaterialInstance>> m_transitionMaterials;

		/// @brief The materials the sub meshes had before the transition effect swapped them, restored
		///        when a spawn effect ends.
		std::vector<std::pair<class SubEntity*, std::shared_ptr<class MaterialInterface>>> m_transitionOriginalMaterials;

		/// @brief Connections to animation notify signals.
		scoped_connection_container m_animNotifyConnections;

		/// Health and power are extrapolated between server syncs (own player only).
		bool m_predictRegeneration = false;

		/// Local time at which health, power or a regeneration rate was last received.
		GameTime m_regenSyncTime = 0;

		/// Extrapolates a synced value by its replicated rate (per five seconds) since the last sync.
		[[nodiscard]] int64 PredictRegeneration(int64 value, int64 maxValue, float ratePerFiveSeconds) const;

		/// @brief Sound entry player used to play PlaySound animation notifies (injected by the client, may be null).
		static SoundEntryPlayer* s_soundEntryPlayer;

		/// @brief Reads model files ahead of use (injected by the client, may be empty).
		static ModelFilePrefetcher s_modelFilePrefetcher;

		/// @brief Id of the deferred display update in flight, or 0. Ids are unique across units, so the
		///	completion of a request never applies to another unit spawned under the same guid.
		uint64 m_pendingDisplayRequest = 0;

		/// @brief Appends the files of a display id's model which were never opened before.
		/// @return false if all of it was loaded before (or the model is unknown) and it can be applied at once.
		bool CollectUnloadedModelFiles(uint32 displayId, std::vector<String>& outFiles) const;

		/// @brief The sparkle of a body that can be looted, or null.
		std::unique_ptr<InteractionSparkles> m_sparkles;

		/// @brief Smoothly interpolated swim pitch (radians) currently applied to the mesh. Blends
		/// toward the control pitch while swimming and moving, and toward 0 when idle/out of water.
		float m_swimMeshPitch = 0.0f;

		/// @brief Client-side spell modifier cache. 
		/// Key: packed (type << 16 | effectIndex << 8 | op), Value: total modifier value.
		std::map<uint32, int32> m_spellMods;

		/// The auras before TakeOver, until EndTakeOver.
		std::optional<AuraCasters> m_auraCastersBefore;
	};
}
