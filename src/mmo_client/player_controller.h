// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "frame_ui/mouse_event_args.h"
#include "game_client/game_unit_c.h"
#include "game_protocol/game_protocol.h"
#include "scene_graph/scene.h"
#include "input_control.h"
#include "base/vector.h"

namespace mmo
{
	class VendorClient;
	class LootClient;
	class TrainerClient;
	class BankClient;
	class QuestClient;
	class Scene;
	class SceneNode;
	class Camera;
	class RealmConnector;
	class SpellCast;
	class Movement;

	/// @brief This class controls a player entity.
	class PlayerController final : public IInputControl
	{
	public:
		PlayerController(Scene& scene, RealmConnector& connector, LootClient& lootClient, VendorClient& vendorClient, TrainerClient& trainerClient, SpellCast& spellCast, BankClient& bankClient, QuestClient& questClient);

		~PlayerController() override;

	public:
		void StopAllMovement();

		void Update(float deltaSeconds);
		
		void OnMouseDown(MouseButton button, int32 x, int32 y);

		void OnMouseUp(MouseButton button, int32 x, int32 y);

		void OnMouseMove(int32 x, int32 y);

		void OnMouseWheel(int32 delta);
		
		void SetControlledUnit(const std::shared_ptr<GameUnitC>& controlledUnit);

		[[nodiscard]] const std::shared_ptr<GameUnitC>& GetControlledUnit() const { return m_controlledUnit; }

		[[nodiscard]] Camera& GetCamera() const { ASSERT(m_defaultCamera); return *m_defaultCamera;}

		[[nodiscard]] SceneNode* GetRootNode() const { return m_controlledUnit ? m_controlledUnit->GetSceneNode() : nullptr; }

		/// @brief Gets the object currently hovered by the mouse. Resolved through the object
		///        manager on every call, so an object that despawned while hovered yields
		///        nullptr instead of a dangling pointer.
		[[nodiscard]] std::shared_ptr<GameObjectC> GetHoveredObject() const;

		/// Performs the default right-click interaction with a game object: attack living
		/// enemies, talk to / trade with friendly NPCs, loot corpses, use world objects.
		/// Shared by the world right-click and the nameplate right-click.
		void InteractWithObject(GameObjectC& object);

		[[nodiscard]] int32 GetMouseX() const { return m_x; }
		[[nodiscard]] int32 GetMouseY() const { return m_y; }

		/// @brief Adds camera shake "trauma". Trauma decays over time and drives a screen shake
		/// whose magnitude scales with trauma squared, so light hits stay subtle. Clamped to [0,1].
		/// @param amount Trauma to add (roughly 0.15 for a light hit, up to ~0.6 for a heavy/critical hit).
		void AddTrauma(float amount);

		/// @brief Orbits the camera around the controlled unit without turning the unit.
		/// @remark Used by scripted captures (the benchmark command) to sweep the view around.
		/// @param degrees The yaw to add, in degrees.
		void RotateCamera(float degrees);

		/// @brief Takes the camera away from the player, fully or in part: the view is the player's own
		///        camera blended towards the given placement. Used by cutscenes. The player camera keeps
		///        being updated underneath, so blending back to it is seamless.
		/// @param position Eye position in world space.
		/// @param orientation Orientation in world space.
		/// @param weight 0 shows the player's camera, 1 the given placement, values between blend.
		/// @param fovDegrees Vertical field of view of the placement in degrees, or 0 to keep the
		///        player camera's field of view.
		void SetCameraOverride(const Vector3& position, const Quaternion& orientation, float weight, float fovDegrees);

		/// @brief Gives the camera back to the player.
		void ClearCameraOverride();

		/// @brief Whether the camera is currently taken away from the player (see SetCameraOverride).
		[[nodiscard]] bool HasCameraOverride() const { return m_cameraOverrideActive; }

		/// @brief Locks or unlocks the player's control over the character and the camera. Locking
		///        releases every held movement key and mouse button; the stop reaches the server
		///        through the regular movement updates. While locked, the mouse cursor is hidden and
		///        nothing in the world can be hovered.
		void SetInputLocked(bool locked);

		/// @brief Whether the player's control is locked (see SetInputLocked).
		[[nodiscard]] bool IsInputLocked() const { return m_inputLocked; }

	private:
		void SetupCamera();

		void ResetControls();
		
		void MovePlayer();

		void StrafePlayer();

		void TurnPlayer();

		void SendMovementUpdate(uint16 opCode) const;

		void SendMovementUpdateWithInfo(uint16 opCode, const MovementInfo& movementInfo) const;

		void NotifyCameraZoomChanged();

		void ClampCameraPitch();

		/// @return Whether the swimming character is as high in the water as it can get.
		[[nodiscard]] bool IsFloatingAtSurface() const;

		void OnMovementCompleted(GameUnitC& unit, const MovementInfo& movementInfo);

		void HandleCameraCollision();

		/// @brief Decays camera shake trauma and applies the resulting screen-shake offset to the
		/// camera node on top of its collision-resolved position. Called once per frame.
		void UpdateCameraShake(float deltaSeconds);

		/// @brief Checks whether the npc would still talk to the player, so its dialog may stay open.
		/// @param npcGuid Guid of the npc whose dialog is open.
		[[nodiscard]] bool CanKeepNpcDialogOpen(ObjectGuid npcGuid) const;

		/// @brief Closes the dialogs (gossip and quests, vendor, trainer, bank) of npcs that would not talk to
		/// the player anymore. Called once per frame, since the npc may move or enter combat on its own.
		void CloseUnreachableNpcDialogs();

		void SetOrbitModeEnabled(bool enable);

		/// @brief Places the camera for the frame: on the player's camera node, or - while an
		///        override is set - on its own node between the player's camera and the override.
		void ApplyCameraOverride();

	public:
		void SetControlBit(const ControlFlags::Type flag, bool set) override;

		void ToggleControlBit(const ControlFlags::Type flag) override { if (m_inputLocked) { return; } if (m_controlFlags & flag) { m_controlFlags &= ~flag; } else { m_controlFlags |= flag; } }

		void Jump() override;

		void StopJump() override;

		void ToggleWalkMode() override;

		void OnHoveredObjectChanged(ObjectGuid previousHoveredObjectGuid);

		void ProcessMovementEvent(const MovementEvent& movementEvent);

	private:
		Scene& m_scene;
		LootClient& m_lootClient;
		VendorClient& m_vendorClient;
		TrainerClient& m_trainerClient;
		BankClient& m_bankClient;
		QuestClient& m_questClient;
		std::unique_ptr<RaySceneQuery> m_selectionSceneQuery;
		RealmConnector& m_connector;
		SpellCast& m_spellCast;
		Camera* m_defaultCamera { nullptr };
		SceneNode* m_cameraOffsetNode{ nullptr };
		SceneNode* m_cameraAnchorNode { nullptr };
		SceneNode* m_cameraPitchNode{ nullptr };
		SceneNode* m_cameraNode { nullptr };
		std::shared_ptr<GameUnitC> m_controlledUnit;
		uint32 m_mouseMoved = 0;
		bool m_leftButtonDown { false };
		bool m_rightButtonDown { false };
		Vector<int32, 2> m_lastMousePosition {};
		GameTime m_lastHeartbeat { 0 };
		uint32 m_controlFlags { ControlFlags::None };
		uint32 m_mouseDownTime = 0;
		int32 m_x = 0, m_y = 0;
		/// GUID of the object currently hovered by the mouse, resolved through ObjectMgr on
		/// access so an object that despawns while hovered is handled safely (no dangling
		/// pointer). 0 when nothing is hovered.
		ObjectGuid m_hoveredObjectGuid = 0;
		/// GUID of the unit currently showing the hover ring, resolved through ObjectMgr so a
		/// despawned unit is handled safely (no dangling pointer). 0 when nothing is highlighted.
		ObjectGuid m_hoverRingGuid = 0;
		scoped_connection_container m_cvarConnections;
		scoped_connection m_moveCompleted;
		GameTime m_nextSetFacing = 0;

		/// Character dive pitch while swimming. Controlled only by right-mouse vertical drag,
		/// clamped, and reset to zero when not swimming. Independent of the visual camera pitch.
		Radian m_swimPitch { 0.0f };
		/// True while the jump key is held; under water this drives an upward swim.
		bool m_swimAscend { false };

		Vector3 m_desiredCameraLocation;
		Quaternion m_savedOrientation;

		/// @brief Node the camera sits on while it is taken away from the player. Child of the scene root.
		SceneNode* m_overrideCameraNode { nullptr };
		bool m_cameraOverrideActive { false };
		/// @brief Whether the camera is currently attached to m_overrideCameraNode instead of m_cameraNode.
		bool m_cameraOnOverrideNode { false };
		Vector3 m_cameraOverridePosition;
		Quaternion m_cameraOverrideOrientation;
		float m_cameraOverrideWeight { 0.0f };
		float m_cameraOverrideFov { 0.0f };
		/// @brief The player camera's own field of view, restored when the override ends.
		Radian m_defaultFovY { 0.0f };
		bool m_inputLocked { false };

		/// @brief Current camera-shake trauma in [0,1]; decays to zero over ~0.4s.
		float m_cameraTrauma { 0.0f };
		/// @brief Time accumulator driving the shake noise while trauma is active.
		float m_cameraShakeTime { 0.0f };
	};
}
