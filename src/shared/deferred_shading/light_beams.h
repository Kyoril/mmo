// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/non_copyable.h"
#include "base/typedefs.h"
#include "graphics/constant_buffer.h"
#include "graphics/sampler_state.h"
#include "graphics/texture_array.h"
#include "math/matrix4.h"
#include "math/vector3.h"
#include "scene_graph/light_beam_parameters.h"

namespace mmo
{
	class GraphicsDevice;

	/// @brief Light falling through tree canopies: beams and cool haze in the volumetric fog, patches of light on
	///        the ground.
	/// @details Owns what the fog and the lighting shaders need for it: the gap pattern and the constants of
	///          LightBeamCommon.hlsli. Where a canopy, and nothing solid, blocks the sun is read from the fog's two
	///          coarse shadow maps (see DeferredRenderer); where in there the light comes through is decided by the
	///          pattern, not by the leaves. Real gaps are far finer than a fog cell and flicker while walking; the
	///          pattern is ours and is filtered over exactly the space a cell covers.
	class LightBeams final : public NonCopyable
	{
	public:
		/// @brief Creates the gap pattern.
		/// @remark Without texture arrays (null device) the beams stay off.
		explicit LightBeams(GraphicsDevice& device);

		~LightBeams() override = default;

	public:
		/// @brief Sets the look of the current zone.
		void SetParameters(const LightBeamParameters& parameters) { m_parameters = parameters; }

		/// @brief Gets the look of the current zone.
		[[nodiscard]] const LightBeamParameters& GetParameters() const { return m_parameters; }

		/// @brief Switches beams, patches and canopy haze on or off.
		void SetEnabled(const bool enabled) { m_enabled = enabled; }

		/// @brief Returns whether beams, patches and canopy haze are switched on.
		[[nodiscard]] bool IsEnabled() const { return m_enabled; }

		/// @brief Fills the constants for a frame in which the sun shines through canopies.
		/// @param shadowViewProj View-projection both fog shadow maps were rendered with.
		/// @param shadowMapSize Edge length of the fog shadow maps in texels.
		/// @param towardSun Unit vector toward the sun. The exact one, not the shadow maps' quantized one: beams
		///        drift with the sun instead of stepping.
		/// @param cameraPosition World position of the camera.
		/// @param range View depth in metres up to which the fog volume reaches.
		void Update(const Matrix4& shadowViewProj, uint32 shadowMapSize, const Vector3& towardSun, const Vector3& cameraPosition, float range);

		/// @brief Fills the constants for a frame without fog shadow maps: nothing is added anywhere.
		void UpdateInactive();

		/// @brief Returns whether the last update left anything to draw in the fog: beams or haze.
		/// @remark They do not depend on the zone's fog density, so the fog pass has to run for them alone.
		[[nodiscard]] bool IsVisibleInFog() const { return m_visibleInFog; }

		/// @brief Binds the constants (b4), the pattern and its sampler (s2) to a shader stage.
		/// @param stage The pixel or compute stage.
		/// @param patternSlot Texture register of the pattern.
		void Bind(ShaderType stage, uint32 patternSlot);

	private:
		GraphicsDevice& m_device;
		LightBeamParameters m_parameters;
		bool m_enabled = true;
		bool m_visibleInFog = false;

		TextureArrayPtr m_pattern;
		SamplerStatePtr m_sampler;
		ConstantBufferPtr m_buffer;
	};
}
