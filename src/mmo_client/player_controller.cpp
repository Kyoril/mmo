// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "player_controller.h"

#include "game/traversal.h"

#include "cursor.h"
#include "event_loop.h"
#include "vector_sink.h"
#include "net/realm_connector.h"
#include "console/console_var.h"
#include "game_client/movement_log.h"
#include "scene_graph/camera.h"
#include "scene_graph/scene.h"
#include "scene_graph/scene_node.h"
#include "mmo_client/systems/loot_client.h"
#include "mmo_client/systems/trainer_client.h"
#include "mmo_client/client_setting_limits.h"
#include "mmo_client/ui/nameplate_frame.h"
#include "game_client/movement_event.h"

#include "platform.h"
#include "frame_ui/button.h"
#include "mmo_client/systems/spell_cast.h"
#include "mmo_client/systems/vendor_client.h"
#include "mmo_client/systems/bank_client.h"
#include "mmo_client/systems/unit_gossip_voice.h"
#include "frame_ui/frame_mgr.h"
#include "game/loot.h"
#include "game_client/object_mgr.h"
#include "game_client/game_world_object_c_base.h"
#include "terrain/tile.h"

namespace mmo
{
	// Console variables for gameplay
	static ConsoleVar* s_mouseSensitivityCVar = nullptr;
	static ConsoleVar* s_invertVMouseCVar = nullptr;
	static ConsoleVar* s_maxCameraZoomCVar = nullptr;
	static ConsoleVar* s_cameraZoomCVar = nullptr;

	static ConsoleVar* s_resetCameraYawCVar = nullptr;
	static ConsoleVar* s_resetCameraPitchCVar = nullptr;
	static ConsoleVar* s_showPlayerCollisionCVar = nullptr;

	static ConsoleVar* s_logMovementCVar = nullptr;

	static ConsoleVar* s_cameraShakeIntensityCVar = nullptr;

	/// Near clip plane of the player camera in metres. The depth buffer resolves roughly
	/// distance^2 / (near * 2^24), so the old 1 cm near plane left only ~6 cm of depth precision at
	/// 100 m and ~0.5 m at 300 m: overlapping rock meshes and distant terrain z-fought. At 20 cm
	/// that error is 20 times smaller, and nothing of the world gets that close to the camera.
	static constexpr float s_cameraNearClip = 0.2f;

	extern Cursor g_cursor;

	PlayerController::PlayerController(Scene& scene, RealmConnector& connector, LootClient& lootClient, VendorClient& vendorClient, TrainerClient& trainerClient, SpellCast& spellCast, BankClient& bankClient)
		: m_scene(scene)
		, m_lootClient(lootClient)
		, m_vendorClient(vendorClient)
		, m_trainerClient(trainerClient)
		, m_bankClient(bankClient)
		, m_connector(connector)
		, m_spellCast(spellCast)
	{
		if (!s_mouseSensitivityCVar)
		{
			s_mouseSensitivityCVar = ConsoleVarMgr::RegisterConsoleVar("MouseSensitivity", "Gets or sets the mouse sensitivity value", "0.25");
			s_invertVMouseCVar = ConsoleVarMgr::RegisterConsoleVar("InvertVMouse", "Whether the vertical camera rotation is inverted.", "1");
			s_maxCameraZoomCVar = ConsoleVarMgr::RegisterConsoleVar("MaxCameraZoom", "Gets or sets the maximum camera zoom value.", "8");
			s_cameraZoomCVar = ConsoleVarMgr::RegisterConsoleVar("CameraZoom", "Gets or sets the current camera zoom value.", "8");

			s_resetCameraYawCVar = ConsoleVarMgr::RegisterConsoleVar("ResetCameraHorizontally", "Gets or sets whether the camera yaw will be reset while moving.", "1");
			s_resetCameraPitchCVar = ConsoleVarMgr::RegisterConsoleVar("ResetCameraVertically", "Gets or sets whether the camera pitch will be reset while moving.", "1");

			s_showPlayerCollisionCVar = ConsoleVarMgr::RegisterConsoleVar("ShowPlayerCollision", "Gets or sets whether the player collision should be visible.", "0");

			s_logMovementCVar = ConsoleVarMgr::RegisterConsoleVar("LogMovement",
				"Set to 1 to write detailed movement events to Logs/Movement.log. 0 disables.", "0");

			s_cameraShakeIntensityCVar = ConsoleVarMgr::RegisterConsoleVar("CameraShakeIntensity",
				"Scales combat camera shake. 1 is default, 0 disables it.", "1");
		}

		m_cvarConnections += {
			s_maxCameraZoomCVar->Changed += [this](ConsoleVar&, const std::string&)
				{
					NotifyCameraZoomChanged();
				},
			s_cameraZoomCVar->Changed += [this](ConsoleVar&, const std::string&)
				{
					NotifyCameraZoomChanged();
				},
			s_showPlayerCollisionCVar->Changed += [this](ConsoleVar& var, const std::string&)
				{
					if (!m_controlledUnit)
					{
						return;
					}

					m_controlledUnit->SetCollisionVisibility(var.GetBoolValue());
				},
			s_logMovementCVar->Changed += [](ConsoleVar& var, const std::string&)
				{
					if (var.GetBoolValue())
					{
						MovementLog::Get().Open("Logs/Movement.log");
						ILOG("Movement logs enabled");
					}
					else
					{
						MovementLog::Get().Close();
						ILOG("Movement logs disabled");
					}
				}
		};

		m_selectionSceneQuery = m_scene.CreateRayQuery(Ray());
		m_selectionSceneQuery->SetQueryMask(0x00000002);

		SetupCamera();
	}

	PlayerController::~PlayerController()
	{
		// A cursor hidden by the input lock must not stay hidden without a controller to show it again
		SetInputLocked(false);

		// Ensure we reset the cursor type properly
		g_cursor.SetCursorType(CursorType::Pointer);
		Platform::ReleaseMouseCapture();

		m_controlledUnit.reset();

		if (m_defaultCamera)
		{
			m_scene.DestroyCamera(*m_defaultCamera);
			m_defaultCamera = nullptr;
		}

		if (m_cameraNode)
		{
			m_scene.DestroySceneNode(*m_cameraNode);
			m_cameraNode = nullptr;
		}

		if (m_overrideCameraNode)
		{
			m_scene.DestroySceneNode(*m_overrideCameraNode);
			m_overrideCameraNode = nullptr;
		}

		if (m_cameraAnchorNode)
		{
			m_scene.DestroySceneNode(*m_cameraAnchorNode);
			m_cameraAnchorNode = nullptr;
		}

		if (m_cameraOffsetNode)
		{
			m_scene.DestroySceneNode(*m_cameraOffsetNode);
			m_cameraOffsetNode = nullptr;
		}
	}

	void PlayerController::StopAllMovement()
	{
		m_controlFlags = ControlFlags::None;
	}

	void PlayerController::MovePlayer()
	{
		int movementDirection = (m_controlFlags & ControlFlags::Autorun) != 0;

		if (m_controlFlags & ControlFlags::MoveForwardKey)
		{
			++movementDirection;
		}
		if (m_controlFlags & ControlFlags::MoveBackwardKey)
		{
			--movementDirection;
		}

		// If both flags are set, we also move the player forward (equal to holding both mouse buttons down at the same time)
		if ((m_controlFlags & ControlFlags::MoveAndTurnPlayer) == ControlFlags::MoveAndTurnPlayer)
		{
			++movementDirection;
		}

		if (!m_controlledUnit->IsAlive() || m_controlledUnit->IsRooted())
		{
			movementDirection = 0;
		}

		if (movementDirection != 0)
		{
			const bool forward = movementDirection > 0;

			if (m_controlFlags & ControlFlags::MoveSent)
			{
				return;
			}

			m_controlledUnit->StartMove(forward);

			SetControlBit(ControlFlags::MoveSent, true);
			return;
		}

		if((m_controlFlags & ControlFlags::MoveSent) != 0)
		{
			m_controlledUnit->StopMove();
			
			SetControlBit(ControlFlags::MoveSent, false);
		}
	}

	void PlayerController::StrafePlayer()
	{
		int direction = (m_controlFlags & ControlFlags::StrafeLeftKey) != 0;
		if ((m_controlFlags & ControlFlags::TurnPlayer) != 0 && (m_controlFlags & ControlFlags::TurnLeftKey) != 0)
		{
			++direction;
		}

		if ((m_controlFlags & ControlFlags::StrafeRightKey) != 0)
		{
			--direction;
		}

		if ((m_controlFlags & ControlFlags::TurnPlayer) != 0 && (m_controlFlags & ControlFlags::TurnRightKey) != 0)
		{
			--direction;
		}


		if (!m_controlledUnit->IsAlive() || m_controlledUnit->IsRooted())
		{
			direction = 0;
		}

		if (direction != 0)
		{
			const bool left = direction > 0;

			if ((m_controlFlags & ControlFlags::StrafeSent) != 0)
			{
				// Already strafing — check if direction changed. If so, send
				// StopStrafe + StartStrafe in the new direction so the network
				// and local physics stay consistent.
				const bool currentlyLeft = (m_controlledUnit->GetMovementInfo().movementFlags & movement_flags::StrafeLeft) != 0;
				if (currentlyLeft != left)
				{
					m_controlledUnit->StopStrafe();
					SetControlBit(ControlFlags::StrafeSent, false);
					// Fall through to start strafe in new direction (StrafeSent is now false)
				}
				else
				{
					return;
				}
			}

			m_controlledUnit->StartStrafe(left);
			
			SetControlBit(ControlFlags::StrafeSent, true);
			return;
		}

		if (m_controlFlags & ControlFlags::StrafeSent)
		{
			m_controlledUnit->StopStrafe();
			SetControlBit(ControlFlags::StrafeSent, false);
		}
	}

	void PlayerController::TurnPlayer()
	{
		if ((m_controlFlags & ControlFlags::TurnPlayer) == 0 || (m_controlFlags & ControlFlags::TurnSent) != 0)
		{
			int direction = ((m_controlFlags & ControlFlags::TurnLeftKey) != 0);
			if ((m_controlFlags & ControlFlags::TurnRightKey))
			{
				--direction;
			}

			if (!m_controlledUnit->IsAlive())
			{
				direction = 0;
			}

			if ((m_controlFlags & ControlFlags::TurnPlayer) != 0)
			{
				direction = 0;
			}

			if (direction != 0)
			{
				//m_controlledUnit->AddYawInput(Radian(m_controlledUnit->GetSpeed(movement_type::Turn)) * direction);

				if ((m_controlFlags & ControlFlags::TurnSent))
				{
					return;
				}
				
				const bool left = direction > 0;
				m_controlledUnit->StartTurn(left);
				
				// Generate movement event instead of sending packet directly
				const MovementInfo& movementInfo = m_controlledUnit->GetMovementInfo();
				//m_movement.QueueMovementEvent(
				//	left ? MovementEventType::StartTurnLeft : MovementEventType::StartTurnRight,
				//	GetAsyncTimeMs(),
				//	movementInfo
				//);
				
				SetControlBit(ControlFlags::TurnSent, true);
			}
			else if (m_controlFlags & ControlFlags::TurnSent)
			{
				m_controlledUnit->StopTurn();
				
				// Generate movement event instead of sending packet directly
				//const MovementInfo& movementInfo = m_controlledUnit->GetMovementInfo();
				//m_movement.QueueMovementEvent(MovementEventType::StopTurn, GetAsyncTimeMs(), movementInfo);
				
				SetControlBit(ControlFlags::TurnSent, false);
			}
		}
	}

	void PlayerController::SendMovementUpdate(const uint16 opCode) const
	{
		// Build the movement data
		MovementInfo info = m_controlledUnit->GetMovementInfo();
		info.timestamp = GetAsyncTimeMs();
		info.position = m_controlledUnit->GetSceneNode()->GetDerivedPosition();
		info.facing = m_controlledUnit->GetSceneNode()->GetDerivedOrientation().GetYaw();
		// Preserve pitch while swimming/flying (it drives vertical movement and is serialized);
		// otherwise the unit has no meaningful pitch and we send zero.
		if (!info.IsSwimming() && (info.movementFlags & movement_flags::Flying) == 0)
		{
			info.pitch = Radian(0);
		}
		m_connector.SendMovementUpdate(m_controlledUnit->GetGuid(), opCode, info);
	}

	void PlayerController::SendMovementUpdateWithInfo(const uint16 opCode, const MovementInfo& movementInfo) const
	{
		// Use the exact MovementInfo from the event to prevent position desync
		m_connector.SendMovementUpdate(m_controlledUnit->GetGuid(), opCode, movementInfo);
	}

	void PlayerController::NotifyCameraZoomChanged()
	{
		ASSERT(s_maxCameraZoomCVar);
		ASSERT(s_cameraZoomCVar);

		const float newZoom = ClampCameraZoom(s_cameraZoomCVar->GetFloatValue(), s_maxCameraZoomCVar->GetFloatValue());
		m_desiredCameraLocation = m_cameraNode->GetOrientation() * (Vector3::UnitZ * newZoom);
	}

	void PlayerController::ClampCameraPitch()
	{
		const float clampDegree = 60.0f;

		// Ensure the camera pitch is clamped
		const Radian pitch = m_cameraPitchNode->GetOrientation().GetPitch();
		if (pitch < Degree(-clampDegree))
		{
			m_cameraPitchNode->Pitch(Degree(-clampDegree) - pitch, TransformSpace::Local);
		}
		if (pitch > Degree(clampDegree))
		{
			m_cameraPitchNode->Pitch(Degree(clampDegree) - pitch, TransformSpace::Local);
		}
	}

	void PlayerController::OnMovementCompleted(GameUnitC& unit, const MovementInfo& movementInfo)
	{
		// This handles automated movement completion (e.g., pathfinding)
		// Keep as direct packet for now since it's not user-initiated movement
		SendMovementUpdate(game::client_realm_packet::MoveEnded);
	}

	void PlayerController::HandleCameraCollision()
	{
		float zoom = ClampCameraZoom(s_cameraZoomCVar->GetFloatValue(), s_maxCameraZoomCVar->GetFloatValue());
		if (zoom <= 0.0f)
		{
			return;
		}

		m_desiredCameraLocation = m_cameraNode->GetOrientation() * (Vector3::UnitZ * zoom);
		m_cameraNode->SetPosition(m_desiredCameraLocation);

		// Camera raycast
		m_selectionSceneQuery->ClearResult();
		m_selectionSceneQuery->SetSortByDistance(true);
		m_selectionSceneQuery->SetQueryMask(1 << 6);
		const Ray cameraRay(m_cameraAnchorNode->GetDerivedPosition(), m_cameraNode->GetDerivedPosition());
		m_selectionSceneQuery->SetRay(cameraRay);
		m_selectionSceneQuery->Execute();

		const auto& cameraHitResult = m_selectionSceneQuery->GetLastResult();

		// Find the closest world-space hit across all candidate objects.
		// penetrationDepth from TestRayCollision is in the entity's local space, so we cannot
		// compare it directly against the world-space zoom distance.  Instead we use the
		// world-space contactPoint that TestRayCollision already converts for us.
		const Vector3 rayOrigin = cameraRay.origin;
		float closestWorldHitDistance = std::numeric_limits<float>::max();

		for (auto& result : cameraHitResult)
		{
			// Check if the movable object is collidable
			const ICollidable* collidable = result.movable->GetCollidable();
			if (!collidable || !collidable->IsCollidable())
			{
				continue;
			}

			CollisionResult collisionResult;
			if (collidable->TestRayCollision(cameraRay, collisionResult))
			{
				// Compute world-space distance from the ray origin to the contact point.
				// This is correct regardless of the entity's scale or orientation.
				const float worldHitDistance = (collisionResult.contactPoint - rayOrigin).GetLength();
				if (worldHitDistance < closestWorldHitDistance)
				{
					closestWorldHitDistance = worldHitDistance;
				}
			}
		}

		if (closestWorldHitDistance < zoom)
		{
			// Keep the near plane (and its corners, which reach a little further out) in front of the wall
			const float safetyOffset = s_cameraNearClip + 0.1f;
			zoom = std::max(0.0f, closestWorldHitDistance - safetyOffset);
		}

		m_desiredCameraLocation = m_cameraNode->GetOrientation() * (Vector3::UnitZ * zoom);
		m_cameraNode->SetPosition(m_desiredCameraLocation);
	}

	void PlayerController::AddTrauma(const float amount)
	{
		if (amount <= 0.0f)
		{
			return;
		}

		m_cameraTrauma = std::min(1.0f, m_cameraTrauma + amount);
	}

	void PlayerController::UpdateCameraShake(const float deltaSeconds)
	{
		if (m_cameraTrauma <= 0.0f)
		{
			return;
		}

		// Decay trauma toward zero (~0.4s to settle from full).
		m_cameraTrauma = std::max(0.0f, m_cameraTrauma - deltaSeconds * 2.5f);
		m_cameraShakeTime += deltaSeconds;

		// No shake in first person (zoom 0), or when disabled via cvar. HandleCameraCollision
		// already left the camera at its base position, so nothing to restore here.
		const float zoom = s_cameraZoomCVar->GetFloatValue();
		const float intensity = s_cameraShakeIntensityCVar ? s_cameraShakeIntensityCVar->GetFloatValue() : 1.0f;
		if (zoom <= 0.0f || intensity <= 0.0f)
		{
			return;
		}

		// Magnitude scales with trauma^2 so weak hits are subtle and strong hits punchy.
		const float shake = m_cameraTrauma * m_cameraTrauma;
		if (shake <= 0.0f)
		{
			// Just settled this frame: make sure the un-shaken position is restored.
			m_cameraNode->SetPosition(m_desiredCameraLocation);
			return;
		}

		constexpr float maxTranslate = 0.25f; // world units of offset at full trauma

		// Summed sines at incommensurate frequencies give smooth, non-repeating motion.
		const float t = m_cameraShakeTime;
		const float offsetX = (std::sin(t * 43.0f) + 0.5f * std::sin(t * 71.0f)) * shake * maxTranslate * intensity;
		const float offsetY = (std::sin(t * 37.0f + 1.7f) + 0.5f * std::sin(t * 61.0f)) * shake * maxTranslate * intensity;

		// Offset within the camera's local view plane so it reads as screen shake, layered on
		// top of the collision-resolved base position computed in HandleCameraCollision.
		const Vector3 shakeOffset = m_cameraNode->GetOrientation() * Vector3(offsetX, offsetY, 0.0f);
		m_cameraNode->SetPosition(m_desiredCameraLocation + shakeOffset);
	}

	void PlayerController::RotateCamera(const float degrees)
	{
		if (m_cameraAnchorNode)
		{
			m_cameraAnchorNode->Yaw(Degree(degrees), TransformSpace::Parent);
		}
	}

	void PlayerController::SetOrbitModeEnabled(bool enable)
	{
		// Already enabled / disabled? Then do nothing
		if (enable == !m_cameraAnchorNode->IsInheritingOrientation())
		{
			return;
		}

		if (enable)
		{
			const Quaternion storedOrientation = m_cameraAnchorNode->GetDerivedOrientation();
			m_cameraAnchorNode->SetInheritOrientation(false);
			m_cameraAnchorNode->SetOrientation(storedOrientation);
		}
		else
		{
			const Quaternion storedOrientation = m_cameraAnchorNode->GetDerivedOrientation();

			// Convert stored world space orientation to parent space
			const Quaternion parentOrientation = m_cameraAnchorNode->GetParentSceneNode()->GetDerivedOrientation().Inverse();
			const Quaternion localOrientation = parentOrientation * storedOrientation;

			m_cameraAnchorNode->SetInheritOrientation(true);
			m_cameraAnchorNode->SetOrientation(localOrientation);
		}
	}

	void PlayerController::SetControlBit(const ControlFlags::Type flag, bool set)
	{
		// A locked controller only lets go of things
		if (set && m_inputLocked)
		{
			return;
		}

		if (set)
		{
			m_controlFlags |= flag;

			// Only forward/backward movement cancels auto run; strafing is allowed while auto running
			if ((flag & (ControlFlags::MoveForwardKey | ControlFlags::MoveBackwardKey)) != 0)
			{
				m_controlFlags &= ~ControlFlags::Autorun;
			}

			if ((flag & (ControlFlags::TurnCamera | ControlFlags::TurnPlayer)) != 0)
			{
				if ((flag & ControlFlags::TurnCamera) != 0 && (m_controlFlags & ControlFlags::TurnPlayer) == 0)
				{
					SetOrbitModeEnabled(true);
				}
				else
				{
					SetOrbitModeEnabled(false);
				}
			}
			
			// If any relevant flag was added and we are moving using both mouse buttons now, remove auto run flag
			if (((flag & ControlFlags::MoveAndTurnPlayer) != 0) &&
				(m_controlFlags & ControlFlags::MoveAndTurnPlayer) == ControlFlags::MoveAndTurnPlayer)
			{
				m_controlFlags &= ~ControlFlags::Autorun;
			}
		}
		else
		{
			m_controlFlags &= ~flag;

			if ((flag & (ControlFlags::TurnCamera | ControlFlags::TurnPlayer)) != 0)
			{
				if ((flag & ControlFlags::TurnPlayer) != 0 && (m_controlFlags & ControlFlags::TurnCamera) != 0)
				{
					SetOrbitModeEnabled(true);
				}
				else
				{
					SetOrbitModeEnabled(false);
				}
			}
		}
	}

	void PlayerController::Jump()
	{
		// Between two shards nobody would hear of the jump or the glider.
		if (!m_controlledUnit || m_inputLocked || m_connector.IsChangingShard())
		{
			return;
		}

		// Can't jump when dead or while the server controls our movement (charge)
		if (!m_controlledUnit->IsAlive() || m_controlledUnit->IsMovementControlledByServer())
		{
			return;
		}

		// Rooted: no jump and no new glide, but an open glider can still be closed. Otherwise a
		// root in an updraft would lift the player until Vigor runs out.
		if (m_controlledUnit->IsRooted())
		{
			if (m_controlledUnit->IsGliding())
			{
				m_controlledUnit->StopGlide();
			}

			return;
		}

		// Under water, the jump key swims the player upward instead of jumping.
		if (m_controlledUnit->GetMovementInfo().IsSwimming())
		{
			m_swimAscend = true;
			return;
		}

		// In the air, the jump key opens or closes the glider instead. A mid-air jump is not
		// possible anyway (one jump at a time), so the jump state is left alone.
		if (m_controlledUnit->GetUnitMovement() && m_controlledUnit->GetUnitMovement()->IsFalling())
		{
			if (!m_controlledUnit->IsGliding() &&
				m_controlledUnit->GetGliderUsability() == glider_usability::NoGliderEquipped)
			{
				FrameManager::Get().TriggerLuaEvent("GAME_ERROR", "ERR_NO_GLIDER_EQUIPPED");
				return;
			}

			m_controlledUnit->TryToggleGlide();
			return;
		}

		m_controlledUnit->Jump();
	}

	void PlayerController::StopJump()
	{
		if (!m_controlledUnit)
		{
			return;
		}

		m_swimAscend = false;

		m_controlledUnit->StopJumping();
	}

	void PlayerController::ToggleWalkMode()
	{
		if (!m_controlledUnit)
		{
			return;
		}

		m_controlledUnit->ToggleWalkMode();
	}

	std::shared_ptr<GameObjectC> PlayerController::GetHoveredObject() const
	{
		if (m_hoveredObjectGuid == 0)
		{
			return nullptr;
		}

		return ObjectMgr::Get<GameObjectC>(m_hoveredObjectGuid);
	}

	void PlayerController::OnHoveredObjectChanged(const ObjectGuid previousHoveredObjectGuid)
	{
		const auto hoveredObject = GetHoveredObject();
		if (hoveredObject)
		{
			if(hoveredObject->CanBeLooted())
			{
				g_cursor.SetCursorType(CursorType::Loot);
			}
			else
			{
				if (hoveredObject->IsUnit())
				{
					GameUnitC& unit = hoveredObject->AsUnit();
					if (unit.IsAlive())
					{
						if (hoveredObject->Get<uint32>(object_fields::NpcFlags) != 0)
						{
							g_cursor.SetCursorType(CursorType::Gossip);
						}
						else
						{
							g_cursor.SetCursorType(m_controlledUnit->IsFriendlyTo(unit) ? CursorType::Pointer : CursorType::Attack);
						}
					}
					else
					{
						g_cursor.SetCursorType(CursorType::Pointer);
					}
				}
				else if (hoveredObject->IsWorldObject())
				{
					// Check if object is usable by the player
					if (hoveredObject->IsUsable(m_controlledUnit->AsPlayer()))
					{
						g_cursor.SetCursorType(CursorType::Interact);
					}
					else
					{
						g_cursor.SetCursorType(CursorType::Pointer);
					}
				}
				else
				{
					g_cursor.SetCursorType(CursorType::Pointer);
				}
			}
		}
		else
		{
			g_cursor.SetCursorType(CursorType::Pointer);
		}

		if (m_hoveredObjectGuid != previousHoveredObjectGuid)
		{
			// Update the ground hover ring. Track it by GUID and resolve through ObjectMgr so a
			// unit that despawned while hovered resolves to null instead of a dangling pointer
			// (its ring is already torn down by its own destructor). The unit itself suppresses
			// the hover ring while it is the current selection target.
			const ObjectGuid newHoverGuid = (hoveredObject && hoveredObject->IsUnit()) ? hoveredObject->GetGuid() : 0;
			if (newHoverGuid != m_hoverRingGuid)
			{
				if (m_hoverRingGuid != 0)
				{
					if (const auto previousHovered = ObjectMgr::Get<GameUnitC>(m_hoverRingGuid))
					{
						previousHovered->SetHoverHighlight(false);
					}
				}

				m_hoverRingGuid = newHoverGuid;

				if (newHoverGuid != 0)
				{
					if (const auto currentHovered = ObjectMgr::Get<GameUnitC>(newHoverGuid))
					{
						currentHovered->SetHoverHighlight(true);
					}
				}
			}

			ObjectMgr::SetHoveredObject(hoveredObject ? hoveredObject->GetGuid() : 0);
			FrameManager::Get().TriggerLuaEvent("HOVERED_OBJECT_CHANGED");
		}
	}

	void PlayerController::ProcessMovementEvent(const MovementEvent& movementEvent)
	{
		switch (movementEvent.eventType)
		{
		case MovementEventType::Heartbeat:
			SendMovementUpdateWithInfo(game::client_realm_packet::MoveHeartBeat, movementEvent.movementInfo);
			break;
		case MovementEventType::Land:
			SendMovementUpdateWithInfo(game::client_realm_packet::MoveFallLand, movementEvent.movementInfo);
			break;
		case MovementEventType::StartMoveForward:
			SendMovementUpdateWithInfo(game::client_realm_packet::MoveStartForward, movementEvent.movementInfo);
			break;
		case MovementEventType::StartMoveBackward:
			SendMovementUpdateWithInfo(game::client_realm_packet::MoveStartBackward, movementEvent.movementInfo);
			break;
		case MovementEventType::StopMove:
			SendMovementUpdateWithInfo(game::client_realm_packet::MoveStop, movementEvent.movementInfo);
			break;
		case MovementEventType::StartStrafeLeft:
			SendMovementUpdateWithInfo(game::client_realm_packet::MoveStartStrafeLeft, movementEvent.movementInfo);
			break;
		case MovementEventType::StartStrafeRight:
			SendMovementUpdateWithInfo(game::client_realm_packet::MoveStartStrafeRight, movementEvent.movementInfo);
			break;
		case MovementEventType::StopStrafe:
			SendMovementUpdateWithInfo(game::client_realm_packet::MoveStopStrafe, movementEvent.movementInfo);
			break;
		case MovementEventType::StartTurnLeft:
			SendMovementUpdateWithInfo(game::client_realm_packet::MoveStartTurnLeft, movementEvent.movementInfo);
			break;
		case MovementEventType::StartTurnRight:
			SendMovementUpdateWithInfo(game::client_realm_packet::MoveStartTurnRight, movementEvent.movementInfo);
			break;
		case MovementEventType::StopTurn:
			SendMovementUpdateWithInfo(game::client_realm_packet::MoveStopTurn, movementEvent.movementInfo);
			break;
		case MovementEventType::Fall:
			SendMovementUpdateWithInfo(game::client_realm_packet::MoveJump, movementEvent.movementInfo);
			break;
		case MovementEventType::SetFacing:
			SendMovementUpdateWithInfo(game::client_realm_packet::MoveSetFacing, movementEvent.movementInfo);
			break;
		case MovementEventType::StartSwim:
			SendMovementUpdateWithInfo(game::client_realm_packet::MoveStartSwim, movementEvent.movementInfo);
			break;
		case MovementEventType::StopSwim:
			SendMovementUpdateWithInfo(game::client_realm_packet::MoveStopSwim, movementEvent.movementInfo);
			break;
		case MovementEventType::StartWalk:
			SendMovementUpdateWithInfo(game::client_realm_packet::MoveStartWalk, movementEvent.movementInfo);
			break;
		case MovementEventType::StopWalk:
			SendMovementUpdateWithInfo(game::client_realm_packet::MoveStopWalk, movementEvent.movementInfo);
			break;
		case MovementEventType::StartGlide:
			SendMovementUpdateWithInfo(game::client_realm_packet::MoveStartGlide, movementEvent.movementInfo);
			break;
		case MovementEventType::StopGlide:
			SendMovementUpdateWithInfo(game::client_realm_packet::MoveStopGlide, movementEvent.movementInfo);
			break;
		default:
			// Unknown event type
			WLOG("Unsupported movement event type: " << static_cast<int>(movementEvent.eventType));
			break;
		}
	}

	void PlayerController::SetCameraOverride(const Vector3& position, const Quaternion& orientation, const float weight, const float fovDegrees)
	{
		m_cameraOverrideActive = true;
		m_cameraOverridePosition = position;
		m_cameraOverrideOrientation = orientation;
		m_cameraOverrideWeight = std::clamp(weight, 0.0f, 1.0f);
		m_cameraOverrideFov = fovDegrees;

		// Right away, not only with the next Update: the world streams in around the camera, also
		// while the world is not loaded yet and Update does not run.
		ApplyCameraOverride();
	}

	void PlayerController::ClearCameraOverride()
	{
		if (!m_cameraOverrideActive)
		{
			return;
		}

		m_cameraOverrideActive = false;
		ApplyCameraOverride();
	}

	void PlayerController::ApplyCameraOverride()
	{
		ASSERT(m_defaultCamera);
		ASSERT(m_cameraNode);
		ASSERT(m_overrideCameraNode);

		if (!m_cameraOverrideActive)
		{
			if (m_cameraOnOverrideNode)
			{
				m_overrideCameraNode->DetachObject(*m_defaultCamera);
				m_cameraNode->AttachObject(*m_defaultCamera);
				m_cameraOnOverrideNode = false;
				m_defaultCamera->SetFOVy(m_defaultFovY);
				m_defaultCamera->InvalidateView();
			}

			return;
		}

		if (!m_cameraOnOverrideNode)
		{
			m_defaultFovY = m_defaultCamera->GetFOVy();
			m_cameraNode->DetachObject(*m_defaultCamera);
			m_overrideCameraNode->AttachObject(*m_defaultCamera);
			m_cameraOnOverrideNode = true;
		}

		// Without a controlled unit the player camera hangs nowhere, and there is nothing to blend with
		const float weight = m_controlledUnit ? m_cameraOverrideWeight : 1.0f;

		Vector3 position = m_cameraOverridePosition;
		Quaternion orientation = m_cameraOverrideOrientation;
		Radian fov = m_cameraOverrideFov > 0.0f ? Radian(Degree(m_cameraOverrideFov)) : m_defaultFovY;

		if (weight < 1.0f)
		{
			m_cameraNode->Update(false, true);
			const Vector3 playerPosition = m_cameraNode->GetDerivedPosition();
			const Quaternion playerOrientation = m_cameraNode->GetDerivedOrientation();

			position = playerPosition.Lerp(m_cameraOverridePosition, weight);
			orientation = Quaternion::Slerp(weight, playerOrientation, m_cameraOverrideOrientation, true);
			fov = Radian(m_defaultFovY.GetValueRadians() + (fov.GetValueRadians() - m_defaultFovY.GetValueRadians()) * weight);
		}

		m_overrideCameraNode->SetPosition(position);
		m_overrideCameraNode->SetOrientation(orientation);
		m_overrideCameraNode->Update(true, true);
		m_defaultCamera->SetFOVy(fov);
		m_defaultCamera->InvalidateView();
	}

	void PlayerController::SetInputLocked(const bool locked)
	{
		if (m_inputLocked == locked)
		{
			return;
		}

		if (locked)
		{
			// Let go of everything that is held. The cleared flags make the next Update send the
			// stop of every movement that was going on.
			SetControlBit(ControlFlags::TurnCamera, false);
			SetControlBit(ControlFlags::TurnPlayer, false);
			m_controlFlags = ControlFlags::None;
			m_leftButtonDown = false;
			m_rightButtonDown = false;
			m_swimAscend = false;
			Platform::ReleaseMouseCapture();

			// Nothing can be pointed at until the lock ends: drop the hovered object together with its
			// tooltip and ring, and hide the cursor.
			const ObjectGuid previousHoveredObjectGuid = m_hoveredObjectGuid;
			m_hoveredObjectGuid = 0;
			OnHoveredObjectChanged(previousHoveredObjectGuid);
			Platform::HideCursor();
		}
		else
		{
			Platform::ShowCursor();
		}

		m_inputLocked = locked;
	}

	void PlayerController::Update(const float deltaSeconds)
	{
		if (!m_controlledUnit)
		{
			ApplyCameraOverride();
			return;
		}

		HandleCameraCollision();

		// Layer combat camera shake on top of the collision-resolved camera position.
		UpdateCameraShake(deltaSeconds);

		// A cutscene may have taken the camera away
		ApplyCameraOverride();

		int32 w, h;
		GraphicsDevice::Get().GetViewport(nullptr, nullptr, &w, &h);
		m_defaultCamera->InvalidateView();

		// No local movement input while a movement path is active or the server announced
		// taking movement control (charge): between the announcement and the arrival of the
		// movement path, no movement packets may be sent either.
		if (!m_controlledUnit->IsBeingMoved() && !m_controlledUnit->IsMovementControlledByServer())
		{
			MovePlayer();
			StrafePlayer();
			TurnPlayer();
		}

		// Swim pitch / ascent. The character's dive pitch is controlled exclusively by right-mouse
		// vertical drag (accumulated in OnMouseMove); the visual camera pitch never drives it.
		// While not swimming, pitch is always treated as zero.
		if (m_controlledUnit->GetMovementInfo().IsSwimming())
		{
			m_controlledUnit->SetMovementPitch(m_swimPitch);
			m_controlledUnit->SetSwimAscending(m_swimAscend);
		}
		else
		{
			m_swimPitch = Radian(0.0f);
			m_controlledUnit->SetMovementPitch(Radian(0.0f));
			m_controlledUnit->SetSwimAscending(false);
		}

		// Gliding with the right mouse button held: the camera turns freely and the glider follows it
		// at its turn rate, instead of snapping to the camera as on foot (see OnMouseMoved).
		if ((m_controlFlags & ControlFlags::TurnPlayer) != 0 && m_controlledUnit->IsGliding() && m_controlledUnit->IsAlive() &&
			!m_controlledUnit->IsBeingMoved() && !m_controlledUnit->IsMovementControlledByServer())
		{
			const float relativeYaw = m_cameraAnchorNode->GetOrientation().GetYaw().GetValueRadians();
			const float step = StepGlideFacing(relativeYaw, m_controlledUnit->GetTraversalSettings().glideTurnRate, deltaSeconds);
			if (step != 0.0f)
			{
				const Radian facing = m_controlledUnit->GetSceneNode()->GetOrientation().GetYaw() + Radian(step);
				m_controlledUnit->GetSceneNode()->SetOrientation(Quaternion(facing, Vector3::UnitY));
				m_cameraAnchorNode->Yaw(Radian(-step), TransformSpace::Parent);

				if (GetAsyncTimeMs() >= m_nextSetFacing)
				{
					m_controlledUnit->SetFacing(facing);
					m_nextSetFacing = GetAsyncTimeMs() + 100;
				}
				else
				{
					m_controlledUnit->SetFacingLocal(facing);
				}
			}
		}

		if (!(m_controlFlags & ControlFlags::TurnCamera) && !(m_controlFlags & ControlFlags::TurnPlayer))
		{
			if (m_controlledUnit->GetMovementInfo().IsChangingPosition() || m_controlledUnit->GetMovementInfo().IsTurning())
			{
				if (s_resetCameraYawCVar->GetBoolValue())
				{
					// Slowly reset the camera yaw over time to the player's facing direction (yaw = 0.0f)
					const float yaw = m_cameraAnchorNode->GetOrientation().GetYaw().GetValueRadians();
					const float newYaw = 0.0f;
					m_cameraAnchorNode->Yaw(Radian((newYaw - yaw) * 4.0f * deltaSeconds), TransformSpace::Parent);
				}

				if (s_resetCameraPitchCVar->GetBoolValue())
				{
					// Get the current pitch in radians.
					const float currentPitch = m_cameraPitchNode->GetOrientation().GetPitch().GetValueRadians();
					// Define the target pitch (-15 degrees converted to radians).
					const float targetPitch = Degree(-15.0f).GetValueRadians();

					// Compute the shortest angular difference.
					const float deltaAngle = std::atan2(std::sin(targetPitch - currentPitch),
						std::cos(targetPitch - currentPitch));

					// Interpolate the pitch correction over time.
					m_cameraPitchNode->Pitch(Radian(deltaAngle * 4.0f * deltaSeconds), TransformSpace::Local);
				}
			}
		}

		// When we are looting, check the distance to the looted object on movement
		if (m_lootClient.IsLooting() && m_controlledUnit->GetMovementInfo().IsChangingPosition())
		{
			const auto lootedObject = ObjectMgr::Get<GameObjectC>(m_lootClient.GetLootedObjectGuid());
			if (lootedObject && !m_controlledUnit->IsWithinRange(*lootedObject, LootDistance))
			{
				m_lootClient.CloseLoot();
			}
		}

		if (m_controlledUnit->GetMovementInfo().IsChangingPosition())
		{
			if (m_vendorClient.HasVendor())
			{
				const auto vendorObject = ObjectMgr::Get<GameObjectC>(m_vendorClient.GetVendorGuid());
				if (vendorObject && !m_controlledUnit->IsWithinRange(*vendorObject, LootDistance))
				{
					m_vendorClient.CloseVendor();
				}
			}
			else if(m_trainerClient.HasTrainer())
			{
				const auto trainerObject = ObjectMgr::Get<GameObjectC>(m_trainerClient.GetTrainerGuid());
				if (trainerObject && !m_controlledUnit->IsWithinRange(*trainerObject, LootDistance))
				{
					m_trainerClient.CloseTrainer();
				}
			}
			else if (m_bankClient.HasBank())
			{
				const auto bankerObject = ObjectMgr::Get<GameObjectC>(m_bankClient.GetBankerGuid());
				if (bankerObject && !m_controlledUnit->IsWithinRange(*bankerObject, LootDistance))
				{
					m_bankClient.CloseBank();
				}
			}
		}

		// The cursor is hidden while the input is locked, so it must not hover anything either
		if (m_inputLocked)
		{
			return;
		}

		// If FrameUI has no window which captures the mouse
		const auto hoverFrame = FrameManager::Get().GetHoveredFrame();

		// Hovering a nameplate counts as hovering the unit it belongs to: it drives the same
		// cursor, tooltip and interaction logic as hovering the unit's model, even where the
		// plate doesn't overlap the model.
		if (const auto nameplate = std::dynamic_pointer_cast<NameplateFrame>(hoverFrame))
		{
			const ObjectGuid previousHoveredObjectGuid = m_hoveredObjectGuid;
			const auto hoveredUnit = ObjectMgr::Get<GameUnitC>(nameplate->GetUnitGuid());
			m_hoveredObjectGuid = hoveredUnit ? hoveredUnit->GetGuid() : 0;
			OnHoveredObjectChanged(previousHoveredObjectGuid);
		}
		else if (const std::string hoverUnit = hoverFrame ? hoverFrame->GetHoverUnit() : std::string(); !hoverUnit.empty())
		{
			// Unit frames (player frame, target frame) count as hovering the unit they show, just
			// like nameplates: the unit's tooltip, cursor and hover ring follow the frame.
			const ObjectGuid previousHoveredObjectGuid = m_hoveredObjectGuid;
			std::shared_ptr<GameUnitC> hoveredUnit;
			if (hoverUnit == "player")
			{
				hoveredUnit = ObjectMgr::GetActivePlayer();
			}
			else if (hoverUnit == "target")
			{
				hoveredUnit = ObjectMgr::GetSelectedObject();
			}

			m_hoveredObjectGuid = hoveredUnit ? hoveredUnit->GetGuid() : 0;
			OnHoveredObjectChanged(previousHoveredObjectGuid);
		}
		else if (!hoverFrame || !(hoverFrame->IsEnabled() && hoverFrame->GetType() == Button::Type))
		{
			// Fire unit raycast
			m_selectionSceneQuery->ClearResult();
			m_selectionSceneQuery->SetSortByDistance(true);
			m_selectionSceneQuery->SetQueryMask(0x00000002);
			m_selectionSceneQuery->SetRay(m_defaultCamera->GetCameraToViewportRay(
				static_cast<float>(m_x) / static_cast<float>(w),
				static_cast<float>(m_y) / static_cast<float>(h), 1000.0f));
			m_selectionSceneQuery->Execute();

			GameObjectC* newHoveredObject = nullptr;

			// When several objects sit under the cursor (e.g. corpses stacked after a pull),
			// the closest hit is not always the most useful one to hover. Apply a priority:
			// living units win over lootable corpses so attacking stays responsive during
			// combat, and lootables still win over dead/empty leftovers. Within the same
			// priority tier the closest hit wins (the result is already sorted by distance,
			// so the first match in a tier is the nearest).
			const auto& hitResult = m_selectionSceneQuery->GetLastResult();

			const auto hoverPriority = [](const GameObjectC& object) -> int
			{
				if (object.IsUnit() && object.AsUnit().IsAlive())
				{
					return 3;
				}

				if (object.CanBeLooted())
				{
					return 2;
				}

				return 1;
			};

			int bestPriority = 0;
			for (const auto& hit : hitResult)
			{
				Entity* entity = static_cast<Entity*>(hit.movable);
				if (!entity)
				{
					continue;
				}

				GameObjectC* candidate = entity->GetUserObject<GameObjectC>();
				if (!candidate)
				{
					continue;
				}

				const int priority = hoverPriority(*candidate);
				if (priority > bestPriority)
				{
					bestPriority = priority;
					newHoveredObject = candidate;

					// Highest tier reached — no farther candidate can beat a living unit hit.
					if (bestPriority >= 3)
					{
						break;
					}
				}
			}

			const ObjectGuid previousHoveredObjectGuid = m_hoveredObjectGuid;
			m_hoveredObjectGuid = newHoveredObject ? newHoveredObject->GetGuid() : 0;
			OnHoveredObjectChanged(previousHoveredObjectGuid);
		}
	}

	void PlayerController::OnMouseDown(const MouseButton button, const int32 x, const int32 y)
	{
		m_x = x;
		m_y = y;

		if (!m_controlledUnit || m_inputLocked)
		{
			return;
		}

		m_mouseDownTime = GetAsyncTimeMs();
		m_mouseMoved = 0;

		if ((m_controlFlags & (ControlFlags::TurnCamera | ControlFlags::TurnPlayer)) == 0)
		{
            Platform::GetCursorPos(m_lastMousePosition[0], m_lastMousePosition[1]);
		}

		if (button == MouseButton_Left)
		{
			SetControlBit(ControlFlags::TurnCamera, true);
		}
		else if (button == MouseButton_Right)
		{
			SetControlBit(ControlFlags::TurnPlayer, true);
		}

		if (button == MouseButton_Left || button == MouseButton_Right)
		{
			Platform::CaptureMouse();
		}
	}

	void PlayerController::OnMouseUp(const MouseButton button, const int32 x, const int32 y)
	{
		m_x = x;
		m_y = y;

		if (!m_controlledUnit || m_inputLocked)
		{
			return;
		}

		// TODO: Drop items we are dragging
		if (g_cursor.GetItemType() == CursorItemType::Item)
		{
			// Drop the item entirely

		}

		if (button == MouseButton_Left)
		{
			SetControlBit(ControlFlags::TurnCamera, false);
		}
		else if (button == MouseButton_Right)
		{
			SetControlBit(ControlFlags::TurnPlayer, false);
		}

		if (m_mouseMoved <= 16)
		{
			const uint64 previousSelectedUnit = m_controlledUnit->Get<uint64>(object_fields::TargetUnit);

			if (const auto hoveredObject = GetHoveredObject())
			{
				if (hoveredObject->GetGuid() != previousSelectedUnit)
				{
					m_controlledUnit->SetTargetUnit(ObjectMgr::Get<GameUnitC>(hoveredObject->GetGuid()));
				}

				// Friendly NPCs greet the player when clicked - both selection (left) and
				// interaction (right) clicks count, exactly once per click. Player characters
				// never gossip, even when their race model has gossip sounds assigned.
				if (hoveredObject->IsUnit() && !hoveredObject->IsPlayer())
				{
					GameUnitC& unit = hoveredObject->AsUnit();
					if (unit.IsAlive() && m_controlledUnit->IsFriendlyTo(unit))
					{
						UnitGossipVoice::Get().OnUnitClicked(unit);
					}
				}

				if (button == MouseButton_Right)
				{
					InteractWithObject(*hoveredObject);
				}
			}
			else
			{
				if (previousSelectedUnit != 0)
				{
					m_controlledUnit->SetTargetUnit(nullptr);
				}
			}
		}

		if ((button == MouseButton_Left || button == MouseButton_Right) &&
			(m_controlFlags & (ControlFlags::MoveAndTurnPlayer)) == 0)
		{
			Platform::ReleaseMouseCapture();
		}
	}

	void PlayerController::InteractWithObject(GameObjectC& object)
	{
		if (!m_controlledUnit)
		{
			return;
		}

		// Living units take priority over everything else (including looting) so attacking
		// stays responsive during combat when corpses overlap living enemies.
		if (object.IsUnit())
		{
			GameUnitC& unit = object.AsUnit();
			if (unit.IsAlive())
			{
				if (m_controlledUnit->IsFriendlyTo(unit) && m_controlledUnit->IsWithinRange(object, LootDistance))
				{
					const uint32 npcFlags = object.Get<uint32>(object_fields::NpcFlags);

					// Check for explicit flags so we can ask the server for a specific action
					switch (npcFlags)
					{
					case npc_flags::QuestGiver:
						m_connector.QuestGiverHello(object.GetGuid());
						break;
					case npc_flags::Trainer:
						m_connector.TrainerMenu(object.GetGuid());
						break;
					case npc_flags::Vendor:
						m_connector.ListInventory(object.GetGuid());
						break;
					case npc_flags::Banker:
						m_connector.BankerActivate(object.GetGuid());
						break;
					default:
						// No specific npc flag set, so ask for the gossip dialog
						if (npcFlags != 0)
						{
							m_connector.GossipHello(object.GetGuid());
						}
						break;
					}
				}
				else
				{
					m_controlledUnit->Attack(unit);
				}

				return;
			}
		}

		if (object.CanBeLooted())
		{
			if (m_controlledUnit->IsWithinRange(object, LootDistance))
			{
				// Open the loot dialog if we are close enough
				m_lootClient.LootObject(object);
			}
			else
			{
				FrameManager::Get().TriggerLuaEvent("GAME_ERROR", "ERR_TOO_FAR_AWAY_TO_LOOT");
			}

			return;
		}

		if (object.IsWorldObject() && object.IsUsable(m_controlledUnit->AsPlayer()))
		{
			GameWorldObjectC* worldObject = static_cast<GameWorldObjectC*>(&object);
			if (worldObject->GetType() == game_world_object_type::Mailbox || worldObject->IsDirectlyUsable())
			{
				// Mailboxes are service objects like npc interactions: no open spell cast involved.
				// Game masters in godmode use every object this way, so no lock can stop them.
				if (m_controlledUnit->IsWithinRange(object, LootDistance))
				{
					m_connector.UseObject(object.GetGuid());
				}
				else
				{
					FrameManager::Get().TriggerLuaEvent("GAME_ERROR", "ERR_TOO_FAR_AWAY_TO_LOOT");
				}
			}
			else
			{
				const proto_client::SpellEntry* openSpell = m_controlledUnit->GetOpenSpell(worldObject);
				if (openSpell)
				{
					m_spellCast.CastSpell(openSpell->id(), &object);
				}
				else
				{
					FrameManager::Get().TriggerLuaEvent("GAME_ERROR", "LOCKED");
				}
			}
		}
	}

	void PlayerController::OnMouseMove(const int32 x, const int32 y)
	{
		if (!m_controlledUnit)
		{
			return;
		}

		m_x = x;
		m_y = y;

		// Not turning camera nor player, then nothing to do for us
		if ((m_controlFlags & (ControlFlags::TurnCamera | ControlFlags::TurnPlayer)) == 0)
		{
			return;
		}

		// Get the local mouse position and calculate delta to the last mouse position
		int32 cursorX, cursorY;
		Platform::GetCursorPos(cursorX, cursorY);
		const int32 deltaX = cursorX - m_lastMousePosition.x();
		const int32 deltaY = cursorY - m_lastMousePosition.y();

		m_mouseMoved += std::abs(deltaX) + std::abs(deltaY);

		// Reset platform mouse cursor to captured position to prevent it from reaching the edge of the screen
		Platform::ResetCursorPosition();

		SceneNode* yawNode = m_cameraAnchorNode;
		if (std::abs(deltaX) > 0)
		{
			yawNode->Yaw(Degree(static_cast<float>(deltaX) * s_mouseSensitivityCVar->GetFloatValue() * -1.0f), TransformSpace::Parent);
		}
		
		if (std::abs(deltaY) > 0)
		{
			const float factor = s_invertVMouseCVar->GetBoolValue() ? -1.0f : 1.0f;

			const Radian deltaPitch = Degree(static_cast<float>(deltaY) * factor * s_mouseSensitivityCVar->GetFloatValue());
			m_cameraPitchNode->Pitch(deltaPitch, TransformSpace::Local);

			ClampCameraPitch();

			// Only the RIGHT mouse button (TurnPlayer) drives the character's swim dive pitch — the
			// left button (TurnCamera) just orbits the camera, like facing. Pitch is clamped and is
			// only relevant while swimming.
			if ((m_controlFlags & ControlFlags::TurnPlayer) != 0 &&
				m_controlledUnit->GetMovementInfo().IsSwimming())
			{
				constexpr float maxSwimPitchDegrees = 80.0f;
				m_swimPitch += deltaPitch;
				m_swimPitch = Degree(Clamp(m_swimPitch.GetValueDegrees(),
					-maxSwimPitchDegrees, maxSwimPitchDegrees));
			}
		}

		// A glider turns toward the camera at its own turn rate (see Update), so it does not snap here.
		if ((m_controlFlags & ControlFlags::TurnPlayer) != 0 && m_controlledUnit->IsAlive() &&
			!m_controlledUnit->IsBeingMoved() && !m_controlledUnit->IsMovementControlledByServer() &&
			!m_controlledUnit->IsGliding() && std::abs(deltaX) > 0)
		{
			const Radian facing = (m_controlledUnit->GetSceneNode()->GetOrientation() * m_cameraAnchorNode->GetOrientation()).GetYaw();
			m_controlledUnit->GetSceneNode()->SetOrientation(Quaternion(facing, Vector3::UnitY));
			m_cameraAnchorNode->SetOrientation(Quaternion::Identity);

			// Rate-limit SetFacing network events to 10 per second.
			// The scene node orientation is updated every frame above for smooth visuals.
			// SetFacing() queues a network packet — flooding the server with per-frame
			// facing updates wastes bandwidth and (before this fix) suppressed heartbeats.
			if (GetAsyncTimeMs() >= m_nextSetFacing)
			{
				m_controlledUnit->SetFacing(facing);
				m_nextSetFacing = GetAsyncTimeMs() + 100;
			}
			else
			{
				// Update the internal facing without queuing a network event
				m_controlledUnit->SetFacingLocal(facing);
			}
		}
	}

	void PlayerController::OnMouseWheel(const int32 delta)
	{
		if (!m_controlledUnit || m_inputLocked)
		{
			return;
		}

		ASSERT(m_cameraNode);

		const float currentZoom = s_cameraZoomCVar->GetFloatValue();
		const float maxZoom = ClampMaxCameraZoom(s_maxCameraZoomCVar->GetFloatValue());
		s_cameraZoomCVar->Set(std::max(0.0f, std::min(currentZoom - static_cast<float>(delta), maxZoom)));
	}
		
	void PlayerController::SetControlledUnit(const std::shared_ptr<GameUnitC>& controlledUnit)
	{
		m_moveCompleted.disconnect();
		m_cameraOffsetNode->RemoveFromParent();
		
		// Re-enable selection for previously controlled unit
		if (m_controlledUnit)
		{
			m_controlledUnit->SetQueryMask(0x00000002);
		}

		m_controlledUnit = controlledUnit;

		if (m_controlledUnit)
		{
			ASSERT(m_controlledUnit->GetSceneNode());
			m_controlledUnit->GetSceneNode()->AddChild(*m_cameraOffsetNode);
			m_cameraOffsetNode->SetPosition(Vector3::UnitY * 0.65f);

			// Not selectable via clicking when controlled
			m_controlledUnit->SetQueryMask(0);

			m_moveCompleted = m_controlledUnit->movementEnded.connect(this, &PlayerController::OnMovementCompleted);
			m_controlledUnit->SetCollisionVisibility(s_showPlayerCollisionCVar->GetBoolValue());
		}
	}

	void PlayerController::SetupCamera()
	{
		// Default camera for the player
		m_defaultCamera = m_scene.CreateCamera("Default");
		m_defaultCamera->SetNearClipDistance(s_cameraNearClip);
		
		// Camera node which will hold the camera but is a child of an anchor node
		m_cameraNode = &m_scene.CreateSceneNode("DefaultCamera");
		m_cameraNode->AttachObject(*m_defaultCamera);
		m_cameraNode->SetPosition(Vector3(0.0f, 0.0f, 3.0f));

		// Anchor node for the camera. This node is directly attached to the player node and marks
		// the target view point of the camera. By adding the camera node as a child, we can rotate
		// the anchor node which results in the camera orbiting around the player entity.
		m_cameraAnchorNode = &m_scene.CreateSceneNode("CameraAnchor");
		m_cameraAnchorNode->SetPosition(Vector3::UnitY);
		// The view point follows the height of the controlled unit, but the zoom distance below it
		// stays in world units, which the camera collision relies on.
		m_cameraAnchorNode->SetInheritScale(false);

		m_cameraPitchNode = m_cameraAnchorNode->CreateChildSceneNode("CameraPitch", Vector3::Zero, Quaternion(Degree(-15.0f), Vector3::UnitX));
		m_cameraPitchNode->AddChild(*m_cameraNode);

		m_cameraOffsetNode = &m_scene.CreateSceneNode("CameraOffset");
		m_cameraOffsetNode->AddChild(*m_cameraAnchorNode);
		m_cameraOffsetNode->Yaw(Degree(-90.0f), TransformSpace::Parent);

		// Where the camera sits while a cutscene has taken it away from the player
		m_overrideCameraNode = m_scene.GetRootSceneNode().CreateChildSceneNode("CameraOverride");
		m_defaultFovY = m_defaultCamera->GetFOVy();

		NotifyCameraZoomChanged();
	}

	void PlayerController::ResetControls()
	{
		m_lastMousePosition.clear();
		m_leftButtonDown = false;
		m_rightButtonDown = false;
		m_controlFlags = ControlFlags::None;

		ASSERT(m_cameraNode);
		ASSERT(m_cameraAnchorNode);
		m_cameraNode->SetPosition(Vector3::UnitZ * 3.0f);
		m_cameraAnchorNode->SetInheritOrientation(true);

		const Quaternion defaultRotation(Degree(0.0f), Vector3::UnitY);
		m_cameraAnchorNode->SetOrientation(defaultRotation);

		NotifyCameraZoomChanged();
	}
}
