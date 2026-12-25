// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Writes the four vertices of every particle that is drawn as a quad. Counterpart of WriteQuadVertices.

#include "ParticleCommon.hlsli"

struct Quad
{
	float3 position;
	float halfSize;
	float3 velocity;
	float rotation;
	uint color;
	uint style;
	float randomPhase;
	uint sprite;
};

struct Style
{
	uint renderMode;
	float lengthScale;
	float glint;
	uint spriteColumns;
	uint spriteRows;
	uint3 padding;
};

StructuredBuffer<Quad> Quads : register(t0);
StructuredBuffer<Style> Styles : register(t1);

// ParticleRenderMode
static const uint ModeVelocityAligned = 1;
static const uint ModeStretched = 2;
static const uint ModeHorizontal = 3;
static const uint ModeTumbling = 6;

// A tumbling splinter spins around its long axis while that axis slowly turns.
void GetTumblingAxes(Quad quad, out float3 right, out float3 up)
{
	const float height = frac(quad.randomPhase * 13.7f) * 2.0f - 1.0f;
	const float turn = frac(quad.randomPhase * 7.31f) * 6.28318531f + quad.rotation * 0.37f;
	const float radius = sqrt(max(0.0f, 1.0f - height * height));
	up = float3(radius * cos(turn), height, radius * sin(turn));

	const float3 side = normalize(cross(up, abs(height) > 0.95f ? float3(1.0f, 0.0f, 0.0f) : float3(0.0f, 1.0f, 0.0f)));
	const float3 front = cross(side, up);
	right = side * cos(quad.rotation) + front * sin(quad.rotation);
}

[numthreads(64, 1, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
	if (id.x >= QuadCount)
	{
		return;
	}

	const Quad quad = Quads[id.x];
	const Style style = Styles[quad.style];
	const float3 toCamera = ViewPosition - quad.position;

	float3 right = ViewRight;
	float3 up = ViewUp;
	float halfLength = quad.halfSize;
	uint color = quad.color;

	if (style.renderMode == ModeTumbling)
	{
		GetTumblingAxes(quad, right, up);

		// A splinter flashes in the moment it faces the camera, like a flake that catches the light.
		const float facing = abs(dot(cross(right, up), SafeNormalize(toCamera, float3(0.0f, 0.0f, 0.0f))));
		const float glint = saturate(style.glint);
		const float alpha = float(color >> 24) / 255.0f;
		color = ReplaceAlpha(color, alpha * ((1.0f - glint) + glint * pow(facing, 8.0f)) + 0.5f / 255.0f);
		halfLength *= max(1.0f, style.lengthScale);
	}
	else if (style.renderMode == ModeVelocityAligned || style.renderMode == ModeStretched)
	{
		const float speed = length(quad.velocity);
		up = speed > 1e-4f ? quad.velocity / speed : ViewUp;
		right = cross(up, ViewForward);
		right = dot(right, right) < 1e-6f ? ViewRight : normalize(right);
		halfLength *= style.renderMode == ModeStretched ? max(1.0f, style.lengthScale) : 1.0f;
	}
	else
	{
		if (style.renderMode == ModeHorizontal)
		{
			right = float3(1.0f, 0.0f, 0.0f);
			up = float3(0.0f, 0.0f, 1.0f);
		}

		const float c = cos(quad.rotation);
		const float s = sin(quad.rotation);
		const float3 turned = right * c + up * s;
		up = up * c - right * s;
		right = turned;
	}

	// Always on the side of the viewer: a particle can be seen from both sides and is lit from the one it shows.
	float3 normal = SafeNormalize(cross(right, up), SafeNormalize(toCamera, float3(0.0f, 1.0f, 0.0f)));
	normal = dot(normal, toCamera) < 0.0f ? -normal : normal;

	const float3 across = right * quad.halfSize;
	const float3 along = up * halfLength;

	const uint columns = max(1u, style.spriteColumns);
	const uint rows = max(1u, style.spriteRows);
	const uint frame = quad.sprite % (columns * rows);
	const float2 cell = float2(1.0f / columns, 1.0f / rows);
	const float2 low = float2(frame % columns, frame / columns) * cell;
	const float2 high = low + cell;

	const uint first = id.x * 4;
	StoreVertex(first + 0, quad.position - across - along, color, normal, up, right, float2(low.x, high.y));
	StoreVertex(first + 1, quad.position + across - along, color, normal, up, right, high);
	StoreVertex(first + 2, quad.position + across + along, color, normal, up, right, float2(high.x, low.y));
	StoreVertex(first + 3, quad.position - across + along, color, normal, up, right, low);
}
