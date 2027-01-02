// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/non_copyable.h"
#include "base/typedefs.h"
#include "graphics/index_buffer.h"
#include "graphics/occlusion_query.h"
#include "graphics/vertex_buffer.h"
#include "math/aabb.h"
#include "math/vector3.h"

#include <array>
#include <memory>
#include <vector>

namespace mmo
{
	class Camera;
	class GraphicsDevice;

	/// @brief Objects that are left out of the view together while something else hides all of them, such as the parts
	///        of a house. See OcclusionCuller.
	class OcclusionVolume final : public NonCopyable
	{
		friend class OcclusionCuller;

	public:
		/// @brief Whether the objects were last found to be completely hidden.
		[[nodiscard]] bool IsHidden() const { return m_hidden; }

		/// @brief Adds an object that would be drawn in this frame. The volume is as large as all of them together, so
		///        objects may come, go and move as they like.
		/// @param worldBounds The object's bounds in the world.
		void Include(const AABB& worldBounds);

		/// @brief The bounds of everything included in this frame.
		[[nodiscard]] const AABB& GetBounds() const { return m_bounds; }

		/// The graphics card answers a few frames late. With this many tests under way, hidden objects are still
		/// tested in every frame and come back as soon as possible.
		static constexpr size_t MaxPendingTests = 4;

		struct PendingTest
		{
			OcclusionQueryPtr query;
			/// Answers for an older state than this one do not count any more.
			uint32 state { 0 };
			/// The frame of the OcclusionCuller in which the test was started.
			uint32 frame { 0 };
		};

		/// @brief Starts a test and returns its entry. At most MaxPendingTests can be under way.
		PendingTest& StartTest();

		/// @brief Takes the result of the oldest test that is still under way.
		/// @param visible Whether any pixel of the bounds passed the depth test.
		void FinishTest(bool visible);

	private:
		/// Draws the objects again, whatever tests under way will say.
		void Show();

		AABB m_bounds;
		bool m_included { false };
		bool m_hidden { false };
		uint32 m_framesUntilTest { 0 };
		uint32 m_state { 0 };
		std::array<PendingTest, MaxPendingTests> m_tests;
		size_t m_oldestTest { 0 };
		size_t m_pendingTests { 0 };
	};

	/// @brief Finds out which parts of the world are hidden behind others, so that they need not be drawn.
	/// @details In a town most houses stand behind other houses, but frustum culling still draws all of them, with
	///          thousands of draw calls. After the solid objects of a frame are drawn, the boxes around the volumes are
	///          tested against the depth buffer, without writing anything. A volume of which no pixel passed is left out
	///          of the following frames until its box is seen again.
	///
	///          The picture does not change: the box is larger than what it stands for and grows with the speed of the
	///          camera, so a house usually comes back before it can be seen. What just came into the view or is close to
	///          the camera always counts as visible. Shadow maps are not affected, since hidden houses still cast
	///          shadows into the view.
	class OcclusionCuller final : public NonCopyable
	{
	public:
		/// Frames between two tests of a volume that is visible.
		static constexpr uint32 VisibleTestInterval = 6;

		/// Frames between two tests of a volume that is hidden. Asking for a result costs the processor about a
		/// microsecond, and with a whole town in view several hundred houses are hidden.
		static constexpr uint32 HiddenTestInterval = 2;

		/// A camera that moves further than this from one frame to the next has jumped, for example to stay in front of a
		/// wall: what it will see is unknown.
		static constexpr float CutDistance = 2.0f;

		/// @brief Creates a volume. It takes part until the last reference to it is gone.
		[[nodiscard]] std::shared_ptr<OcclusionVolume> CreateVolume();

		/// @brief Starts a frame, before the visible objects are collected: takes the results that have arrived.
		void BeginView(const Vector3& cameraPosition);

		/// @brief Decides what is to be tested, after the visible objects are collected.
		/// @param cameraPosition The camera's position.
		/// @param maxTests Upper limit for the tests of a frame.
		/// @return The volumes to test, valid until the next call.
		const std::vector<std::shared_ptr<OcclusionVolume>>& SelectTests(const Vector3& cameraPosition, size_t maxTests);

		/// @brief Starts a test of a volume and returns its entry.
		OcclusionVolume::PendingTest& StartTest(OcclusionVolume& volume) const;

		/// @brief Tests volumes against the depth buffer that is bound. Changes shaders and depth states.
		void Test(GraphicsDevice& device, const Camera& camera);

		/// @brief Shows everything again and ignores the tests under way.
		void ShowAll();

		/// @brief By how much the boxes are enlarged on every side in this frame, in metres.
		[[nodiscard]] float GetMargin() const { return m_margin; }

		/// @brief The number of volumes left out of the last frame.
		[[nodiscard]] size_t GetHiddenCount() const { return m_hiddenCount; }

	private:
		/// Calls a function with every living volume and forgets the others.
		template <typename Function>
		void ForEachVolume(Function&& function);

		/// Writes the corners of the boxes to test into the vertex buffer.
		bool UploadBoxes(GraphicsDevice& device);

		std::vector<std::weak_ptr<OcclusionVolume>> m_volumes;
		std::vector<std::shared_ptr<OcclusionVolume>> m_selected;
		Vector3 m_lastCameraPosition;
		bool m_hasLastCameraPosition { false };
		float m_margin { 0.0f };
		size_t m_hiddenCount { 0 };
		size_t m_nextPhase { 0 };
		uint32 m_frame { 0 };
		/// Whether the device can count pixels. Without that, nothing is ever hidden.
		bool m_supported { true };
		VertexBufferPtr m_vertices;
		IndexBufferPtr m_indices;
	};
}
