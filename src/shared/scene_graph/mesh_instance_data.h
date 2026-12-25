// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "math/matrix4.h"
#include "math/vector4.h"

namespace mmo
{
	/// @brief Per-instance data for one hardware-instanced draw of a mesh.
	/// @details This structure is uploaded to the GPU as a per-instance vertex stream. Its layout is
	///          fixed by VertexDeclarationD3D11::BindInstanced, which declares a world matrix at
	///          TEXCOORD8-11 followed by a tint at TEXCOORD12, both with
	///          D3D11_INPUT_PER_INSTANCE_DATA and a step rate of one. The generated instanced vertex
	///          shader uses the matrix as the full world transform (it ignores the per-object matWorld
	///          constant entirely) and multiplies the vertex colour by the tint, so instance matrices
	///          must always be world-space.
	///
	///          Every instanced renderable in the engine shares this layout: foliage and world model
	///          batches leave the tint white, particle mesh emitters drive it from colour-over-life.
	///
	///          Instances of a mesh with a masked material can show only a share of their pixels, see
	///          instance_coverage. The tint's alpha carries it.
	struct MeshInstanceData
	{
		/// @brief World transform matrix for this instance (4x4 = 64 bytes).
		Matrix4 worldMatrix;

		/// @brief Per-instance tint (RGBA). Defaults to opaque white, which renders unchanged.
		Vector4 color { 1.0f, 1.0f, 1.0f, 1.0f };
	};

	static_assert(sizeof(MeshInstanceData) == 80, "MeshInstanceData size mismatch");

	/// @brief Which share of its pixels an instance shows, packed into the alpha of its tint.
	/// @details Shares lie outside of the range of real alpha values, so an instance without one is drawn as
	///          before. Only masked materials know them: the instanced vertex shader unpacks the share and the
	///          pixel shaders leave out the other pixels (see MaterialCompilerHlsl, which has the same numbers).
	namespace instance_coverage
	{
		/// @brief Added to the share of an instance that appears.
		constexpr float AppearingOffset = 2.0f;

		/// @brief Subtracted from the (negative) share of an instance that disappears.
		constexpr float DisappearingOffset = 1.0f;

		/// @brief Packs a share.
		/// @param coverage 0 to 1 for an instance that appears, -1 to 0 for one that disappears. Instances with the
		///        shares s and s - 1 show different pixels and together all of them. 1 = all pixels.
		[[nodiscard]] constexpr float Pack(const float coverage)
		{
			if (coverage >= 1.0f)
			{
				return 1.0f;
			}
			return coverage >= 0.0f ? AppearingOffset + coverage : coverage - DisappearingOffset;
		}
	}
}
