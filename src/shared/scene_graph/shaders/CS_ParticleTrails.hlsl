// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Writes the two vertices of every point along a trail. Counterpart of WriteTrailVertices.

#include "ParticleCommon.hlsli"

struct Trail
{
	uint color;
	float alpha;
	float halfSize;
	float fill;
	uint firstPoint;
	uint pointCount;
	uint2 padding;
};

struct TrailPoint
{
	float3 position;
	uint trail;
};

StructuredBuffer<Trail> Trails : register(t0);
StructuredBuffer<TrailPoint> Points : register(t1);

// Half the width of the thinnest ribbon as seen from the camera, in radians.
static const float MinTrailAngle = 0.0015f;

float3 GetDirection(uint firstPoint, uint pointCount, uint index)
{
	const uint before = index > 0 ? index - 1 : 0;
	const uint after = min(index + 1, pointCount - 1);
	return Points[firstPoint + before].position - Points[firstPoint + after].position;
}

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= PointCount)
	{
		return;
	}

	const TrailPoint current = Points[id.x];
	const Trail trail = Trails[current.trail];
	const uint index = id.x - trail.firstPoint;

	const float3 toCamera = ViewPosition - current.position;
	const float distance = length(toCamera);

	float3 across = ViewRight;
	float slant = 1.0f;
	const float3 along = GetDirection(trail.firstPoint, trail.pointCount, index);
	const float3 side = cross(along, toCamera);
	if (dot(side, side) > 1e-10f)
	{
		// The sine of the angle between ribbon and line of sight. A ribbon seen almost end-on has no length on the
		// screen, and at full width its points would fan out into a star.
		slant = length(side) / (length(along) * distance);
		across = normalize(side);
	}
	else
	{
		// Where the ribbon runs straight at the camera or has no length yet, the last side is kept, which avoids a twist.
		[loop]
		for (uint step = 1; step <= index; ++step)
		{
			const uint other = index - step;
			const float3 otherSide = cross(GetDirection(trail.firstPoint, trail.pointCount, other),
				ViewPosition - Points[trail.firstPoint + other].position);
			if (dot(otherSide, otherSide) > 1e-10f)
			{
				across = normalize(otherSide);
				break;
			}
		}
	}

	const float t = min(1.0f, float(index) / (float(trail.pointCount - 1) * trail.fill));
	// Pointed at both ends and widest in the front third: a ribbon that starts at full width looks cut off.
	const float profile = max(0.0f, sin(3.14159265f * pow(abs(t), 0.6f)));
	const float halfWidth = trail.halfSize * profile * (0.15f + 0.85f * slant);

	// A line thinner than a pixel breaks up into dots. From where that starts it keeps its width on the screen and gets
	// fainter instead.
	const float minHalfWidth = max(distance * MinTrailAngle, 1e-5f);
	const float3 offset = across * max(halfWidth, minHalfWidth);
	const uint color = ReplaceAlpha(trail.color, trail.alpha * (1.0f - t) * min(1.0f, halfWidth / minHalfWidth));

	const uint first = FirstTrailVertex + id.x * 2;
	const float3 binormal = float3(0.0f, 1.0f, 0.0f);
	// Towards the viewer, like the normal of every other particle.
	StoreVertex(first + 0, current.position - offset, color, -ViewForward, binormal, across, float2(0.0f, t));
	StoreVertex(first + 1, current.position + offset, color, -ViewForward, binormal, across, float2(1.0f, t));
}
