// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "cached_frustum_planes.h"

#include "base/typedefs.h"
#include "math/aabb.h"

#include <vector>

namespace mmo
{
	class Camera;
	class MovableObject;

	/// @brief A shadow map that is about to be drawn, see Scene::GatherShadowCasters.
	struct ShadowView
	{
		/// The camera that looks along the light.
		Camera* camera { nullptr };

		/// Casters whose world half-extent is smaller than this are left out, 0 keeps all: what is smaller than a
		/// texel of the map leaves no shadow in it.
		float minCasterWorldRadius { 0.0f };
	};

	/// @brief An object that casts a shadow into at least one of several shadow maps.
	struct ShadowCaster
	{
		MovableObject* object { nullptr };

		/// Bit n: whether the n-th shadow map sees it.
		uint32 views { 0 };

		/// @brief Whether the shadow map with the given index sees it.
		[[nodiscard]] bool IsIn(const size_t view) const { return (views & (1u << view)) != 0; }

		[[nodiscard]] bool operator==(const ShadowCaster&) const = default;
	};

	/// @brief Tells which of several shadow maps see something.
	/// @details Takes a copy of the cameras' planes, so that worker threads can ask it: cameras update theirs when
	///          they are read.
	class ShadowCasterFilter final
	{
	public:
		/// How many shadow maps can be asked for at once.
		static constexpr size_t MaxViews = 31;

		/// The bit in ShadowCaster::views of a caster whose bounds are outdated, see Test.
		static constexpr uint32 OutdatedBounds = 1u << MaxViews;

	public:
		/// @brief Takes over the shadow maps. Main thread only.
		/// @param views The shadow maps, MaxViews at most.
		explicit ShadowCasterFilter(const std::vector<ShadowView>& views);

	public:
		/// @brief The bits of all shadow maps.
		[[nodiscard]] uint32 GetAllViews() const { return (1u << m_views.size()) - 1u; }

		/// @brief Tells which shadow maps see a box.
		/// @param bounds The box in world space.
		/// @param candidates The bits of the shadow maps that are asked for.
		/// @return The bits of those of them that see the box.
		[[nodiscard]] uint32 GetViews(const AABB& bounds, uint32 candidates) const;

		/// @brief Tells which shadow maps an object is drawn into. Only reads, for worker threads.
		/// @param object The object.
		/// @param candidates The bits of the shadow maps that are asked for.
		/// @param isInCandidates Whether all of these are known to see the object's bounds.
		/// @return The bits of those of them that draw it, 0 if it casts no shadow. With OutdatedBounds the main thread
		///         has to decide, see Resolve: to bring the bounds up to date writes to the object.
		[[nodiscard]] uint32 Test(const MovableObject& object, uint32 candidates, bool isInCandidates) const;

		/// @brief Decides about the casters that Test could not decide about. Main thread only.
		/// @param casters The casters, from which those that no shadow map sees are removed.
		void Resolve(std::vector<ShadowCaster>& casters) const;

	private:
		[[nodiscard]] uint32 GetViewsForSize(const MovableObject& object, uint32 candidates) const;

	private:
		struct View
		{
			CachedFrustumPlanes planes;
			float minCasterWorldRadius;
		};

		std::vector<View> m_views;

		/// Around all shadow maps. Sorts out what only touches the prolonged planes of a map near its corners.
		AABB m_region;
	};
}
