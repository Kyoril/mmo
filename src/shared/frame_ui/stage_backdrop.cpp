// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "stage_backdrop.h"

#include "color.h"
#include "frame_mgr.h"
#include "geometry_buffer.h"
#include "graphics/texture_mgr.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace mmo
{
	namespace
	{
		/// The UI draws textures without perspective correction, so the ground is cut into small cells.
		constexpr int32 GroundRows = 48;
		constexpr int32 Columns = 16;
		constexpr int32 ShadowCells = 8;

		/// Strength of the shadow below the whole body, relative to the one below the feet.
		constexpr float BodyShadowOpacity = 0.7f;

		float ReadFloat(Frame& frame, const char* propertyName)
		{
			const char* value = frame.GetPropertyValue(propertyName);
			return value ? std::strtof(value, nullptr) : 0.0f;
		}

		Color ReadColor(Frame& frame, const char* propertyName)
		{
			const char* value = frame.GetPropertyValue(propertyName);
			return Color(static_cast<argb_t>(value ? std::strtoul(value, nullptr, 16) : 0xFFFFFFFFul));
		}

		bool IsSameView(const StageView& a, const StageView& b)
		{
			if (a.camera.distance != b.camera.distance || a.camera.height != b.camera.height ||
				a.fovY != b.fovY || a.modelScale != b.modelScale || a.contactCount != b.contactCount ||
				a.hasModel != b.hasModel)
			{
				return false;
			}

			for (uint32 i = 0; i < a.contactCount; ++i)
			{
				if (a.contacts[i].x != b.contacts[i].x || a.contacts[i].depth != b.contacts[i].depth)
				{
					return false;
				}
			}
			return true;
		}

		TexturePtr LoadClamped(const std::string& filename)
		{
			if (filename.empty())
			{
				return nullptr;
			}

			TexturePtr texture = TextureManager::Get().CreateOrRetrieve(filename);
			if (texture)
			{
				texture->SetTextureAddressMode(TextureAddressMode::Clamp);
			}
			return texture;
		}
	}

	StageBackdrop::StageBackdrop(const std::string& type, const std::string& name)
		: Frame(type, name)
	{
		m_propConnections += AddProperty("Texture").Changed.connect(this, &StageBackdrop::OnTextureChanged);
		m_propConnections += AddProperty("ShadowTexture").Changed.connect(this, &StageBackdrop::OnShadowTextureChanged);
		m_propConnections += AddProperty("ModelFrame").Changed.connect(this, &StageBackdrop::OnModelFrameChanged);

		const std::pair<const char*, const char*> geometryProperties[] = {
			{ "Tint", "FFFFFFFF" },
			{ "ReferenceDistance", "5.0" },
			{ "ReferenceHeight", "1.0" },
			{ "AnchorU", "0.5" },
			{ "AnchorV", "0.7" },
			{ "WallV", "0.6" },
			{ "PaintingScale", "1.0" },
			{ "SwayX", "0" },
			{ "SwayY", "0" },
			{ "ShadowRadius", "0.8" },
			{ "ContactRadius", "0.3" },
			{ "ShadowColor", "B3000000" }
		};
		for (const auto& [propertyName, defaultValue] : geometryProperties)
		{
			m_propConnections += AddProperty(propertyName, defaultValue).Changed.connect(this, &StageBackdrop::OnGeometryChanged);
		}
	}

	void StageBackdrop::Copy(Frame& other)
	{
		Frame::Copy(other);
		if (auto* backdrop = dynamic_cast<StageBackdrop*>(&other))
		{
			backdrop->m_texture = m_texture;
			backdrop->m_shadowTexture = m_shadowTexture;
		}
	}

	void StageBackdrop::DrawSelf()
	{
		const StageView previousView = m_view;
		const Rect previousRect = m_viewRect;
		RefreshView();
		if (!IsSameView(previousView, m_view) || previousRect != m_viewRect)
		{
			m_needsRedraw = true;
		}

		Frame::DrawSelf();
	}

	void StageBackdrop::RefreshView()
	{
		FramePtr modelFrame = m_modelFrame.lock();
		if (!modelFrame)
		{
			const char* name = GetPropertyValue("ModelFrame");
			if (name && *name)
			{
				modelFrame = FrameManager::Get().Find(name);
				m_modelFrame = modelFrame;
			}
		}

		if (const auto* source = dynamic_cast<const IStageViewSource*>(modelFrame.get()))
		{
			m_view = source->GetStageView();
			m_viewRect = modelFrame->GetAbsoluteFrameRect();
			return;
		}

		// Nothing stands here: show the painting as it was painted.
		m_view = StageView();
		m_view.camera = { ReadFloat(*this, "ReferenceDistance"), ReadFloat(*this, "ReferenceHeight") };
		m_viewRect = GetAbsoluteFrameRect();
	}

	void StageBackdrop::PopulateGeometryBuffer()
	{
		if (!m_texture || m_texture->GetHeight() == 0 || m_viewRect.GetHeight() <= 0.0f)
		{
			return;
		}

		const Rect area = GetAbsoluteFrameRect();
		const StageCamera reference{ ReadFloat(*this, "ReferenceDistance"), ReadFloat(*this, "ReferenceHeight") };
		const StagePoint center{ (m_viewRect.left + m_viewRect.right) * 0.5f, (m_viewRect.top + m_viewRect.bottom) * 0.5f };
		const float focalLength = StageProjection::GetFocalLength(m_viewRect.GetHeight(), m_view.fovY);

		// Hang the painting so that its anchor is where the reference camera sees the model's feet.
		const float paintingHeight = area.GetHeight() * ReadFloat(*this, "PaintingScale");
		const float paintingWidth = paintingHeight * static_cast<float>(m_texture->GetWidth()) / static_cast<float>(m_texture->GetHeight());
		const float left = center.x - ReadFloat(*this, "AnchorU") * paintingWidth;
		const float top = center.y + focalLength * reference.height / reference.distance - ReadFloat(*this, "AnchorV") * paintingHeight;
		const float wallY = top + ReadFloat(*this, "WallV") * paintingHeight;
		if (paintingWidth <= 0.0f)
		{
			return;
		}

		m_view.camera.swayX = ReadFloat(*this, "SwayX");
		m_view.camera.swayY = ReadFloat(*this, "SwayY");

		const StageProjection stage(center, focalLength, reference, wallY);
		AppendPainting(stage, area, paintingWidth, paintingHeight, left, top, wallY);

		if (m_shadowTexture && m_view.hasModel)
		{
			StageContact middle;
			for (uint32 i = 0; i < m_view.contactCount; ++i)
			{
				middle.x += m_view.contacts[i].x / static_cast<float>(m_view.contactCount);
				middle.depth += m_view.contacts[i].depth / static_cast<float>(m_view.contactCount);
			}
			AppendShadow(stage, middle, ReadFloat(*this, "ShadowRadius") * m_view.modelScale, BodyShadowOpacity);

			const float contactRadius = ReadFloat(*this, "ContactRadius") * m_view.modelScale;
			for (uint32 i = 0; i < m_view.contactCount; ++i)
			{
				AppendShadow(stage, m_view.contacts[i], contactRadius, 1.0f);
			}
		}
	}

	void StageBackdrop::AppendPainting(const StageProjection& stage, const Rect& area, const float paintingWidth, const float paintingHeight, const float left, const float top, const float wallY)
	{
		Color tint = ReadColor(*this, "Tint");
		tint.SetAlpha(tint.GetAlpha() * GetOpacity(true));
		const uint32 color = tint.GetARGB();

		GetGeometryBuffer().SetActiveTexture(m_texture);

		const float columnWidth = paintingWidth / static_cast<float>(Columns);
		const float groundHeight = top + paintingHeight - wallY;

		// Row 0 is the whole wall: it stays a plain rectangle from every camera.
		for (int32 row = 0; row <= GroundRows; ++row)
		{
			const float y0 = row == 0 ? top : wallY + groundHeight * static_cast<float>(row - 1) / static_cast<float>(GroundRows);
			const float y1 = wallY + groundHeight * static_cast<float>(row) / static_cast<float>(GroundRows);
			const float v0 = (y0 - top) / paintingHeight;
			const float v1 = (y1 - top) / paintingHeight;

			// One mirrored copy of the painting on either side of it.
			for (int32 column = -Columns; column < 2 * Columns; ++column)
			{
				const float x0 = left + columnWidth * static_cast<float>(column);
				const float x1 = x0 + columnWidth;
				const StagePoint corners[4] = {
					stage.Reproject({ x0, y0 }, m_view.camera),
					stage.Reproject({ x1, y0 }, m_view.camera),
					stage.Reproject({ x0, y1 }, m_view.camera),
					stage.Reproject({ x1, y1 }, m_view.camera)
				};

				if (std::max(corners[1].x, corners[3].x) < area.left || std::min(corners[0].x, corners[2].x) > area.right ||
					corners[2].y < area.top || corners[0].y > area.bottom)
				{
					continue;
				}

				const auto mirroredU = [](const int32 edge)
				{
					const int32 distance = edge < 0 ? -edge : (edge > Columns ? 2 * Columns - edge : edge);
					return static_cast<float>(distance) / static_cast<float>(Columns);
				};
				AppendQuad(corners, mirroredU(column), v0, mirroredU(column + 1), v1, color);
			}
		}
	}

	void StageBackdrop::AppendShadow(const StageProjection& stage, const StageContact& center, const float radius, const float opacity)
	{
		Color shadow = ReadColor(*this, "ShadowColor");
		shadow.SetAlpha(shadow.GetAlpha() * opacity * GetOpacity(true));
		const uint32 color = shadow.GetARGB();

		GetGeometryBuffer().SetActiveTexture(m_shadowTexture);

		const auto offset = [radius](const int32 cell)
		{
			return radius * (2.0f * static_cast<float>(cell) / static_cast<float>(ShadowCells) - 1.0f);
		};
		const auto coordinate = [](const int32 cell)
		{
			return static_cast<float>(cell) / static_cast<float>(ShadowCells);
		};

		for (int32 row = 0; row < ShadowCells; ++row)
		{
			// From the far edge of the shadow towards the camera, which is top to bottom on screen.
			const float farDepth = center.depth - offset(row);
			const float nearDepth = center.depth - offset(row + 1);
			for (int32 column = 0; column < ShadowCells; ++column)
			{
				const StagePoint corners[4] = {
					stage.ProjectGround(center.x + offset(column), farDepth, m_view.camera),
					stage.ProjectGround(center.x + offset(column + 1), farDepth, m_view.camera),
					stage.ProjectGround(center.x + offset(column), nearDepth, m_view.camera),
					stage.ProjectGround(center.x + offset(column + 1), nearDepth, m_view.camera)
				};
				AppendQuad(corners, coordinate(column), coordinate(row), coordinate(column + 1), coordinate(row + 1), color);
			}
		}
	}

	void StageBackdrop::AppendQuad(const StagePoint (&corners)[4], const float u0, const float v0, const float u1, const float v1, const uint32 color)
	{
		const GeometryBuffer::Vertex topLeft{ { corners[0].x, corners[0].y, 0.0f }, color, { u0, v0 } };
		const GeometryBuffer::Vertex topRight{ { corners[1].x, corners[1].y, 0.0f }, color, { u1, v0 } };
		const GeometryBuffer::Vertex bottomLeft{ { corners[2].x, corners[2].y, 0.0f }, color, { u0, v1 } };
		const GeometryBuffer::Vertex bottomRight{ { corners[3].x, corners[3].y, 0.0f }, color, { u1, v1 } };
		const GeometryBuffer::Vertex vertices[6] = { topLeft, bottomLeft, bottomRight, bottomRight, topRight, topLeft };
		GetGeometryBuffer().AppendGeometry(vertices, 6);
	}

	void StageBackdrop::OnTextureChanged(const Property& property)
	{
		m_texture = LoadClamped(property.GetValue());
		Invalidate(false);
	}

	void StageBackdrop::OnShadowTextureChanged(const Property& property)
	{
		m_shadowTexture = LoadClamped(property.GetValue());
		Invalidate(false);
	}

	void StageBackdrop::OnModelFrameChanged(const Property& property)
	{
		m_modelFrame.reset();
		Invalidate(false);
	}

	void StageBackdrop::OnGeometryChanged(const Property& property)
	{
		Invalidate(false);
	}
}
