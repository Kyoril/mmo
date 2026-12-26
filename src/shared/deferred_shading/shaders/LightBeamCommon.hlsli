// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.
//
// Light falling through tree canopies, shared by the fog injection (beams, canopy haze) and the deferred lighting
// (patches on the ground). Include after AtmosphereCommon.hlsli and after defining the registers, which differ
// between the two: BEAM_PATTERN_REGISTER, SOLID_SHADOW_REGISTER and CANOPY_SHADOW_REGISTER.

#ifndef LIGHT_BEAM_COMMON_HLSLI
#define LIGHT_BEAM_COMMON_HLSLI

// MUST stay field-for-field in sync with LightBeamConstants in light_beams.cpp.
cbuffer LightBeamBuffer : register(b4)
{
    float4 BeamRowU[2];             // pattern coordinates of a camera-relative position (light_beam_math.h), one row
    float4 BeamRowV[2];             // per stretch level
    column_major matrix BeamShadowViewProj; // both fog shadow maps were rendered with it
    float BeamLevelBlend;           // weight of stretch level 1
    float BeamScattering;           // in-scattering per metre of a fully lit beam; 0 = no beams
    float BeamPatchStrength;        // share of the sunlight a gap lets through to the ground; 0 = no patches
    float BeamRange;                // view depth in metres the fog volume covers
    float3 CanopyHazeColor;         // radiance of the haze in canopy shade
    float CanopyHazeDensity;        // extinction per metre of that haze; 0 = none
    float BeamShadowTexel;          // one texel of the fog shadow maps in texture space
    float BeamShadowTexelMetres;    // and in metres
    float BeamShadowDepthPerMetre;  // depth in the maps per metre along the sun
    float _BeamPadding;
};

Texture2DArray BeamPattern : register(BEAM_PATTERN_REGISTER);   // r = how much sun a gap lets through
Texture2D SolidShadowMap : register(SOLID_SHADOW_REGISTER);     // fog shadow map of everything without an alpha test
Texture2D CanopyShadowMap : register(CANOPY_SHADOW_REGISTER);   // fog shadow map of alpha-tested casters: leaves
SamplerState BeamSampler : register(s2);

// Lit share of the 4x4 texels around a position in one of the fog shadow maps. Positions outside count as lit.
// slope: how much the compared depth grows per texel of uv, for a surface that is tilted against the map; 0 in the air.
float FogShadowTent(Texture2D shadowMap, SamplerComparisonState shadowSampler, float2 uv, float texel, float compare, float2 slope)
{
    return 0.25f * (
        shadowMap.SampleCmpLevelZero(shadowSampler, uv + float2(-texel, -texel), compare - slope.x - slope.y) +
        shadowMap.SampleCmpLevelZero(shadowSampler, uv + float2(texel, -texel), compare + slope.x - slope.y) +
        shadowMap.SampleCmpLevelZero(shadowSampler, uv + float2(-texel, texel), compare - slope.x + slope.y) +
        shadowMap.SampleCmpLevelZero(shadowSampler, uv + float2(texel, texel), compare + slope.x + slope.y));
}

float2 BeamPatternVector(int level, float3 direction)
{
    return float2(dot(BeamRowU[level].xyz, direction), dot(BeamRowV[level].xyz, direction));
}

float SampleBeamLevel(int level, float3 position, float3 edgeX, float3 edgeY, float3 edgeZ)
{
    float2 a = BeamPatternVector(level, edgeX);
    float2 b = BeamPatternVector(level, edgeY);
    float2 c = BeamPatternVector(level, edgeZ);

    // The box seen along the sun covers a hexagon of the pattern. Its long and its short axis (the eigenvectors of
    // the sum of the edges' outer products) are what an anisotropic lookup averages over.
    float xx = a.x * a.x + b.x * b.x + c.x * c.x;
    float yy = a.y * a.y + b.y * b.y + c.y * c.y;
    float xy = a.x * a.y + b.x * b.y + c.x * c.y;
    float halfSum = 0.5f * (xx + yy);
    float halfDifference = 0.5f * (xx - yy);
    float root = sqrt(halfDifference * halfDifference + xy * xy);
    float2 axis = halfDifference >= 0.0f ? float2(halfDifference + root, xy) : float2(xy, root - halfDifference);
    float axisLength = length(axis);
    axis = axisLength > 1e-20f ? axis / axisLength : float2(1.0f, 0.0f);

    float2 uv = BeamPatternVector(level, position) + float2(BeamRowU[level].w, BeamRowV[level].w);
    return BeamPattern.SampleGrad(BeamSampler, float3(uv, 0.0f), axis * sqrt(halfSum + root), float2(-axis.y, axis.x) * sqrt(max(halfSum - root, 0.0f))).r;
}

// Light the canopy lets through, averaged over a box around a camera-relative position given by its three edges.
float BeamPatternAt(float3 position, float3 edgeX, float3 edgeY, float3 edgeZ)
{
    float light = 0.0f;
    [branch]
    if (BeamLevelBlend < 1.0f)
    {
        light += (1.0f - BeamLevelBlend) * SampleBeamLevel(0, position, edgeX, edgeY, edgeZ);
    }
    [branch]
    if (BeamLevelBlend > 0.0f)
    {
        light += BeamLevelBlend * SampleBeamLevel(1, position, edgeX, edgeY, edgeZ);
    }
    return light;
}

#endif
