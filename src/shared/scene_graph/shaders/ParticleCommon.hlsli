// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Shared by the compute shaders that turn particles into vertices. Their counterpart on the processor is
// particle_geometry.cpp; both have to give the same vertices.

cbuffer ParticleConstants : register(b0)
{
	float3 ViewPosition;
	uint QuadCount;
	float3 ViewRight;
	uint PointCount;
	float3 ViewUp;
	uint FirstTrailVertex;
	float3 ViewForward;
	uint ConstantsPadding;
};

RWByteAddressBuffer Vertices : register(u0);

// POS_COL_NORMAL_BINORMAL_TANGENT_TEX_VERTEX
static const uint VertexSize = 60;

void StoreVertex(uint index, float3 position, uint color, float3 normal, float3 binormal, float3 tangent, float2 uv)
{
	const uint address = index * VertexSize;
	Vertices.Store4(address, uint4(asuint(position), color));
	Vertices.Store3(address + 16, asuint(normal));
	Vertices.Store3(address + 28, asuint(binormal));
	Vertices.Store3(address + 40, asuint(tangent));
	Vertices.Store2(address + 52, asuint(uv));
}

uint ReplaceAlpha(uint color, float alpha)
{
	return (color & 0x00ffffff) | (uint(saturate(alpha) * 255.0f) << 24);
}

float3 SafeNormalize(float3 v, float3 fallback)
{
	const float squared = dot(v, v);
	return squared > 1e-12f ? v / sqrt(squared) : fallback;
}
