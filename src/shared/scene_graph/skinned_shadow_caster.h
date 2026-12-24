// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/non_copyable.h"
#include "base/typedefs.h"
#include "scene_graph/renderable.h"

#include <array>
#include <memory>
#include <vector>

namespace mmo
{
	class IndexData;
	class RenderQueue;
	class SkinnedShadowGeometry;
	class SubEntity;

	/// @brief Draws the opaque parts of one figure into a shadow map together.
	/// @details A dressed figure consists of a dozen parts or more, which used to be as many draws in every
	///          shadow cascade. The entity offers its visible parts for each pass anew, so a part that is hidden,
	///          swapped or given another material needs no notification: the triangles are fetched again once the
	///          list of parts differs from the last one.
	///
	///          Main thread only.
	class SkinnedShadowCaster final : public NonCopyable
	{
	public:
		/// @brief Starts a new pass.
		/// @param geometry The joined geometry of the entity's current mesh.
		void Begin(SkinnedShadowGeometry& geometry);

		/// @brief Offers a visible part.
		/// @param subEntity The part.
		/// @param part Its index in the mesh. Parts are offered in ascending order.
		/// @return False if it has to be drawn on its own: cut-out parts need the texture, translucent and
		///         wireframe ones are no solid shadow casters, and some have no skinned geometry.
		bool Add(SubEntity& subEntity, uint16 part);

		/// @brief Queues what was added since Begin.
		void Queue(RenderQueue& renderQueue, uint8 groupId);

	private:
		/// @brief Parts that share the face culling. Everything a draw needs apart from the triangles is
		///        the same for all of them and is taken from the first one.
		class Parts final : public Renderable
		{
		public:
			void Begin();

			void Add(SubEntity& subEntity, uint16 part);

			void Queue(SkinnedShadowGeometry& geometry, RenderQueue& renderQueue, uint8 groupId);

		public:
			/// @copydoc Renderable::PrepareRenderOperation
			void PrepareRenderOperation(RenderOperation& operation) override;

			/// @copydoc Renderable::GetWorldTransform
			[[nodiscard]] const Matrix4& GetWorldTransform() const override;

			/// @copydoc Renderable::GetSquaredViewDepth
			[[nodiscard]] float GetSquaredViewDepth(const Camera& camera) const override;

			/// @copydoc Renderable::GetCastsShadows
			[[nodiscard]] bool GetCastsShadows() const override;

			/// @copydoc Renderable::GetMaterial
			[[nodiscard]] MaterialPtr GetMaterial() const override;

		private:
			SubEntity* m_first { nullptr };
			std::vector<uint16> m_parts;

			/// What m_indices was made for.
			SkinnedShadowGeometry* m_geometry { nullptr };
			std::vector<uint16> m_indexedParts;
			std::shared_ptr<IndexData> m_indices;
		};

	private:
		SkinnedShadowGeometry* m_geometry { nullptr };

		/// One-sided and two-sided parts.
		std::array<Parts, 2> m_parts;
	};
}
