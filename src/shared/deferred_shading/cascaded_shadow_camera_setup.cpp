// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "cascaded_shadow_camera_setup.h"

#include "scene_graph/scene.h"
#include "scene_graph/camera.h"
#include "scene_graph/light.h"
#include "graphics/graphics_device.h"
#include "math/constants.h"

#include <algorithm>
#include <cmath>

namespace mmo
{
	CascadedShadowCameraSetup::CascadedShadowCameraSetup()
	{
		m_splitDistances.fill(0.0f);
		for (auto& cascade : m_cascades)
		{
			cascade.viewProjection = Matrix4::Identity;
			cascade.splitDistance = 0.0f;
			cascade.worldTexelSize = 0.0f;
		}
	}

	bool CascadedShadowCameraSetup::UpdateLightDirection(const Vector3& worldLightDir)
	{
		Vector3 dir = worldLightDir;
		dir.Normalize();

		if (m_config.lightStepDegrees <= 0.0f)
		{
			// Quantization disabled: track the light continuously.
			const bool changed = !m_hasQuantizedLightDir || dir != m_quantizedLightDir;
			m_quantizedLightDir = dir;
			m_hasQuantizedLightDir = true;
			return changed;
		}

		if (m_hasQuantizedLightDir)
		{
			const float cosStep = std::cos(m_config.lightStepDegrees * Pi / 180.0f);
			if (m_quantizedLightDir.Dot(dir) >= cosStep)
			{
				return false;
			}
		}

		m_quantizedLightDir = dir;
		m_hasQuantizedLightDir = true;
		return true;
	}

	void CascadedShadowCameraSetup::SetupShadowCamera(Scene& scene, Camera& camera, Light& light, Camera& shadowCamera)
	{
		// This is called for single shadow camera setup - we'll use the first cascade
		std::array<Camera*, NUM_SHADOW_CASCADES> cameras = { &shadowCamera, nullptr, nullptr, nullptr };
		SetupCascades(scene, camera, light, cameras);
	}

	void CascadedShadowCameraSetup::SetupCascades(
		Scene& scene,
		Camera& camera,
		Light& light,
		std::array<Camera*, NUM_SHADOW_CASCADES>& shadowCameras,
		uint32 updateMask)
	{
		if (light.GetType() != LightType::Directional)
		{
			return;
		}

		const float nearClip = camera.GetNearClipDistance();
		const float farClip = std::min(camera.GetFarClipDistance(), m_config.maxShadowDistance);

		// Calculate cascade split distances
		CalculateSplitDistances(nearClip, farClip);

		// Use the quantized light direction so the cascade matrices stay bit-identical between light
		// steps (see CascadedShadowConfig::lightStepDegrees). Idempotent if the renderer already fed
		// the quantizer this frame.
		UpdateLightDirection(light.GetDerivedDirection());
		const Vector3 lightDir = m_quantizedLightDir;

		// Setup each active cascade (inactive cascades are neither set up nor rendered).
		const uint32 activeCascades = m_config.GetActiveCascadeCount();
		for (uint32 i = 0; i < activeCascades; ++i)
		{
			if (!shadowCameras[i])
			{
				continue;
			}

			// The split distance is cheap and stable; refresh it for every active cascade so the
			// lighting shader's cascade selection stays correct even for cascades we skip this frame.
			m_cascades[i].splitDistance = m_splitDistances[i + 1];

			// Temporal staggering: if this cascade is not scheduled for an update this frame, leave its
			// shadow camera (and therefore its view-projection matrix) exactly as it was. The deferred
			// renderer will reuse last frame's depth map for it, and because the matrix is unchanged the
			// cached map and the matrix in the shadow buffer stay consistent.
			if ((updateMask & (1u << i)) == 0u)
			{
				continue;
			}

			Camera& shadowCam = *shadowCameras[i];

			// Get frustum corners for this cascade
			std::array<Vector3, 8> frustumCorners;
			GetFrustumCornersWorldSpace(camera, m_splitDistances[i], m_splitDistances[i + 1], frustumCorners);

			// Compute the cascade view-projection matrix
			Matrix4 viewProj;
			float worldTexelSize;
			ComputeCascadeMatrix(lightDir, frustumCorners, i, viewProj, worldTexelSize);
			m_cascades[i].viewProjection = viewProj;

			Quaternion lightRotation;
			const ShadowWindow window = GetShadowWindow(scene, frustumCorners, lightDir, lightRotation);
			m_cascades[i].worldTexelSize = PlaceShadowCamera(window, lightRotation, m_config.GetCascadeMapSize(i), shadowCam);
		}
	}

	bool CascadedShadowCameraSetup::UpdateFogShadowCamera(Scene& scene, Camera& camera, const float range, const uint16 mapSize, const bool refresh, Camera& fogShadowCamera)
	{
		// One map over the whole fog volume (near plane to range), placed exactly like a cascade so it is
		// texel-snapped and reaches as far toward the sun. Uses the light direction the cascades were set up
		// with this frame (SetupCascades runs first).
		std::array<Vector3, 8> frustumCorners;
		GetFrustumCornersWorldSpace(camera, camera.GetNearClipDistance(), range, frustumCorners);
		Quaternion lightRotation;
		const ShadowWindow needed = GetShadowWindow(scene, frustumCorners, m_quantizedLightDir, lightRotation);

		// The middle of the view is far ahead of the camera, so without a margin every turn of the camera moves
		// the window and the map would be rendered anew in every frame of it.
		if (!refresh && m_fogShadowWindow.Contains(needed))
		{
			return false;
		}

		const float margin = needed.radius * FogShadowMargin;
		m_fogShadowWindow = needed;
		m_fogShadowWindow.radius += margin;
		m_fogShadowWindow.lightwardReach += margin;
		m_fogShadowTexelSize = PlaceShadowCamera(m_fogShadowWindow, lightRotation, mapSize, fogShadowCamera);

		// Snapping moves the window by up to one texel
		m_fogShadowWindow.radius -= m_fogShadowTexelSize;
		return true;
	}

	ShadowWindow CascadedShadowCameraSetup::GetShadowWindow(Scene& scene, const std::array<Vector3, 8>& frustumCorners, const Vector3& lightDir, Quaternion& outLightRotation) const
	{
		// Calculate frustum center for camera position
		Vector3 frustumCenter(0.0f, 0.0f, 0.0f);
		for (const auto& corner : frustumCorners)
		{
			frustumCenter += corner;
		}
		frustumCenter /= 8.0f;

		// Build look-at vectors
		Vector3 up = Vector3::UnitY;
		if (std::abs(up.Dot(lightDir)) >= 0.99f)
		{
			up = Vector3::UnitZ;
		}

		Vector3 right = up.Cross(lightDir);
		right.Normalize();
		up = lightDir.Cross(right);
		up.Normalize();

		// Calculate the bounding sphere radius for the cascade
		float radius = 0.0f;
		for (const auto& corner : frustumCorners)
		{
			float distance = (corner - frustumCenter).GetLength();
			radius = std::max(radius, distance);
		}

		// Quantize the radius so the ortho window is piecewise constant. The corner math above
		// re-derives the radius from camera state every frame, and its float noise would rescale
		// the texel grid slightly each frame — a whole-map sub-texel shimmer that no position
		// snap can fix. (The previous code rounded the radius "up to the nearest texel", but
		// texelSize was itself defined as radius / (mapSize / 2), which makes that rounding an
		// exact no-op.) Half a world unit is far coarser than the noise and widens the window by
		// at most ~2.5% on the nearest cascade.
		if (m_config.stableCascades)
		{
			radius = std::ceil(radius * 2.0f) * 0.5f;
		}

		// Position the shadow camera. The near plane must lie beyond every caster whose shadow can
		// reach the cascade: anything closer to the light that falls outside gets sliced by the near
		// plane, and since the plane moves with the camera, a low sun's long tree shadows (and the
		// light shafts between them) popped in and out while walking. See GetLightwardReach.
		const float baseExtrusionDistance = scene.GetShadowDirectionalLightExtrusionDistance();
		const float extrusionDistance = std::max({ baseExtrusionDistance, radius * 2.0f + 100.0f, radius + m_config.GetLightwardReach(lightDir) });

		// The exact light-space basis the texel snap below works in. The camera orientation must
		// use this same basis: deriving it any other way (e.g. LookAt, whose roll comes from the
		// node's previous orientation) rotates the rendered texel grid out of alignment with the
		// grid we snapped to, silently defeating the stabilization.
		outLightRotation.FromAxes(right, up, lightDir);

		return ShadowWindow { outLightRotation.Inverse() * frustumCenter, radius, extrusionDistance };
	}

	float CascadedShadowCameraSetup::PlaceShadowCamera(const ShadowWindow& window, const Quaternion& lightRotation, const uint16 mapSize, Camera& shadowCam) const
	{
		shadowCam.SetCustomViewMatrix(false);
		shadowCam.SetCustomProjMatrix(false);
		shadowCam.SetProjectionType(ProjectionType::Orthographic);

		// The texel size of the map as actually rendered with this window. The position snap
		// below MUST use exactly this value: snapping to any other grid spacing (e.g. the one
		// ComputeCascadeMatrix derives from a differently-rounded radius) leaves sub-texel
		// drift whenever the camera moves.
		const float snapTexelSize = (window.radius * 2.0f) / static_cast<float>(mapSize);

		Vector3 lightSpacePos = window.center;
		lightSpacePos.z -= window.lightwardReach;

		// Snap to texel grid to prevent shadow swimming
		if (m_config.stableCascades)
		{
			lightSpacePos.x = std::floor(lightSpacePos.x / snapTexelSize) * snapTexelSize;
			lightSpacePos.y = std::floor(lightSpacePos.y / snapTexelSize) * snapTexelSize;
		}

		// Set camera parameters. Orientation comes straight from the snap basis (local +Z is the
		// render direction for the orthographic projection, exactly along the light).
		shadowCam.GetParentNode()->SetPosition(lightRotation * lightSpacePos);
		shadowCam.GetParentSceneNode()->SetOrientation(lightRotation);

		// Set orthographic projection to exactly fit the cascade
		shadowCam.SetOrthoWindow(window.radius * 2.0f, window.radius * 2.0f);
		// The far plane ends at the far side of the cascade's bounding sphere: nothing farther from the
		// light can shadow a receiver inside it. Reaching further (it used to be another full
		// extrusion distance) rasterized a long corridor of casters behind the cascade for nothing;
		// with a low sun that corridor runs flat through whole forests.
		shadowCam.SetNearClipDistance(0.1f);
		shadowCam.SetFarClipDistance(window.lightwardReach + window.radius);

		shadowCam.InvalidateView();
		shadowCam.InvalidateFrustum();

		return snapTexelSize;
	}

	void CascadedShadowCameraSetup::CalculateSplitDistances(float nearClip, float farClip)
	{
		// Check if manual splits are provided
		bool useManualSplits = false;
		for (uint32 i = 0; i < NUM_SHADOW_CASCADES; ++i)
		{
			if (m_config.cascadeSplits[i] > 0.0f)
			{
				useManualSplits = true;
				break;
			}
		}

		// Distribute the splits over exactly the active number of cascades so that reducing the
		// cascade count (a quality setting) keeps the same overall shadow distance, just with coarser
		// near-camera resolution.
		const uint32 count = m_config.GetActiveCascadeCount();

		m_splitDistances[0] = nearClip;

		if (useManualSplits)
		{
			// Use manual split distances
			for (uint32 i = 0; i < NUM_SHADOW_CASCADES; ++i)
			{
				m_splitDistances[i + 1] = m_config.cascadeSplits[i];
			}
		}
		else
		{
			// Calculate split distances using practical split scheme (mix of uniform and logarithmic)
			for (uint32 i = 1; i <= count; ++i)
			{
				const float p = static_cast<float>(i) / static_cast<float>(count);

				// Logarithmic split
				const float logSplit = nearClip * std::pow(farClip / nearClip, p);

				// Uniform split
				const float uniformSplit = nearClip + (farClip - nearClip) * p;

				// Blend between logarithmic and uniform using lambda
				m_splitDistances[i] = m_config.splitLambda * logSplit + (1.0f - m_config.splitLambda) * uniformSplit;
			}
		}

		// Ensure the last active split exactly matches the far clip, and pin any unused trailing
		// splits to the far clip as well so stale data never leaks into the shader.
		for (uint32 i = count; i <= NUM_SHADOW_CASCADES; ++i)
		{
			m_splitDistances[i] = farClip;
		}
	}

	void CascadedShadowCameraSetup::GetFrustumCornersWorldSpace(
		const Camera& camera,
		float nearDist,
		float farDist,
		std::array<Vector3, 8>& outCorners) const
	{
		const Matrix4& viewMatrix = camera.GetViewMatrix();
		const float fov = camera.GetFOVy().GetValueRadians();
		const float aspectRatio = camera.GetAspectRatio();

		const float tanHalfFOV = std::tan(fov * 0.5f);

		// Calculate near plane dimensions
		const float nearHeight = 2.0f * tanHalfFOV * nearDist;
		const float nearWidth = nearHeight * aspectRatio;

		// Calculate far plane dimensions
		const float farHeight = 2.0f * tanHalfFOV * farDist;
		const float farWidth = farHeight * aspectRatio;

		// Get camera transform
		const Vector3 camPos = camera.GetDerivedPosition();
		const Vector3 camDir = camera.GetDerivedDirection();
		const Quaternion camOrientation = camera.GetDerivedOrientation();
		const Vector3 camUp = camOrientation * Vector3::UnitY;
		const Vector3 camRight = camOrientation * Vector3::UnitX;

		// Calculate center points of near and far planes
		const Vector3 nearCenter = camPos + camDir * nearDist;
		const Vector3 farCenter = camPos + camDir * farDist;

		// Calculate frustum corners
		// Near plane corners (0-3)
		outCorners[0] = nearCenter - camUp * (nearHeight * 0.5f) - camRight * (nearWidth * 0.5f); // Bottom-left
		outCorners[1] = nearCenter - camUp * (nearHeight * 0.5f) + camRight * (nearWidth * 0.5f); // Bottom-right
		outCorners[2] = nearCenter + camUp * (nearHeight * 0.5f) + camRight * (nearWidth * 0.5f); // Top-right
		outCorners[3] = nearCenter + camUp * (nearHeight * 0.5f) - camRight * (nearWidth * 0.5f); // Top-left

		// Far plane corners (4-7)
		outCorners[4] = farCenter - camUp * (farHeight * 0.5f) - camRight * (farWidth * 0.5f); // Bottom-left
		outCorners[5] = farCenter - camUp * (farHeight * 0.5f) + camRight * (farWidth * 0.5f); // Bottom-right
		outCorners[6] = farCenter + camUp * (farHeight * 0.5f) + camRight * (farWidth * 0.5f); // Top-right
		outCorners[7] = farCenter + camUp * (farHeight * 0.5f) - camRight * (farWidth * 0.5f); // Top-left
	}

	void CascadedShadowCameraSetup::ComputeCascadeMatrix(
		const Vector3& lightDir,
		const std::array<Vector3, 8>& frustumCorners,
		uint32 cascadeIndex,
		Matrix4& outViewProj,
		float& outWorldTexelSize) const
	{
		// Calculate frustum center
		Vector3 frustumCenter(0.0f, 0.0f, 0.0f);
		for (const auto& corner : frustumCorners)
		{
			frustumCenter += corner;
		}
		frustumCenter /= 8.0f;

		// Build light-space basis vectors
		Vector3 up = Vector3::UnitY;
		if (std::abs(up.Dot(lightDir)) >= 0.99f)
		{
			up = Vector3::UnitZ;
		}

		Vector3 right = up.Cross(lightDir);
		right.Normalize();
		up = lightDir.Cross(right);
		up.Normalize();

		// Create light view matrix
		// The light looks along its direction (into the scene)
		const Vector3 lightPos = frustumCenter - lightDir * 100.0f; // Back the light up

		Matrix4 lightView = Matrix4::Identity;
		lightView[0][0] = right.x;
		lightView[1][0] = right.y;
		lightView[2][0] = right.z;
		lightView[3][0] = -right.Dot(lightPos);

		lightView[0][1] = up.x;
		lightView[1][1] = up.y;
		lightView[2][1] = up.z;
		lightView[3][1] = -up.Dot(lightPos);

		lightView[0][2] = lightDir.x;
		lightView[1][2] = lightDir.y;
		lightView[2][2] = lightDir.z;
		lightView[3][2] = -lightDir.Dot(lightPos);

		// Transform frustum corners to light space and find bounds
		float minX = std::numeric_limits<float>::max();
		float maxX = std::numeric_limits<float>::lowest();
		float minY = std::numeric_limits<float>::max();
		float maxY = std::numeric_limits<float>::lowest();
		float minZ = std::numeric_limits<float>::max();
		float maxZ = std::numeric_limits<float>::lowest();

		for (const auto& corner : frustumCorners)
		{
			Vector4 lightSpaceCorner = lightView * Vector4(corner, 1.0f);

			minX = std::min(minX, lightSpaceCorner.x);
			maxX = std::max(maxX, lightSpaceCorner.x);
			minY = std::min(minY, lightSpaceCorner.y);
			maxY = std::max(maxY, lightSpaceCorner.y);
			minZ = std::min(minZ, lightSpaceCorner.z);
			maxZ = std::max(maxZ, lightSpaceCorner.z);
		}

		// Expand Z range to capture shadow casters behind the camera
		const float zExpansion = 100.0f;
		minZ -= zExpansion;

		// Calculate world texel size for stable cascades
		const float cascadeWidth = maxX - minX;
		const float cascadeHeight = maxY - minY;
		outWorldTexelSize = std::max(cascadeWidth, cascadeHeight) / static_cast<float>(m_config.shadowMapSize);

		// Snap to texel boundaries to prevent shadow swimming
		if (m_config.stableCascades)
		{
			// Use bounding sphere approach for more stable shadows
			float radius = 0.0f;
			for (const auto& corner : frustumCorners)
			{
				float distance = (corner - frustumCenter).GetLength();
				radius = std::max(radius, distance);
			}

			// Round up to prevent clipping
			radius = std::ceil(radius);

			// Use sphere-based bounds for stability
			minX = -radius;
			maxX = radius;
			minY = -radius;
			maxY = radius;

			// Recalculate texel size with sphere bounds
			outWorldTexelSize = (radius * 2.0f) / static_cast<float>(m_config.shadowMapSize);

			// Snap bounds to texel grid
			minX = std::floor(minX / outWorldTexelSize) * outWorldTexelSize;
			maxX = std::floor(maxX / outWorldTexelSize) * outWorldTexelSize;
			minY = std::floor(minY / outWorldTexelSize) * outWorldTexelSize;
			maxY = std::floor(maxY / outWorldTexelSize) * outWorldTexelSize;
		}

		// Create orthographic projection matrix (DirectX-style, Z in [0,1])
		Matrix4 lightProj = Matrix4::Identity;

		const float width = maxX - minX;
		const float height = maxY - minY;
		const float depth = maxZ - minZ;

		lightProj[0][0] = 2.0f / width;
		lightProj[1][1] = 2.0f / height;
		lightProj[2][2] = 1.0f / depth;
		lightProj[3][0] = -(maxX + minX) / width;
		lightProj[3][1] = -(maxY + minY) / height;
		lightProj[3][2] = -minZ / depth;

		outViewProj = lightProj * lightView;
	}
}
