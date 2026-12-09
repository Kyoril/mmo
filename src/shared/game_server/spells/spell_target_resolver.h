// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "shared/proto_data/spells.pb.h"
#include "math/radian.h"
#include "math/vector3.h"

#include <memory>
#include <vector>

namespace mmo
{
	class SpellCastContext;
	class GameObjectS;
	class GameUnitS;
	class GameCreatureS;

	/// Width of a ConeEnemy effect whose miscvalueb leaves it unset, in degrees.
	constexpr float DefaultConeDegrees = 90.0f;

	/// Tests whether a position lies inside a horizontal cone. The height difference is ignored.
	/// @param origin Apex of the cone.
	/// @param facing Direction the cone opens along, in the engine's facing convention.
	/// @param halfConeRadians Half of the cone's full width.
	/// @param position Position to test.
	/// @return True if the position is inside the cone, or on its apex.
	bool IsInPlanarCone(const Vector3& origin, const Radian& facing, float halfConeRadians, const Vector3& position);

	/// Width of a LineEnemy effect whose miscvalueb leaves it unset, in yards.
	constexpr float DefaultLineWidth = 2.0f;

	/// Tests whether a position lies inside a horizontal rectangle that starts at the origin and runs
	/// along the facing. The height difference is ignored.
	/// @param origin Start of the rectangle, centered on its short edge.
	/// @param facing Direction the rectangle runs along, in the engine's facing convention.
	/// @param length Length of the rectangle in yards.
	/// @param width Full width of the rectangle in yards.
	/// @param position Position to test.
	/// @param outAlong Optional, receives the distance of the position along the facing.
	/// @return True if the position is inside the rectangle (edges included).
	bool IsInPlanarLine(const Vector3& origin, const Radian& facing, float length, float width, const Vector3& position, float* outAlong = nullptr);

	/// Picks which line candidates survive a target cap: the ones nearest to the caster along the line.
	/// @param alongDistances Distance along the line of each candidate.
	/// @param maxTargets Maximum number of picks, 0 for no limit.
	/// @return Indices into alongDistances, nearest first.
	std::vector<size_t> SelectNearestAlongLine(const std::vector<float>& alongDistances, size_t maxTargets);

	class SpellTargetResolver final
	{
	public:
		explicit SpellTargetResolver(const SpellCastContext& context);

		GameUnitS* ResolveUnitTarget() const;
		std::shared_ptr<GameUnitS> ResolveEffectUnitTarget(const proto::SpellEffect& effect) const;
		bool ResolveEffectTargets(const proto::SpellEffect& effect, std::vector<GameObjectS*>& targets) const;

	private:
		void PrepareTargetsBuffer(std::vector<GameObjectS*>& targets) const;
		bool ResolveSingleCasterTarget(std::vector<GameObjectS*>& targets) const;
		bool ResolveSingleObjectTarget(std::vector<GameObjectS*>& targets) const;
		bool ResolveSingleUnitTarget(const proto::SpellEffect& effect, std::vector<GameObjectS*>& targets) const;
		bool ResolvePartyOrNearbyTargets(const proto::SpellEffect& effect, std::vector<GameObjectS*>& targets) const;
		bool ResolveAreaEnemyTargets(const proto::SpellEffect& effect, std::vector<GameObjectS*>& targets) const;
		bool ResolveConeEnemyTargets(const proto::SpellEffect& effect, std::vector<GameObjectS*>& targets) const;
		/// Resolves effect target LineEnemy: hostile units inside a rectangle along the caster's facing
		/// (radius = length, miscvalueb = width). When maxtargets caps the result, the units nearest to the caster
		/// along the line are kept.
		bool ResolveLineEnemyTargets(const proto::SpellEffect& effect, std::vector<GameObjectS*>& targets) const;
		/// @return The caster's summoned persistent pet if it is alive, else nullptr.
		GameCreatureS* FindLivingPersistentPet() const;
		/// Resolves effect target Pet: the caster's living, summoned persistent pet.
		bool ResolvePetTarget(std::vector<GameObjectS*>& targets) const;
		bool ResolveSecondaryEnemyTargets(const proto::SpellEffect& effect, std::vector<GameObjectS*>& targets) const;
		bool CollectEnemyUnitsInRadius(const proto::SpellEffect& effect, float centerX, float centerZ, std::vector<GameObjectS*>& targets) const;
		bool CanAddUnitTarget(const std::vector<GameObjectS*>& targets, const GameUnitS& unit) const;
		bool ValidateEffectRadius(const proto::SpellEffect& effect) const;

		const SpellCastContext& m_context;
	};
}
