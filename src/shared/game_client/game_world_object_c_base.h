#pragma once

#include "game_object_c.h"
#include "game_world_object_c_type_base.h"
#include "interaction_sparkles.h"
#include "game/world_object_flags.h"

namespace mmo
{
	namespace proto_client
	{
		class ObjectDisplayEffect;
		class ObjectDisplayLight;
	}

	struct ObjectInfo;
	class NetClient;
	class GamePlayerC;
	class Light;
	class ParticleSystem;
	class SceneNode;
	class AnimationState;
	class MaterialInstance;

	class GameWorldObjectC : public GameObjectC
	{
	public:
		explicit GameWorldObjectC(Scene& scene, const proto_client::Project& project, NetClient& netDriver, uint32 map);
		virtual ~GameWorldObjectC() override;

		void InitializeFieldMap() override;

		void Deserialize(io::Reader& reader, bool complete) override;

		/// @brief Advances the door open/close animation, if one is playing, and lets a closed door
		/// block once the local player is out of it.
		void Update(float deltaTime) override;

		/// @copydoc GameObjectC::GetName
		const String& GetName() const override;

		virtual void NotifyObjectData(const	ObjectInfo& data);

		const ObjectInfo* GetEntry() const { return m_entry; }

		/// @brief Checks if this object can be used by the given player.
		/// @param player The player attempting to use the object.
		/// @return true if the object is usable, false otherwise.
		bool IsUsable(const GamePlayerC& player) const override;

		/// @brief Checks if this object is currently flagged as interactable for the local player.
		/// @return true if the Interactable dynamic flag is set, false otherwise.
		bool IsInteractable() const
		{
			return (Get<uint32>(object_fields::DynamicObjectFlags) & dynamic_world_object_flags::Interactable) != 0;
		}

		/// @brief Checks if the local player may use this object directly, without an open spell that
		///	fits its lock (game masters in godmode).
		/// @return true if the DirectUse dynamic flag is set, false otherwise.
		bool IsDirectlyUsable() const
		{
			return (Get<uint32>(object_fields::DynamicObjectFlags) & dynamic_world_object_flags::DirectUse) != 0;
		}

	protected:
		virtual void SetupSceneObjects();

		/// A name for a scene object of this object.
		[[nodiscard]] String MakeSceneName(const String& prefix) const;

		virtual void OnDisplayIdChanged();

		virtual void OnEntryChanged();

		/// @brief Gets the quest ID required to use this object, if any.
		/// @return Quest ID or 0 if no quest is required.
		virtual uint32 GetRequiredQuestId() const
		{
			return 0;
		}

	public:
		virtual GameWorldObjectType GetType() const { return static_cast<GameWorldObjectType>(Get<uint32>(object_fields::ObjectTypeId)); }

	protected:
		/// @brief Creates or destroys the spark particle emitter based on the interactable flag.
		/// @param active If true, creates and plays the emitter; if false, destroys it.
		void UpdateSparkEmitter(bool active);

		/// @brief Gives the object the point light of its display, or takes it away if the display has none.
		/// @param light The light of the current display, or nullptr if it gives no light.
		void UpdateDisplayLight(const proto_client::ObjectDisplayLight* light);

		/// @brief Gives the object the particle effect of its display, or takes it away if the display has none.
		/// @param effect The effect of the current display, or nullptr if it has none.
		void UpdateDisplayEffect(const proto_client::ObjectDisplayEffect* effect);

		/// @brief Applies the open or closed state of a door or chest from the State field. No-op for
		/// other objects. A door's collision is disabled the instant opening starts and re-enabled
		/// with the first update after closing starts, matching the server's edge-triggered line of
		/// sight blocking (see UpdateDoorCollision); a chest only moves its lid.
		/// @param animate true to play the Open/Close clip, false to snap to the settled pose
		/// (initial spawn, mesh swap).
		void ApplyOpenState(bool animate);

		/// @brief Turns the collision of a closed door on as soon as the local player is out of it.
		/// A door which closes on the player would otherwise hold them until it opens again. No-op
		/// unless a door is waiting to block.
		void UpdateDoorCollision();

		/// @brief Gives every sub entity whose material exposes the "Dissolve" scalar parameter its
		/// own material instance, so doors drawn as e.g. magic barriers can fade per object instead
		/// of playing an Open clip. Must run after every mesh change, which resets the materials.
		void SetupDoorDissolveMaterials();

		/// @brief Writes the current dissolve value to the door's material instances and hides the
		/// entity once it has fully dissolved.
		void ApplyDoorDissolve();

	protected:
		NetClient& m_netDriver;
		const ObjectInfo* m_entry = nullptr;
		std::unique_ptr<GameWorldObjectC_Type_Base> m_typeData;

	private:
		/// @brief The sparkle of an object that can be used, or null.
		std::unique_ptr<InteractionSparkles> m_sparkles;

		/// @brief The point light of the current display, if it has one.
		Light* m_displayLight = nullptr;
		SceneNode* m_displayLightNode = nullptr;

		/// @brief The particle effect of the current display, if it has one.
		ParticleSystem* m_displayEffect = nullptr;
		SceneNode* m_displayEffectNode = nullptr;

		/// @brief Currently advancing open/close animation state (owned by the entity), if any.
		AnimationState* m_openAnimState = nullptr;

		/// @brief True while a closed door does not block yet, see UpdateDoorCollision.
		bool m_doorCollisionPending = false;

		/// @brief Per-object instances of the door materials that expose the "Dissolve" parameter.
		std::vector<std::shared_ptr<MaterialInstance>> m_doorDissolveMaterials;

		/// @brief Current dissolve value: 0 = fully visible (closed), 1 = fully dissolved (open).
		float m_doorDissolve = 0.0f;

		/// @brief Dissolve value the door is animating towards.
		float m_doorDissolveTarget = 0.0f;
	};
}
