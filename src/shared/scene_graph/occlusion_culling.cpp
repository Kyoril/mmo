// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "occlusion_culling.h"

#include "camera.h"
#include "base/macros.h"
#include "base/profiler.h"
#include "graphics/graphics_device.h"

#include <algorithm>
#include <cstring>

namespace mmo
{
	namespace
	{
		/// Tests in one frame. The rest waits for the next one.
		constexpr size_t MaxTestsPerFrame = 1024;

		constexpr size_t CornersPerBox = 8;
		constexpr size_t IndicesPerBox = 36;

		/// The answers are a few frames old when they arrive, during which the camera moved on.
		constexpr float FramesOfDelay = 5.0f;
		constexpr float MinMargin = 0.25f;

		/// Boxes this close to the camera may be cut open by its near plane.
		constexpr float NearDistance = 1.0f;

		/// Corner i has the larger x with bit 0 set, the larger y with bit 1 and the larger z with bit 2.
		constexpr uint16 BoxIndices[IndicesPerBox] =
		{
			0, 2, 1, 1, 2, 3,
			4, 5, 6, 5, 7, 6,
			0, 1, 4, 1, 5, 4,
			2, 6, 3, 3, 6, 7,
			0, 4, 2, 2, 4, 6,
			1, 3, 5, 3, 7, 5
		};

		AABB Enlarge(const AABB& box, const float margin)
		{
			const Vector3 offset(margin, margin, margin);
			return AABB(box.min - offset, box.max + offset);
		}
	}

	void OcclusionVolume::Include(const AABB& worldBounds)
	{
		if (worldBounds.IsNull())
		{
			return;
		}

		if (!m_included)
		{
			m_bounds = worldBounds;
			m_included = true;
			return;
		}

		m_bounds.Combine(worldBounds);
	}

	void OcclusionVolume::FinishTest(const bool visible)
	{
		ASSERT(m_pendingTests > 0);

		const bool outdated = m_tests[m_oldestTest].state != m_state;
		m_oldestTest = (m_oldestTest + 1) % MaxPendingTests;
		--m_pendingTests;
		if (!outdated)
		{
			m_hidden = !visible;
		}
	}

	OcclusionVolume::PendingTest& OcclusionVolume::StartTest()
	{
		ASSERT(m_pendingTests < MaxPendingTests);

		PendingTest& test = m_tests[(m_oldestTest + m_pendingTests) % MaxPendingTests];
		test.state = m_state;
		++m_pendingTests;
		m_framesUntilTest = (m_hidden ? OcclusionCuller::HiddenTestInterval : OcclusionCuller::VisibleTestInterval) - 1;
		return test;
	}

	void OcclusionVolume::Show()
	{
		m_hidden = false;
		m_framesUntilTest = 0;
		++m_state;
	}

	std::shared_ptr<OcclusionVolume> OcclusionCuller::CreateVolume()
	{
		auto volume = std::make_shared<OcclusionVolume>();

		// Spreads the tests over the frames
		volume->m_framesUntilTest = static_cast<uint32>(m_nextPhase++ % VisibleTestInterval);
		m_volumes.push_back(volume);
		return volume;
	}

	template <typename Function>
	void OcclusionCuller::ForEachVolume(Function&& function)
	{
		for (size_t i = 0; i < m_volumes.size();)
		{
			if (const std::shared_ptr<OcclusionVolume> volume = m_volumes[i].lock())
			{
				function(volume);
				++i;
				continue;
			}

			m_volumes[i] = std::move(m_volumes.back());
			m_volumes.pop_back();
		}
	}

	void OcclusionCuller::BeginView(const Vector3& cameraPosition)
	{
		const float distance = m_hasLastCameraPosition ? (cameraPosition - m_lastCameraPosition).GetLength() : 0.0f;
		const bool jumped = distance > CutDistance;
		m_lastCameraPosition = cameraPosition;
		m_hasLastCameraPosition = true;
		m_margin = MinMargin + (jumped ? 0.0f : distance * FramesOfDelay);

		// The answers arrive in the order of the tests. Once one is missing there is no use in asking for those of
		// the same frame or a later one, and asking in vain takes as long as getting an answer.
		++m_frame;
		uint32 missingAge = 0;

		m_hiddenCount = 0;
		ForEachVolume([this, jumped, &missingAge](const std::shared_ptr<OcclusionVolume>& volume)
			{
				while (volume->m_pendingTests > 0)
				{
					const OcclusionVolume::PendingTest& test = volume->m_tests[volume->m_oldestTest];
					const uint32 age = m_frame - test.frame;
					if (!test.query || age <= missingAge)
					{
						break;
					}

					uint64 pixels = 0;
					if (!test.query->TryGetResult(pixels))
					{
						missingAge = age;
						break;
					}

					volume->FinishTest(pixels > 0);
				}

				if (jumped)
				{
					volume->Show();
				}

				m_hiddenCount += volume->m_hidden ? 1 : 0;
				volume->m_included = false;
			});
	}

	const std::vector<std::shared_ptr<OcclusionVolume>>& OcclusionCuller::SelectTests(const Vector3& cameraPosition, const size_t maxTests)
	{
		m_selected.clear();
		ForEachVolume([this, &cameraPosition, maxTests](const std::shared_ptr<OcclusionVolume>& volume)
			{
				// Out of view its state is soon outdated
				if (!volume->m_included || Enlarge(volume->m_bounds, m_margin + NearDistance).Intersects(cameraPosition))
				{
					volume->Show();
					return;
				}

				// One that was hidden only now does not wait until its next test as a visible one
				if (volume->m_hidden)
				{
					volume->m_framesUntilTest = std::min(volume->m_framesUntilTest, HiddenTestInterval - 1);
				}

				if (volume->m_framesUntilTest > 0)
				{
					--volume->m_framesUntilTest;
					return;
				}

				if (volume->m_pendingTests < OcclusionVolume::MaxPendingTests && m_selected.size() < maxTests)
				{
					m_selected.push_back(volume);
				}
			});

		return m_selected;
	}

	OcclusionVolume::PendingTest& OcclusionCuller::StartTest(OcclusionVolume& volume) const
	{
		OcclusionVolume::PendingTest& test = volume.StartTest();
		test.frame = m_frame;
		return test;
	}

	bool OcclusionCuller::UploadBoxes(GraphicsDevice& device)
	{
		if (!m_indices)
		{
			std::vector<uint16> indices;
			indices.reserve(MaxTestsPerFrame * IndicesPerBox);
			for (size_t box = 0; box < MaxTestsPerFrame; ++box)
			{
				for (const uint16 index : BoxIndices)
				{
					indices.push_back(static_cast<uint16>(box * CornersPerBox + index));
				}
			}

			m_indices = device.CreateIndexBuffer(indices.size(), IndexBufferSize::Index_16, BufferUsage::StaticWriteOnly, indices.data());
			m_vertices = device.CreateVertexBuffer(MaxTestsPerFrame * CornersPerBox, sizeof(Vector3), BufferUsage::DynamicWriteOnlyDiscardable, nullptr);
		}

		auto* corners = m_vertices && m_indices ? static_cast<Vector3*>(m_vertices->Map(LockOptions::Discard)) : nullptr;
		if (!corners)
		{
			return false;
		}

		for (const std::shared_ptr<OcclusionVolume>& volume : m_selected)
		{
			const AABB box = Enlarge(volume->m_bounds, m_margin);
			for (size_t corner = 0; corner < CornersPerBox; ++corner)
			{
				*corners++ = Vector3(
					(corner & 1) ? box.max.x : box.min.x,
					(corner & 2) ? box.max.y : box.min.y,
					(corner & 4) ? box.max.z : box.min.z);
			}
		}

		m_vertices->Unmap();
		return true;
	}

	void OcclusionCuller::Test(GraphicsDevice& device, const Camera& camera)
	{
		PROFILE_SCOPE("Occlusion tests");

		if (!m_supported || SelectTests(camera.GetDerivedPosition(), MaxTestsPerFrame).empty() || !UploadBoxes(device))
		{
			return;
		}

		device.SetTransformMatrix(World, Matrix4::Identity);
		device.SetTransformMatrix(View, camera.GetViewMatrix());
		device.SetTransformMatrix(Projection, camera.GetProjectionMatrix());
		device.SetFillMode(FillMode::Solid);
		device.SetFaceCullMode(FaceCullMode::None);
		device.SetDepthEnabled(true);
		device.SetDepthWriteEnabled(false);
		device.SetDepthTestComparison(DepthTestMethod::LessEqual);
		device.SetVertexFormat(VertexFormat::Pos);
		device.SetTopologyType(TopologyType::TriangleList);
		device.BindNullPixelShader();
		m_vertices->Set(0);
		m_indices->Set(0);

		uint32 firstIndex = 0;
		for (const std::shared_ptr<OcclusionVolume>& volume : m_selected)
		{
			OcclusionVolume::PendingTest& test = StartTest(*volume);
			if (!test.query)
			{
				test.query = device.CreateOcclusionQuery();
			}

			if (test.query)
			{
				test.query->Begin();
				device.DrawIndexed(firstIndex, firstIndex + IndicesPerBox);
				test.query->End();
			}
			else
			{
				m_supported = false;
				volume->FinishTest(true);
			}
			firstIndex += IndicesPerBox;
		}

		device.SetDepthWriteEnabled(true);
		device.InvalidateBoundMaterial();
	}

	void OcclusionCuller::ShowAll()
	{
		m_hiddenCount = 0;
		ForEachVolume([](const std::shared_ptr<OcclusionVolume>& volume) { volume->Show(); });
	}
}
