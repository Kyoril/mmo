#include "unit_movement.h"

#include "game_unit_c.h"
#include "movement_log.h"
#include "game/movement_ability.h"
#include "game/traversal.h"
#include "log/default_log_levels.h"

#include <sstream>
#include "base/guarded_value.h"
#include "scene_graph/scene.h"
#include "math/capsule.h"
#include "math/aabb.h"
#include "math/ray.h"

#include <cmath>
#include <cfloat>
#include <algorithm>

#include "debug_interface.h"

namespace mmo
{
	/// @brief Debug flag to enable detailed movement logging.
	/// Set to true to see detailed logs for debugging movement issues.
	#define DEBUG_MOVEMENT_LOGS 0
	
	// Helper macro for movement debug logging - only logs when DEBUG_MOVEMENT_LOGS is true
	#if DEBUG_MOVEMENT_LOGS
	#	define MOVEMENT_LOG(msg) if (DEBUG_MOVEMENT_LOGS) { DLOG(msg); }
	#else
	#	define MOVEMENT_LOG(msg)
	#endif

	constexpr float MIN_TICK_TIME = 1e-6f;

	/// Submersion (water surface above feet) required before the player starts swimming.
	/// Intended to scale with unit height later. Shared with the server, which lifts the
	/// navigation paths of swimming creatures into the water surface band.
	constexpr float SWIM_START_DEPTH = swim::StartDepth;

	/// While swimming, if submersion drops below this AND the unit is resting on walkable floor,
	/// the player stops swimming and resumes walking (shallow water / wading out).
	constexpr float SWIM_STOP_DEPTH = 1.2f;

	/// Minimum submersion kept when the swimmer reaches the surface. The body cannot rise above
	/// this depth (capped here), but may dive freely below. The swim clip lays the body out
	/// horizontally at roughly hip height above the feet, so this must be deep enough that the
	/// torso sits in the water with only head and shoulders above it — at 0.9 the whole back
	/// floated above the surface. Kept close to SWIM_START_DEPTH so wading in does not snap the
	/// body down when swimming starts.
	constexpr float SWIM_SURFACE_MARGIN = swim::SurfaceMargin;

	constexpr float MIN_FLOOR_DIST = 0.019f;
	constexpr float MAX_FLOOR_DIST = 0.024f;
	constexpr float BRAKE_TO_STOP_VELOCITY = 0.1f;
	constexpr float SWEEP_EDGE_REJECT_DISTANCE = 0.0015f;
	
	/// @brief Minimum time threshold for velocity computation after collision deflection.
	/// If remaining time is smaller than this, we use this value to prevent velocity explosion.
	constexpr float MIN_TIME_FOR_VELOCITY_COMPUTATION = 0.001f;
	
	/// @brief Maximum velocity boost factor allowed when computing deflection velocity.
	/// This prevents extreme velocities when the remaining time is very small.
	constexpr float MAX_VELOCITY_BOOST_FACTOR = 2.0f;

	static const auto s_stringColor = Color(0.0f, 0.66f, 1.0f);

	namespace
	{
	/// @brief Normal of the triangle a collision result was produced by, oriented to the side the
	/// capsule touched it from. Falls back to the contact normal without a usable triangle.
	Vector3 faceNormalTowardsContact(const CollisionResult& collisionRes)
	{
		Vector3 faceNormal = (collisionRes.b - collisionRes.a).Cross(collisionRes.c - collisionRes.a);
		const float length = faceNormal.GetLength();
		if (length < 1.e-6f)
		{
			return collisionRes.contactNormal;
		}

		faceNormal /= length;
		if (faceNormal.Dot(collisionRes.contactNormal) < 0.f)
		{
			faceNormal = -faceNormal;
		}

		return faceNormal;
	}

	/// @brief Moves the most relevant of several simultaneous blocking hits to the front.
	/// A capsule touching an edge reports every face that meets there at the same time of impact.
	/// Taking whichever came first makes the result depend on triangle order and flip between frames.
	/// Prefers the contact that opposes the sweep most, then the face that does: for a downward
	/// floor sweep over a ledge that is the flat top rather than the wall below it, and for a
	/// sideways sweep into a step it is the wall.
	void promoteBestSimultaneousHit(std::vector<CollisionHitResult>& hits, const Vector3& sweepDirection, const float sweepDistance)
	{
		const auto first = std::find_if(hits.begin(), hits.end(), [](const CollisionHitResult& hit) { return hit.bBlockingHit; });
		if (first == hits.end())
		{
			return;
		}

		// Hits within a millimetre of travel count as simultaneous.
		const float tieTime = first->Time + 0.001f / std::max(sweepDistance, 0.001f);
		constexpr float normalEpsilon = 1.e-3f;

		auto best = first;
		for (auto it = std::next(first); it != hits.end() && it->Time <= tieTime; ++it)
		{
			if (!it->bBlockingHit)
			{
				continue;
			}

			const float contactDot = it->Normal.Dot(sweepDirection);
			const float bestContactDot = best->Normal.Dot(sweepDirection);
			if (contactDot < bestContactDot - normalEpsilon ||
				(contactDot <= bestContactDot + normalEpsilon && it->ImpactNormal.Dot(sweepDirection) < best->ImpactNormal.Dot(sweepDirection) - normalEpsilon))
			{
				best = it;
			}
		}

		if (best != first)
		{
			std::iter_swap(first, best);
		}
	}
	}

	void FindFloorResult::SetFromSweep(const CollisionHitResult& hit, const float sweepFloorDistance,
	                                   const bool isWalkableFloor)
	{
		// For valid floor detection, we accept either a valid blocking hit OR
		// a penetrating hit that has a walkable surface (we can depenetrate from it)
		bValidFloor = hit.IsValidBlockingHit() || (hit.bStartPenetrating && isWalkableFloor);
		bWalkableFloor = isWalkableFloor;
		bLineTrace = false;
		FloorDistance = sweepFloorDistance;
		LineDist = 0.f;
		HitResult = hit;
	}

	void FindFloorResult::SetFromLineTrace(const CollisionHitResult& hit, const float sweepFloorDistance,
	                                       const float lineDistance, const bool isWalkableFloor)
	{
		// We require a sweep that hit if we are going to use a line result.
		if (HitResult.bBlockingHit && hit.bBlockingHit)
		{
			// Override most of the sweep result with the line result, but save some values
			CollisionHitResult OldHit(HitResult);
			HitResult = hit;

			// Restore some of the old values. We want the new normals and hit actor, however.
			HitResult.Time = OldHit.Time;
			HitResult.ImpactPoint = OldHit.ImpactPoint;
			HitResult.Location = OldHit.Location;
			HitResult.TraceStart = OldHit.TraceStart;
			HitResult.TraceEnd = OldHit.TraceEnd;

			bLineTrace = true;
			FloorDistance = sweepFloorDistance;
			LineDist = lineDistance;
			bWalkableFloor = isWalkableFloor;
		}
	}

	UnitMovement::UnitMovement(GameUnitC& owner)
		: m_movedUnit(owner)
		  , m_movementMode(MovementMode::Falling)
	{
		SetWalkableFloorY(0.71f);
	}

	void UnitMovement::Tick(const float deltaSeconds)
	{
		const Vector3 inputVector = m_movedUnit.ConsumeInputVector();

		if (m_movedUnit.IsControlledByLocalPlayer())
		{
			ControlledCharacterMove(inputVector, deltaSeconds);
		}
		else if (m_movedUnit.IsPlayer())
		{
			RemotePlayerMove(inputVector, deltaSeconds);
		}
	}

	float UnitMovement::ComputeAnalogInputModifier() const
	{
		const float maxAcceleration = GetMaxAcceleration();
		if (m_acceleration.GetSquaredLength() > 0.f && maxAcceleration > 1.e-8f)
		{
			const float ratio = m_acceleration.GetLength() / maxAcceleration;
			return (ratio < 0.0f) ? 0.0f : (ratio > 1.0f) ? 1.0f : ratio;
		}

		return 0.0f;
	}

	void UnitMovement::PerformMovement(const float frameTime)
	{
		// A frame may take many seconds: loading the world blocks the main loop behind the loading screen.
		// The last simulation step takes all the time that is left, so a character who logged in above the
		// ground used to drop hundreds of units in one step. Such a sweep tests too few places on its way
		// to notice the ground. What does not fit into full steps is therefore not simulated.
		const float deltaTime = std::min(frameTime, GetMaxTickTime());

		// Apply rotation if there is any
		GetUpdatedNode().Yaw(m_movedUnit.ConsumeRotation() * deltaTime, TransformSpace::World);

		ASSERT(!m_velocity.IsNAN());
		m_movedUnit.ClearJumpInput(deltaTime);

		// Change position
		RunSimulation(deltaTime, 0);

		// Detect entering water (wading in) for the locally controlled player. Exiting water is
		// handled inside HandleSwimming once the swim simulation is active.
		UpdateSwimState();

		if (m_movedUnit.IsControlledByLocalPlayer())
		{
			const Vector3& p = GetUpdatedNode().GetPosition();
			MOVEMENT_EVENT("MOVE_TICK_POST",
				"pos=(" << p.x << "," << p.y << "," << p.z << ")"
				<< " vel=(" << m_velocity.x << "," << m_velocity.y << "," << m_velocity.z << ")"
				<< " speed=" << m_velocity.GetLength()
				<< " mode=" << static_cast<int>(m_movementMode));
		}

#if defined(_DEBUG) && false
		DEBUG_OUTPUT_STRING_EX("Position: " + GetUpdatedNode().GetPosition().ToString(), 0.f, s_stringColor);
#endif
	}

	void UnitMovement::RunSimulation(const float deltaTime, const int32 iterations)
	{
		if ((deltaTime < MIN_TICK_TIME) || (iterations >= m_maxSimulationIterations))
		{
			return;
		}

		const bool savedMovementInProgress = m_movementInProgress;
		m_movementInProgress = true;

		switch (m_movementMode)
		{
		case MovementMode::None:
			break;

		case MovementMode::Walking:
			HandleWalking(deltaTime, iterations);
			break;

		case MovementMode::Falling:
			HandleFalling(deltaTime, iterations);
			break;

		case MovementMode::Swimming:
			HandleSwimming(deltaTime, iterations);
			break;

		case MovementMode::Flying:
			HandleFlying(deltaTime, iterations);
			break;

		default:
			SetMovementMode(MovementMode::None);
			break;
		}

		m_movementInProgress = savedMovementInProgress;
	}

	void UnitMovement::SetMovementMode(const MovementMode newMovementMode)
	{
		if (m_movementMode == newMovementMode)
		{
			return;
		}

		const MovementMode prevMovementMode = m_movementMode;
		m_movementMode = newMovementMode;

		// React to changes in the movement mode.
		if (m_movementMode == MovementMode::Walking)
		{
			// Walking uses only XZ velocity, and must be on a walkable floor, with a Base.
			m_velocity = Vector3::VectorPlaneProject(m_velocity, -GetGravityDirection());

			// make sure we update our new floor/base on initial entry of the walking physics
			FindFloor(GetUpdatedNode().GetPosition(), m_currentFloor, nullptr);
			
			// Handle initial penetration when switching to walking mode
			// This helps when a character spawns slightly inside the ground
			if (m_currentFloor.HitResult.bStartPenetrating && !m_currentFloor.IsWalkableFloor())
			{
				MOVEMENT_LOG("SetMovementMode: Starting in penetration, attempting to resolve");
				CollisionHitResult hit(m_currentFloor.HitResult);
				
				// Try pushing upward to get out of the floor
				const float penetrationDepth = hit.PenetrationDepth > 0.f ? hit.PenetrationDepth : 0.125f;
				const Vector3 upwardAdjustment = -GetGravityDirection() * (penetrationDepth + 0.05f);
				
				if (ResolvePenetration(upwardAdjustment, hit, GetUpdatedNode().GetOrientation()))
				{
					// After resolving penetration, re-check the floor
					FindFloor(GetUpdatedNode().GetPosition(), m_currentFloor, nullptr);
				}
			}
			
			AdjustFloorHeight();
		}
		else
		{
			m_currentFloor.Clear();

			// Step-up overshoot only makes sense while ground-walking; drop any
			// outstanding debt so it can't shorten moves after landing or surfacing.
			m_stepUpForwardDebt = 0.0f;

			if (m_movementMode == MovementMode::Falling)
			{
				m_movedUnit.OnStartFalling();
			}

			if (m_movementMode == MovementMode::None)
			{
				m_movedUnit.ResetJumpState();
			}
		}

		m_movedUnit.OnMovementModeChanged(prevMovementMode, m_movementMode);
	}

	void UnitMovement::ControlledCharacterMove(const Vector3& inputVector, const float deltaTime)
	{
		m_movedUnit.CheckJumpInput();

		m_acceleration = ScaleInputAcceleration(ConstrainInputAcceleration(inputVector));
		m_analogInputModifier = ComputeAnalogInputModifier();

		PerformMovement(deltaTime);
	}

	void UnitMovement::RemotePlayerMove(const Vector3& inputVector, const float deltaTime)
	{
		if (deltaTime < MIN_TICK_TIME)
		{
			return;
		}

		// Apply rotation from turn flags
		GetUpdatedNode().Yaw(m_movedUnit.ConsumeRotation() * deltaTime, TransformSpace::World);

		Vector3 currentPos = GetUpdatedNode().GetPosition();

		const Vector3 lateralInput = Vector3::VectorPlaneProject(inputVector, -GetGravityDirection());

		// Gliding: the glide model moves the unit along its input, as on the owning client.
		if (m_movementMode == MovementMode::Falling && m_movedUnit.IsGliding())
		{
			m_velocity = StepGlideVelocity(m_velocity, lateralInput, GetUpdraftStrength(currentPos), m_movedUnit.GetTraversalSettings(), deltaTime);
			currentPos += m_velocity * deltaTime;
			GetUpdatedNode().SetPosition(currentPos);
			return;
		}

		// Extrapolate lateral position from movement flags.
		// The input vector already contains direction * speed from the Update() loop.
		if (!inputVector.IsZero())
		{
			currentPos += lateralInput * deltaTime;
		}

		// Simulate gravity while falling so jumps look correct on other clients.
		if (m_movementMode == MovementMode::Falling)
		{
			const Vector3 gravity = -GetGravityDirection() * GetGravityY();
			m_velocity = NewFallVelocity(m_velocity, gravity, deltaTime);
			currentPos += m_velocity * deltaTime;
		}

		GetUpdatedNode().SetPosition(currentPos);
	}

	void UnitMovement::RemotePlayerMoveCollide(const Vector3& delta)
	{
		if (delta.IsZero())
		{
			return;
		}

		const Quaternion rot = GetUpdatedNode().GetOrientation();
		CollisionHitResult hit;
		SafeMoveNode(delta, rot, true, &hit);

		// SafeMoveNode reports success even when it stopped at a blocking hit, so check
		// the hit result itself.
		if (!hit.IsValidBlockingHit())
		{
			return;
		}

		// Stairs: mirror the local player's MoveAlongFloor and try to step over the barrier first.
		// Without this the capsule jams against every riser.
		const float remainingFraction = 1.0f - hit.Time;
		if (CanStepUp(hit) && StepUp(GetGravityDirection(), delta * remainingFraction, hit, nullptr))
		{
			return;
		}

		// Slide the rest of the move along the surface, like the local player does.
		SlideAlongSurface(delta, remainingFraction, hit.Normal, hit, false);
	}

	Vector3 UnitMovement::ConstrainInputAcceleration(const Vector3& inputAcceleration) const
	{
		// walking or falling pawns ignore up/down sliding
		const float inputAccelerationDotGravityNormal = inputAcceleration.Dot(-GetGravityDirection());
		if (!(std::abs(inputAccelerationDotGravityNormal) < FLT_EPSILON) && (IsMovingOnGround() || IsFalling()))
		{
			return Vector3::VectorPlaneProject(inputAcceleration, -GetGravityDirection());
		}

		return inputAcceleration;
	}

	Vector3 UnitMovement::ScaleInputAcceleration(const Vector3& inputAcceleration) const
	{
		return inputAcceleration.GetClampedToMaxSize(1.0f) * GetMaxAcceleration();
	}

	void UnitMovement::CalcVelocity(const float deltaTime, float friction, const bool fluid, const float brakingDeceleration)
	{
		if (deltaTime < MIN_TICK_TIME)
		{
			return;
		}

		friction = std::max(0.f, friction);
		const float maxAccel = GetMaxAcceleration();
		const float maxSpeed = GetMaxSpeed();

		if (m_forceMaxAcceleration)
		{
			// Force acceleration at full speed.
			// In consideration order for direction: Acceleration, then Velocity, then Unit's rotation.
			if (m_acceleration.GetSquaredLength() > 1.e-8f)
			{
				m_acceleration = m_acceleration.NormalizedCopy() * maxAccel;
			}
			else
			{
				m_acceleration = (m_velocity.GetSquaredLength() < 1.e-8f
					                  ? (GetUpdatedNode().GetOrientation() * Vector3::UnitZ)
					                  : m_velocity.NormalizedCopy()) * maxAccel;
			}

			m_analogInputModifier = 1.f;
		}

		// Path following above didn't care about the analog modifier, but we do for everything else below, so get the fully modified value.
		// Use max of requested speed and max speed if we modified the speed in ApplyRequestedMove above.
		const float maxInputSpeed = std::max(maxSpeed * m_analogInputModifier, GetMinAnalogSpeed());

		// Apply braking or deceleration
		const bool zeroAcceleration = m_acceleration.IsZero();
		const bool velocityOverMax = IsExceedingMaxSpeed(maxSpeed);

		// Only apply braking if there is no acceleration, or we are over our max speed and need to slow down to it.
		if (zeroAcceleration || velocityOverMax)
		{
			const Vector3 oldVelocity = m_velocity;

			const float actualBrakingFriction = friction;
			ApplyVelocityBraking(deltaTime, actualBrakingFriction, brakingDeceleration);

			// Don't allow braking to lower us below max speed if we started above it.
			if (velocityOverMax && m_velocity.GetSquaredLength() < maxSpeed * maxSpeed && m_acceleration.Dot(oldVelocity) > 0.0f)
			{
				m_velocity = oldVelocity.NormalizedCopy() * maxSpeed;
			}
		}
		else if (!zeroAcceleration)
		{
			// Friction affects our ability to change direction
			const Vector3 accelDir = m_acceleration.NormalizedCopy();
			const float velSize = m_velocity.GetLength();
			m_velocity = m_velocity - (m_velocity - accelDir * velSize) * std::min(deltaTime * friction, 1.f);
		}

		// Apply fluid friction
		if (fluid)
		{
			m_velocity = m_velocity * (1.f - std::min(friction * deltaTime, 1.f));
		}

		// Apply input acceleration
		if (!zeroAcceleration)
		{
			// When velocity already exceeds the speed cap (e.g. the cap was just
			// reduced by a slow), use the new cap so the player decelerates to it.
			// When velocity is over cap for a different reason (external impulse/boost),
			// use current velocity length so player input doesn't accelerate further.
			const float NewMaxInputSpeed = (IsExceedingMaxSpeed(maxInputSpeed) && !velocityOverMax)
				? m_velocity.GetLength()
				: maxInputSpeed;
			m_velocity += m_acceleration * deltaTime;
			m_velocity = m_velocity.GetClampedToMaxSize(NewMaxInputSpeed);
		}
	}

	void UnitMovement::ApplyVelocityBraking(float deltaTime, float friction, float brakingDeceleration)
	{
		if (m_velocity.IsZero() || deltaTime < MIN_TICK_TIME)
		{
			return;
		}

		const float frictionFactor = std::max(0.f, m_brakingFrictionFactor);
		friction = std::max(0.f, friction * frictionFactor);
		brakingDeceleration = std::max(0.f, brakingDeceleration);
		const bool zeroFriction = (friction == 0.f);
		const bool zeroBraking = (brakingDeceleration == 0.f);

		if (zeroFriction && zeroBraking)
		{
			return;
		}

		const Vector3 oldVel = m_velocity;

		float remainingTime = deltaTime;
		const float maxTimeStep = (m_brakingSubStepTime < 1.0f / 75.0f)
			                          ? 1.0f / 75.0f
			                          : (m_brakingSubStepTime > 1.0f / 20.0f)
			                          ? 1.0f / 20.0f
			                          : m_brakingSubStepTime;

		// Decelerate to brake to a stop
		const Vector3 revAccel = (zeroBraking ? Vector3::Zero : (m_velocity.NormalizedCopy() * -brakingDeceleration));
		while (remainingTime >= MIN_TICK_TIME)
		{
			// Zero friction uses constant deceleration, so no need for iteration.
			const float dt = ((remainingTime > maxTimeStep && !zeroFriction)
				                  ? std::min(maxTimeStep, remainingTime * 0.5f)
				                  : remainingTime);
			remainingTime -= dt;

			// apply friction and braking
			m_velocity = m_velocity + (m_velocity * (-friction) + revAccel) * dt;

			// Don't reverse direction
			if ((m_velocity | oldVel) <= 0.f)
			{
				m_velocity = Vector3::Zero;
				return;
			}
		}

		// Clamp to zero if nearly zero, or if below min threshold and braking.
		const float velocitySizeSquared = m_velocity.GetSquaredLength();
		if (velocitySizeSquared <= 1.e-4f || (!zeroBraking && velocitySizeSquared <= BRAKE_TO_STOP_VELOCITY * BRAKE_TO_STOP_VELOCITY))
		{
			m_velocity = Vector3::Zero;
		}
	}

	bool UnitMovement::IsExceedingMaxSpeed(float maxSpeed) const
	{
		maxSpeed = std::max(0.f, maxSpeed);
		const float maxSpeedSquared = maxSpeed * maxSpeed;

		// Allow 1% error tolerance, to account for numeric imprecision.
		constexpr float overVelocityPercent = 1.01f;
		return (m_velocity.GetSquaredLength() > maxSpeedSquared * overVelocityPercent);
	}

	float UnitMovement::GetMaxSpeed() const
	{
		// Check if the unit is moving backward (but NOT forward at the same time)
		// so we can apply the reduced backward speed cap.
		const uint32 flags = m_movedUnit.GetMovementInfo().movementFlags;
		const bool movingBackward = (flags & movement_flags::Backward) != 0 &&
		                            (flags & movement_flags::Forward) == 0;

		switch (m_movementMode)
		{
		case MovementMode::Walking:
			if (movingBackward)
				return m_movedUnit.GetSpeed(movement_type::Backwards);
			return m_movedUnit.IsWalkModeEnabled()
				? m_movedUnit.GetSpeed(movement_type::Walk)
				: m_movedUnit.GetSpeed(movement_type::Run);
		case MovementMode::Falling:
			return movingBackward
				? m_movedUnit.GetSpeed(movement_type::Backwards)
				: m_movedUnit.GetSpeed(movement_type::Run);
		case MovementMode::Swimming:
			return movingBackward
				? m_movedUnit.GetSpeed(movement_type::SwimBackwards)
				: m_movedUnit.GetSpeed(movement_type::Swim);
		case MovementMode::Flying:
			return movingBackward
				? m_movedUnit.GetSpeed(movement_type::FlightBackwards)
				: m_movedUnit.GetSpeed(movement_type::Flight);
		case MovementMode::None:
		default:
			return 0.f;
		}
	}

	float UnitMovement::GetMinAnalogSpeed() const
	{
		switch (m_movementMode)
		{
		case MovementMode::Walking:
		case MovementMode::Falling:
			return m_minAnalogWalkSpeed;
		default:
			return 0.f;
		}
	}

	float UnitMovement::GetMaxJumpHeight() const
	{
		return 0.0f;
	}

	float UnitMovement::GetMaxAcceleration() const
	{
		return m_maxAcceleration;
	}

	float UnitMovement::GetMaxBrakingDeceleration() const
	{
		switch (m_movementMode)
		{
		case MovementMode::Walking:
			return m_brakingDecelerationWalking;
		case MovementMode::Falling:
			return m_brakingDecelerationFalling;
		case MovementMode::Swimming:
			return m_brakingDecelerationSwimming;
		case MovementMode::Flying:
			return m_brakingDecelerationFlying;
		case MovementMode::None:
		default:
			return 0.f;
		}
	}

	Vector3 UnitMovement::GetCurrentAcceleration() const
	{
		return m_acceleration;
	}

	float UnitMovement::GetAnalogInputModifier() const
	{
		return m_analogInputModifier;
	}

	void UnitMovement::HandleWalking(const float deltaTime, int32 iterations)
	{
		if (deltaTime < MIN_TICK_TIME)
		{
			return;
		}

		m_justTeleported = false;
		bool checkedFall = false;
		bool triedLedgeMove = false;
		float remainingTime = deltaTime;

		const MovementMode startingMovementMode = m_movementMode;

		// Perform the move
		while ((remainingTime >= MIN_TICK_TIME) && (iterations < m_maxSimulationIterations))
		{
			iterations++;
			m_justTeleported = false;

			const float timeTick = GetSimulationTimeStep(remainingTime, iterations);
			remainingTime -= timeTick;

			const Vector3 oldLocation = GetUpdatedNode().GetPosition();

			// Ensure velocity is horizontal.
			MaintainHorizontalGroundVelocity();
			m_acceleration = Vector3::VectorPlaneProject(m_acceleration, -m_gravityDirection);

			// The input acceleration is deliberately not projected onto a wall the unit pressed
			// against: CalcVelocity accelerates to max speed in whatever direction it points, so a
			// projected acceleration turns any push into the wall into a full-speed slide along it.
			// Kept as it is, the move points into the wall and the slide keeps only the parallel
			// part of the run speed (speed * sin(angle to the wall normal)).
			m_hasWallContact = false;

			// Apply acceleration
			const bool bSkipForLedgeMove = triedLedgeMove;
			if (!bSkipForLedgeMove)
			{
				CalcVelocity(timeTick, m_groundFriction, false, GetMaxBrakingDeceleration());
			}

			// Compute move parameters
			Vector3 moveVelocity = m_velocity;
			Vector3 delta = moveVelocity * timeTick;

			// Repay outstanding step-up overshoot: StepUp may advance the capsule farther than
			// the intended move to clear a stair edge. Shrink subsequent moves (never by more
			// than half, to keep motion visually continuous) until the overshoot is repaid, so
			// the average ground speed stays at the input speed.
			if (m_stepUpForwardDebt > 0.f)
			{
				const float deltaLen = delta.GetLength();
				if (deltaLen > 1.e-6f)
				{
					const float repaid = std::min(m_stepUpForwardDebt, deltaLen * 0.5f);
					const float scale = (deltaLen - repaid) / deltaLen;
					moveVelocity *= scale;
					delta *= scale;
					m_stepUpForwardDebt -= repaid;

					// Skip the displacement-based velocity recompute this tick so the shortened
					// move doesn't read back as a loss of speed.
					m_justTeleported = true;
				}
			}

			const bool zeroDelta = delta.IsNearlyEqual(Vector3::Zero, 1.e-4f);
			StepDownResult stepDownResult;

			if (zeroDelta)
			{
				remainingTime = 0.f;
			}
			else
			{
				MoveAlongFloor(moveVelocity, timeTick, &stepDownResult);

				if (IsSwimming()) // just entered water
				{
					// TODO
					//StartSwimming(OldLocation, OldVelocity, timeTick, remainingTime, Iterations);
					return;
				}

				if (m_movementMode != startingMovementMode)
				{
					// unit ended up in a different mode, probably due to the step-up-and-over flow
					// let's refund the estimated unused time (if any) and keep moving in the new mode
					const float desiredDist = delta.GetLength();
					if (desiredDist > 1.e-4f)
					{
						const float actualDist = ProjectToGravityFloor(GetUpdatedNode().GetPosition() - oldLocation).
							GetLength();
						remainingTime += timeTick * (1.f - std::min(1.f, actualDist / desiredDist));
					}

					RunSimulation(remainingTime, iterations);
					return;
				}
			}

			// Update floor.
			// StepUp might have already done it for us.
			if (stepDownResult.bComputedFloor)
			{
				m_currentFloor = stepDownResult.FloorResult;
			}
			else
			{
				FindFloor(GetUpdatedNode().GetPosition(), m_currentFloor, nullptr);
			}

			// Validate the floor check
			if (m_currentFloor.IsWalkableFloor())
			{
				AdjustFloorHeight();
			}
			else if (m_currentFloor.HitResult.bStartPenetrating)
			{
				// The floor check failed because it started in penetration
				// We do not want to try to move downward because the downward sweep failed, rather we'd like to try to pop out of the floor.
				CollisionHitResult hit(m_currentFloor.HitResult);
				hit.TraceEnd = hit.TraceStart + -GetGravityDirection() * MAX_FLOOR_DIST;
				
				// For penetration, push upward (against gravity) to get out of the floor
				Vector3 requestedAdjustment = GetPenetrationAdjustment(hit);
				
				// If the normal-based adjustment is too horizontal (which can happen when hitting terrain edges),
				// try pushing directly upward instead
				const float adjustmentUpwardComponent = GetGravitySpaceY(-requestedAdjustment);
				if (adjustmentUpwardComponent < 0.01f && hit.bStartPenetrating)
				{
					// The adjustment is mostly horizontal - try pushing straight up instead
					const float penetrationDepth = hit.PenetrationDepth > 0.f ? hit.PenetrationDepth : 0.125f;
					requestedAdjustment = -GetGravityDirection() * (penetrationDepth + 0.01f);
					MOVEMENT_LOG("HandleWalking: Penetration adjustment was horizontal, pushing up instead: " 
						<< requestedAdjustment.x << ", " << requestedAdjustment.y << ", " << requestedAdjustment.z);
				}
				
				if (ResolvePenetration(requestedAdjustment, hit, GetUpdatedNode().GetOrientation()))
				{
					// After resolving penetration, re-check the floor
					FindFloor(GetUpdatedNode().GetPosition(), m_currentFloor, nullptr);
					if (m_currentFloor.IsWalkableFloor())
					{
						AdjustFloorHeight();
					}
				}
			}

			// check if just entered water
			if (IsSwimming())
			{
				// TODO
				//StartSwimming(OldLocation, Velocity, timeTick, remainingTime, Iterations);
				return;
			}

			// See if we need to start falling.
			if (!m_currentFloor.IsWalkableFloor() && !m_currentFloor.HitResult.bStartPenetrating)
			{
				MOVEMENT_LOG("HandleWalking: Floor not walkable! bBlockingHit=" << m_currentFloor.HitResult.bBlockingHit 
					<< ", normal=(" << m_currentFloor.HitResult.ImpactNormal.x << "," << m_currentFloor.HitResult.ImpactNormal.y << "," << m_currentFloor.HitResult.ImpactNormal.z << ")"
					<< ", bLineTrace=" << m_currentFloor.bLineTrace << ", FloorDistance=" << m_currentFloor.FloorDistance);
				const bool bMustJump = m_justTeleported || zeroDelta;
				if ((bMustJump || !checkedFall) && CheckFall(delta, oldLocation, remainingTime, timeTick,
				                                             iterations))
				{
					return;
				}
				checkedFall = true;
			}

			// Allow overlap events and such to change physics state and velocity
			if (IsMovingOnGround())
			{
				// Make velocity reflect actual move
				if (!m_justTeleported && timeTick >= MIN_TICK_TIME)
				{
					m_velocity = (GetUpdatedNode().GetPosition() - oldLocation) / timeTick;
					MaintainHorizontalGroundVelocity();

					// Clamp to max speed so wall-slide geometry can't boost velocity above the run cap.
					// ComputeGroundMovementDelta / slide projection can return a displacement slightly
					// larger than speed * dt; clamping here keeps it honest.
					const float maxSpeed = GetMaxSpeed();
					if (m_velocity.GetSquaredLength() > maxSpeed * maxSpeed)
					{
						m_velocity = m_velocity.NormalizedCopy() * maxSpeed;
					}
				}
			}

			// If we didn't move at all this iteration then abort (since future iterations will also be stuck).
			if (GetUpdatedNode().GetPosition() == oldLocation)
			{
				remainingTime = 0.f;
				break;
			}
		}

		if (IsMovingOnGround())
		{
			MaintainHorizontalGroundVelocity();
		}
	}

	bool UnitMovement::ResolvePenetration(const Vector3& ProposedAdjustment, const CollisionHitResult& Hit, const Quaternion& NewRotationQuat)
	{
		// SceneComponent can't be in penetration, so this function really only applies to PrimitiveComponent.
		const Vector3 Adjustment = ProposedAdjustment;
		if (!Adjustment.IsZero())
		{
			// We really want to make sure that precision differences or differences between the overlap test and sweep tests don't put us into another overlap,
			// so make the overlap test a bit more restrictive.
			const float OverlapInflation = 0.001f;

			bool bEncroached = OverlapTest(Hit.TraceStart + Adjustment, CollisionParams());
			if (!bEncroached)
			{
				// Move without sweeping.
				SafeMoveNode(Adjustment, NewRotationQuat, false, nullptr);
				m_justTeleported |= true;
			}
			else
			{
				// Try sweeping as far as possible...
				CollisionHitResult SweepOutHit(1.f);
				bool bMoved = SafeMoveNode(Adjustment, NewRotationQuat, true, &SweepOutHit);

				// Still stuck?
				if (!bMoved && SweepOutHit.bStartPenetrating)
				{
					// Combine two MTD results to get a new direction that gets out of multiple surfaces.
					const Vector3 SecondMTD = GetPenetrationAdjustment(SweepOutHit);
					const Vector3 CombinedMTD = Adjustment + SecondMTD;
					if (SecondMTD != Adjustment && !CombinedMTD.IsZero())
					{
						bMoved = SafeMoveNode(CombinedMTD, NewRotationQuat, true, nullptr);
					}
				}

				// Still stuck?
				if (!bMoved)
				{
					// Try moving the proposed adjustment plus the attempted move direction. This can sometimes get out of penetrations with multiple objects
					const Vector3 MoveDelta = Hit.TraceEnd - Hit.TraceStart;
					if (!MoveDelta.IsZero())
					{
						bMoved = SafeMoveNode(Adjustment + MoveDelta, NewRotationQuat, true, nullptr);
						
						// Finally, try the original move without MTD adjustments, but allowing depenetration along the MTD normal.
						// This was blocked because MOVECOMP_NeverIgnoreBlockingOverlaps was true for the original move to try a better depenetration normal, but we might be running in to other geometry in the attempt.
						// This won't necessarily get us all the way out of penetration, but can in some cases and does make progress in exiting the penetration.
						if (!bMoved && MoveDelta.Dot(Adjustment) > 0.f)
						{
							bMoved = SafeMoveNode(MoveDelta, NewRotationQuat, true, nullptr);
						}
					}
				}

				m_justTeleported |= bMoved;
			}
		}

		return m_justTeleported;
	}

	bool UnitMovement::CheckFall(const Vector3& delta, const Vector3& oldLocation, const float remainingTime, const float timeTick, const int32 iterations)
	{
		if (IsMovingOnGround())
		{
			// If still walking, then fall. If not, assume the user set a different mode they want to keep.
			StartFalling(iterations, remainingTime, timeTick, delta, oldLocation);
		}
		return true;
	}

	void UnitMovement::StartFalling(const int32 iterations, float remainingTime, const float timeTick, const Vector3& delta, const Vector3& subLoc)
	{
		// start falling 
		const float desiredDist = delta.GetLength();
		const float actualDist = ProjectToGravityFloor(GetUpdatedNode().GetPosition() - subLoc).GetLength();
		remainingTime = (desiredDist < 1.e-4f)
			                ? 0.f
			                : remainingTime + timeTick * (1.f - std::min(1.f, actualDist / desiredDist));

		if (IsMovingOnGround())
		{
			SetMovementMode(MovementMode::Falling);
		}

		RunSimulation(remainingTime, iterations);
	}

	Vector3 UnitMovement::GetPenetrationAdjustment(const CollisionHitResult& hit)
	{
		if (!hit.bStartPenetrating)
		{
			return Vector3::Zero;
		}

		constexpr float pullBackDistance = 0.00125f;
		const float penetrationDepth = (hit.PenetrationDepth > 0.f ? hit.PenetrationDepth : 0.125f);

		Vector3 result = hit.Normal * (penetrationDepth + pullBackDistance);
		result = result.GetClampedToMaxSize(1.0f);

		return result;
	}

	void UnitMovement::SetGravitySpaceY(Vector3& vector, const float y) const
	{
		vector = ProjectToGravityFloor(vector) - GetGravityDirection() * y;
	}

	Vector3 UnitMovement::ComputeGroundMovementDelta(const Vector3& delta, const CollisionHitResult& rampHit, const bool hitFromLineTrace) const
	{
		const Vector3 floorNormal = rampHit.ImpactNormal;
		const float floorNormalY = GetGravitySpaceY(floorNormal);
		const float contactNormalY = GetGravitySpaceY(rampHit.Normal);

		if (floorNormalY < (1.f - 1.e-4f) && floorNormalY > 1.e-4f && contactNormalY > 1.e-4f && !hitFromLineTrace &&
			IsWalkable(rampHit))
		{
			// Compute a vector that moves parallel to the surface, by projecting the horizontal movement direction onto the ramp.
			const float floorDotDelta = (floorNormal | delta);
			Vector3 rampMovement = delta;
			SetGravitySpaceY(rampMovement, -floorDotDelta / floorNormalY);
			if (m_maintainHorizontalGroundVelocity)
			{
				return rampMovement;
			}

			return rampMovement.NormalizedCopy() * delta.GetLength();
		}

		return delta;
	}

	float UnitMovement::SlideAlongSurface(const Vector3& delta, const float time, const Vector3& inNormal, CollisionHitResult& hit, const bool handleImpact)
	{
		if (!hit.bBlockingHit)
		{
			return 0.f;
		}

		Vector3 normal(inNormal);
		const float normalY = GetGravitySpaceY(normal);
		if (IsMovingOnGround())
		{
			// We don't want to be pushed up an unwalkable surface.
			if (normalY > 0.f)
			{
				if (!IsWalkable(hit))
				{
					normal = ProjectToGravityFloor(normal).NormalizedCopy();
				}
			}
			else if (normalY < -1.e-4f)
			{
				// Don't push down into the floor when the impact is on the upper portion of the capsule.
				if (m_currentFloor.FloorDistance < MIN_FLOOR_DIST && m_currentFloor.bValidFloor)
				{
					const Vector3 floorNormal = m_currentFloor.HitResult.Normal;
					const bool floorOpposedToMovement = (delta | floorNormal) < 0.f && (GetGravitySpaceY(floorNormal) <
						1.f - 0.00001f);
					if (floorOpposedToMovement)
					{
						normal = floorNormal;
					}

					normal = ProjectToGravityFloor(normal).NormalizedCopy();
				}
			}
		}

		const Vector3 oldHitNormal = normal;

		Vector3 slideDelta = ComputeSlideVector(delta, time, normal);
		if ((slideDelta | delta) > 0.f)
		{
			const Quaternion rotation = GetUpdatedNode().GetOrientation();
			SafeMoveNode(slideDelta, rotation, true, &hit);

			const float firstHitPercent = hit.Time;
			float percentTimeApplied = firstHitPercent;
			if (hit.IsValidBlockingHit())
			{
				// Notify first impact
				if (handleImpact)
				{
					HandleImpact(hit, firstHitPercent * time, slideDelta);
				}

				// Compute new slide normal when hitting multiple surfaces.
				TwoWallAdjust(slideDelta, hit, oldHitNormal);

				// Only proceed if the new direction is of significant length and not in reverse of original attempted move.
				if (!slideDelta.IsNearlyZero(1e-3f) && (slideDelta | delta) > 0.f)
				{
					// Perform second move
					SafeMoveNode(slideDelta, rotation, true, &hit);
					const float secondHitPercent = hit.Time * (1.f - firstHitPercent);
					percentTimeApplied += secondHitPercent;

					// Notify second impact
					if (handleImpact && hit.bBlockingHit)
					{
						HandleImpact(hit, secondHitPercent * time, slideDelta);
					}
				}
			}

			return Clamp(percentTimeApplied, 0.f, 1.f);
		}

		return 0.f;
	}

	void UnitMovement::TwoWallAdjust(Vector3& worldSpaceDelta, const CollisionHitResult& hit, const Vector3& oldHitNormal) const
	{
		const Vector3 inDelta = worldSpaceDelta;

		Vector3 delta = worldSpaceDelta;
		const Vector3 hitNormal = hit.Normal;

		if ((oldHitNormal | hitNormal) <= 0.f) //90 or less corner, so use cross product for direction
		{
			const Vector3 desiredDir = delta;
			Vector3 newDir = hitNormal.Cross(oldHitNormal);
			newDir = newDir.NormalizedCopy();
			delta = newDir * (delta | newDir) * (1.f - hit.Time);
			if ((desiredDir | delta) < 0.f)
			{
				delta = delta * -1.f;
			}
		}
		else //adjust to new wall
		{
			const Vector3 desiredDir = delta;
			delta = ComputeSlideVector(delta, 1.f - hit.Time, hitNormal);
			if ((delta | desiredDir) <= 0.f)
			{
				delta = Vector3::Zero;
			}
			else if (std::abs((hitNormal | oldHitNormal) - 1.f) < 1.e-4f)
			{
				// we hit the same wall again even after adjusting to move along it the first time
				// nudge away from it (this can happen due to precision issues)
				delta += hitNormal * 0.01f;
			}
		}

		worldSpaceDelta = delta;

		if (IsMovingOnGround())
		{
			// Allow slides up walkable surfaces, but not unwalkable ones (treat those as vertical barriers).
			const float worldSpaceDeltaY = GetGravitySpaceY(worldSpaceDelta);
			if (worldSpaceDeltaY > 0.f)
			{
				const float hitNormalY = GetGravitySpaceY(hit.Normal);
				if ((hitNormalY >= m_walkableFloorY || IsWalkable(hit)) && hitNormalY > 1.e-4f)
				{
					// Maintain horizontal velocity
					const float time = (1.f - hit.Time);
					const Vector3 scaledDelta = worldSpaceDelta.NormalizedCopy() * inDelta.GetLength();
					const float newDeltaY = (GetGravitySpaceY(scaledDelta) / hitNormalY);
					worldSpaceDelta = (ProjectToGravityFloor(inDelta) + -GetGravityDirection() * newDeltaY) * time;

					// Should never exceed MaxStepHeight in vertical component, so rescale if necessary.
					// This should be rare (Hit.Normal.y above would have been very small) but we'd rather lose horizontal velocity than go too high.
					const float deltaY = GetGravitySpaceY(worldSpaceDelta);
					if (deltaY > m_maxStepHeight)
					{
						const float rescale = m_maxStepHeight / deltaY;
						worldSpaceDelta *= rescale;
					}
				}
				else
				{
					worldSpaceDelta = ProjectToGravityFloor(worldSpaceDelta);
				}
			}
			else if (worldSpaceDeltaY < 0.f)
			{
				// Don't push down into the floor.
				if (m_currentFloor.FloorDistance < MIN_FLOOR_DIST && m_currentFloor.bValidFloor)
				{
					worldSpaceDelta = ProjectToGravityFloor(worldSpaceDelta);
				}
			}
		}
	}

	Vector3 UnitMovement::ComputeSlideVector(const Vector3& delta, const float time, const Vector3& normal) const
	{
		Vector3 result = Vector3::VectorPlaneProject(delta, normal) * time;

		if (IsFalling())
		{
			result = HandleSlopeBoosting(result, delta, time, normal);
		}

		return result;
	}

	Vector3 UnitMovement::HandleSlopeBoosting(const Vector3& slideResult, const Vector3& delta, const float time, const Vector3& normal) const
	{
		Vector3 result = slideResult;
		const float resultY = GetGravitySpaceY(result);
		if (resultY > 0.f)
		{
			// Don't move any higher than we originally intended.
			const float yLimit = GetGravitySpaceY(delta) * time;
			if (resultY - yLimit > 1.e-4f)
			{
				if (yLimit > 0.f)
				{
					// Rescale the entire vector (not just the Y component) otherwise we change the direction and likely head right back into the impact.
					const float UpPercent = yLimit / resultY;
					result *= UpPercent;
				}
				else
				{
					// We were heading down but were going to deflect upwards. Just make the deflection horizontal.
					result = Vector3::Zero;
				}

				// Make remaining portion of original result horizontal and parallel to impact normal.
				const Vector3 remainderXz = ProjectToGravityFloor(slideResult - result);
				const Vector3 normalXz = ProjectToGravityFloor(normal).NormalizedCopy();
				const Vector3 adjust = Vector3::VectorPlaneProject(remainderXz, normalXz);
				result += adjust;
			}
		}

		return result;
	}

	void UnitMovement::HandleImpact(const CollisionHitResult& impact, float timeSlice, const Vector3& moveDelta)
	{
		// TODO: Do something on impact
	}

	void UnitMovement::MoveAlongFloor(const Vector3& inVelocity, const float deltaSeconds, StepDownResult* outStepDownResult)
	{
		if (!m_currentFloor.IsWalkableFloor())
		{
			return;
		}

		// Move along the current floor
		const Vector3 delta = ProjectToGravityFloor(inVelocity) * deltaSeconds;

		CollisionHitResult hit(1.f);
		Vector3 rampVector = ComputeGroundMovementDelta(delta, m_currentFloor.HitResult, m_currentFloor.bLineTrace);

		const Vector3 prePos = GetUpdatedNode().GetPosition();
		MOVEMENT_EVENT("MOVE_TICK_PRE",
			"pos=(" << prePos.x << "," << prePos.y << "," << prePos.z << ")"
			<< " vel=(" << m_velocity.x << "," << m_velocity.y << "," << m_velocity.z << ")"
			<< " delta=(" << delta.x << "," << delta.y << "," << delta.z << ")");

		SafeMoveNode(rampVector, GetUpdatedNode().GetOrientation(), true, &hit);
		float lastMoveTimeSlice = deltaSeconds;

		if (hit.bBlockingHit || hit.bStartPenetrating)
		{
			const Vector3 postHitPos = GetUpdatedNode().GetPosition();
			MOVEMENT_EVENT("WALL_HIT",
				"pos_before=(" << prePos.x << "," << prePos.y << "," << prePos.z << ")"
				<< " pos_after=(" << postHitPos.x << "," << postHitPos.y << "," << postHitPos.z << ")"
				<< " hit_normal=(" << hit.Normal.x << "," << hit.Normal.y << "," << hit.Normal.z << ")"
				<< " hit_time=" << hit.Time
				<< " start_penetrating=" << hit.bStartPenetrating
				<< " vel=(" << m_velocity.x << "," << m_velocity.y << "," << m_velocity.z << ")");
		}

		if (hit.bStartPenetrating)
		{
			// Allow this hit to be used as an impact we can deflect off, otherwise we do nothing the rest of the update and appear to hitch.
			HandleImpact(hit);
			const Vector3 wallNormal = hit.Normal;
			SlideAlongSurface(delta, 1.f, wallNormal, hit, true);

			// Record wall contact and strip the into-wall velocity.
			m_hasWallContact = true;
			m_wallContactNormal = wallNormal;
			m_velocity = Vector3::VectorPlaneProject(m_velocity, wallNormal);

			const Vector3 postSlidePos = GetUpdatedNode().GetPosition();
			MOVEMENT_EVENT("SLIDE_PENETRATION",
				"pos=(" << postSlidePos.x << "," << postSlidePos.y << "," << postSlidePos.z << ")"
				<< " vel=(" << m_velocity.x << "," << m_velocity.y << "," << m_velocity.z << ")");

			if (hit.bStartPenetrating)
			{
				// Still stuck - try to resolve the penetration
				const Vector3 requestedAdjustment = GetPenetrationAdjustment(hit);
				if (!requestedAdjustment.IsZero())
				{
					ResolvePenetration(requestedAdjustment, hit, GetUpdatedNode().GetOrientation());
				}
				//OnCharacterStuckInGeometry(&Hit);
			}
		}
		else if (hit.IsValidBlockingHit())
		{
			// We impacted something (most likely another ramp, but possibly a barrier).
			float percentTimeApplied = hit.Time;
			if ((hit.Time > 0.f) && (GetGravitySpaceY(hit.Normal) > 1.e-4f) && IsWalkable(hit))
			{
				// Another walkable ramp.
				const float initialPercentRemaining = 1.f - percentTimeApplied;
				rampVector = ComputeGroundMovementDelta(delta * initialPercentRemaining, hit, false);
				lastMoveTimeSlice = initialPercentRemaining * lastMoveTimeSlice;
				SafeMoveNode(rampVector, GetUpdatedNode().GetOrientation(), true, &hit);

				const float secondHitPercent = hit.Time * initialPercentRemaining;
				percentTimeApplied = Clamp(percentTimeApplied + secondHitPercent, 0.f, 1.f);
			}

			if (hit.IsValidBlockingHit())
			{
				const Vector3 wallNormal = hit.Normal;

				// Record wall contact so next frame's CalcVelocity projects acceleration correctly.
				m_hasWallContact = true;
				m_wallContactNormal = wallNormal;

				// Project velocity onto the wall plane only when we have meaningful into-wall
				// momentum: either (a) we just hit the wall this frame (hit.Time > 0) so we need
				// to strip the impact impulse, or (b) the velocity still has a component pushing
				// into the wall (dot < 0).  Sustained-contact frames where CalcVelocity already
				// built the correct along-wall velocity are left untouched.
				const float velIntoWall = m_velocity.Dot(wallNormal);
				if (hit.Time > 0.f || velIntoWall < 0.f)
				{
					m_velocity = Vector3::VectorPlaneProject(m_velocity, wallNormal);
				}

				if (CanStepUp(hit))
				{
					// hit a barrier, try to step up
					MOVEMENT_LOG("MoveAlongFloor: Attempting StepUp, hit.ImpactPoint=(" << hit.ImpactPoint.x << "," << hit.ImpactPoint.y << "," << hit.ImpactPoint.z << "), hit.ImpactNormal=(" << hit.ImpactNormal.x << "," << hit.ImpactNormal.y << "," << hit.ImpactNormal.z << ")");
					const Vector3 preStepUpLocation = GetUpdatedNode().GetPosition();
					if (!StepUp(GetGravityDirection(), delta * (1.f - percentTimeApplied), hit, outStepDownResult))
					{
						HandleImpact(hit, lastMoveTimeSlice, rampVector);
						SlideAlongSurface(delta, 1.f - percentTimeApplied, wallNormal, hit, true);

						const Vector3 postSlidePos = GetUpdatedNode().GetPosition();
						MOVEMENT_EVENT("SLIDE_WALL",
							"pos=(" << postSlidePos.x << "," << postSlidePos.y << "," << postSlidePos.z << ")"
							<< " normal=(" << wallNormal.x << "," << wallNormal.y << "," << wallNormal.z << ")"
							<< " vel=(" << m_velocity.x << "," << m_velocity.y << "," << m_velocity.z << ")");
					}
					else
					{
						if (!m_maintainHorizontalGroundVelocity)
						{
							// Don't recalculate velocity based on this height adjustment, if considering vertical adjustments. Only consider horizontal movement.
							m_justTeleported = true;
							const float stepUpTimeSlice = (1.f - percentTimeApplied) * deltaSeconds;
							if (stepUpTimeSlice >= 1.e-4f)
							{
								m_velocity = (GetUpdatedNode().GetPosition() - preStepUpLocation) / stepUpTimeSlice;
								m_velocity = ProjectToGravityFloor(m_velocity);
							}
						}
					}
				}
				else if (false)	// TODO: Only do this if character can not step up on hit component
				{
					HandleImpact(hit, lastMoveTimeSlice, rampVector);
					SlideAlongSurface(delta, 1.f - percentTimeApplied, hit.Normal, hit, true);
				}
			}
		}
	}

	void UnitMovement::MaintainHorizontalGroundVelocity()
	{
		if (GetGravitySpaceY(m_velocity) != 0.f)
		{
			if (m_maintainHorizontalGroundVelocity)
			{
				// Ramp movement already maintained the velocity, so we just want to remove the vertical component.
				m_velocity = ProjectToGravityFloor(m_velocity);
			}
			else
			{
				// Rescale velocity to be horizontal but maintain magnitude of last update.
				m_velocity = ProjectToGravityFloor(m_velocity).NormalizedCopy() * m_velocity.GetLength();
			}
		}
	}


	float UnitMovement::GetMaxTickTime() const
	{
		return m_maxSimulationTimeStep * static_cast<float>(m_maxSimulationIterations);
	}

	float UnitMovement::GetSimulationTimeStep(float remainingTime, const int32 iterations) const
	{
		if (remainingTime > m_maxSimulationTimeStep)
		{
			if (iterations < m_maxSimulationIterations)
			{
				// Subdivide moves to be no longer than MaxSimulationTimeStep seconds
				remainingTime = std::min(m_maxSimulationTimeStep, remainingTime * 0.5f);
			}
		}

		// no less than MIN_TICK_TIME (to avoid potential divide-by-zero during simulation).
		return std::max(MIN_TICK_TIME, remainingTime);
	}

	bool UnitMovement::CanEverSwim() const
	{
		// Only the locally controlled player simulates swimming here (see UpdateSwimState).
		// Creature swimming is server driven: the server lifts their paths into the water
		// surface band and UpdateRemoteSwimState keeps them there.
		return m_movedUnit.IsPlayer();
	}

	float UnitMovement::GetSwimStartDepth() const
	{
		// Constant for now. TODO: scale with the unit's capsule height.
		return SWIM_START_DEPTH;
	}

	bool UnitMovement::CheckWaterVolume(const Vector3& feet, float& outSurfaceY, float& outSubmersion) const
	{
		float surfaceY = 0.0f;
		if (!m_movedUnit.QueryWaterAt(feet.x, feet.z, surfaceY))
		{
			outSurfaceY = 0.0f;
			outSubmersion = 0.0f;
			return false;
		}

		outSurfaceY = surfaceY;
		// Gravity points straight down, so the gravity-space height equals the world Y of the feet.
		outSubmersion = surfaceY - GetGravitySpaceY(feet);
		return true;
	}

	void UnitMovement::UpdateSwimState()
	{
		if (!m_movedUnit.IsControlledByLocalPlayer() || !CanEverSwim())
		{
			return;
		}

		float surfaceY = 0.0f;
		float submersion = 0.0f;
		const bool inWater = CheckWaterVolume(GetUpdatedNode().GetPosition(), surfaceY, submersion);

		m_inWater = inWater;
		if (inWater)
		{
			m_waterSurfaceY = surfaceY;
		}

		// Begin swimming once we are submerged deep enough. Exiting is handled in HandleSwimming.
		if (!IsSwimming() && inWater && submersion >= GetSwimStartDepth())
		{
			StartSwimming();
		}
	}

	void UnitMovement::StartSwimming()
	{
		if (IsSwimming())
		{
			return;
		}

		// Switch physics mode first (clears floor/jump state), then set the network flag and emit
		// the StartSwim packet. OnMovementModeChanged is guarded to not emit a Land event here.
		SetMovementMode(MovementMode::Swimming);
		m_movedUnit.OnStartSwimming();
		m_swimContactAge = 1000.0f;

		// Swimming has no gravity contribution; drop any residual fall velocity.
		m_velocity = ProjectToGravityFloor(m_velocity);
	}

	void UnitMovement::StopSwimming()
	{
		if (!IsSwimming())
		{
			return;
		}

		// Clear the network flag and emit the StopSwim packet, then let the walking floor check
		// re-resolve to walking or falling depending on whether there is ground below.
		m_movedUnit.OnStopSwimming();
		m_inWater = false;
		SetMovementMode(MovementMode::Walking);
	}

	Vector3 UnitMovement::DeflectSwimDirection(const Vector3& direction, const Vector3& normal) const
	{
		const Vector3 plain = Vector3::VectorPlaneProject(direction, normal);

		const Vector3 horizontal = ProjectToGravityFloor(direction);
		const float horizontalDistance = horizontal.GetLength();
		const float normalY = GetGravitySpaceY(normal);

		// Walls, overhangs and swimming straight down: an ordinary slide.
		constexpr float steepestGroundY = 0.4f;
		if (normalY <= steepestGroundY || horizontalDistance < 0.05f)
		{
			return plain;
		}

		// The ground only turns the swimmer: the way leads on in the direction it is heading, up or down with
		// the ground, however far the view is tilted towards it.
		const Vector3 heading = GetGravitySpaceY(direction) < 0.0f ? horizontal / horizontalDistance : direction;
		const Vector3 along = Vector3::VectorPlaneProject(heading, normal);
		const float alongLength = along.GetLength();
		if (alongLength < 1.e-3f)
		{
			return plain;
		}

		// Ground one could walk on takes no speed. The steeper it is beyond that, the more it is a wall.
		constexpr float gentleGroundY = 0.7f;
		const auto smooth = [](const float value) { const float t = Clamp(value, 0.0f, 1.0f); return t * t * (3.0f - 2.0f * t); };
		const float gentle = smooth((normalY - steepestGroundY) / (gentleGroundY - steepestGroundY));
		const float kept = alongLength + (1.0f - alongLength) * gentle;

		// Who looks almost straight down wants to stay here, not to be carried away.
		constexpr float forwardShare = 0.5f;
		const float forward = smooth(horizontalDistance / forwardShare);

		return along * (kept * forward / alongLength);
	}

	Vector3 UnitMovement::GlideAlongUnderwaterSurface(const Vector3& delta, CollisionHitResult& hit)
	{
		const Quaternion rotation = GetUpdatedNode().GetOrientation();

		Vector3 direction = delta;
		float remaining = 1.0f;

		// Each turn follows the next triangle of the ground. Touching the same one again needs a small push away
		// from it, or rounding stops the swimmer at the seams.
		constexpr int32 maxTurns = 4;
		constexpr float pushAway = 0.003f;
		for (int32 turn = 0; turn < maxTurns && hit.IsValidBlockingHit(); ++turn)
		{
			remaining *= 1.0f - hit.Time;
			const Vector3 normal = hit.Normal;

			Vector3 next = direction;
			const float distance = direction.GetLength();
			if (direction.Dot(normal) < 0.0f && distance > 0.0f)
			{
				next = DeflectSwimDirection(direction / distance, normal) * distance;

				// A swimmer that is on the ground already has the speed this ground allows.
				const float nextDistance = next.GetLength();
				constexpr float sameSurface = 0.9f;
				if (HasSwimContact() && normal.Dot(m_swimContactNormal) > sameSurface && nextDistance > 1.e-6f)
				{
					next *= distance / nextDistance;
				}
			}
			m_swimContactNormal = normal;
			m_swimContactAge = 0.0f;

			if (next.Dot(delta) <= 0.0f)
			{
				// A corner: the ordinary slide knows how to follow the edge between two walls.
				SlideAlongSurface(direction, remaining, normal, hit, true);
				return direction;
			}

			direction = next;

			CollisionHitResult pushHit(1.f);
			SafeMoveNode(normal * pushAway, rotation, true, &pushHit);

			SafeMoveNode(direction * remaining, rotation, true, &hit);
			if (hit.IsValidBlockingHit())
			{
				HandleImpact(hit, remaining, direction);
			}
		}

		return direction;
	}

	void UnitMovement::HandleSwimming(const float deltaTime, int32 iterations)
	{
		if (deltaTime < MIN_TICK_TIME)
		{
			return;
		}

		// Refresh the water column at our current position.
		const Vector3 feetStart = GetUpdatedNode().GetPosition();
		float surfaceY = 0.0f;
		float submersion = 0.0f;
		const bool inWater = CheckWaterVolume(feetStart, surfaceY, submersion);

		// Exit conditions:
		//  - no water column at all (swam/walked out of the body of water), or
		//  - the water is shallow here and there is walkable floor right beneath us (wading out).
		if (!inWater)
		{
			StopSwimming();
			RunSimulation(deltaTime, iterations);
			return;
		}

		m_inWater = true;
		m_waterSurfaceY = surfaceY;

		// Stop swimming (resume walking) when the total water depth here is too shallow to swim, i.e.
		// the player could stand with their head above water. Total depth = submersion + distance
		// from the feet down to walkable floor. SWIM_STOP_DEPTH (< SWIM_START_DEPTH) gives hysteresis
		// so wading in/out near the threshold doesn't flicker.
		if (submersion < SWIM_START_DEPTH)
		{
			FindFloorResult floor;
			FindFloor(feetStart, floor, nullptr);
			if (floor.IsWalkableFloor())
			{
				const float totalWaterDepth = submersion + floor.GetDistanceToFloor();
				if (totalWaterDepth < SWIM_STOP_DEPTH)
				{
					StopSwimming();
					RunSimulation(deltaTime, iterations);
					return;
				}
			}
		}

		const float maxFeetY = m_waterSurfaceY - SWIM_SURFACE_MARGIN;

		// Capture the horizontal input acceleration once: the sub-step loop mutates m_acceleration
		// (adding the vertical dive/ascend/buoyancy components), so re-reading it would progressively
		// shrink the horizontal part across iterations.
		const Vector3 swimInputAccelH = ProjectToGravityFloor(m_acceleration);

		float remainingTime = deltaTime;
		while ((remainingTime >= MIN_TICK_TIME) && (iterations < m_maxSimulationIterations))
		{
			iterations++;
			m_justTeleported = false;

			const float timeTick = GetSimulationTimeStep(remainingTime, iterations);
			remainingTime -= timeTick;

			const Vector3 oldLocation = GetUpdatedNode().GetPosition();

			// Build a 3D swim acceleration.
			//  - Horizontal movement comes from the forward/back/strafe input.
			//  - Pitch tilts that movement continuously: looking up swims up, looking down dives,
			//    looking level holds the current depth. This lets the player maintain a chosen depth
			//    just by swimming level, instead of constantly fighting an upward buoyancy force.
			//  - Swimming straight up is available via the Ascending flag (the held jump key),
			//    independent of look direction.
			//  - There is no automatic buoyancy: when the player stops, they hold their current
			//    depth rather than drifting upward (which previously also triggered server-side
			//    position drift warnings). Surfacing is always an explicit action (look up / ascend).
			const uint32 flags = m_movedUnit.GetMovementInfo().movementFlags;
			const float maxAccel = GetMaxAcceleration();

			Vector3 swimAccel = swimInputAccelH;
			const float horizMag = swimAccel.GetLength();
			const bool hasHorizontalInput = horizMag > 1.e-4f &&
				(flags & (movement_flags::Forward | movement_flags::Backward)) != 0;

			if (hasHorizontalInput)
			{
				// Tilt the horizontal swim direction by the character pitch so the player swims
				// exactly where they are looking (full 3D), including up, down, or level.
				const float pitch = m_movedUnit.GetMovementInfo().pitch.GetValueRadians();
				const Vector3 rightAxis = m_movedUnit.GetRightVector();
				swimAccel = (Quaternion(Radian(pitch), rightAxis) * swimAccel.NormalizedCopy()) * horizMag;
			}

			const bool ascending = (flags & movement_flags::Ascending) != 0;
			if (ascending)
			{
				// Holding jump under water swims straight up.
				swimAccel += (-GetGravityDirection()) * maxAccel;
			}

			m_acceleration = swimAccel.GetClampedToMaxSize(maxAccel);

			// Recompute the analog input modifier from the full 3D swim acceleration. The value set
			// in ControlledCharacterMove only considered horizontal input, so a purely vertical swim
			// command (holding jump to ascend while idle) would otherwise leave the modifier at 0,
			// driving maxInputSpeed to 0 in CalcVelocity and clamping the ascent velocity to nothing.
			m_analogInputModifier = ComputeAnalogInputModifier();

			// The friction of the water ends the acceleration at a fixed speed. A swimmer with a bonus has to
			// get beyond that, so its strength grows with the speed it may reach.
			constexpr float accelerationReserve = 1.5f;
			const float neededAccel = m_swimmingFriction * GetMaxSpeed() * accelerationReserve;
			if (neededAccel > maxAccel && maxAccel > 0.0f)
			{
				m_acceleration *= neededAccel / maxAccel;
			}

			// On the ground the swimmer pulls along it, not into it. Otherwise every step would lose the part
			// that points into the ground, and uphill little of the speed would be left.
			m_swimContactAge += timeTick;
			float speedShare = 1.0f;
			if (HasSwimContact() && m_acceleration.Dot(m_swimContactNormal) < 0.0f)
			{
				const float strength = m_acceleration.GetLength();
				const Vector3 along = DeflectSwimDirection(m_acceleration / strength, m_swimContactNormal);
				speedShare = along.GetLength();
				m_acceleration = speedShare > 1.e-3f ? along * (strength / speedShare) : Vector3::Zero;
			}

			// Velocity: fluid friction, no gravity.
			CalcVelocity(timeTick, m_swimmingFriction, true, GetMaxBrakingDeceleration());
			if (speedShare < 1.0f)
			{
				m_velocity = m_velocity.GetClampedToMaxSize(GetMaxSpeed() * speedShare);
			}

			Vector3 delta = m_velocity * timeTick;

			// Set when the swimmer touches something: the velocity it goes on with.
			std::optional<Vector3> groundVelocity;

			if (!delta.IsNearlyEqual(Vector3::Zero, 1.e-4f))
			{
				CollisionHitResult hit(1.f);
				SafeMoveNode(delta, GetUpdatedNode().GetOrientation(), true, &hit);

				if (hit.bStartPenetrating)
				{
					HandleImpact(hit);
					SlideAlongSurface(delta, 1.f, hit.Normal, hit, true);

					const Vector3 adjustment = GetPenetrationAdjustment(hit);
					if (!adjustment.IsZero())
					{
						ResolvePenetration(adjustment, hit, GetUpdatedNode().GetOrientation());
					}
				}
				else if (hit.IsValidBlockingHit())
				{
					HandleImpact(hit, timeTick, delta);
					groundVelocity = GlideAlongUnderwaterSurface(delta, hit) / timeTick;
				}
			}

			// Surface cap: the body cannot rise above the water surface. Diving down is unrestricted
			// except by geometry collision handled above.
			Vector3 newPos = GetUpdatedNode().GetPosition();
			const float newFeetY = GetGravitySpaceY(newPos);
			if (newFeetY > maxFeetY)
			{
				// Never push the feet below a walkable floor. In shallow water (e.g. wading out on a
				// slope) the floor sits above the surface-margin cap; clamping all the way down to
				// maxFeetY would bury the character in the terrain and trap it underwater instead of
				// letting it stand and walk out. Clamp to the floor in that case so the exit-to-
				// walking check (top of this function) can fire on the next tick.
				float targetFeetY = maxFeetY;
				FindFloorResult capFloor;
				FindFloor(newPos, capFloor, nullptr);
				if (capFloor.IsWalkableFloor())
				{
					const float floorY = newFeetY - capFloor.GetDistanceToFloor();
					targetFeetY = std::max(targetFeetY, floorY);
				}

				if (newFeetY > targetFeetY)
				{
					// Sweep down instead of setting the height: on a slope too steep to stand on there is ground
					// between here and the cap, and a character put into it cannot move in any direction.
					const Vector3 sink = GetGravityDirection() * (newFeetY - targetFeetY);
					CollisionHitResult sinkHit(1.f);
					SafeMoveNode(sink, GetUpdatedNode().GetOrientation(), true, &sinkHit);
					if (sinkHit.IsValidBlockingHit())
					{
						SlideAlongSurface(sink, 1.f - sinkHit.Time, sinkHit.Normal, sinkHit, true);
					}

					// Remove any upward velocity so we don't keep fighting the cap.
					if (GetGravitySpaceY(m_velocity) > 0.0f)
					{
						m_velocity = ProjectToGravityFloor(m_velocity);
					}
				}
			}

			// Recompute velocity from the actual movement this tick.
			if (!m_justTeleported && timeTick >= MIN_TICK_TIME)
			{
				m_velocity = (GetUpdatedNode().GetPosition() - oldLocation) / timeTick;

				// A seam in the ground can take a part of a single step. The swimmer keeps its speed then,
				// unless most of the way was blocked. Below the surface cap the real movement counts.
				if (groundVelocity && GetGravitySpaceY(GetUpdatedNode().GetPosition()) < maxFeetY - 0.01f &&
					m_velocity.Dot(*groundVelocity) > 0.5f * groundVelocity->GetSquaredLength())
				{
					m_velocity = *groundVelocity;
				}
			}

			// If we didn't move at all, abort to avoid spinning the simulation.
			if (GetUpdatedNode().GetPosition().IsNearlyEqual(oldLocation, 1.e-5f))
			{
				break;
			}
		}
	}

	void UnitMovement::HandleFalling(const float deltaTime, int32 iterations)
	{
		if (deltaTime < MIN_TICK_TIME)
		{
			return;
		}

		const Vector3 fallAcceleration = ProjectToGravityFloor(GetFallingLateralAcceleration(deltaTime));

		// An open glider replaces gravity and air control with the shared glide model
		// (StepGlideVelocity), which the server validates the glide against. It steers along the
		// unscaled movement input. Collision and landing are handled exactly like a normal fall.
		const bool bGliding = m_movedUnit.IsGliding();
		const Vector3 glideDirection = bGliding ? ProjectToGravityFloor(m_acceleration) : Vector3::Zero;
		const TraversalSettings& glideSettings = m_movedUnit.GetTraversalSettings();

		const bool bHasLimitedAirControl = !bGliding && ShouldLimitAirControl(fallAcceleration);

		float remainingTime = deltaTime;
		while ((remainingTime >= MIN_TICK_TIME) && (iterations < m_maxSimulationIterations))
		{
			iterations++;
			float timeTick = GetSimulationTimeStep(remainingTime, iterations);
			remainingTime -= timeTick;

			const Quaternion pawnRotation = GetUpdatedNode().GetOrientation();
			m_justTeleported = false;

			const Vector3 oldVelocity = m_velocity;

			// Apply input
			const float maxDeceleration = GetMaxBrakingDeceleration();

			// Compute current gravity
			const Vector3 gravity = -GetGravityDirection() * GetGravityY();
			float gravityTime = timeTick;
			bool bEndingJumpForce = false;

			if (bGliding)
			{
				// The glider ends any remaining jump force.
				if (m_movedUnit.GetJumpForceTimeRemaining() > 0.0f)
				{
					m_movedUnit.SetJumpForceTimeRemining(0.0f);
				}

				m_velocity = StepGlideVelocity(oldVelocity, glideDirection,
					GetUpdraftStrength(GetUpdatedNode().GetPosition()), glideSettings, timeTick);
			}
			else
			{
				// Compute Velocity
				{
					// Acceleration = FallAcceleration for CalcVelocity(), but we restore it after using it.
					GuardValue restoreAcceleration(m_acceleration, fallAcceleration);

					m_velocity.y = 0.f;
					CalcVelocity(timeTick, m_fallingLateralFriction, false, maxDeceleration);
					m_velocity.y = oldVelocity.y;
				}
			}

			// If jump is providing force, gravity may be affected.
			if (!bGliding && m_movedUnit.GetJumpForceTimeRemaining() > 0.0f)
			{
				// Consume some of the force time. Only the remaining time (if any) is affected by gravity when bApplyGravityWhileJumping=false.
				const float jumpForceTime = std::min(m_movedUnit.GetJumpForceTimeRemaining(), timeTick);
				gravityTime = m_applyGravityWhileJumping ? timeTick : std::max(0.0f, timeTick - jumpForceTime);

				// Update Character state
				m_movedUnit.SetJumpForceTimeRemining(m_movedUnit.GetJumpForceTimeRemaining() - jumpForceTime);
				if (m_movedUnit.GetJumpForceTimeRemaining() <= 0.0f)
				{
					m_movedUnit.ResetJumpState();
					bEndingJumpForce = true;
				}
			}

			// Apply gravity
			if (!bGliding)
			{
				m_velocity = NewFallVelocity(m_velocity, gravity, gravityTime);
			}

			// Compute change in position (using midpoint integration method).
			Vector3 adjusted = (oldVelocity + m_velocity) * 0.5f * timeTick;

			// Special handling if ending the jump force where we didn't apply gravity during the jump.
			if (bEndingJumpForce && !m_applyGravityWhileJumping)
			{
				// We had a portion of the time at constant speed then a portion with acceleration due to gravity.
				// Account for that here with a more correct change in position.
				const float nonGravityTime = std::max(0.f, timeTick - gravityTime);
				adjusted = (oldVelocity * nonGravityTime) + ((oldVelocity + m_velocity) * 0.5f * gravityTime);
			}

			// Move and check for collisions
			CollisionHitResult hit(1.f);
			SafeMoveNode(adjusted, pawnRotation, true, &hit);

			float lastMoveTimeSlice = timeTick;
			float subTimeTickRemaining = timeTick * (1.f - hit.Time);

			if (IsSwimming()) //just entered water
			{
				remainingTime += subTimeTickRemaining;
				//TODO: StartSwimming(OldLocation, OldVelocity, timeTick, remainingTime, Iterations);
				return;
			}

			if (hit.bBlockingHit)
			{
				// If we're penetrating the floor from below and moving away (upward), don't land.
				// This happens when the unit starts exactly on the floor surface and jumps upward —
				// the initial capsule sweep reports a start-penetrating hit against the floor even
				// though the unit is moving away from it.
				const bool bMovingAwayFromHit = hit.bStartPenetrating &&
					(m_velocity.Dot(hit.Normal) > 0.0f);

				if (bMovingAwayFromHit)
				{
					// Move the unit slightly away from the surface so subsequent sweeps don't re-detect it.
					const Vector3 escapeStep = hit.Normal * (GetCapsuleRadius() * 0.01f);
					GetUpdatedNode().SetPosition(GetUpdatedNode().GetPosition() + escapeStep);
					// Skip all hit handling — let the unit fly upward freely this iteration.
					continue;
				}
				else if (IsValidLandingSpot(GetUpdatedNode().GetPosition(), hit))
				{
					remainingTime += subTimeTickRemaining;
					ProcessLanded(hit, remainingTime, iterations);
					return;
				}

				// Compute impact deflection based on final velocity, not integration step.
				// This allows us to compute a new velocity from the deflected vector, and ensures the full gravity effect is included in the slide result.
				adjusted = m_velocity * timeTick;

				// See if we can convert a normally invalid landing spot (based on the hit result) to a usable one.
				if (!hit.bStartPenetrating && ShouldCheckForValidLandingSpot(hit))
				{
					const Vector3 pawnLocation = GetUpdatedNode().GetPosition();
					FindFloorResult floorResult;
					FindFloor(pawnLocation, floorResult, nullptr);

					// Note that we only care about capsule sweep floor results, since the line trace may detect a lower walkable surface that our falling capsule wouldn't actually reach yet.
					if (!floorResult.bLineTrace && floorResult.IsWalkableFloor() && IsValidLandingSpot(
						pawnLocation, floorResult.HitResult))
					{
						remainingTime += subTimeTickRemaining;
						ProcessLanded(floorResult.HitResult, remainingTime, iterations);
						return;
					}
				}

				HandleImpact(hit, lastMoveTimeSlice, adjusted);

				// If we've changed physics mode, abort.
				if (!IsFalling())
				{
					return;
				}

				// Limit air control based on what we hit.
				// We moved to the impact point using air control, but may want to deflect from there based on a limited air control acceleration.
				Vector3 velocityNoAirControl = oldVelocity;
				Vector3 airControlAccel = m_acceleration;
				if (bHasLimitedAirControl)
				{
					// Compute VelocityNoAirControl
					{
						// Find velocity *without* acceleration.
						GuardValue restoreAcceleration(m_acceleration, Vector3::Zero);
						GuardValue restoreVelocity(m_velocity, oldVelocity);

						m_velocity.y = 0.f;
						CalcVelocity(timeTick, m_fallingLateralFriction, false, maxDeceleration);
						// Horizontal components come from the acceleration-free CalcVelocity above,
						// the vertical one from the velocity before this step. Taking the vertical
						// component from oldVelocity.z instead turned the horizontal run speed into
						// upward speed, so deflecting off a wall while falling launched the unit up
						// its face for as long as the player kept pushing into it.
						velocityNoAirControl = Vector3(m_velocity.x, oldVelocity.y, m_velocity.z);

						velocityNoAirControl = NewFallVelocity(velocityNoAirControl, gravity, gravityTime);
					}

					constexpr bool bCheckLandingSpot = false; // we already checked above.
					airControlAccel = (m_velocity - velocityNoAirControl) / timeTick;
					const Vector3 airControlDeltaV = LimitAirControl(airControlAccel, hit, bCheckLandingSpot) * lastMoveTimeSlice;
					adjusted = (velocityNoAirControl + airControlDeltaV) * lastMoveTimeSlice;
				}

				const Vector3 oldHitNormal = hit.Normal;
				const Vector3 oldHitImpactNormal = hit.ImpactNormal;
				Vector3 delta = ComputeSlideVector(adjusted, 1.f - hit.Time, oldHitNormal);

				// Compute velocity after deflection (only gravity component for RootMotion)
				// Use a safe minimum time to prevent velocity explosion when subTimeTickRemaining is very small
				if (subTimeTickRemaining > 1.e-4f && !m_justTeleported)
				{
					const float safeTimeRemaining = std::max(subTimeTickRemaining, MIN_TIME_FOR_VELOCITY_COMPUTATION);
					Vector3 newVelocity = delta / safeTimeRemaining;
					
					// Clamp velocity magnitude to prevent extreme values
					// The new velocity should not exceed the original velocity by more than a reasonable factor
					const float originalSpeed = oldVelocity.GetLength();
					const float maxAllowedSpeed = std::max(originalSpeed * MAX_VELOCITY_BOOST_FACTOR, GetMaxSpeed());
					const float newSpeed = newVelocity.GetLength();
					
					if (newSpeed > maxAllowedSpeed && newSpeed > 1.e-4f)
					{
						newVelocity = newVelocity * (maxAllowedSpeed / newSpeed);
					}
					
					m_velocity = newVelocity;
				}

				if (subTimeTickRemaining > 1.e-4f && (delta | adjusted) > 0.f)
				{
					// Move in deflected direction.
					SafeMoveNode(delta, pawnRotation, true, &hit);

					if (hit.bBlockingHit)
					{
						// hit second wall
						lastMoveTimeSlice = subTimeTickRemaining;
						subTimeTickRemaining = subTimeTickRemaining * (1.f - hit.Time);

						if (IsValidLandingSpot(GetUpdatedNode().GetPosition(), hit))
						{
							remainingTime += subTimeTickRemaining;
							ProcessLanded(hit, remainingTime, iterations);
							return;
						}

						HandleImpact(hit, lastMoveTimeSlice, delta);

						// If we've changed physics mode, abort.
						if (!IsFalling())
						{
							return;
						}

						// Act as if there was no air control on the last move when computing new deflection.
						if (bHasLimitedAirControl && GetGravitySpaceY(hit.Normal) > 0.001f /*VERTICAL_SLOPE_NORMAL_Z*/)
						{
							const Vector3 lastMoveNoAirControl = velocityNoAirControl * lastMoveTimeSlice;
							delta = ComputeSlideVector(lastMoveNoAirControl, 1.f, oldHitNormal);
						}

						TwoWallAdjust(delta, hit, oldHitNormal);

						// Limit air control, but allow a slide along the second wall.
						if (bHasLimitedAirControl)
						{
							constexpr bool checkLandingSpot = false; // we already checked above.
							const Vector3 airControlDeltaV = LimitAirControl(
								airControlAccel, hit, checkLandingSpot) * subTimeTickRemaining;

							// Only allow if not back in to first wall
							if (airControlDeltaV.Dot(oldHitNormal) > 0.f)
							{
								delta += (airControlDeltaV * subTimeTickRemaining);
							}
						}

						// Compute velocity after deflection (only gravity component for RootMotion)
						// Use a safe minimum time to prevent velocity explosion when subTimeTickRemaining is very small
						if (subTimeTickRemaining > 1.e-4f && !m_justTeleported)
						{
							const float safeTimeRemaining = std::max(subTimeTickRemaining, MIN_TIME_FOR_VELOCITY_COMPUTATION);
							Vector3 newVelocity = delta / safeTimeRemaining;
							
							// Clamp velocity magnitude to prevent extreme values
							const float originalSpeed = oldVelocity.GetLength();
							const float maxAllowedSpeed = std::max(originalSpeed * MAX_VELOCITY_BOOST_FACTOR, GetMaxSpeed());
							const float newSpeed = newVelocity.GetLength();
							
							if (newSpeed > maxAllowedSpeed && newSpeed > 1.e-4f)
							{
								newVelocity = newVelocity * (maxAllowedSpeed / newSpeed);
							}
							
							m_velocity = newVelocity;
						}

						// bDitch=true means that pawn is straddling two slopes, neither of which it can stand on
						bool bDitch = ((GetGravitySpaceY(oldHitImpactNormal) > 0.f) && (
								GetGravitySpaceY(hit.ImpactNormal) > 0.f) && (std::abs(GetGravitySpaceY(delta)) <=
								1.e-4f)
							&& ((hit.ImpactNormal | oldHitImpactNormal) < 0.f));
						SafeMoveNode(delta, pawnRotation, true, &hit);

						if (hit.Time == 0.f)
						{
							// if we are stuck then try to side step
							Vector3 sideDelta = ProjectToGravityFloor(oldHitNormal + hit.ImpactNormal).NormalizedCopy();
							if (sideDelta.IsNearlyZero())
							{
								sideDelta = Vector3(oldHitNormal.z, 0.0f, -oldHitNormal.x).NormalizedCopy();
							}
							SafeMoveNode(sideDelta, pawnRotation, true, &hit);
						}

						if (bDitch || IsValidLandingSpot(GetUpdatedNode().GetPosition(), hit) ||
							(hit.Time == 0.f && m_velocity.Dot(hit.Normal) <= 0.0f))
						{
							remainingTime = 0.f;
							ProcessLanded(hit, remainingTime, iterations);
							return;
						}
						/*
						if (GetPerchRadiusThreshold() > 0.f && Hit.Time == 1.f && GetGravitySpaceY(oldHitImpactNormal) >= m_walkableFloorY)
						{
							// We might be in a virtual 'ditch' within our perch radius. This is rare.
							const Vector3 PawnLocation = GetBase().GetPosition();
							const float ZMovedDist = std::abs(GetGravitySpaceY(PawnLocation - OldLocation));
							const float MovedDist2D = ProjectToGravityFloor(PawnLocation - OldLocation).GetLength();
							if (ZMovedDist <= 0.2f * timeTick && MovedDist2D <= 4.f * timeTick)
							{
								Vector3 GravityRelativeVelocity = RotateWorldToGravity(Velocity);
								GravityRelativeVelocity.x += 0.25f * GetMaxSpeed() * (RandomStream.FRand() - 0.5f);
								GravityRelativeVelocity.z += 0.25f * GetMaxSpeed() * (RandomStream.FRand() - 0.5f);
								GravityRelativeVelocity.y = std::max<float>(m_jumpYVelocity * 0.25f, 1.f);
								m_velocity = RotateGravityToWorld(GravityRelativeVelocity);
								delta = m_velocity * timeTick;
								SafeMoveNode(delta, PawnRotation, true, &Hit);
							}
						}
						*/
					}
				}
			}

			const Vector3 gravityProjectedVelocity = ProjectToGravityFloor(m_velocity);
			if (gravityProjectedVelocity.GetSquaredLength() <= 1.e-4f * 10.f)
			{
				m_velocity = GetGravitySpaceComponentY(m_velocity);
			}
		}
	}

	bool UnitMovement::CanStepUp(const CollisionHitResult& hit) const
	{
		if (!hit.IsValidBlockingHit() || m_movementMode == MovementMode::Falling)
		{
			return false;
		}

		return true;
	}

	class ScopedNodeUpdate : public NonCopyable
	{
	public:
		explicit ScopedNodeUpdate(SceneNode& node)
			: m_node(node)
		{
			m_initialPosition = node.GetPosition();
			m_initialRotation = node.GetOrientation();
			m_initialScale = node.GetScale();
		}

		void RevertMove()
		{
			m_node.SetPosition(m_initialPosition);
			m_node.SetOrientation(m_initialRotation);
			m_node.SetScale(m_initialScale);
		}

	private:
		SceneNode& m_node;
		Vector3 m_initialPosition;
		Quaternion m_initialRotation;
		Vector3 m_initialScale;
	};

	bool UnitMovement::StepUp(const Vector3& gravDir, const Vector3& delta, const CollisionHitResult& inHit, StepDownResult* outStepDownResult)
	{
		if (!CanStepUp(inHit) || m_maxStepHeight <= 0.f)
		{
			MOVEMENT_LOG("StepUp: Failed - CanStepUp=" << CanStepUp(inHit) << ", maxStepHeight=" << m_maxStepHeight);
			return false;
		}

		const Vector3 oldLocation = GetUpdatedNode().GetPosition();
		const float pawnRadius = GetCapsuleRadius();
		const float pawnHalfHeight = GetCapsuleHalfHeight();

		// Don't bother stepping up if top of capsule is hitting something.
		// With feet-based positioning: top of lower hemisphere = feetY + radius
		// Top of capsule = feetY + totalHeight = feetY + 2*halfHeight
		const float initialImpactY = inHit.ImpactPoint | -gravDir;
		const float oldLocationY = oldLocation | -gravDir;
		// Check if impact is above the top of lower hemisphere (which starts at feetY + radius)
		if (initialImpactY > oldLocationY + (pawnHalfHeight * 2.0f - pawnRadius))
		{
			MOVEMENT_LOG("StepUp: Failed - impact above capsule top. impactY=" << initialImpactY << ", limit=" << (oldLocationY + pawnHalfHeight * 2.0f - pawnRadius));
			return false;
		}

		if (gravDir.IsZero())
		{
			MOVEMENT_LOG("StepUp: Failed - gravDir is zero");
			return false;
		}

		float stepTravelUpHeight = m_maxStepHeight;
		float stepTravelDownHeight = stepTravelUpHeight;
		const float stepSideY = -1.f * inHit.ImpactNormal.Dot(gravDir);
		// With feet-based positioning, the floor base IS the feet position (oldLocationY)
		float initialFloorBaseY = oldLocationY;
		float floorPointY = initialFloorBaseY;

		if (IsMovingOnGround() && m_currentFloor.IsWalkableFloor())
		{
			// Since we float a variable amount off the floor, we need to enforce max step height off the actual point of impact with the floor.
			const float floorDist = std::max(0.f, m_currentFloor.GetDistanceToFloor());
			initialFloorBaseY -= floorDist;
			stepTravelUpHeight = std::max(stepTravelUpHeight - floorDist, 0.f);
			stepTravelDownHeight = (m_maxStepHeight + MAX_FLOOR_DIST * 2.f);

			MOVEMENT_LOG("StepUp: floorDist=" << floorDist << ", stepTravelUpHeight=" << stepTravelUpHeight);

			const bool bHitVerticalFace = !IsWithinEdgeTolerance(inHit.Location, inHit.ImpactPoint, pawnRadius);
			if (!m_currentFloor.bLineTrace && !bHitVerticalFace)
			{
				floorPointY = m_currentFloor.HitResult.ImpactPoint | -gravDir;
			}
			else
			{
				// Base floor point is the base of the capsule moved down by how far we are hovering over the surface we are hitting.
				floorPointY -= m_currentFloor.FloorDistance;
			}
		}

		// Don't step up if the impact is below us, accounting for distance from floor.
		if (initialImpactY <= initialFloorBaseY)
		{
			MOVEMENT_LOG("StepUp: Failed - impact below floor. impactY=" << initialImpactY << ", floorBaseY=" << initialFloorBaseY);
			return false;
		}

		// Scope our movement updates, and do not apply them until all intermediate moves are completed.
		ScopedNodeUpdate scopedStepUpMovement(GetUpdatedNode());

		// step up - treat as vertical wall
		CollisionHitResult sweepUpHit(1.f);
		const Quaternion rotation = GetUpdatedNode().GetOrientation();
		SafeMoveNode(-gravDir * stepTravelUpHeight, rotation, true, &sweepUpHit);

		if (sweepUpHit.bStartPenetrating)
		{
			MOVEMENT_LOG("StepUp: Failed - sweepUp started penetrating");
			// Undo movement
			scopedStepUpMovement.RevertMove();
			return false;
		}
		MOVEMENT_LOG("StepUp: Swept up by " << stepTravelUpHeight << ", hit=" << sweepUpHit.bBlockingHit << ", time=" << sweepUpHit.Time);

		// step fwd
		// First try with original delta, but if that fails due to hitting the step's front face,
		// we may need a slightly larger forward movement to clear the edge.
		// We use a smaller boost (half radius) to avoid excessive speed on stairs.
		Vector3 forwardDelta = delta;
		const float deltaLength = delta.GetLength();
		const float minForwardDist = pawnRadius * 0.5f;  // Use half radius as minimum to balance step-up vs speed
		bool didBoostForward = false;
		
		if (deltaLength > 1e-6f && deltaLength < minForwardDist)
		{
			// Scale up the delta to ensure minimum forward movement
			forwardDelta = delta.NormalizedCopy() * minForwardDist;
			didBoostForward = true;
			MOVEMENT_LOG("StepUp: Boosting forward delta from " << deltaLength << " to " << minForwardDist);
		}

		CollisionHitResult hit(1.f);
		SafeMoveNode(forwardDelta, rotation, true, &hit);
		MOVEMENT_LOG("StepUp: Forward move delta=(" << forwardDelta.x << "," << forwardDelta.y << "," << forwardDelta.z << "), hit=" << hit.bBlockingHit << ", time=" << hit.Time);

		// Something is still in the way at step height: the obstacle is taller than a step.
		const bool forwardBlocked = hit.bBlockingHit;
		if (forwardBlocked && didBoostForward)
		{
			// The boost exists to clear a stair edge, and there is none to clear. Sliding the
			// boosted distance along the wall instead would move the unit a fixed distance per
			// tick, regardless of the tick length: along a wall at high frame rates that is far
			// above run speed (and trips the server's speed check). MoveAlongFloor slides instead.
			MOVEMENT_LOG("StepUp: Failed - boosted forward move blocked, this is a wall");
			scopedStepUpMovement.RevertMove();
			return false;
		}

		// Check result of forward movement
		if (hit.bBlockingHit)
		{
			if (hit.bStartPenetrating)
			{
				MOVEMENT_LOG("StepUp: Failed - forward move started penetrating");
				// Undo movement
				scopedStepUpMovement.RevertMove();
				return false;
			}

			// If we hit something above us and also something ahead of us, we should notify about the upward hit as well.
			// The forward hit will be handled later (in the bSteppedOver case below).
			// In the case of hitting something above but not forward, we are not blocked from moving so we don't need the notification.
			if (sweepUpHit.bBlockingHit && hit.bBlockingHit)
			{
				HandleImpact(sweepUpHit);
			}

			// pawn ran into a wall
			HandleImpact(hit);
			if (IsFalling())
			{
				return true;
			}

			// adjust and try again
			const float forwardHitTime = hit.Time;
			const float forwardSlideAmount = SlideAlongSurface(forwardDelta, 1.f - hit.Time, hit.Normal, hit, true);

			if (IsFalling())
			{
				scopedStepUpMovement.RevertMove();
				return false;
			}

			// If both the forward hit and the deflection got us nowhere, there is no point in this step up.
			if (forwardHitTime == 0.f && forwardSlideAmount == 0.f)
			{
				MOVEMENT_LOG("StepUp: Failed - no forward progress. forwardHitTime=" << forwardHitTime << ", forwardSlideAmount=" << forwardSlideAmount);
				scopedStepUpMovement.RevertMove();
				return false;
			}
		}

		// Step down
		MOVEMENT_LOG("StepUp: About to step down by " << stepTravelDownHeight);
		SafeMoveNode(gravDir * stepTravelDownHeight, GetUpdatedNode().GetOrientation(), true, &hit);
		MOVEMENT_LOG("StepUp: Step down hit=" << hit.bBlockingHit << ", time=" << hit.Time << ", penetrating=" << hit.bStartPenetrating);

		// If step down was initially penetrating abort the step-up
		if (hit.bStartPenetrating)
		{
			MOVEMENT_LOG("StepUp: Failed - step down started penetrating");
			scopedStepUpMovement.RevertMove();
			return false;
		}

		StepDownResult stepDownResult;
		if (hit.IsValidBlockingHit())
		{
			// See if this step sequence had allowed us to travel higher than our max step height allows.
			const float deltaZ = (hit.ImpactPoint | -gravDir) - floorPointY;
			MOVEMENT_LOG("StepUp: deltaZ=" << deltaZ << ", impactPointY=" << (hit.ImpactPoint | -gravDir) << ", floorPointY=" << floorPointY);
			if (deltaZ > m_maxStepHeight)
			{
				MOVEMENT_LOG("StepUp: Failed - deltaZ > maxStepHeight (" << deltaZ << " > " << m_maxStepHeight << ")");
				scopedStepUpMovement.RevertMove();
				return false;
			}

			// Blocked at step height and back down on the floor we started from: nothing was
			// stepped onto, the move only slid along a wall. Leave that to MoveAlongFloor, which
			// slides without lifting and dropping the unit (a visible bob every other frame).
			if (forwardBlocked && deltaZ <= MAX_FLOOR_DIST)
			{
				MOVEMENT_LOG("StepUp: Failed - only slid along a wall (deltaZ=" << deltaZ << ")");
				scopedStepUpMovement.RevertMove();
				return false;
			}

			// Reject unwalkable surface normals here.
			if (!IsWalkable(hit))
			{
				MOVEMENT_LOG("StepUp: Surface not walkable, normal=(" << hit.ImpactNormal.x << "," << hit.ImpactNormal.y << "," << hit.ImpactNormal.z << ")");
				// Reject if normal opposes movement direction
				const bool bNormalTowardsMe = (delta | hit.ImpactNormal) < 0.f;
				if (bNormalTowardsMe)
				{
					MOVEMENT_LOG("StepUp: Failed - unwalkable surface normal towards me");
					scopedStepUpMovement.RevertMove();
					return false;
				}

				// Also reject if we would end up being higher than our starting location by stepping down.
				// It's fine to step down onto an unwalkable normal below us, we will just slide off. Rejecting those moves would prevent us from being able to walk off the edge.
				if ((hit.Location | -gravDir) > oldLocationY)
				{
					MOVEMENT_LOG("StepUp: Failed - unwalkable surface and ending higher than start");
					scopedStepUpMovement.RevertMove();
					return false;
				}
			}

			// Reject moves where the downward sweep hit something very close to the edge of the capsule. This maintains consistency with FindFloor as well.
			if (!IsWithinEdgeTolerance(hit.Location, hit.ImpactPoint, pawnRadius))
			{
				MOVEMENT_LOG("StepUp: Failed - not within edge tolerance");
				scopedStepUpMovement.RevertMove();
				return false;
			}

			// Don't step up onto invalid surfaces if traveling higher.
			if (deltaZ > 0.f && !CanStepUp(hit))
			{
				MOVEMENT_LOG("StepUp: Failed - deltaZ>0 but CanStepUp=false");
				scopedStepUpMovement.RevertMove();
				return false;
			}

			// See if we can validate the floor as a result of this step down. In almost all cases this should succeed, and we can avoid computing the floor outside this method.
			if (outStepDownResult != nullptr)
			{
				FindFloor(GetUpdatedNode().GetPosition(), stepDownResult.FloorResult, &hit);

				// Reject unwalkable normals if we end up higher than our initial height.
				// It's fine to walk down onto an unwalkable surface, don't reject those moves.
				if ((hit.Location | -gravDir) > oldLocationY)
				{
					// We should reject the floor result if we are trying to step up an actual step where we are not able to perch (this is rare).
					// In those cases we should instead abort the step-up and try to slide along the stair.
					if (!stepDownResult.FloorResult.bValidFloor && stepSideY < 0.08f /*MAX_STEP_SIDE_Y*/)
					{
						scopedStepUpMovement.RevertMove();
						return false;
					}
				}

				stepDownResult.bComputedFloor = true;
			}
		}

		// Copy step down result.
		if (outStepDownResult != nullptr)
		{
			*outStepDownResult = stepDownResult;
		}

		// Don't recalculate velocity based on this height adjustment, if considering vertical adjustments.
		m_justTeleported |= !m_maintainHorizontalGroundVelocity;

		// If the forward sweep was boosted to clear the stair edge, the capsule advanced farther
		// than the intended move. Remember the horizontal overshoot so HandleWalking repays it by
		// shrinking subsequent ground moves — otherwise every stair at high frame rates teleports
		// the character forward by the boost amount, which reads as a lurch and inflates the
		// average ground speed past what the server expects for the unit's run speed.
		if (didBoostForward)
		{
			const float intendedAdvance = ProjectToGravityFloor(delta).GetLength();
			const float actualAdvance = ProjectToGravityFloor(GetUpdatedNode().GetPosition() - oldLocation).GetLength();
			const float overshoot = actualAdvance - intendedAdvance;
			if (overshoot > 0.f)
			{
				m_stepUpForwardDebt = std::min(m_stepUpForwardDebt + overshoot, GetCapsuleRadius());
			}
		}

		MOVEMENT_LOG("StepUp: SUCCESS!");
		return true;
	}


	Vector3 UnitMovement::GetGravitySpaceComponentY(const Vector3& vector) const
	{
		return GetGravityDirection() * vector.Dot(GetGravityDirection());
	}

	Vector3 UnitMovement::LimitAirControl(const Vector3& fallAcceleration, const CollisionHitResult& hitResult, const bool checkForValidLandingSpot) const
	{
		Vector3 result(fallAcceleration);

		if (hitResult.IsValidBlockingHit() && GetGravitySpaceY(hitResult.Normal) > 0.001f /*VERTICAL_SLOPE_NORMAL_Y*/)
		{
			if (!checkForValidLandingSpot || !IsValidLandingSpot(hitResult.Location, hitResult))
			{
				// If acceleration is into the wall, limit contribution.
				if (fallAcceleration.Dot(hitResult.Normal) < 0.f)
				{
					// Allow movement parallel to the wall, but not into it because that may push us up.
					const Vector3 normal2D = ProjectToGravityFloor(hitResult.Normal).NormalizedCopy();
					result = Vector3::VectorPlaneProject(fallAcceleration, normal2D);
				}
			}
		}
		else if (hitResult.bStartPenetrating)
		{
			// Allow movement out of penetration.
			return (result.Dot(hitResult.Normal) > 0.f ? result : Vector3::Zero);
		}

		return result;
	}

	bool UnitMovement::ShouldCheckForValidLandingSpot(const CollisionHitResult& hit) const
	{
		// See if we hit an edge of a surface on the lower portion of the capsule.
		// In this case the normal will not equal the impact normal, and a downward sweep may find a walkable surface on top of the edge.
		if (GetGravitySpaceY(hit.Normal) > 1.e-4f && !hit.Normal.IsNearlyEqual(hit.ImpactNormal))
		{
			const Vector3 pawnLocation = GetUpdatedNode().GetPosition();
			if (IsWithinEdgeTolerance(pawnLocation, hit.ImpactPoint, GetCapsuleRadius()))
			{
				return true;
			}
		}

		return false;
	}

	void UnitMovement::ProcessLanded(const CollisionHitResult& hit, const float remainingTime, const int32 iterations)
	{
		m_movedUnit.OnLanded();

		if (IsFalling())
		{
			SetPostLandedPhysics(hit);
		}

		RunSimulation(remainingTime, iterations);
	}

	void UnitMovement::SetPostLandedPhysics(const CollisionHitResult& hit)
	{
		// Always resolve to walking on landing. Entering water is handled centrally by
		// StartSwimming() (driven by UpdateSwimState) so the Swimming flag and the MoveStartSwim
		// packet are always produced together — landing must never enter Swimming mode directly.
		SetMovementMode(MovementMode::Walking);
	}

	bool UnitMovement::IsValidLandingSpot(const Vector3& capsuleLocation, const CollisionHitResult& hit) const
	{
		if (!hit.bBlockingHit)
		{
			MOVEMENT_LOG("IsValidLandingSpot: Failed - no blocking hit");
			return false;
		}

		// Skip some checks if penetrating. Penetration will be handled by the FindFloor call (using a smaller capsule)
		if (!hit.bStartPenetrating)
		{
			// Reject unwalkable floor normals.
			if (!IsWalkable(hit))
			{
				MOVEMENT_LOG("IsValidLandingSpot: Failed - not walkable. ImpactNormal=(" << hit.ImpactNormal.x << "," << hit.ImpactNormal.y << "," << hit.ImpactNormal.z << "), walkableFloorY=" << m_walkableFloorY);
				return false;
			}

			const float pawnRadius = GetCapsuleRadius();

			// Reject hits that are above our lower hemisphere (can happen when sliding down a vertical surface).
			// With feet-based positioning, the lower hemisphere center is at feetY + radius
			const float lowerHemisphereCenterY = GetGravitySpaceY(hit.Location) + pawnRadius;
			if (GetGravitySpaceY(hit.ImpactPoint) >= lowerHemisphereCenterY)
			{
				MOVEMENT_LOG("IsValidLandingSpot: Failed - impact above lower hemisphere. impactY=" << GetGravitySpaceY(hit.ImpactPoint) << ", lowerHemisphereCenterY=" << lowerHemisphereCenterY);
				return false;
			}

			// Reject hits that are barely on the cusp of the radius of the capsule.
			// However, skip this check for walkable surfaces since:
			// 1. Terrain triangles may report impact points that are geometrically at triangle
			//    edges/vertices rather than directly below the capsule center
			// 2. A walkable slope is not a thin ledge that we could perch on
			// The edge tolerance check is specifically to prevent perching on thin ledges,
			// which will have steep (non-walkable) normals anyway.
			const float gravityNormalY = GetGravitySpaceY(hit.ImpactNormal);
			const bool isWalkableSurface = gravityNormalY >= m_walkableFloorY;
			
			if (!isWalkableSurface && !IsWithinEdgeTolerance(hit.Location, hit.ImpactPoint, pawnRadius))
			{
				const float distFromCenterSq = ProjectToGravityFloor(hit.ImpactPoint - hit.Location).GetSquaredLength();
				const float reducedRadius = std::max(SWEEP_EDGE_REJECT_DISTANCE + 1.e-4f, pawnRadius - SWEEP_EDGE_REJECT_DISTANCE);
				MOVEMENT_LOG("IsValidLandingSpot: Failed - not within edge tolerance. distFromCenter=" << std::sqrt(distFromCenterSq) << ", reducedRadius=" << reducedRadius << ", pawnRadius=" << pawnRadius);
				return false;
			}
		}
		else
		{
			// Penetrating
			if (GetGravitySpaceY(hit.Normal) < 1.e-4f)
			{
				// Normal is nearly horizontal or downward, that's a penetration adjustment next to a vertical or overhanging wall. Don't pop to the floor.
				return false;
			}
		}

		FindFloorResult floorResult;
		FindFloor(capsuleLocation, floorResult, &hit);

		if (!floorResult.IsWalkableFloor())
		{
			MOVEMENT_LOG("IsValidLandingSpot: Failed - FindFloor returned non-walkable. bLineTrace=" << floorResult.bLineTrace << ", FloorDistance=" << floorResult.FloorDistance);
			return false;
		}

		MOVEMENT_LOG("IsValidLandingSpot: SUCCESS");
		return true;
	}

	bool UnitMovement::IsWithinEdgeTolerance(const Vector3& capsuleLocation, const Vector3& testImpactPoint, const float capsuleRadius) const
	{
		const float distFromCenterSq = ProjectToGravityFloor(testImpactPoint - capsuleLocation).GetSquaredLength();
		const float reducedRadius = std::max(SWEEP_EDGE_REJECT_DISTANCE + 1.e-4f, capsuleRadius - SWEEP_EDGE_REJECT_DISTANCE);
		return distFromCenterSq < (reducedRadius * reducedRadius);
	}

	void UnitMovement::HandleFlying(float deltaTime, int32 iterations)
	{
		// TODO
		SetMovementMode(MovementMode::Falling);
	}

	Vector3 UnitMovement::NewFallVelocity(const Vector3& initialVelocity, const Vector3& gravity, const float deltaTime)
	{
		Vector3 result = initialVelocity;

		if (deltaTime > 0.f)
		{
			// Apply gravity.
			result += gravity * deltaTime;

			// Don't exceed terminal velocity.
			const float terminalLimit = std::abs(55.0f);
			if (result.GetSquaredLength() > terminalLimit * terminalLimit)
			{
				const Vector3 gravityDir = gravity.NormalizedCopy();
				if ((result | gravityDir) > terminalLimit)
				{
					result = Vector3::PointPlaneProject(result, Vector3::Zero, gravityDir) + gravityDir * terminalLimit;
				}
			}
		}

		return result;
	}

	float UnitMovement::GetGravityY() const
	{
		return -9.8f * m_gravityScale;
	}

	Vector3 UnitMovement::GetFallingLateralAcceleration(const float deltaTime) const
	{
		// No acceleration in Y
		Vector3 fallAcceleration = ProjectToGravityFloor(m_acceleration);

		// bound acceleration, falling object has minimal ability to impact acceleration
		if (fallAcceleration.GetSquaredLength() > 0.f)
		{
			fallAcceleration = GetAirControl(m_airControl, fallAcceleration);
			fallAcceleration = fallAcceleration.GetClampedToMaxSize(GetMaxAcceleration());
		}

		return fallAcceleration;
	}

	float UnitMovement::BoostAirControl(float tickAirControl) const
	{
		// Allow a burst of initial acceleration
		if (m_airControlBoostMultiplier > 0.f && ProjectToGravityFloor(m_velocity).GetSquaredLength() <
			m_airControlBoostVelocityThreshold * m_airControlBoostVelocityThreshold)
		{
			tickAirControl = std::min(1.f, m_airControlBoostMultiplier * tickAirControl);
		}

		return tickAirControl;
	}

	bool UnitMovement::SafeMoveNode(const Vector3& delta, const Quaternion& newRotation, bool bSweep,
	                                CollisionHitResult* outHit, const CollisionParams& params) const
	{
		// Set up
		const Vector3 traceStart = GetUpdatedNode().GetPosition();
		const Vector3 traceEnd = traceStart + delta;
		float DeltaSizeSq = (traceEnd - traceStart).GetSquaredLength();
		// Recalc here to account for precision loss of float addition
		const Quaternion initialRotationQuat = GetUpdatedNode().GetOrientation();

		constexpr float smallNumber = 4.f * 1.e-4f;

		// ComponentSweepMulti does nothing if moving < KINDA_SMALL_NUMBER in distance, so it's important to not try to sweep distances smaller than that. 
		const float minMovementDistSq = (bSweep ? smallNumber * smallNumber : 0.f);
		if (DeltaSizeSq <= minMovementDistSq)
		{
			// Skip if no vector or rotation.
			if (newRotation.Equals(initialRotationQuat, Radian(1.e-8f)))
			{
				// copy to optional output param
				if (outHit)
				{
					outHit->Init(traceStart, traceEnd);
				}
				return true;
			}
			DeltaSizeSq = 0.f;
		}

		// WARNING: HitResult is only partially initialized in some paths. All data is valid only if bFilledHitResult is true.
		CollisionHitResult blockingHit;
		blockingHit.bBlockingHit = false;
		blockingHit.Time = 1.f;
		bool bFilledHitResult = false;
		bool bMoved = false;
		bool bIncludesOverlapsAtEnd = false;
		bool bRotationOnly = false;

		if (!bSweep)
		{
			// not sweeping, just go directly to the new transform
			GetUpdatedNode().SetPosition(traceEnd);
			GetUpdatedNode().SetOrientation(newRotation);
			bMoved = true;
			bRotationOnly = (DeltaSizeSq == 0);
		}
		else
		{
			std::vector<CollisionHitResult> hits;

			// Perform the sweep using our SweepMultiCast implementation
			const int32 numHits = SweepMultiCast(traceStart, traceEnd, hits, params);
			const bool bHadBlockingHit = (numHits > 0 && CollisionHitResult::GetFirstBlockingHit(hits) != nullptr);

			if (!hits.empty())
			{
				const float deltaSize = std::sqrt(DeltaSizeSq);
				for (auto& hit : hits)
				{
					// Pull back slightly to prevent precision problems
					if (hit.bBlockingHit && hit.Time > 0.0f)
					{
						const float pullBack = std::max(SWEEP_EDGE_REJECT_DISTANCE, deltaSize * 0.01f);
						hit.Time = std::max(0.0f, hit.Time - (pullBack / deltaSize));
						hit.Location = hit.TraceStart + (hit.TraceEnd - hit.TraceStart) * hit.Time;
						hit.Distance = (hit.Location - hit.TraceStart).GetLength();
					}
				}

				// Find the first blocking hit
				CollisionHitResult* firstBlockingHit = CollisionHitResult::GetFirstBlockingHit(hits);
				if (firstBlockingHit)
				{
					blockingHit = *firstBlockingHit;
					bFilledHitResult = true;
				}
			}

			if (bHadBlockingHit)
			{
				// Move to the blocking hit location
				Vector3 newLocation = blockingHit.Location;
				GetUpdatedNode().SetPosition(newLocation);
				GetUpdatedNode().SetOrientation(newRotation);
				bMoved = true;
			}
			else
			{
				// No blocking hit, move to the end position
				GetUpdatedNode().SetPosition(traceEnd);
				GetUpdatedNode().SetOrientation(newRotation);
				bMoved = true;
			}
		}

		// copy to optional output param
		if (outHit)
		{
			if (bFilledHitResult)
			{
				*outHit = blockingHit;
			}
			else
			{
				outHit->Init(traceStart, traceEnd);
			}
		}

		// Return whether we moved at all.
		return bMoved;
	}

	bool UnitMovement::OverlapTest(const Vector3& position, const CollisionParams& params) const
	{
		Scene& scene = GetUpdatedNode().GetScene();
		
		// Create capsules for the sweep
		const Capsule startCapsule = CreateCapsuleAtPosition(position);

		// Create a bounding box that encompasses the entire sweep
		const AABB& sweepBounds = startCapsule.GetBounds();

		// Query the scene for potential collision candidates
		const auto query = scene.CreateAABBQuery(sweepBounds);
		if (query)
		{
			query->SetQueryMask(params.QueryMask);
			query->Execute(*query);

			const auto& queryResult = query->GetLastResult();
			for (const auto& movable : queryResult)
			{
				const ICollidable* collidable = movable->GetCollidable();
				if (!collidable || !collidable->IsCollidable())
				{
					continue;
				}

				// Perform swept collision test against this collidable
				std::vector<CollisionResult> collisionResults;

				if (collidable->TestCapsuleCollision(startCapsule, collisionResults))
				{
					return true;
				}
			}
		}

		return false;
	}

	int32 UnitMovement::SweepMultiCast(const Vector3& start, const Vector3& end,
	                                   std::vector<CollisionHitResult>& outHits, const CollisionParams& params,
	                                   const HitResultCallback* callback) const
	{
		outHits.clear();

		Scene& scene = GetUpdatedNode().GetScene();
		const Vector3 sweepVector = end - start;
		const float sweepDistance = sweepVector.GetLength();

		// Early exit for zero-distance sweeps
		if (sweepDistance < 1e-6f)
		{
			return 0;
		}

		// Create capsules for the sweep
		const Capsule startCapsule = CreateCapsuleAtPosition(start);
		const Capsule endCapsule = CreateCapsuleAtPosition(end);

		// Create a bounding box that encompasses the entire sweep
		AABB sweepBounds = startCapsule.GetBounds();
		sweepBounds.Combine(endCapsule.GetBounds());

		// Query the scene for potential collision candidates
		const auto query = scene.CreateAABBQuery(sweepBounds);
		if (query)
		{
			query->SetQueryMask(params.QueryMask);
			query->Execute(*query);

			const auto& queryResult = query->GetLastResult();
			for (const auto& movable : queryResult)
			{
				const ICollidable* collidable = movable->GetCollidable();
				if (!collidable || !collidable->IsCollidable())
				{
					continue;
				}

				// Perform swept collision test against this collidable
				std::vector<CollisionResult> collisionResults;
				if (SweepCapsuleAgainstCollidable(startCapsule, endCapsule, collidable, collisionResults))
				{
					// Convert collision results to FHitResults
					for (const auto& collisionResult : collisionResults)
					{
						CollisionHitResult hitResult = ConvertCollisionToHitResult(
							collisionResult, start, end, collisionResult.distance);

						// Apply callback if provided
						if (callback && !(*callback)(hitResult))
						{
							// Early exit requested by callback
							break;
						}

						outHits.push_back(hitResult);

						// bFindClosestOnly does not stop here: every face of a collidable is hit at the
						// same time, and the closest one is chosen among all of them below.

						if (params.MaxHits > 0 && outHits.size() >= params.MaxHits)
						{
							break;
						}
					}
				}

				// Early exit if we found enough hits
				if (params.MaxHits > 0 && outHits.size() >= params.MaxHits)
				{
					break;
				}
			}
		}

		// Sort hits by time/distance (closest first)
		std::stable_sort(outHits.begin(), outHits.end(), [](const CollisionHitResult& a, const CollisionHitResult& b)
		{
			return a.Time < b.Time;
		});
		promoteBestSimultaneousHit(outHits, sweepVector / sweepDistance, sweepDistance);

		return static_cast<int32>(outHits.size());
	}

	bool UnitMovement::SweepSingleCast(const Vector3& start, const Vector3& end, CollisionHitResult& outHit, const CollisionParams& params) const
	{
		std::vector<CollisionHitResult> hits;
		CollisionParams singleParams = params;
		singleParams.bFindClosestOnly = true;

		const int32 numHits = SweepMultiCast(start, end, hits, singleParams);

		if (numHits > 0)
		{
			// Find the first blocking hit, or just the first hit if no blocking hits
			const CollisionHitResult* blockingHit = CollisionHitResult::GetFirstBlockingHit(hits);
			outHit = blockingHit ? *blockingHit : hits[0];
			return true;
		}

		// No hits found
		outHit.Init(start, end);
		return false;
	}

	bool UnitMovement::SweepSingleCastWithRadius(const Vector3& start, const Vector3& end, const float radius, CollisionHitResult& outHit, const CollisionParams& params) const
	{
		// Similar to SweepMultiCast but uses a custom capsule radius
		Scene& scene = GetUpdatedNode().GetScene();

		const Vector3 sweepVector = end - start;
		const float sweepDistance = sweepVector.GetLength();

		// Early exit for zero-distance sweeps
		if (sweepDistance < 1e-6f)
		{
			outHit.Init(start, end);
			return false;
		}

		// Create capsules with custom radius for the sweep
		const Capsule startCapsule = CreateCapsuleAtPositionWithRadius(start, radius);
		const Capsule endCapsule = CreateCapsuleAtPositionWithRadius(end, radius);

		// Create a bounding box that encompasses the entire sweep
		AABB sweepBounds = startCapsule.GetBounds();
		sweepBounds.Combine(endCapsule.GetBounds());

		std::vector<CollisionHitResult> hits;

		// Query the scene for potential collision candidates
		const auto query = scene.CreateAABBQuery(sweepBounds);
		if (query)
		{
			query->SetQueryMask(params.QueryMask);
			query->Execute(*query);

			const auto& queryResult = query->GetLastResult();
			for (const auto& movable : queryResult)
			{
				const ICollidable* collidable = movable->GetCollidable();
				if (!collidable || !collidable->IsCollidable())
				{
					continue;
				}

				// Perform swept collision test against this collidable
				std::vector<CollisionResult> collisionResults;
				if (SweepCapsuleAgainstCollidable(startCapsule, endCapsule, collidable, collisionResults))
				{
					// Convert collision results to HitResults
					for (const auto& collisionResult : collisionResults)
					{
						CollisionHitResult hitResult = ConvertCollisionToHitResult(
							collisionResult, start, end, collisionResult.distance);
						hits.push_back(hitResult);
					}
				}
			}
		}

		if (!hits.empty())
		{
			// Sort by time and get first blocking hit
			std::stable_sort(hits.begin(), hits.end(), [](const CollisionHitResult& a, const CollisionHitResult& b)
			{
				return a.Time < b.Time;
			});
			promoteBestSimultaneousHit(hits, sweepVector / sweepDistance, sweepDistance);

			const CollisionHitResult* blockingHit = CollisionHitResult::GetFirstBlockingHit(hits);
			outHit = blockingHit ? *blockingHit : hits[0];
			return true;
		}

		outHit.Init(start, end);
		return false;
	}

	bool UnitMovement::DoJump()
	{
		if (m_movedUnit.CanJump())
		{
			const bool bFirstJump = (m_movedUnit.GetJumpCurrentCountPreJump() == 0);
			if (bFirstJump || m_dontFallBelowJumpZVelocityDuringJump)
			{
				m_velocity.y = std::max(m_velocity.y, m_jumpYVelocity);
			}

			SetMovementMode(MovementMode::Falling);
			return true;
		}

		return false;
	}

	void UnitMovement::SetWalkableFloorY(const float walkableFloorY)
	{
		m_walkableFloorY = Clamp(walkableFloorY, 0.f, 1.f);
		m_walkableFloorAngle = Radian(std::acos(m_walkableFloorY));
	}

	void UnitMovement::SetWalkableFloorAngle(const Radian& walkableFloorAngle)
	{
		m_walkableFloorAngle = Degree(Clamp(walkableFloorAngle.GetValueDegrees(), 0.f, 90.0f));
		m_walkableFloorY = std::cos(m_walkableFloorAngle.GetValueRadians());
	}

	float UnitMovement::GetCapsuleRadius() const
	{
		return m_movedUnit.GetCollider().GetRadius();
	}

	float UnitMovement::GetCapsuleHalfHeight() const
	{
		// Half-height is the distance from center to the sphere centers at top/bottom
		// This matches Unreal's convention for capsule half-height
		constexpr float lineHalfHeight = 0.65f; // From GameUnitC::UpdateCollider
		return lineHalfHeight + GetCapsuleRadius();
	}

	float UnitMovement::GetCapsuleTotalHeight() const
	{
		// Total height = line segment length + diameter of sphere caps
		constexpr float lineHalfHeight = 0.65f;
		const float radius = GetCapsuleRadius();
		return (lineHalfHeight * 2.0f) + (radius * 2.0f);
	}

	Capsule UnitMovement::CreateCapsuleAtPosition(const Vector3& position) const
	{
		// NOTE: 'position' is the BOTTOM CENTER (feet) of the capsule, not the center.
		// This differs from Unreal Engine which uses center-based positioning.
		const float radius = GetCapsuleRadius();
		constexpr float halfHeight = 0.65f; // From GameUnitC::UpdateCollider

		return {
			position + Vector3(0.0f, radius, 0.0f),
			position + Vector3(0.0f, radius + halfHeight * 2.0f, 0.0f),
			radius
		};
	}

	Capsule UnitMovement::CreateCapsuleAtPositionWithRadius(const Vector3& position, const float radius) const
	{
		// NOTE: 'position' is the BOTTOM CENTER (feet) of the capsule, not the center.
		constexpr float halfHeight = 0.65f; // From GameUnitC::UpdateCollider

		return {
			position + Vector3(0.0f, radius, 0.0f),
			position + Vector3(0.0f, radius + halfHeight * 2.0f, 0.0f),
			radius
		};
	}

	CollisionHitResult UnitMovement::ConvertCollisionToHitResult(const CollisionResult& collisionRes, const Vector3& traceStart, const Vector3& traceEnd, const float hitTime)
	{
		CollisionHitResult result;
		result.Init(traceStart, traceEnd);

		// Set hit information
		result.bBlockingHit = collisionRes.hasCollision;
		result.bStartPenetrating = collisionRes.distance == 0 && collisionRes.hasCollision;
		result.Time = hitTime;
		result.Distance = hitTime * (traceEnd - traceStart).GetLength();
		result.PenetrationDepth = collisionRes.penetrationDepth;

		if (collisionRes.hasCollision)
		{
			// Set hit location (center of capsule at hit time)
			result.Location = traceStart + (traceEnd - traceStart) * hitTime;
			
			// Set impact point to actual contact point on the surface
			// This is critical for step-up logic to correctly determine impact height
			result.ImpactPoint = collisionRes.contactPoint;

			// Normal is the direction from the contact point to the capsule, ImpactNormal the normal
			// of the face that was hit (as in Unreal). They differ whenever the capsule touches an
			// edge or vertex: resting on a ledge, the contact direction tilts towards horizontal
			// as the capsule moves outwards, while the face it stands on is still flat. Walkability
			// is judged by the face, so the two must not be conflated.
			result.Normal = collisionRes.contactNormal;
			result.ImpactNormal = faceNormalTowardsContact(collisionRes);
		}

		return result;
	}

	bool UnitMovement::SweepCapsuleAgainstCollidable(const Capsule& startCapsule, const Capsule& endCapsule, const ICollidable* collidable, std::vector<CollisionResult>& collisionResults) const
	{
		// First test starting position for penetration
		std::vector<CollisionResult> startResults;
		if (collidable->TestCapsuleCollision(startCapsule, startResults))
		{
			for (auto& result : startResults)
			{
				result.distance = 0.0f;
				// Mark as penetrating start
			}
			collisionResults = startResults;
			return true;
		}

		// Handle zero-distance case
		const Vector3 sweepDelta = endCapsule.GetPointA() - startCapsule.GetPointA();
		const float totalDist = sweepDelta.GetLength();
		if (totalDist < 0.0001f)
		{
			return collidable->TestCapsuleCollision(startCapsule, collisionResults);
		}

		const Vector3 capsuleAxis = startCapsule.GetPointB() - startCapsule.GetPointA();
		const float radius = startCapsule.GetRadius();

		std::vector<CollisionResult> testResults;
		const auto testAtTime = [&](const float t) -> bool
		{
			const Vector3 testPos = startCapsule.GetPointA() + sweepDelta * t;
			const Capsule testCapsule(testPos, testPos + capsuleAxis, radius);
			testResults.clear();
			return collidable->TestCapsuleCollision(testCapsule, testResults);
		};

		// Conservative forward stepping: sample the sweep at intervals no larger than half the
		// capsule radius so thin geometry between start and end cannot be skipped. Testing only
		// the end position would tunnel through any obstacle thinner than the sweep distance —
		// e.g. a fall at terminal velocity covers several units per sub-step and would pass
		// straight through a thin floor whose far side is free.
		const float maxStepDist = std::max(0.05f, radius * 0.5f);
		const int32 numSteps = std::min(32, std::max(1, static_cast<int32>(std::ceil(totalDist / maxStepDist))));

		float lastFreeT = 0.0f;
		float firstHitT = -1.0f;
		std::vector<CollisionResult> hitResults;
		for (int32 i = 1; i <= numSteps; ++i)
		{
			const float t = static_cast<float>(i) / static_cast<float>(numSteps);
			if (testAtTime(t))
			{
				firstHitT = t;
				hitResults = testResults;
				break;
			}
			lastFreeT = t;
		}

		if (firstHitT < 0.0f)
		{
			// No contact anywhere along the sweep.
			return false;
		}

		// Binary search between the last free sample and the first overlapping sample to find
		// the time of first contact.
		float minT = lastFreeT;
		float maxT = firstHitT;
		constexpr int32 maxIterations = 12;
		for (int32 iter = 0; iter < maxIterations; ++iter)
		{
			if ((maxT - minT) * totalDist < 0.001f)
			{
				break;
			}

			const float midT = (minT + maxT) * 0.5f;
			if (testAtTime(midT))
			{
				maxT = midT;
				hitResults = testResults;
			}
			else
			{
				minT = midT;
			}
		}

		// Report the last known free time rather than the overlapping one so the move resolves
		// to a position that does not start the next sweep in penetration (recurring start-
		// penetration is what caused jitter while sliding along walls). Keep it above zero: a
		// distance of exactly 0 is reserved for genuine start-penetration (the start was tested
		// free above), and would otherwise engage the depenetration machinery every frame while
		// simply pressing against a wall.
		const float contactT = std::max(minT, 1.0e-4f);
		for (auto& result : hitResults)
		{
			result.distance = contactT;
		}

		collisionResults = std::move(hitResults);
		return !collisionResults.empty();
	}

	float UnitMovement::GetPerchRadiusThreshold() const
	{
		// Don't allow negative values.
		return std::max(0.f, m_perchRadiusThreshold);
	}


	float UnitMovement::GetValidPerchRadius() const
	{
		const float pawnRadius = GetCapsuleRadius();
		return Clamp(pawnRadius - GetPerchRadiusThreshold(), 0.0011f, pawnRadius);
	}

	bool UnitMovement::ShouldComputePerchResult(const CollisionHitResult& inHit, const bool bCheckRadius) const
	{
		if (!inHit.IsValidBlockingHit())
		{
			return false;
		}

		// Don't try to perch if the edge radius is very small.
		if (GetPerchRadiusThreshold() <= SWEEP_EDGE_REJECT_DISTANCE)
		{
			return false;
		}

		if (bCheckRadius)
		{
			const float distFromCenterSq = ProjectToGravityFloor(inHit.ImpactPoint - inHit.Location).GetSquaredLength();
			const float standOnEdgeRadius = GetValidPerchRadius();
			if (distFromCenterSq <= standOnEdgeRadius * standOnEdgeRadius)
			{
				// Already within perch radius.
				return false;
			}
		}

		return true;
	}

	Vector3 UnitMovement::GetAirControl(float tickAirControl, const Vector3& fallAcceleration) const
	{
		if (tickAirControl != 0.f)
		{
			tickAirControl = BoostAirControl(tickAirControl);
		}

		return fallAcceleration * tickAirControl;
	}

	bool UnitMovement::ShouldLimitAirControl(const Vector3& fallAcceleration) const
	{
		return (ProjectToGravityFloor(fallAcceleration).GetSquaredLength() > 0.f);
	}

	bool UnitMovement::ComputePerchResult(const float testRadius, const CollisionHitResult& inHit, const float inMaxFloorDist, FindFloorResult& outPerchFloorResult) const
	{
		if (inMaxFloorDist <= 0.f)
		{
			return false;
		}

		const float pawnRadius = GetCapsuleRadius();
		// Sweep further than actual requested distance, because a reduced capsule radius means we could miss some hits that the normal radius would contact.
		const Vector3 capsuleLocation = inHit.Location;

		// With feet-based positioning, the impact point height above the base is simply the difference
		// (no need to add pawnHalfHeight since capsuleLocation is already at the base)
		const float inHitAboveBase = std::max<float>(
			0.f, GetGravitySpaceY(inHit.ImpactPoint - capsuleLocation));
		const float perchLineDist = std::max(0.f, inMaxFloorDist - inHitAboveBase);
		const float perchSweepDist = std::max(0.f, inMaxFloorDist);

		const float actualSweepDist = perchSweepDist + pawnRadius;
		ComputeFloorDist(capsuleLocation, perchLineDist, actualSweepDist, outPerchFloorResult, testRadius);

		if (!outPerchFloorResult.IsWalkableFloor())
		{
			return false;
		}

		if (inHitAboveBase + outPerchFloorResult.FloorDistance > inMaxFloorDist)
		{
			// Hit something past max distance
			outPerchFloorResult.bWalkableFloor = false;
			return false;
		}

		return true;
	}

	void UnitMovement::FindFloor(const Vector3& capsuleLocation, FindFloorResult& floorResult,
	                             const CollisionHitResult* downwardSweepResult) const
	{
		const float heightCheckAdjust = (IsMovingOnGround() ? MAX_FLOOR_DIST + 1.e-4f : -MAX_FLOOR_DIST);

		const float floorSweepTraceDist = std::max(MAX_FLOOR_DIST, m_maxStepHeight + heightCheckAdjust);
		const float floorLineTraceDist = floorSweepTraceDist;

		// Sweep floor
		if (floorLineTraceDist > 0.f || floorSweepTraceDist > 0.f || m_justTeleported)
		{
			ComputeFloorDist(capsuleLocation, floorLineTraceDist, floorSweepTraceDist, floorResult, GetCapsuleRadius(),
			                 downwardSweepResult);
		}

		// OutFloorResult.HitResult is now the result of the vertical floor check.
		// See if we should try to "perch" at this location.
		if (floorResult.bValidFloor && !floorResult.bLineTrace)
		{
			constexpr bool bCheckRadius = true;
			if (ShouldComputePerchResult(floorResult.HitResult, bCheckRadius))
			{
				MOVEMENT_LOG("FindFloor: Checking perch result...");
				float maxPerchFloorDist = std::max(MAX_FLOOR_DIST, m_maxStepHeight + heightCheckAdjust);
				if (IsMovingOnGround())
				{
					maxPerchFloorDist += std::max(0.f, m_perchAdditionalHeight);
				}

				FindFloorResult perchFloorResult;
				if (ComputePerchResult(GetValidPerchRadius(), floorResult.HitResult, maxPerchFloorDist, perchFloorResult))
				{
					// Don't allow the floor distance adjustment to push us up too high, or we will move beyond the perch distance and fall next time.
					constexpr float avgFloorDist = (MIN_FLOOR_DIST + MAX_FLOOR_DIST) * 0.5f;
					const float moveUpDist = (avgFloorDist - floorResult.FloorDistance);
					if (moveUpDist + perchFloorResult.FloorDistance >= maxPerchFloorDist)
					{
						floorResult.FloorDistance = avgFloorDist;
					}

					// If the regular capsule is on an unwalkable surface but the perched one would allow us to stand, override the normal to be one that is walkable.
					if (!floorResult.bWalkableFloor)
					{
						// Floor distances are used as the distance of the regular capsule to the point of collision, to make sure AdjustFloorHeight() behaves correctly.
						floorResult.SetFromLineTrace(perchFloorResult.HitResult, floorResult.FloorDistance,
						                             std::max(floorResult.FloorDistance, MIN_FLOOR_DIST), true);
					}
				}
				else
				{
					// We had no floor (or an invalid one because it was unwalkable), and couldn't perch here, so invalidate floor (which will cause us to start falling).
					// However, don't invalidate if the floor was already marked as walkable by ComputeFloorDist
					if (!floorResult.bWalkableFloor)
					{
						MOVEMENT_LOG("FindFloor: Perch failed, invalidating non-walkable floor");
						floorResult.bWalkableFloor = false;
					}
					else
					{
						MOVEMENT_LOG("FindFloor: Perch failed, but floor was already walkable - keeping it");
					}
				}
			}
		}
	}

	void UnitMovement::ComputeFloorDist(const Vector3& capsuleLocation, const float lineDistance, const float sweepDistance,
	                                    FindFloorResult& outFloorResult, const float sweepRadius,
	                                    const CollisionHitResult* downwardSweepResult) const
	{
		outFloorResult.Clear();

		const float pawnRadius = GetCapsuleRadius();
		const float pawnHalfHeight = GetCapsuleHalfHeight();

		bool skipSweep = false;
		if (downwardSweepResult != nullptr && downwardSweepResult->IsValidBlockingHit())
		{
			// Only if the supplied sweep was vertical and downward.
			const bool bIsDownward = GetGravitySpaceY(downwardSweepResult->TraceStart - downwardSweepResult->TraceEnd) > 0;
			const bool bIsVertical = ProjectToGravityFloor(downwardSweepResult->TraceStart - downwardSweepResult->TraceEnd).GetSquaredLength() <= 1.e-4f;

			if (bIsDownward && bIsVertical)
			{
				// Reject hits that are barely on the cusp of the radius of the capsule
				if (IsWithinEdgeTolerance(downwardSweepResult->Location, downwardSweepResult->ImpactPoint, pawnRadius))
				{
					// Don't try a redundant sweep, regardless of whether this sweep is usable.
					skipSweep = true;

					const bool isWalkable = IsWalkable(*downwardSweepResult);
					const float floorDist = GetGravitySpaceY(capsuleLocation - downwardSweepResult->Location);
					outFloorResult.SetFromSweep(*downwardSweepResult, floorDist, isWalkable);

					if (isWalkable)
					{
						// Use the supplied downward sweep as the floor hit result.			
						return;
					}
				}
			}
		}

		// We require the sweep distance to be >= the line distance, otherwise the HitResult can't be interpreted as the sweep result.
		if (sweepDistance < lineDistance)
		{
			ASSERT(sweepDistance >= lineDistance);
			return;
		}

		bool bBlockingHit = false;

		// Sweep test
		if (!skipSweep && sweepDistance > 0.f && sweepRadius > 0.f)
		{
			// Use a shorter height to avoid sweeps giving weird results if we start on a surface.
			// This also allows us to adjust out of penetrations.
			// With feet-based positioning, the shrinkable portion is the line segment portion (halfHeight - radius)
			constexpr float shrinkScale = 0.9f;
			const float shrinkHeight = (pawnHalfHeight - pawnRadius) * (1.f - shrinkScale);
			const float traceDist = sweepDistance + shrinkHeight;

			// Unreal shrinks the capsule around its centre, which lifts its bottom by ShrinkHeight. Our
			// sweep capsule has a fixed size and is placed by its feet, so the start is lifted instead;
			// sweeping from the feet would make every floor read ShrinkHeight too close, and the unit
			// would ride that far above the ground wherever the sweep (not the line trace) finds it.
			const Vector3 traceStart = capsuleLocation - GetGravityDirection() * shrinkHeight;

			CollisionHitResult hit(1.f);
			bBlockingHit = SweepSingleCast(traceStart, traceStart + GetGravityDirection() * traceDist, hit);

			if (bBlockingHit)
			{
				// Report the location in feet space again, like a sweep from capsuleLocation would
				// (perching measures the impact height against it).
				hit.Location += GetGravityDirection() * shrinkHeight;

				// Reduce hit distance by ShrinkHeight because we shrank the capsule for the trace.
				// We allow negative distances here, because this allows us to pull out of penetrations.
				const float maxPenetrationAdjust = std::max(MAX_FLOOR_DIST, pawnRadius);
				const float sweepResult = std::max(-maxPenetrationAdjust, hit.Time * traceDist - shrinkHeight);

				MOVEMENT_LOG("ComputeFloorDist: bBlockingHit=1, hit.Time=" << hit.Time << ", traceDist=" << traceDist 
					<< ", shrinkHeight=" << shrinkHeight << ", sweepResult=" << sweepResult
					<< ", ImpactNormal=(" << hit.ImpactNormal.x << "," << hit.ImpactNormal.y << "," << hit.ImpactNormal.z << ")"
					<< ", bStartPenetrating=" << static_cast<int32>(hit.bStartPenetrating));

				outFloorResult.SetFromSweep(hit, sweepResult, false);
				
				// Check if walkable - for penetration cases (hit.Time == 0), we still want to 
				// accept surfaces with walkable normals since we can depenetrate from them
				const bool bIsWalkableNormal = IsWalkable(hit);
				const bool bAcceptHit = hit.IsValidBlockingHit() || (hit.bStartPenetrating && bIsWalkableNormal);
				
				if (bAcceptHit && bIsWalkableNormal)
				{
					if (sweepResult <= sweepDistance)
					{
						// Hit within test distance.
						outFloorResult.bWalkableFloor = true;
						outFloorResult.bValidFloor = true;  // Also mark as valid floor
						MOVEMENT_LOG("ComputeFloorDist: Floor is WALKABLE (penetrating=" << static_cast<int32>(hit.bStartPenetrating) << ")");
						return;
					}
					MOVEMENT_LOG("ComputeFloorDist: sweepResult > sweepDistance (" << sweepResult << " > " << sweepDistance << ")");
				}
				else
				{
					MOVEMENT_LOG("ComputeFloorDist: Not walkable - IsValidBlockingHit=" << hit.IsValidBlockingHit() << ", IsWalkable=" << bIsWalkableNormal << ", bAcceptHit=" << bAcceptHit);
				}
			}
		}

		// Since we require a longer sweep than line trace, we don't want to run the line trace if the sweep missed everything.
		// We do however want to try a line trace if the sweep was stuck in penetration.
		if (!outFloorResult.bValidFloor && !outFloorResult.HitResult.bStartPenetrating)
		{
			outFloorResult.FloorDistance = sweepDistance;
			return;
		}

		// Line trace - if the sweep hit an unwalkable surface OR if we started in penetration,
		// try a line trace to find walkable floor beneath.
		// This helps when the capsule sweep hits beveled edges of geometry but there's flat floor nearby,
		// or when the character spawns slightly inside the ground.
		const bool bShouldTryLineTrace = (outFloorResult.bValidFloor && !outFloorResult.bWalkableFloor) ||
		                                  outFloorResult.HitResult.bStartPenetrating;
		if (lineDistance > 0.f && bShouldTryLineTrace)
		{
			// The sweep found an unwalkable surface or started in penetration. Try a sweep with a very small radius 
			// (like a line trace) straight down from the center of the capsule to check if there's walkable floor beneath.
			// With feet-based positioning, trace from feet position + small offset down to lineDistance.
			// For penetration cases, start the trace from higher up to get clear of the penetrating geometry.
			const float traceStartOffset = outFloorResult.HitResult.bStartPenetrating ? 
			                               (pawnHalfHeight * 0.5f) : MAX_FLOOR_DIST;
			const Vector3 traceStart = capsuleLocation - GetGravityDirection() * traceStartOffset;
			const Vector3 traceEnd = capsuleLocation + GetGravityDirection() * lineDistance;
			
			// Use a very small radius for line-like trace - this avoids hitting beveled edges
			constexpr float lineTraceRadius = 0.05f;
			
			const float traceDist = (traceEnd - traceStart).GetLength();
			
			// Perform sweep with tiny radius
			CollisionHitResult innerHit(1.f);
			const bool bInnerHit = SweepSingleCastWithRadius(traceStart, traceEnd, lineTraceRadius, innerHit);
			
			if (bInnerHit && innerHit.bBlockingHit && IsWalkable(innerHit))
			{
				// Found walkable floor with line trace - use it
				const float lineFloorDist = innerHit.Time * traceDist - traceStartOffset;
				if (lineFloorDist <= lineDistance || outFloorResult.HitResult.bStartPenetrating)
				{
					MOVEMENT_LOG("ComputeFloorDist: Line trace found walkable floor at dist=" << lineFloorDist 
						<< " (penetrating=" << static_cast<int32>(outFloorResult.HitResult.bStartPenetrating) << ")");
					
					// For penetration cases, mark the floor as valid so we can try to depenetrate
					outFloorResult.SetFromLineTrace(innerHit, outFloorResult.FloorDistance, lineFloorDist, true);
					outFloorResult.bValidFloor = true;
					return;
				}
			}
		}

		// No hits were acceptable.
		outFloorResult.bWalkableFloor = false;
	}

	bool UnitMovement::IsWalkable(const CollisionHitResult& hit) const
	{
		// Check if we have a blocking hit (including penetration cases)
		if (!hit.bBlockingHit)
		{
			return false;
		}

		// Never walk up vertical surfaces.
		const float impactNormalY = GetGravitySpaceY(hit.ImpactNormal);
		if (impactNormalY < 1.e-4f)
		{
			return false;
		}

		const float testWalkableY = m_walkableFloorY;

		// Can't walk on this surface if it is too steep.
		if (impactNormalY < testWalkableY)
		{
			return false;
		}

		return true;
	}

	void UnitMovement::AdjustFloorHeight()
	{
		if (!m_currentFloor.IsWalkableFloor())
		{
			return;
		}

		float oldFloorDist = m_currentFloor.FloorDistance;
		if (m_currentFloor.bLineTrace)
		{
			if (oldFloorDist < MIN_FLOOR_DIST && m_currentFloor.LineDist >= MIN_FLOOR_DIST)
			{
				// This would cause us to scale unwalkable walls
				return;
			}

			// Falling back to a line trace means the sweep was unwalkable (or in penetration). Use the line distance for the vertical adjustment.
			oldFloorDist = m_currentFloor.LineDist;
		}

		// Move up or down to maintain floor height.
		if (oldFloorDist < MIN_FLOOR_DIST || oldFloorDist > MAX_FLOOR_DIST)
		{
			CollisionHitResult adjustHit(1.f);
			const float initialY = GetGravitySpaceY(GetUpdatedNode().GetPosition());
			constexpr float avgFloorDist = (MIN_FLOOR_DIST + MAX_FLOOR_DIST) * 0.5f;
			const float moveDist = avgFloorDist - oldFloorDist;
			
			// If we're starting in penetration (negative floor distance indicates we're below the floor surface),
			// we need to move without sweeping to get out, as a sweep will fail immediately.
			// Check both the HitResult flag AND negative floor distance, since the line trace might have 
			// replaced the HitResult with one that doesn't have bStartPenetrating set.
			const bool bStartingInPenetration = m_currentFloor.HitResult.bStartPenetrating || oldFloorDist < 0.f;
			if (bStartingInPenetration && moveDist > 0.f)
			{
				MOVEMENT_LOG("AdjustFloorHeight: Attempting penetration escape, oldFloorDist=" << oldFloorDist << ", moveDist=" << moveDist);
				
				// We're in penetration and need to move up - try without sweep first to escape
				// Check if the destination is clear using an overlap test
				const Vector3 targetPosition = GetUpdatedNode().GetPosition() - GetGravityDirection() * moveDist;
				if (!OverlapTest(targetPosition, CollisionParams()))
				{
					// Destination is clear, teleport there
					GetUpdatedNode().SetPosition(targetPosition);
					m_currentFloor.FloorDistance = avgFloorDist;
					m_justTeleported = true;
					MOVEMENT_LOG("AdjustFloorHeight: Teleported up " << moveDist << " to escape penetration");
					return;
				}
				else
				{
					// Try smaller increments to find a valid position
					constexpr int maxSteps = 10;
					const float stepSize = moveDist / maxSteps;
					for (int i = maxSteps; i > 0; --i)
					{
						const float testDist = stepSize * i;
						const Vector3 testPosition = GetUpdatedNode().GetPosition() - GetGravityDirection() * testDist;
						if (!OverlapTest(testPosition, CollisionParams()))
						{
							GetUpdatedNode().SetPosition(testPosition);
							m_currentFloor.FloorDistance = oldFloorDist + testDist;
							m_justTeleported = true;
							MOVEMENT_LOG("AdjustFloorHeight: Teleported up " << testDist << " (partial) to escape penetration");
							return;
						}
					}
					// Could not find clear space - this is problematic, but continue with normal logic
					MOVEMENT_LOG("AdjustFloorHeight: Could not find clear space above to escape penetration");
				}
			}
			
			SafeMoveNode(-GetGravityDirection() * moveDist, GetUpdatedNode().GetOrientation(), true, &adjustHit);

			// Check if we actually moved - bStartPenetrating means sweep failed at start
			if (adjustHit.bStartPenetrating)
			{
				// Sweep started in penetration and couldn't move - don't update floor distance
				MOVEMENT_LOG("AdjustFloorHeight: Sweep failed due to penetration, no movement");
				return;
			}

			if (!adjustHit.IsValidBlockingHit())
			{
				m_currentFloor.FloorDistance += moveDist;
			}
			else if (moveDist > 0.f)
			{
				const float currentY = GetGravitySpaceY(GetUpdatedNode().GetPosition());
				m_currentFloor.FloorDistance += currentY - initialY;
			}
			else
			{
				m_currentFloor.FloorDistance = GetGravitySpaceY(GetUpdatedNode().GetPosition() - adjustHit.Location);
				if (IsWalkable(adjustHit))
				{
					m_currentFloor.SetFromSweep(adjustHit, m_currentFloor.FloorDistance, true);
				}
			}

			// Don't recalculate velocity based on this height adjustment, if considering vertical adjustments.
			// Also avoid it if we moved out of penetration
			m_justTeleported |= !m_maintainHorizontalGroundVelocity || (oldFloorDist < 0.f);
		}
	}

	bool UnitMovement::CorrectGroundHeight(const float maxCorrectionDistance, const std::optional<float> referenceHeight)
	{
		const Vector3 currentPosition = GetUpdatedNode().GetPosition();
		Scene& scene = GetUpdatedNode().GetScene();

		// The search band covers the current height and, if provided, the reference
		// (server-authoritative) height. Anchoring only at the current position fails
		// when the unit slipped below a raised floor: the floor top sits above the ray
		// start, so the search only ever finds the terrain underneath and keeps the
		// unit trapped there.
		const float bandTopY = referenceHeight ? (std::max)(currentPosition.y, *referenceHeight) : currentPosition.y;
		const float bandBottomY = referenceHeight ? (std::min)(currentPosition.y, *referenceHeight) : currentPosition.y;

		// Create a ray going straight down through the search band
		// Start slightly above the band to handle cases where we're already on or in the ground
		const Vector3 rayStart(currentPosition.x, bandTopY + 1.0f, currentPosition.z);
		const Vector3 rayEnd(currentPosition.x, bandBottomY - maxCorrectionDistance - 1.0f, currentPosition.z);
		const Ray ray(rayStart, rayEnd);

		// Query the scene for collidable objects in the sweep path
		const AABB sweepBounds(
			Vector3(
				currentPosition.x - 0.5f,
				bandBottomY - maxCorrectionDistance - 1.0f,
				currentPosition.z - 0.5f),
			Vector3(
				currentPosition.x + 0.5f,
				bandTopY + 2.0f,
				currentPosition.z + 0.5f));

		const auto query = scene.CreateAABBQuery(sweepBounds);
		if (!query)
		{
			return false;
		}

		query->SetQueryMask(0xFFFFFFFF);
		query->Execute(*query);

		const auto& queryResult = query->GetLastResult();
		
		float closestHitY = bandBottomY - maxCorrectionDistance - 1.0f;
		bool foundGround = false;

		for (const auto& movable : queryResult)
		{
			const ICollidable* collidable = movable->GetCollidable();
			if (!collidable || !collidable->IsCollidable())
			{
				continue;
			}

			// Test ray collision against this collidable
			CollisionResult result;
			if (collidable->TestRayCollision(ray, result))
			{
				if (result.hasCollision && result.contactPoint.y > closestHitY)
				{
					// Check if the surface normal indicates walkable ground (mostly pointing up)
					if (result.contactNormal.y > 0.5f)
					{
						closestHitY = result.contactPoint.y;
						foundGround = true;
					}
				}
			}
		}

		// A creature swims at the water surface instead of being snapped onto the bottom of the
		// water body it is in: the server paths it on a nav mesh baked on the ground. Players
		// are left alone - the local one runs its own swim simulation in UpdateSwimState /
		// HandleSwimming, and a remote one is placed by the height its own client reports, which
		// is also where it dives to.
		if (!m_movedUnit.IsPlayer() && UpdateRemoteSwimState(currentPosition, closestHitY, foundGround))
		{
			return true;
		}

		if (!foundGround)
		{
			return false;
		}

		// Calculate the target position (slightly above the ground)
		constexpr float groundOffset = 0.02f;
		const float targetY = closestHitY + groundOffset;

		// Only adjust if the difference is significant
		const float heightDiff = std::abs(currentPosition.y - targetY);
		if (heightDiff < 0.01f)
		{
			return true; // Already close enough
		}

		// Apply the height correction
		Vector3 newPosition = currentPosition;
		newPosition.y = targetY;
		GetUpdatedNode().SetPosition(newPosition);

		return true;
	}

	bool UnitMovement::UpdateRemoteSwimState(const Vector3& position, const float groundY, const bool hasGround)
	{
		const auto stopSwimming = [this]()
			{
				if (m_movedUnit.GetMovementInfo().IsSwimming())
				{
					m_movedUnit.OnStopSwimming();
				}

				return false;
			};

		float surfaceY = 0.0f;
		if (!m_movedUnit.QueryWaterAt(position.x, position.z, surfaceY))
		{
			return stopSwimming();
		}

		// Above the surface (on a bridge over the water, or falling towards it): not in the
		// water at all, so the height stays with the ground below.
		if (position.y > surfaceY)
		{
			return stopSwimming();
		}

		// Water the unit can stand in is waded through on the ground rather than swum in. With
		// no ground within reach the water is deeper than the search band, so it is swum in.
		if (hasGround && (surfaceY - groundY) < SWIM_START_DEPTH)
		{
			return stopSwimming();
		}

		if (!m_movedUnit.GetMovementInfo().IsSwimming())
		{
			m_movedUnit.OnStartSwimming();
		}

		// Float at the surface: the swim animation lays the body out flat, so only the surface
		// margin of it stays submerged.
		Vector3 newPosition = position;
		newPosition.y = surfaceY - SWIM_SURFACE_MARGIN;
		GetUpdatedNode().SetPosition(newPosition);

		return true;
	}

	bool UnitMovement::SettleOnFloor()
	{
		FindFloorResult floorResult;
		FindFloor(GetUpdatedNode().GetPosition(), floorResult, nullptr);

		if (!floorResult.IsWalkableFloor())
		{
			return false;
		}

		m_currentFloor = floorResult;
		AdjustFloorHeight();

		return true;
	}

	bool UnitMovement::PlaceOnGround(const Vector3& position, const float range)
	{
		GetUpdatedNode().SetPosition(position);

		const float topY = position.y + range;
		const float bottomY = position.y - range;
		const auto query = GetUpdatedNode().GetScene().CreateAABBQuery(AABB(
			Vector3(position.x - 0.5f, bottomY, position.z - 0.5f),
			Vector3(position.x + 0.5f, topY, position.z + 0.5f)));
		if (!query)
		{
			return false;
		}

		query->SetQueryMask(0xFFFFFFFF);
		query->Execute(*query);

		std::optional<float> groundY;
		for (const auto& movable : query->GetLastResult())
		{
			const ICollidable* collidable = movable->GetCollidable();
			if (!collidable || !collidable->IsCollidable())
			{
				continue;
			}

			// A ray only tells the first surface, so go on below each one.
			constexpr int maxSurfaces = 8;
			constexpr float belowSurface = 0.05f;
			constexpr float walkableNormalY = 0.5f;
			float startY = topY;
			for (int i = 0; i < maxSurfaces && startY > bottomY; ++i)
			{
				CollisionResult hit;
				const Ray ray(Vector3(position.x, startY, position.z), Vector3(position.x, bottomY, position.z));
				if (!collidable->TestRayCollision(ray, hit) || !hit.hasCollision)
				{
					break;
				}

				const float hitY = hit.contactPoint.y;
				if (hit.contactNormal.y > walkableNormalY &&
					(!groundY || std::abs(hitY - position.y) < std::abs(*groundY - position.y)))
				{
					groundY = hitY;
				}
				startY = std::min(startY, hitY) - belowSurface;
			}
		}

		constexpr float closeBy = 0.3f;
		if (!groundY || std::abs(*groundY - position.y) > closeBy)
		{
			// On the edge of a step or a ledge the capsule stands on something its centre is not above of.
			if (SettleOnFloor() && std::abs(GetUpdatedNode().GetPosition().y - position.y) <= closeBy &&
				!OverlapTest(GetUpdatedNode().GetPosition(), CollisionParams()))
			{
				return true;
			}

			GetUpdatedNode().SetPosition(position);
			if (!groundY)
			{
				return false;
			}
		}

		// The surface is where the ray hit it, and the capsule settles on what is around that.
		constexpr float averageFloorDistance = (MIN_FLOOR_DIST + MAX_FLOOR_DIST) * 0.5f;
		const Vector3 onSurface(position.x, *groundY + averageFloorDistance, position.z);
		GetUpdatedNode().SetPosition(onSurface);
		if (!SettleOnFloor() || std::abs(GetUpdatedNode().GetPosition().y - onSurface.y) > closeBy)
		{
			GetUpdatedNode().SetPosition(onSurface);
		}

		return true;
	}

	void UnitMovement::MoveRemotePlayerTowards(const Vector3& position, const bool onGround)
	{
		Vector3 delta = position - GetUpdatedNode().GetPosition();
		if (!onGround)
		{
			RemotePlayerMoveCollide(delta);
			return;
		}

		delta.y = 0.0f;
		constexpr float longestStep = 0.3f;
		constexpr int maxSteps = 8;
		const int numSteps = std::clamp(static_cast<int>(std::ceil(delta.GetLength() / longestStep)), 1, maxSteps);
		const Vector3 step = delta / static_cast<float>(numSteps);
		for (int i = 0; i < numSteps; ++i)
		{
			// Along the slope, not into it.
			RemotePlayerMoveCollide(m_currentFloor.IsWalkableFloor()
				? ComputeGroundMovementDelta(step, m_currentFloor.HitResult, m_currentFloor.bLineTrace)
				: step);
			if (!SettleOnFloor())
			{
				PlaceOnGround(GetUpdatedNode().GetPosition(), 1.0f);
			}
		}
	}

	bool UnitMovement::CorrectIdleGroundHeight(const float deltaTime, const std::optional<float> referenceHeight)
	{
		// An idle NPC re-ran a full octree query plus ray tests every frame for a result that
		// cannot change while nothing moves - with ~25 NPCs that was a fifth of the client's
		// main thread in Debug.
		constexpr float idleGroundRecheckInterval = 0.5f;

		// Without ground the unit is where the world has not streamed in yet, which takes many frames.
		constexpr float missingGroundRecheckInterval = 0.1f;

		const float interval = m_idleGroundValid ? idleGroundRecheckInterval : missingGroundRecheckInterval;
		if (m_idleGroundChecked && GetUpdatedNode().GetPosition() == m_idleGroundPosition)
		{
			m_idleGroundRecheckTimer -= deltaTime;
			if (m_idleGroundRecheckTimer > 0.0f)
			{
				return m_idleGroundValid;
			}

			m_idleGroundRecheckTimer = interval;
		}
		else
		{
			// Spread the re-checks of units that settle in the same frame (a whole camp
			// streaming in at once) over the interval instead of spiking one frame.
			m_idleGroundRecheckTimer = interval * static_cast<float>(m_movedUnit.GetGuid() % 16) / 16.0f;
		}

		m_idleGroundValid = CorrectGroundHeight(5.0f, referenceHeight);
		m_idleGroundPosition = GetUpdatedNode().GetPosition();
		m_idleGroundChecked = true;

		return m_idleGroundValid;
	}

	SceneNode& UnitMovement::GetUpdatedNode() const
	{
		return *m_movedUnit.GetSceneNode();
	}
}
