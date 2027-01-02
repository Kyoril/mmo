// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "graphics/material.h"
#include "base/typedefs.h"
#include "graphics/graphics_device.h"

#include <vector>

namespace mmo
{
	class Camera;
	class Scene;
	class RenderOperation;
	class IndexData;
	struct MeshInstanceData;

	/// Interface for a renderable object in a scene.
	class Renderable
	{
	public:
		class Visitor
        {
        public:
            /// Virtual destructor needed as class has virtual methods.
            virtual ~Visitor() = default;

		public:
            /// Generic visitor method. 
            /// @param rend The Renderable instance being visited
            /// @param lodIndex The LOD index to which this Renderable belongs. Some
            ///                 objects support LOD and this will tell you whether the Renderable
            ///                 you're looking at is from the top LOD (0) or otherwise
            /// @param isDebug Whether this is a debug renderable or not.
            virtual void Visit(Renderable& rend, uint16 lodIndex, bool isDebug) = 0;
        };

	public:
		virtual ~Renderable() = default;

	public:

        /// @brief Called just before the renderable is being rendered.
        /// @param scene The scene that this renderable belongs to.
        /// @param graphicsDevice The graphics device that is used for rendering.
		/// @param camera The camera that is used for rendering.
        /// @return true if the automatic rendering should proceed, false to skip rendering.
        virtual bool PreRender(Scene& scene, GraphicsDevice& graphicsDevice, Camera& camera)
		{
            return true;
		}

        /// @brief Called immediately after the renderable has been rendered.
        /// @param scene The scene that this renderable belongs to.
        /// @param graphicsDevice The graphics device that was used for rendering.
		/// @param camera The camera that was used for rendering.
        virtual void PostRender(Scene& scene, GraphicsDevice& graphicsDevice, Camera& camera)
        {
        }

        /// @brief Gets the render operation which tells the engine how this renderable should be rendered.
        /// @param operation The render operation to setup.
        virtual void PrepareRenderOperation(RenderOperation& operation) = 0;

		[[nodiscard]] virtual const Matrix4& GetWorldTransform() const = 0;

		[[nodiscard]] virtual float GetSquaredViewDepth(const Camera& camera) const = 0;
        
        /// @brief Whether this renderable casts shadows - both into the cascaded shadow maps and,
        ///        via a stencil tag written during the G-Buffer pass, into screen-space contact
        ///        shadows.
        /// @remark MUST agree with the owning MovableObject's IsCastingShadows(), which is what the
        ///         shadow-caster gather actually filters on. Implementations forward to it rather
        ///         than storing a second copy - the two silently disagreeing is exactly the bug this
        ///         default used to cause: it returned false while MovableObject defaulted to true,
        ///         so anything trusting the Renderable saw "nothing casts shadows".
        [[nodiscard]] virtual bool GetCastsShadows() const { return true; }

        /// @brief Whether this renderable stays out of the main view's depth pre-pass.
        /// @remark The G-Buffer pass still draws it (with depth writes), so this only costs the
        ///         early-Z benefit. Used for geometry whose depth-only alpha test is not guaranteed to
        ///         match its G-Buffer alpha test: any mismatch leaves depth without colour (black holes).
        [[nodiscard]] virtual bool IsExcludedFromDepthPrepass() const { return false; }

        /// @brief How much of it is to be seen in the G-Buffer pass, from 0 to 1.
        /// @remark Anything below 1 has to be drawn after the opaque geometry behind it, and must stay
        ///         out of the depth pre-pass.
        [[nodiscard]] virtual float GetOpacity() const { return 1.0f; }
        
        [[nodiscard]] virtual MaterialPtr GetMaterial() const = 0;

        /// @brief Identifies the geometry for merging this renderable with others into one instanced draw.
        /// @return Address of the shared geometry (the SubMesh), or nullptr to always draw on its own.
        ///         Renderables returning the same address must draw exactly the same vertices and indices,
        ///         need no per-object shader state besides their world transform, and must not rely on
        ///         PreRender or PostRender: neither is called for a merged draw.
        [[nodiscard]] virtual const void* GetInstancingGeometry() const { return nullptr; }

        /// @brief The renderable's part of an index buffer that it shares with others, along with the vertex buffer.
        /// @details Neighbours in the buffer are drawn in one call if they have the same material and world transform.
        /// @return The indices, or nullptr if the renderable has buffers of its own. The same rules as for
        ///         GetInstancingGeometry apply.
        [[nodiscard]] virtual const IndexData* GetJoinableIndices() const { return nullptr; }

        /// @brief Appends the instances this renderable draws in the current pass, in world space.
        /// @remark Only called if GetInstancingGeometry returns a geometry.
        virtual void AppendInstances(std::vector<MeshInstanceData>& instances) const {}

        /// @brief Sets up the geometry and material of a merged draw this renderable is the first of.
        ///        The scene fills in the instance buffer.
        /// @param operation The render operation to setup.
        virtual void PrepareInstancedRenderOperation(RenderOperation& operation) { PrepareRenderOperation(operation); }
	};
}
