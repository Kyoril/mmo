// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "font_image.h"
#include "font_imageset.h"

#include <algorithm>


namespace mmo
{
	bool ClipHorizontally(Rect& src, Rect& dst, const HorizontalClip& clip)
	{
		const float width = dst.GetWidth();
		const float left = std::max(dst.left, clip.left);
		const float right = std::min(dst.right, clip.right);
		if (width <= 0.0f || left >= right)
		{
			return false;
		}

		const float texelsPerPixel = src.GetWidth() / width;
		src.right -= (dst.right - right) * texelsPerPixel;
		src.left += (left - dst.left) * texelsPerPixel;
		dst.left = left;
		dst.right = right;
		return true;
	}

	FontImage::FontImage()
		: m_owner(nullptr)
	{
	}

	FontImage::FontImage(const FontImageset & owner, const Rect & area, const Point & renderOffset, float horzScaling, float vertScaling)
		: m_owner(&owner)
		, m_area(area)
		, m_offset(renderOffset)
	{
#define PixelAligned(x)	( (float)(int)(( x ) + (( x ) > 0.0f ? 0.5f : -0.5f)) )

		m_scaledSize = Size(PixelAligned(m_area.GetWidth() * horzScaling), PixelAligned(m_area.GetHeight() * vertScaling));
		m_scaledOffset = Point(PixelAligned(m_offset.x * horzScaling), PixelAligned(m_offset.y * vertScaling));

#undef PixelAligned
	}

	const Rect & FontImage::GetSourceTextureArea() const
	{
		return m_area;
	}

	void FontImage::Draw(const Point & position, const Size & size, GeometryBuffer & buffer, argb_t color, const HorizontalClip* clip) const
	{
		if (!m_owner)
			return;

		Rect source = m_area;
		Rect target(Point(position.x + m_scaledOffset.x, position.y + m_scaledOffset.y), size);
		if (clip && !ClipHorizontally(source, target, *clip))
		{
			return;
		}

		m_owner->Draw(source, target, buffer, color);
	}
}
