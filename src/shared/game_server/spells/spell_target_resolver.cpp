// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "game_server/spells/spell_target_resolver.h"

#include "game_server/spells/spell_cast_context.h"
#include "game_server/world/world_instance.h"
#include "game_server/objects/game_object_s.h"
#include "game_server/objects/game_creature_s.h"
#include "game_server/pets/pet_manager.h"
#include "game/spell.h"
#include "log/default_log_levels.h"
#include "math/math_utils.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace mmo
{
	bool IsInPlanarCone(const Vector3& origin, const Radian& facing, const float halfConeRadians, const Vector3& position)
	{
		const float dx = position.x - origin.x;
		const float dz = position.z - origin.z;
		const float distanceSq = dx * dx + dz * dz;

		// A unit standing on the caster's own spot is inside every cone.
		if (distanceSq < 0.0001f)
		{
			return true;
		}

		const Vector3 forward = FacingToDirection(facing);
		const float forwardLength = std::sqrt(forward.x * forward.x + forward.z * forward.z);
		const float cosAngle = std::clamp((dx * forward.x + dz * forward.z) / (std::sqrt(distanceSq) * forwardLength), -1.0f, 1.0f);
		return std::acos(cosAngle) <= halfConeRadians;
	}

	bool IsInPlanarLine(const Vector3& origin, const Radian& facing, const float length, const float width, const Vector3& position, float* outAlong)
	{
		const Vector3 forward = FacingToDirection(facing);
		const float forwardLength = std::sqrt(forward.x * forward.x + forward.z * forward.z);
		if (forwardLength < 0.0001f)
		{
			return false;
		}

		const float fx = forward.x / forwardLength;
		const float fz = forward.z / forwardLength;
		const float dx = position.x - origin.x;
		const float dz = position.z - origin.z;

		const float along = dx * fx + dz * fz;
		const float across = dx * -fz + dz * fx;
		if (outAlong)
		{
			*outAlong = along;
		}

		return along >= 0.0f && along <= length && std::abs(across) <= width * 0.5f;
	}

	std::vector<size_t> SelectNearestAlongLine(const std::vector<float>& alongDistances, const size_t maxTargets)
	{
		std::vector<size_t> order(alongDistances.size());
		for (size_t i = 0; i < order.size(); ++i)
		{
			order[i] = i;
		}

		std::stable_sort(order.begin(), order.end(), [&alongDistances](const size_t a, const size_t b)
		{
			return alongDistances[a] < alongDistances[b];
		});

		if (maxTargets > 0 && order.size() > maxTargets)
		{
			order.resize(maxTargets);
		}

		return order;
	}

	SpellTargetResolver::SpellTargetResolver(const SpellCastContext& context)
		: m_context(context)
	{
	}

	GameUnitS* SpellTargetResolver::ResolveUnitTarget() const
	{
		if (!m_context.GetTarget().HasUnitTarget())
		{
			return nullptr;
		}

		return m_context.FindUnitByGuid(m_context.GetTarget().GetUnitTarget());
	}

	std::shared_ptr<GameUnitS> SpellTargetResolver::ResolveEffectUnitTarget(const proto::SpellEffect& effect) const
	{
		switch (effect.targeta())
		{
		case spell_effect_targets::Caster:
		case spell_effect_targets::NearbyParty:
			// TODO: Nearby party
			return std::static_pointer_cast<GameUnitS>(m_context.GetExecutor().shared_from_this());
		case spell_effect_targets::TargetAlly:
		case spell_effect_targets::TargetEnemy:
		case spell_effect_targets::TargetAny:
			{
				GameObjectS* targetObject = m_context.FindObjectByGuid(m_context.GetTarget().GetUnitTarget());
				if (!targetObject)
				{
					return nullptr;
				}

				auto unit = std::dynamic_pointer_cast<GameUnitS>(targetObject->shared_from_this());
				if (unit)
				{
					switch (effect.targeta())
					{
					case spell_effect_targets::TargetAlly:
						if (!m_context.GetExecutor().UnitIsFriendly(*unit))
						{
							return nullptr;
						}
						break;
					case spell_effect_targets::TargetEnemy:
						if (m_context.GetExecutor().UnitIsFriendly(*unit))
						{
							return nullptr;
						}
						break;
					}
				}

				return unit;
			}
		case spell_effect_targets::Pet:
			{
				GameCreatureS* pet = FindLivingPersistentPet();
				return pet ? std::static_pointer_cast<GameUnitS>(pet->shared_from_this()) : nullptr;
			}
		default:
			return nullptr;
		}
	}

	GameCreatureS* SpellTargetResolver::FindLivingPersistentPet() const
	{
		const PetManager* pets = m_context.GetExecutor().FindPets();
		GameCreatureS* pet = pets ? pets->GetPersistentPet() : nullptr;
		return pet && pet->IsAlive() ? pet : nullptr;
	}

	bool SpellTargetResolver::ResolvePetTarget(std::vector<GameObjectS*>& targets) const
	{
		GameCreatureS* pet = FindLivingPersistentPet();
		if (!pet)
		{
			return false;
		}

		targets.push_back(pet);
		return true;
	}

	void SpellTargetResolver::PrepareTargetsBuffer(std::vector<GameObjectS*>& targets) const
	{
		targets.clear();
		if (targets.capacity() < 8)
		{
			targets.reserve(8);
		}
	}

	bool SpellTargetResolver::ResolveSingleCasterTarget(std::vector<GameObjectS*>& targets) const
	{
		targets.push_back(&m_context.GetExecutor());
		return true;
	}

	bool SpellTargetResolver::ResolveSingleObjectTarget(std::vector<GameObjectS*>& targets) const
	{
		if (!m_context.GetTarget().HasGOTarget())
		{
			return false;
		}

		GameObjectS* target = m_context.FindObjectByGuid(m_context.GetTarget().GetGOTarget());
		if (!target)
		{
			return false;
		}

		targets.push_back(target);
		return true;
	}

	bool SpellTargetResolver::ResolveSingleUnitTarget(const proto::SpellEffect& effect, std::vector<GameObjectS*>& targets) const
	{
		GameUnitS* unit = m_context.FindUnitByGuid(m_context.GetTarget().GetUnitTarget());
		if (!unit)
		{
			return false;
		}

		switch (effect.targeta())
		{
		case spell_effect_targets::TargetAlly:
			if (!m_context.GetExecutor().UnitIsFriendly(*unit))
			{
				return false;
			}
			break;
		case spell_effect_targets::TargetEnemy:
			if (m_context.GetExecutor().UnitIsFriendly(*unit))
			{
				return false;
			}
			break;
		}

		targets.push_back(unit);
		return true;
	}

	bool SpellTargetResolver::ValidateEffectRadius(const proto::SpellEffect& effect) const
	{
		if (effect.radius() > 0.0f)
		{
			return true;
		}

		ELOG("Spell " << m_context.GetSpell().id() << " (" << m_context.GetSpell().name() << ") effect has no radius >= 0 set");
		return false;
	}

	bool SpellTargetResolver::CanAddUnitTarget(const std::vector<GameObjectS*>& targets, const GameUnitS& unit) const
	{
		if (m_context.GetSpell().maxtargets() > 0 && targets.size() >= m_context.GetSpell().maxtargets())
		{
			return false;
		}

		if (!(m_context.GetSpell().attributes(0) & spell_attributes::CanTargetDead) && !unit.IsAlive())
		{
			return false;
		}

		// Area-of-effect LOS check: each candidate must be visible from the caster.
		// Skipped for the caster themselves, passive spells, and spells with IgnoreLineOfSight.
		const bool isSelf     = (&unit == &m_context.GetExecutor());
		const bool isPassive  = (m_context.GetSpell().attributes(0) & spell_attributes::Passive) != 0;
		const bool ignoresLos = m_context.GetSpell().attributes_size() >= 2 &&
		                        (m_context.GetSpell().attributes(1) & spell_attributes_b::IgnoreLineOfSight) != 0;

		if (!isSelf && !isPassive && !ignoresLos)
		{
			const WorldInstance* world = m_context.GetWorldInstance();
			if (world)
			{
				MapData* mapData = world->GetMapData();
				if (mapData && !mapData->IsInLineOfSight(m_context.GetExecutor().GetPosition(), unit.GetPosition()))
				{
					return false;
				}
			}
		}

		return true;
	}

	bool SpellTargetResolver::ResolvePartyOrNearbyTargets(const proto::SpellEffect& effect, std::vector<GameObjectS*>& targets) const
	{
		if (!ValidateEffectRadius(effect))
		{
			return false;
		}

		const bool isPartyTargetType =
			effect.targeta() == spell_effect_targets::CasterAreaParty ||
			effect.targeta() == spell_effect_targets::NearbyParty;

		if (isPartyTargetType)
		{
			if (!m_context.GetExecutor().IsPlayer() || m_context.GetExecutor().AsPlayer().GetGroupId() == 0)
			{
				targets.push_back(&m_context.GetExecutor());
				return true;
			}
		}

		auto* world = m_context.GetWorldInstance();
		if (!world)
		{
			return false;
		}

		const auto& position = m_context.GetExecutor().GetPosition();
		world->GetUnitFinder().FindUnits(Circle(position.x, position.z, effect.radius()), [this, &effect, &targets, isPartyTargetType](GameUnitS& unit)
		{
			if (!CanAddUnitTarget(targets, unit))
			{
				return true;
			}

			if (isPartyTargetType)
			{
				if (unit.IsPlayer() && unit.AsPlayer().GetGroupId() == m_context.GetExecutor().AsPlayer().GetGroupId())
				{
					targets.push_back(&unit);
				}
				return true;
			}

			if (effect.targeta() == spell_effect_targets::NearbyAlly)
			{
				if (!m_context.GetExecutor().UnitIsFriendly(unit))
				{
					return true;
				}

				targets.push_back(&unit);
				return true;
			}

			if (effect.targeta() == spell_effect_targets::NearbyEnemy)
			{
				if (m_context.GetExecutor().UnitIsFriendly(unit))
				{
					return true;
				}

				targets.push_back(&unit);
			}

			return true;
		});

		return true;
	}

	bool SpellTargetResolver::CollectEnemyUnitsInRadius(const proto::SpellEffect& effect, float centerX, float centerZ, std::vector<GameObjectS*>& targets) const
	{
		if (!ValidateEffectRadius(effect))
		{
			return false;
		}

		auto* world = m_context.GetWorldInstance();
		if (!world)
		{
			return false;
		}

		world->GetUnitFinder().FindUnits(Circle(centerX, centerZ, effect.radius()), [this, &targets](GameUnitS& unit)
		{
			if (!CanAddUnitTarget(targets, unit))
			{
				return true;
			}

			if (m_context.GetExecutor().UnitIsFriendly(unit))
			{
				return true;
			}

			targets.push_back(&unit);
			return true;
		});

		return true;
	}

	bool SpellTargetResolver::ResolveAreaEnemyTargets(const proto::SpellEffect& effect, std::vector<GameObjectS*>& targets) const
	{
		if (effect.targeta() == spell_effect_targets::TargetAreaEnemy)
		{
			GameObjectS* targetObject = m_context.FindObjectByGuid(m_context.GetTarget().GetUnitTarget());
			if (!targetObject)
			{
				return false;
			}

			const auto& position = targetObject->GetPosition();
			return CollectEnemyUnitsInRadius(effect, position.x, position.z, targets);
		}

		if (effect.targeta() == spell_effect_targets::SourceAreaEnemy)
		{
			const auto& position = m_context.GetExecutor().GetPosition();
			return CollectEnemyUnitsInRadius(effect, position.x, position.z, targets);
		}

		return false;
	}

	bool SpellTargetResolver::ResolveConeEnemyTargets(const proto::SpellEffect& effect, std::vector<GameObjectS*>& targets) const
	{
		if (!ValidateEffectRadius(effect))
		{
			return false;
		}

		auto* world = m_context.GetWorldInstance();
		if (!world)
		{
			return false;
		}

		// The cone opens along the caster's facing; miscvalueb is its full width in degrees.
		const float coneDegrees = effect.miscvalueb() > 0 ? static_cast<float>(effect.miscvalueb()) : DefaultConeDegrees;
		const float halfConeRadians = coneDegrees * 0.5f * Pi / 180.0f;
		const Radian facing = m_context.GetExecutor().GetFacing();
		const Vector3& origin = m_context.GetExecutor().GetPosition();

		world->GetUnitFinder().FindUnits(Circle(origin.x, origin.z, effect.radius()), [this, &targets, &origin, &facing, halfConeRadians](GameUnitS& unit)
		{
			if (&unit == &m_context.GetExecutor() || m_context.GetExecutor().UnitIsFriendly(unit))
			{
				return true;
			}

			if (!IsInPlanarCone(origin, facing, halfConeRadians, unit.GetPosition()))
			{
				return true;
			}

			if (!CanAddUnitTarget(targets, unit))
			{
				return true;
			}

			targets.push_back(&unit);
			return true;
		});

		return true;
	}

	bool SpellTargetResolver::ResolveLineEnemyTargets(const proto::SpellEffect& effect, std::vector<GameObjectS*>& targets) const
	{
		if (!ValidateEffectRadius(effect))
		{
			return false;
		}

		auto* world = m_context.GetWorldInstance();
		if (!world)
		{
			return false;
		}

		// The line runs along the caster's facing; radius is its length, miscvalueb its full width in yards.
		const float length = effect.radius();
		const float width = effect.miscvalueb() > 0 ? static_cast<float>(effect.miscvalueb()) : DefaultLineWidth;
		const Radian facing = m_context.GetExecutor().GetFacing();
		const Vector3& origin = m_context.GetExecutor().GetPosition();

		// The finder takes a circle; widen it so units at the far corners of the rectangle are still candidates.
		const float searchRadius = std::sqrt(length * length + width * width * 0.25f);
		// Candidates are gathered uncapped (CanAddUnitTarget still applies the dead and line of sight checks) so
		// that a target cap keeps the units nearest to the caster along the line, not whichever the finder yields first.
		std::vector<GameObjectS*> candidates;
		std::vector<float> alongDistances;
		const std::vector<GameObjectS*> noTargetsYet;
		world->GetUnitFinder().FindUnits(Circle(origin.x, origin.z, searchRadius), [this, &candidates, &alongDistances, &noTargetsYet, &origin, &facing, length, width](GameUnitS& unit)
		{
			if (&unit == &m_context.GetExecutor() || m_context.GetExecutor().UnitIsFriendly(unit))
			{
				return true;
			}

			float along = 0.0f;
			if (!IsInPlanarLine(origin, facing, length, width, unit.GetPosition(), &along))
			{
				return true;
			}

			if (!CanAddUnitTarget(noTargetsYet, unit))
			{
				return true;
			}

			candidates.push_back(&unit);
			alongDistances.push_back(along);
			return true;
		});

		const size_t maxTargets = m_context.GetSpell().maxtargets();
		const size_t room = maxTargets > targets.size() ? maxTargets - targets.size() : 0;
		if (maxTargets > 0 && room == 0)
		{
			return true;
		}

		for (const size_t index : SelectNearestAlongLine(alongDistances, maxTargets > 0 ? room : 0))
		{
			targets.push_back(candidates[index]);
		}

		return true;
	}

	bool SpellTargetResolver::ResolveSecondaryEnemyTargets(const proto::SpellEffect& effect, std::vector<GameObjectS*>& targets) const
	{
		if (!ValidateEffectRadius(effect))
		{
			return false;
		}

		// The "secondary enemy" target type is anchored on the spell's primary unit
		// target. Without a primary target there is nothing to gather neighbours
		// around, so the effect resolves to no targets.
		GameUnitS* primaryTarget = m_context.FindUnitByGuid(m_context.GetTarget().GetUnitTarget());
		if (!primaryTarget)
		{
			return false;
		}

		auto* world = m_context.GetWorldInstance();
		if (!world)
		{
			return false;
		}

		// chaintarget controls how many secondary enemies are taken. Default to a
		// single secondary target when the field is left at 0.
		const uint32 maxSecondary = effect.chaintarget() > 0 ? effect.chaintarget() : 1;

		const uint64 primaryGuid = primaryTarget->GetGuid();
		const Vector3& primaryPos = primaryTarget->GetPosition();

		// Gather every eligible enemy in range of the primary target (excluding the
		// primary target itself) together with its squared distance to the primary,
		// then sort nearest-first. Deterministic ordering guarantees that two effects
		// using this target type within the same cast pick the same unit(s).
		std::vector<std::pair<float, GameUnitS*>> candidates;
		world->GetUnitFinder().FindUnits(Circle(primaryPos.x, primaryPos.z, effect.radius()), [this, &targets, &candidates, primaryGuid, &primaryPos](GameUnitS& unit)
		{
			if (unit.GetGuid() == primaryGuid)
			{
				return true;
			}

			if (m_context.GetExecutor().UnitIsFriendly(unit))
			{
				return true;
			}

			if (!CanAddUnitTarget(targets, unit))
			{
				return true;
			}

			const Vector3& unitPos = unit.GetPosition();
			const float dx = unitPos.x - primaryPos.x;
			const float dz = unitPos.z - primaryPos.z;
			candidates.emplace_back(dx * dx + dz * dz, &unit);
			return true;
		});

		std::sort(candidates.begin(), candidates.end(),
			[](const std::pair<float, GameUnitS*>& a, const std::pair<float, GameUnitS*>& b)
			{
				return a.first < b.first;
			});

		const uint32 count = std::min<uint32>(maxSecondary, static_cast<uint32>(candidates.size()));
		for (uint32 i = 0; i < count; ++i)
		{
			targets.push_back(candidates[i].second);
		}

		return true;
	}

	bool SpellTargetResolver::ResolveEffectTargets(const proto::SpellEffect& effect, std::vector<GameObjectS*>& targets) const
	{
		PrepareTargetsBuffer(targets);

		switch (effect.targeta())
		{
		case spell_effect_targets::Caster:
			return ResolveSingleCasterTarget(targets);
		case spell_effect_targets::ObjectTarget:
			return ResolveSingleObjectTarget(targets);
		case spell_effect_targets::TargetAlly:
		case spell_effect_targets::TargetAny:
		case spell_effect_targets::TargetEnemy:
			return ResolveSingleUnitTarget(effect, targets);
		case spell_effect_targets::CasterAreaParty:
		case spell_effect_targets::NearbyParty:
		case spell_effect_targets::NearbyAlly:
		case spell_effect_targets::NearbyEnemy:
			return ResolvePartyOrNearbyTargets(effect, targets);
		case spell_effect_targets::TargetAreaEnemy:
		case spell_effect_targets::SourceAreaEnemy:
			return ResolveAreaEnemyTargets(effect, targets);
		case spell_effect_targets::TargetSecondaryEnemy:
			return ResolveSecondaryEnemyTargets(effect, targets);
		case spell_effect_targets::ConeEnemy:
			return ResolveConeEnemyTargets(effect, targets);
		case spell_effect_targets::LineEnemy:
			return ResolveLineEnemyTargets(effect, targets);
		case spell_effect_targets::Pet:
			return ResolvePetTarget(targets);
		default:
			return false;
		}
	}
}
