#pragma once

#include "game_client/game_unit_c.h"
#include "test_scene.h"
#include "test_net_client.h"

namespace mmo
{
	namespace proto_client { class Project; }

	/// @brief Minimal GameUnitC subclass for use in headless movement tests.
	class TestGameUnit final : public GameUnitC
	{
	public:
		explicit TestGameUnit(TestScene& scene, TestNetClient& net,
			const proto_client::Project& project, uint32 map)
			: GameUnitC(scene, net, project, map)
		{
			// Initialize the field map so field accesses don't assert.
			InitializeFieldMap();
			// Allow jumping so jump impulse tests work correctly.
			GetUnitMovement()->SetJumpAllowed(true);
		}

		/// @brief Override the collider for testing (e.g. place capsule at specific position).
		void SetColliderForTest(const Capsule& c)
		{
			const_cast<Capsule&>(GetCollider()) = c;
		}

		/// @brief Report this unit as locally controlled so UnitMovement::Tick applies input.
		bool IsControlledByLocalPlayer() const override
		{
			return m_locallyControlled;
		}

		/// @brief Makes this unit a remotely simulated one (an NPC or another player's character).
		void SetLocallyControlledForTest(const bool locallyControlled)
		{
			m_locallyControlled = locallyControlled;
		}

		/// @brief Reports this unit as a player character (only players simulate swimming).
		ObjectTypeId GetTypeId() const override
		{
			return m_reportsAsPlayer ? ObjectTypeId::Player : ObjectTypeId::Unit;
		}

		/// @brief Makes this unit report itself as a player character. The field map stays a unit's.
		void SetReportsAsPlayerForTest(const bool reportsAsPlayer)
		{
			m_reportsAsPlayer = reportsAsPlayer;
		}

		/// @brief Gives this unit an identity.
		void SetGuidForTest(const uint64 guid)
		{
			m_fieldMap.SetFieldValue(object_fields::Guid, guid);
		}

		/// @brief Dresses this unit in the outfit of its model, see GameUnitC::ApplyModelItemDisplays.
		using GameUnitC::ApplyModelItemDisplays;

		/// @brief Gives this unit an entity of its scene, which it destroys at its end.
		void SetEntityForTest(Entity& entity)
		{
			m_entity = &entity;
			m_sceneNode->AttachObject(entity);
		}

	private:
		bool m_locallyControlled = true;
		bool m_reportsAsPlayer = false;
	};
}
