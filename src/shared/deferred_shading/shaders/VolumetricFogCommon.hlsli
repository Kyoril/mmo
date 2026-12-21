// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Froxel volumetric fog: the pass constant buffer and the grid math shared by the inject, temporal,
// integrate and composite shaders. The slice math and noise weighting mirror
// deferred_shading/volumetric_fog_settings.h (unit-tested) - change both together.

#ifndef VOLUMETRIC_FOG_COMMON_HLSLI
#define VOLUMETRIC_FOG_COMMON_HLSLI

#include "AtmosphereCommon.hlsli"

// MUST stay field-for-field in sync with VolumetricFogConstants in volumetric_fog_pass.cpp.
cbuffer VolumetricFogBuffer : register(b2)
{
    column_major matrix FogRayMatrix;   // inverse view-projection WITHOUT the camera translation (fog_ray.h)
    column_major matrix PrevViewProj;
    float3 CameraForward;
    float Jitter;               // [0, 1) depth offset of this frame's samples, in slices
    float3 PrevCameraPosition;
    float TemporalBlend;        // history weight
    float3 PrevCameraForward;
    float HistoryValid;         // 1 when the history volume may be reprojected
    uint GridWidth;
    uint GridHeight;
    uint GridDepth;
    uint DebugMode;             // 0 off, 1 scattered light, 2 transmittance, 3 density (zone fog + local volumes), 4 lights per fog block
    float NearDistance;
    float FarDistance;
    float NoiseSize;            // metres per noise tile
    float NoiseAmount;          // 0 smooth .. 1 patchy
    float2 WindOffset;          // accumulated wind scroll in noise tiles, wrapped to [0, 1)
    float SkyDistance;
    float VolumeEnabled;        // 0 when the froxel volume is off (analytic fog only)
    uint LightCount;            // entries in the deferred renderer's light buffer (t9)
    float LightScatterStrength; // zone multiplier on point and spot light scattering
    float2 ScreenJitter;        // [0, 1) offset of this frame's samples within their froxel, in cells
    uint FogVolumeCount;        // entries in the local fog volume buffer (t10)
    uint SunTapsXY;             // sun shadow taps per froxel along each screen axis
    uint SunTapsZ;              // sun shadow taps per froxel along its depth
    uint FogShadowValid;        // 1 when FogShadowMap (t12) holds this frame's coarse fog shadow map
    column_major matrix FogShadowViewProj;
    float SunTemporalBlend;     // history weight of the sun scattering volume (0 = no sun history)
    uint SunMode;               // VolumetricFogSettings::SunMode: 0 box filter, 1 temporal (fog shadow map), 2 temporal (cascades)
    float GoldenJitter;         // [0, 1) per-frame offset added to every froxel's blue-noise jitter (temporal sun modes)
    float FogShadowMapSize;     // edge length of FogShadowMap in texels (when FogShadowValid)
};

// Edge length of the blue noise jitter texture. Mirrors VolumetricFogSettings::BlueNoiseResolution.
static const uint BLUE_NOISE_SIZE = 64;

// View depth of a normalized slice coordinate, exponential between NearDistance and FarDistance.
float SliceToDepth(float slice01)
{
    return NearDistance * pow(abs(FarDistance / NearDistance), slice01);
}

// Normalized slice coordinate of a view depth: 0 at or before the near plane, above 1 past the far plane.
float DepthToSlice(float viewDepth)
{
    if (viewDepth <= NearDistance)
    {
        return 0.0f;
    }

    return log(viewDepth / NearDistance) / log(FarDistance / NearDistance);
}

// Density multiplier of a noise sample. Averages 1 over uniform noise.
float NoiseDensityFactor(float noise, float amount)
{
    return max(0.0f, 1.0f + amount * (2.0f * noise - 1.0f));
}

// Texture-space z coordinate sampling the integrated volume at the end of the slice containing slice01.
// Integrated texel z holds the accumulated value at slice coordinate (z + 1) / GridDepth, one
// texel-width ahead of the texel-centre convention SliceToDepth/DepthToSlice use. Mirrors
// IntegratedTexelCoordinate in volumetric_fog_settings.h.
float IntegratedTexelCoordinate(float slice01)
{
    return saturate((slice01 * float(GridDepth) - 0.5f) / float(GridDepth));
}

// World-space unit ray through a screen UV (y down). The camera position must stay out of this: subtracting it from a
// point unprojected through the full inverse cancels nearly all float digits and shook the fog while walking. The
// homogeneous w only scales the ray. Mirrors volumetric_fog::FogWorldRay in fog_ray.h.
float3 FogWorldRay(float2 uv)
{
    float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
    return normalize(mul(float4(ndc, 1.0f, 1.0f), FogRayMatrix).xyz);
}

// World position at a view depth (distance along the camera's forward axis) on a ray.
float3 FogWorldPosition(float3 ray, float viewDepth)
{
    return CameraPosition + ray * (viewDepth / max(dot(ray, CameraForward), 1e-4f));
}

#endif
