// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "movable_object.h"
#include "light_math.h"
#include "math/vector3.h"
#include "math/vector4.h"

namespace mmo
{
	/// @brief Enumeration of different light types.
	enum class LightType
	{
		/// @brief A point light that emits light in all directions from a single point.
		Point,

		/// @brief A directional light that emits light in a single direction.
		Directional,

		/// @brief A spot light that emits light in a cone from a single point.
		Spot
	};

	/// @brief Class that represents a light source in the scene.
	class Light : public MovableObject
	{
	public:
		/// @brief Creates a new instance of the Light class.
		/// @param type The type of the light.
		explicit Light(LightType type = LightType::Point);

		/// @brief Creates a new instance of the Light class with a name.
		/// @param name The name of the light.
		/// @param type The type of the light.
		explicit Light(const String& name, LightType type = LightType::Point);

		/// @brief Virtual destructor.
		~Light() override = default;

	protected:
		void Update() const;

	public:
		/// @brief Gets the type of the light.
		/// @return The type of the light.
		[[nodiscard]] LightType GetType() const { return m_type; }

		/// @brief Sets the type of the light.
		/// @param type The new type of the light.
		void SetType(LightType type) { m_type = type; }

		/// @brief Gets the color of the light.
		/// @return The color of the light.
		[[nodiscard]] const Vector4& GetColor() const { return m_color; }

		/// @brief Sets the color of the light.
		/// @param color The new color of the light.
		void SetColor(const Vector4& color) { m_color = color; }

		/// @brief Gets the intensity of the light.
		/// @return The intensity of the light.
		[[nodiscard]] float GetIntensity() const { return m_intensity; }

		/// @brief Sets the intensity of the light.
		/// @param intensity The new intensity of the light.
		void SetIntensity(float intensity) { m_intensity = intensity; }

		/// @brief Gets the range of the light.
		/// @return The range of the light.
		[[nodiscard]] float GetRange() const { return m_range; }

		/// @brief Sets the range of the light.
		/// @param range The new range of the light.
		void SetRange(float range) { m_range = range; }

		/// @brief Gets the full inner cone angle of the spot light, in degrees. Inside it the light is at full strength.
		[[nodiscard]] float GetInnerConeAngle() const { return m_innerConeAngle; }

		/// @brief Sets the full inner cone angle of the spot light, in degrees.
		/// @param degrees Clamped to [light_math::MinConeAngle, outer cone angle].
		void SetInnerConeAngle(float degrees);

		/// @brief Gets the full outer cone angle of the spot light, in degrees. Outside it the light has no effect.
		[[nodiscard]] float GetOuterConeAngle() const { return m_outerConeAngle; }

		/// @brief Sets the full outer cone angle of the spot light, in degrees.
		/// @param degrees Clamped to [light_math::MinConeAngle, light_math::MaxConeAngle]. Lowers the inner angle if it would exceed it.
		void SetOuterConeAngle(float degrees);

		/// @brief Gets the multiplier on this light's scattering into volumetric fog.
		[[nodiscard]] float GetFogScattering() const { return m_fogScattering; }

		/// @brief Sets the multiplier on this light's scattering into volumetric fog (0 = none).
		/// @param value Clamped to [0, light_math::MaxFogScattering].
		void SetFogScattering(float value);

		/// @brief Gets how much of the light's strength flickers like a fire (0 = steady, 1 = all of it).
		[[nodiscard]] float GetFlicker() const { return m_flicker; }

		/// @brief Sets how much of the light's strength flickers like a fire.
		/// @param value Clamped to [0, 1].
		void SetFlicker(float value);

		/// @brief Gets the intensity of the light at a moment, with its flicker applied.
		/// @remark Lights at different positions flicker out of step with each other.
		/// @param timeSeconds Any running clock. Keep it small (wrapped) so float precision holds.
		[[nodiscard]] float GetFlickeredIntensity(float timeSeconds) const;

		const Vector3& GetPosition() const { return m_position; }

		void SetPosition(const Vector3& position) { m_position = position; m_derivedTransformDirty = true; }

		void NotifyMoved() override;

		/// @brief Gets the direction of the light.
		/// @return The direction of the light.
		[[nodiscard]] Vector3 GetDirection() const;

		/// @brief Sets the direction of the light.
		/// @param direction The new direction of the light.
		void SetDirection(const Vector3& direction);

		/// @brief Gets the derived position of the light in world space.
		/// @return The derived position of the light in world space.
		[[nodiscard]] Vector3 GetDerivedPosition() const;

		// Implement MovableObject abstract methods
		[[nodiscard]] const String& GetMovableType() const override;
		[[nodiscard]] const AABB& GetBoundingBox() const override;
		[[nodiscard]] float GetBoundingRadius() const override;
		void VisitRenderables(Renderable::Visitor& visitor, bool debugRenderables = false) override;
		void PopulateRenderQueue(RenderQueue& queue) override;

		void NotifyAttachmentChanged(Node* parent, bool isTagPoint) override;

		float DeriveShadowNearClipDistance(const Camera& camera);

		float DeriveShadowFarClipDistance(const Camera& camera);

		const Vector3& GetDerivedDirection() const;

		/** Sets the maximum distance away from the camera that shadows
			by this light will be visible.
		@remarks
			Shadow techniques can be expensive, therefore it is a good idea
			to limit them to being rendered close to the camera if possible,
			and to skip the expense of rendering shadows for distance objects.
			This method allows you to set the distance at which shadows will no
			longer be rendered.
		@note
			Each shadow technique can interpret this subtely differently.
			For example, one technique may use this to eliminate casters,
			another might use it to attenuate the shadows themselves.
			You should tweak this value to suit your chosen shadow technique
			and scene setup.
		*/
		void SetShadowFarDistance(float distance);
		/** Tells the light to use the shadow far distance of the SceneManager
		*/
		void ResetShadowFarDistance();
		/** Gets the maximum distance away from the camera that shadows
			by this light will be visible.
		*/
		float GetShadowFarDistance() const;

		float GetShadowFarDistanceSquared() const;

		void SetShadowNearClipDistance(float nearClip) { m_shadowNearClipDist = nearClip; }

		float GetShadowNearClipDistance() const { return m_shadowNearClipDist; }

		void SetShadowFarClipDistance(float farClip) { m_shadowFarClipDist = farClip; }

		float GetShadowFarClipDistance() const { return m_shadowFarClipDist; }


	private:
		static const String LIGHT_TYPE_NAME;
		mutable AABB m_boundingBox;
		LightType m_type;
		Vector4 m_color { 1.0f, 1.0f, 1.0f, 1.0f };
		float m_intensity { 1.0f };
		float m_range { 10.0f };
		float m_innerConeAngle { light_math::DefaultInnerConeAngle };
		float m_outerConeAngle { light_math::DefaultOuterConeAngle };
		float m_fogScattering { 1.0f };
		float m_flicker { 0.0f };

		Vector3 m_position{ Vector3::Zero };
		Vector3 m_direction{ Vector3::UnitZ };
		mutable bool m_derivedTransformDirty{ false };

		mutable Vector3 m_derivedPosition{ Vector3::Zero };
		mutable Vector3 m_derivedDirection { Vector3::UnitZ};

		float m_shadowNearClipDist{-1.0f};
		float m_shadowFarClipDist{-1.0f};
		bool m_ownShadowFarDist{false};
		float m_shadowFarDist {0.0f};
		float m_shadowFarDistSquared {0.0f};
	};
}
