// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

static const float PI = 3.14159265359;
static const uint NUM_SHADOW_CASCADES = 4;

// Input structure from the vertex shader
struct PS_INPUT
{
    float4 Position : SV_POSITION;
    float4 Color : COLOR0;
    float2 TexCoord : TEXCOORD0;
};

// G-Buffer textures
Texture2D AlbedoTexture : register(t0);
Texture2D NormalTexture : register(t1);
Texture2D MaterialTexture : register(t2);
Texture2D EmissiveTexture : register(t3);
// Screen-space ambient occlusion term (single channel, R). A 1x1 white texture is bound here
// when SSAO is disabled, so this can be sampled unconditionally.
Texture2D SsaoTexture : register(t4);

// Cascade shadow maps
Texture2D ShadowMapCascade0 : register(t5);
Texture2D ShadowMapCascade1 : register(t6);
Texture2D ShadowMapCascade2 : register(t7);
Texture2D ShadowMapCascade3 : register(t8);

// Screen-space contact shadow term for the sun (single channel, R). A 1x1 white texture is bound
// here when the effect is disabled, so this can be sampled unconditionally.
Texture2D ContactShadowTexture : register(t10);

#define SOLID_SHADOW_REGISTER t11
#define CANOPY_SHADOW_REGISTER t12
#define BEAM_PATTERN_REGISTER t13

// Samplers
// NOTE: despite the name, s0 is NOT a point sampler - RenderLightingPass binds a Trilinear filter
// here, which the half-resolution SSAO upsample depends on. Full-screen terms produced at G-Buffer
// resolution (contact shadows) are unaffected: their texels map 1:1 to pixels.
SamplerState PointSampler : register(s0);
SamplerComparisonState ShadowSampler : register(s1);

// Poisson disk samples for shadow sampling
static const float2 POISSON_DISK[16] = {
    float2(-0.94201624, -0.39906216),
    float2(0.94558609, -0.76890725),
    float2(-0.094184101, -0.92938870),
    float2(0.34495938, 0.29387760),
    float2(-0.91588581, 0.45771432),
    float2(-0.81544232, -0.87912464),
    float2(-0.38277543, 0.27676845),
    float2(0.97484398, 0.75648379),
    float2(0.44323325, -0.97511554),
    float2(0.53742981, -0.47373420),
    float2(-0.26496911, -0.41893023),
    float2(0.79197514, 0.19090188),
    float2(-0.24188840, 0.99706507),
    float2(-0.81409955, 0.91437590),
    float2(0.19984126, 0.78641367),
    float2(0.14383161, -0.14100790)
};


#include "AtmosphereCommon.hlsli"
#include "LightCommon.hlsli"
#include "LightBeamCommon.hlsli"

// Light metadata constant buffer (small - just count and ambient color)
cbuffer LightMetadata : register(b2)
{
    uint LightCount;
    float3 AmbientColor;
}

// Structured buffer containing light data (can hold many more lights than constant buffers)
StructuredBuffer<Light> Lights : register(t9);

// One bit per light for every screen tile, followed by every distance slice. A light reaches a pixel only if its bit is
// set in both the pixel's tile and slice. Mirrors LightTiles in light_tiles.h - change both together.
static const uint LIGHT_TILES_X = 32;
static const uint LIGHT_TILES_Y = 18;
static const uint LIGHT_SLICES = 32;
static const uint LIGHT_MASK_WORDS = 8;

struct LightMask
{
    uint Words[LIGHT_MASK_WORDS];
};
StructuredBuffer<LightMask> LightMasks : register(t14);

// Mirrors LightTiles::GetSlice.
uint LightSlice(float distance)
{
    return min(LIGHT_SLICES - 1, uint(log2(1.0f + distance) * 3.2f));
}

cbuffer ShadowBuffer : register(b3)
{
    // Cascade view-projection matrices
    column_major matrix CascadeViewProj[NUM_SHADOW_CASCADES];
    
    // Cascade split distances (in view space)
    float4 CascadeSplitDistances;
    
    // Shadow filter parameters
    float ShadowBias;           // Depth bias to prevent shadow acne
    float NormalBiasScale;      // Bias scale factor based on normal
    float ShadowSoftness;       // Controls general softness of shadows
    float BlockerSearchRadius;  // Search radius for the blocker search phase
    
    float LightSize;            // Controls the size of the virtual light (larger = softer shadows)
    uint CascadeCount;          // Number of active cascades
    uint DebugCascades;         // Whether to show cascade debug colors
    float CascadeBlendFactor;   // Blend factor for cascade transitions

    uint PcfSampleCount;        // Number of PCF taps per shadow lookup (shadow quality)
    uint SsaoDebugMode;         // Non-zero: lighting pass outputs the raw SSAO term instead of the lit scene.

    // MUST stay field-for-field in sync with struct ShadowBuffer in deferred_renderer.cpp - a drift
    // of one field silently makes every field after it read garbage, with no error anywhere.
    uint ContactShadowDebugMode;    // Non-zero: output the raw contact shadow term
    float _ShadowPadding0;

    float2 _ShadowPadding;
};

// Debug colors for cascade visualization
static const float3 CASCADE_COLORS[4] = {
    float3(1.0, 0.0, 0.0),  // Red - cascade 0 (nearest)
    float3(0.0, 1.0, 0.0),  // Green - cascade 1
    float3(0.0, 0.0, 1.0),  // Blue - cascade 2
    float3(1.0, 1.0, 0.0)   // Yellow - cascade 3 (farthest)
};

// Reconstructs world position from depth
float3 ReconstructPosition(float linearDepth, float3 viewRay)
{
    float3 viewPos = viewRay * linearDepth;
    return mul(float4(viewPos, 1.0), matInvView).xyz;
}

float3 F_Schlick(float3 F0, float cosTheta)
{
    return F0 + (1.0 - F0) * pow(1.0 - cosTheta, 5.0);
}

float D_GGX(float NdotH, float roughness)
{
    float a = roughness * roughness;
    float a2 = a * a;
    float denom = NdotH * NdotH * (a2 - 1.0) + 1.0;
    return a2 / (PI * denom * denom);
}


float G_SchlickGGX(float NdotV, float roughness)
{
    float r = roughness + 1.0;
    float k = (r * r) / 8.0;
    return NdotV / (NdotV * (1.0 - k) + k);
}

float G_Smith(float NdotV, float NdotL, float roughness)
{
    return G_SchlickGGX(NdotV, roughness) * G_SchlickGGX(NdotL, roughness);
}

// Calculates point light contribution
float3 CalculatePointLight(Light light, float3 viewDir, float3 worldPos, float3 normal, float3 albedo, float metallic, float roughness, float specular)
{
    float3 lightDir = light.Position - worldPos;
    float distance = length(lightDir);

    if (distance > light.Range)
        return float3(0, 0, 0);
    
    lightDir = normalize(lightDir);
    float3 halfway = normalize(lightDir + viewDir);

    float NdotL = max(dot(normal, lightDir), 0.0);
    float NdotV = max(dot(normal, viewDir), 0.0);
    float NdotH = max(dot(normal, halfway), 0.0);
    float VdotH = max(dot(viewDir, halfway), 0.0);
    
    // Attenuation
    float attenuation = LightAttenuation(distance, light.Range);
    
    float3 F0 = lerp(float3(0.04, 0.04, 0.04), albedo, metallic);
    float3 F = F_Schlick(F0, VdotH);
    float D = D_GGX(NdotH, roughness);
    float G = G_Smith(NdotV, NdotL, roughness);

    float3 specularBRDF = (D * G * F) / (4.0 * max(NdotV * NdotL, 0.001)) * saturate(specular);
    float3 kS = F;
    float3 kD = 1.0 - kS;
    kD *= 1.0 - metallic;

    float3 diffuse = albedo / PI;

    float3 radiance = light.Color * light.Intensity * attenuation;

    return (kD * diffuse + specularBRDF) * radiance * NdotL;
}

// Helper function to find average blocker depth for a specific cascade
float FindBlockerDepthCascade(Texture2D shadowMap, float2 uv, float receiverDepth, float searchRadius, out float numBlockers)
{
    float blockerSum = 0.0f;
    numBlockers = 0.0f;
    
    // Generate a random rotation angle to reduce banding artifacts
    float angle = frac(sin(dot(uv, float2(12.9898, 78.233))) * 43758.5453) * PI;
    float cosAngle = cos(angle);
    float sinAngle = sin(angle);
    float2x2 rot = float2x2(cosAngle, -sinAngle, sinAngle, cosAngle);
    
    // Sample potential blockers
    [unroll]
    for (int i = 0; i < 16; i++)
    {
        float2 offset = mul(rot, POISSON_DISK[i]) * searchRadius;
        float shadowMapDepth = shadowMap.SampleLevel(PointSampler, uv + offset, 0).r;
        
        // If the depth is less than the receiver's depth, it's a blocker
        if (shadowMapDepth < receiverDepth - ShadowBias)
        {
            blockerSum += shadowMapDepth;
            numBlockers++;
        }
    }
    
    if (numBlockers > 0.0f)
    {
        return blockerSum / numBlockers;
    }
        
    return 1.0f;
}

// Weight of the texel whose centre lies d filter texels from the sample point, in a trapezoid filter
// of width n + 1 (an n-texel box widened by bilinear filtering). The weights of every texel sum to 1.
float TentTexelWeight(float d, float n)
{
    return saturate((n + 1.0f) * 0.5f - abs(d)) / n;
}

// One axis of the tent filter as (n + 1) / 2 bilinear taps: each tap covers two adjacent texels, placed
// between them so the hardware's bilinear weights reproduce both texels' trapezoid weights exactly.
// x: sample position in filter texels. Outputs tap positions (filter texels) and weights.
void TentAxisTaps(float x, uint n, out float4 positions, out float4 weights)
{
    positions = 0.0f;
    weights = 0.0f;
    float first = floor(x - float(n) * 0.5f);
    [unroll]
    for (uint j = 0; j < 4; ++j)
    {
        if (j < (n + 1) / 2)
        {
            float texel = first + 2.0f * float(j);
            float a = TentTexelWeight(texel + 0.5f - x, float(n));
            float b = TentTexelWeight(texel + 1.5f - x, float(n));
            weights[j] = a + b;
            positions[j] = texel + 0.5f + b / max(a + b, 1e-6f);
        }
    }
}

// Deterministic n x n tent PCF (n = 3, 5 or 7 -> 4, 9 or 16 bilinear comparison taps). Every texel's
// weight is a fixed function of its distance to the sample, so the filtered shadow is continuous in
// world space: it neither crawls nor sparkles while the camera moves, which a per-pixel randomly
// rotated kernel cannot avoid. filterScale >= 1 widens the filter (texels per filter texel) for the
// sky profile's softness.
float PCF_FilterCascade(Texture2D shadowMap, float2 uv, float receiverDepth, uint n, float filterScale)
{
    float2 mapSize;
    shadowMap.GetDimensions(mapSize.x, mapSize.y);
    float2 filterTexel = filterScale / mapSize;
    float2 position = uv / filterTexel;

    float4 positionsU, weightsU, positionsV, weightsV;
    TentAxisTaps(position.x, n, positionsU, weightsU);
    TentAxisTaps(position.y, n, positionsV, weightsV);

    float compareDepth = receiverDepth - ShadowBias;
    float sum = 0.0f;
    uint taps = (n + 1) / 2;
    [loop]
    for (uint j = 0; j < taps; ++j)
    {
        [loop]
        for (uint i = 0; i < taps; ++i)
        {
            float2 tapUv = float2(positionsU[i], positionsV[j]) * filterTexel;
            sum += weightsU[i] * weightsV[j] * shadowMap.SampleCmpLevelZero(ShadowSampler, tapUv, compareDepth);
        }
    }

    return sum;
}

// Sample shadow from a specific cascade
float SampleShadowCascade(Texture2D shadowMap, float3 worldPos, float3 normal, uint cascadeIndex)
{
    // Apply normal-based bias to reduce shadow acne on sloped surfaces
    float3 lightDir = -normalize(Lights[0].Direction);
    float NdotL = saturate(dot(normal, lightDir));
    
    // Scale bias based on slope - more bias for grazing angles
    float slopeBias = NormalBiasScale * (1.0 - NdotL);
    float3 biasedWorldPos = worldPos + normal * slopeBias;
    
    // Transform to light space
    float4 lightSpacePos = mul(float4(biasedWorldPos, 1.0f), CascadeViewProj[cascadeIndex]);
    
    if (lightSpacePos.w <= 0.0f)
    {
        return 1.0f;
    }
        
    // Perspective division
    float3 ndc = lightSpacePos.xyz / lightSpacePos.w;
    
    // Convert to texture coordinates
    float2 uv = ndc.xy * float2(1.0f, -1.0f) * 0.5f + 0.5f;
    float receiverDepth = ndc.z;
    
    // Early out if outside shadow map
    if (uv.x < 0.0f || uv.x > 1.0f || uv.y < 0.0f || uv.y > 1.0f || ndc.z > 1.0f || ndc.z < 0.0f)
    {
        return 1.0f;
    }
    
    // Check if surface is facing light
    if (NdotL <= 0.0f)
    {
        return 0.0f;  // Surface faces away from light
    }
    
    // Shadow quality picks the tent size (PcfSampleCount = bilinear taps: 4 -> 3x3, 9 -> 5x5, 16 -> 7x7).
    // The sky profile's softness can widen it further, in the units the old Poisson radius used (2048
    // texels per map, growing with the cascade index).
    uint tentSize = PcfSampleCount <= 4u ? 3u : (PcfSampleCount <= 9u ? 5u : 7u);
    float2 mapSize;
    shadowMap.GetDimensions(mapSize.x, mapSize.y);
    float softnessTexels = ShadowSoftness * (1.0f + float(cascadeIndex) * 0.5f) * (mapSize.x / 2048.0f);
    float filterScale = max(1.0f, softnessTexels * 2.0f / float(tentSize));

    return PCF_FilterCascade(shadowMap, uv, receiverDepth, tentSize, filterScale);
}

// Select cascade and sample shadow with optional blending
float SampleShadowCSM(float3 worldPos, float3 normal, float viewDepth, out uint selectedCascade)
{
    selectedCascade = 0;
    
    // Early out if no cascades
    if (CascadeCount == 0)
    {
        return 1.0f;
    }
    
    // Find the appropriate cascade based on view depth
    // Cascades are ordered by distance, so find the first one that contains our depth
    float cascadeSplits[4] = { 
        CascadeSplitDistances.x, 
        CascadeSplitDistances.y, 
        CascadeSplitDistances.z, 
        CascadeSplitDistances.w 
    };
    
    // Select cascade - find the first cascade where our depth is within range
    selectedCascade = CascadeCount - 1;  // Default to last cascade
    for (uint i = 0; i < CascadeCount; i++)
    {
        if (viewDepth <= cascadeSplits[i])
        {
            selectedCascade = i;
            break;
        }
    }
    
    // Sample the selected cascade
    float shadow = 1.0f;
    
    // Use switch for proper texture sampling (can't index textures dynamically in SM5)
    switch (selectedCascade)
    {
        case 0: shadow = SampleShadowCascade(ShadowMapCascade0, worldPos, normal, 0); break;
        case 1: shadow = SampleShadowCascade(ShadowMapCascade1, worldPos, normal, 1); break;
        case 2: shadow = SampleShadowCascade(ShadowMapCascade2, worldPos, normal, 2); break;
        case 3: shadow = SampleShadowCascade(ShadowMapCascade3, worldPos, normal, 3); break;
    }
    
    // Optional: Blend between cascades for smoother transitions
    if (CascadeBlendFactor > 0.0f && selectedCascade < CascadeCount - 1)
    {
        float currentSplit = cascadeSplits[selectedCascade];
        float blendStart = currentSplit * (1.0f - CascadeBlendFactor);
        
        if (viewDepth > blendStart)
        {
            float blendWeight = (viewDepth - blendStart) / (currentSplit - blendStart);
            blendWeight = smoothstep(0.0f, 1.0f, blendWeight);
            
            float nextShadow = 1.0f;
            switch (selectedCascade + 1)
            {
                case 1: nextShadow = SampleShadowCascade(ShadowMapCascade1, worldPos, normal, 1); break;
                case 2: nextShadow = SampleShadowCascade(ShadowMapCascade2, worldPos, normal, 2); break;
                case 3: nextShadow = SampleShadowCascade(ShadowMapCascade3, worldPos, normal, 3); break;
            }
            
            shadow = lerp(shadow, nextShadow, blendWeight);
        }
    }
    
    return shadow;
}

// Calculates directional light contribution
float3 CalculateDirectionalLight(Light light, float3 viewDir, float3 worldPos, float3 normal, float3 albedo, float metallic, float roughness, float specular, float shadow)
{
    float3 lightDir = -normalize(light.Direction);

    float3 halfway = normalize(lightDir + viewDir);

    float NdotL = max(dot(normal, lightDir), 0.0);
    float NdotV = max(dot(normal, viewDir), 0.0);
    float NdotH = max(dot(normal, halfway), 0.0);
    float VdotH = max(dot(viewDir, halfway), 0.0);

    float3 F0 = lerp(float3(0.04, 0.04, 0.04), albedo, metallic);
    float3 F = F_Schlick(F0, VdotH);
    float D = D_GGX(NdotH, roughness);
    float G = G_Smith(NdotV, NdotL, roughness);

    float3 specularBRDF = (D * G * F) / (4.0 * max(NdotV * NdotL, 0.001));
    specularBRDF *= specular;

    float3 kS = F;
    float3 kD = 1.0 - kS;
    kD *= 1.0 - metallic;

    float3 diffuse = albedo / PI;

    float3 radiance = light.Color * light.Intensity;

    return ((kD * diffuse + specularBRDF) * radiance * NdotL) * shadow;
}

// Calculates spot light contribution
float3 CalculateSpotLight(Light light, float3 viewDir, float3 worldPos, float3 normal, float3 albedo, float metallic, float roughness, float specular)
{
    float3 lightDir = light.Position - worldPos;
    float distance = length(lightDir);

    if (distance > light.Range)
        return float3(0, 0, 0);

    lightDir = normalize(lightDir);

    // Spot cone. lightDir points from the surface to the light.
    float spotAttenuation = SpotFactor(light, -lightDir);
    if (spotAttenuation <= 0.0)
        return float3(0, 0, 0);

    // Distance attenuation
    float attenuation = LightAttenuation(distance, light.Range) * spotAttenuation;

    // Cook-Torrance lighting
    float3 halfway = normalize(lightDir + viewDir);

    float NdotL = max(dot(normal, lightDir), 0.0);
    float NdotV = max(dot(normal, viewDir), 0.0);
    float NdotH = max(dot(normal, halfway), 0.0);
    float VdotH = max(dot(viewDir, halfway), 0.0);

    float3 F0 = lerp(float3(0.04, 0.04, 0.04), albedo, metallic);
    float3 F = F_Schlick(F0, VdotH);
    float D = D_GGX(NdotH, roughness);
    float G = G_Smith(NdotV, NdotL, roughness);

    float3 specularBRDF = (D * G * F) / (4.0 * max(NdotV * NdotL, 0.001));
    specularBRDF *= specular;

    float3 kS = F;
    float3 kD = 1.0 - kS;
    kD *= 1.0 - metallic;

    float3 diffuse = albedo / PI;
    float3 radiance = light.Color * light.Intensity * attenuation;

    return (kD * diffuse + specularBRDF) * radiance * NdotL;
}

// Share of the sunlight that falls through a gap in the canopy onto a surface whose shadow maps say "shade". Uses the
// same pattern as the beams in the fog, so a beam ends in its patch. 0 where something solid is in the way.
// rayDx, rayDy: screen-space derivatives of the unit view ray. The pixel's footprint comes from them and not from the
// derivatives of the position: between two blades of grass the position jumps by metres, and the pattern averaged over
// such a step is an even grey.
float CanopyLightPatch(float3 worldPos, float3 position, float3 normal, float3 towardSun, float viewDepth, float3 rayDx, float3 rayDy)
{
    float3 light = mul(float4(worldPos, 1.0f), BeamShadowViewProj).xyz;
    float2 uv = light.xy * float2(0.5f, -0.5f) + 0.5f;
    if (!all(uv >= 0.0f) || !all(uv <= 1.0f) || light.z < 0.0f || light.z > 1.0f)
    {
        return 0.0f;
    }

    // The maps' texels are metres wide: without an offset toward the sun, every slope shades itself. For the canopy it
    // may be generous, leaves hang high above the ground.
    float cosine = clamp(dot(normal, towardSun), 0.2f, 1.0f);
    float slope = sqrt(1.0f - cosine * cosine) / cosine;
    float canopyOffset = (1.0f + 2.0f * BeamShadowTexelMetres * slope) * BeamShadowDepthPerMetre;
    float canopy = FogShadowTent(CanopyShadowMap, ShadowSampler, uv, BeamShadowTexel, light.z - canopyOffset, float2(0.0f, 0.0f));
    [branch]
    if (canopy >= 1.0f)
    {
        return 0.0f;
    }

    // Roofs are low, so the taps follow the surface's own tilt in the map instead and need half the offset: anything
    // more than about two metres above the ground shades it at any height of the sun.
    float2 tilt = mul(float4(normal, 0.0f), BeamShadowViewProj).xy * float2(1.0f, -1.0f) * (0.5f * BeamShadowTexelMetres / BeamShadowTexel);
    float2 solidSlope = tilt * (BeamShadowTexelMetres / cosine * BeamShadowDepthPerMetre);
    float solidOffset = (0.5f + BeamShadowTexelMetres * slope) * BeamShadowDepthPerMetre;
    float solid = FogShadowTent(SolidShadowMap, ShadowSampler, uv, BeamShadowTexel, light.z - solidOffset, solidSlope);
    [branch]
    if (solid <= 0.0f)
    {
        return 0.0f;
    }

    float grazing = max(abs(dot(normal, position)) / max(viewDepth, 1e-3f), 0.1f);
    float gaps = BeamPatternAt(position, rayDx * viewDepth, rayDy * viewDepth, position * (length(rayDy) / grazing));
    return BeamPatchStrength * solid * (1.0f - canopy) * gaps * (1.0f - smoothstep(0.7f * BeamRange, BeamRange, viewDepth));
}

float4 main(PS_INPUT input) : SV_TARGET
{
    // Sample G-Buffer textures
    float4 albedoData = AlbedoTexture.Sample(PointSampler, input.TexCoord);
    float4 normalData = NormalTexture.Sample(PointSampler, input.TexCoord);
    float4 materialData = MaterialTexture.Sample(PointSampler, input.TexCoord);
    float4 emissiveData = EmissiveTexture.Sample(PointSampler, input.TexCoord);
    float depth = normalData.a;

    // Reconstruct the view-space ray direction for this pixel from the inverse projection matrix
    // and the screen UV, replacing the former ViewRay G-Buffer target. The G-Buffer stored
    // viewRay = normalize(viewPos) and depth = length(viewPos); unprojecting the pixel's NDC gives
    // a point on the exact same ray from the camera, so its normalised direction is identical.
    float2 ndc = float2(input.TexCoord.x * 2.0f - 1.0f, 1.0f - input.TexCoord.y * 2.0f);
    float4 viewH = mul(float4(ndc, 1.0f, 1.0f), InverseProjection);
    float3 viewRay = normalize(viewH.xyz / viewH.w);
    
    // Extract G-Buffer data
    float3 albedo = albedoData.rgb;
    float opacity = albedoData.a;
    
    // Transform normal from [0, 1] to [-1, 1]
    float3 normal = normalData.rgb * 2.0f - 1.0f;
    
    float metallic = materialData.r;
    float roughness = materialData.g;
    float specular = materialData.b;
    // Combine the material's baked AO with the screen-space AO term. Sampled with a linear
    // sampler so a half-resolution AO target upsamples smoothly.
    float ssao = SsaoTexture.Sample(PointSampler, input.TexCoord).r;
    float ao = materialData.a * ssao;

    // Screen-space contact shadow term for the sun. White (1.0) when disabled or unoccluded.
    float contactShadowTerm = ContactShadowTexture.Sample(PointSampler, input.TexCoord).r;
    
    float3 emissive = emissiveData.rgb;
    
    // Reconstruct world position from depth
    float3 worldPos = ReconstructPosition(depth, viewRay);

    // Calculate view depth for cascade selection - use distance from camera
    float3 cameraRelativePos = worldPos - CameraPosition;
    float viewDepth = length(cameraRelativePos);
    float3 worldRay = cameraRelativePos / max(viewDepth, 1e-3f);
    float3 rayDx = ddx(worldRay);
    float3 rayDy = ddy(worldRay);

    // Initialize lighting with ambient and emissive
    // Hemispheric ambient: surfaces facing up get more and cooler light (sky), surfaces facing down
    // less and warmer light (ground bounce), a vertical surface exactly AmbientColor. Mirrors
    // ambient_hemisphere::Evaluate in ambient_hemisphere.h - change both together.
    float3 ambient = AmbientColor * (1.0f + float3(0.10f, 0.18f, 0.35f) * clamp(normal.y, -1.0f, 1.0f));
    float3 lighting = albedo * ambient * ao + emissive;
    
    float3 viewDir = normalize(CameraPosition - worldPos);
    
    // Debug cascade visualization color
    float3 cascadeDebugColor = float3(1.0, 1.0, 1.0);


    // Calculate lighting for each light that can reach this pixel
    uint2 tile = min(uint2(input.TexCoord * float2(LIGHT_TILES_X, LIGHT_TILES_Y)), uint2(LIGHT_TILES_X - 1, LIGHT_TILES_Y - 1));
    uint tileIndex = tile.y * LIGHT_TILES_X + tile.x;
    uint sliceIndex = LIGHT_TILES_X * LIGHT_TILES_Y + LightSlice(viewDepth);
    uint wordCount = min((LightCount + 31) / 32, LIGHT_MASK_WORDS);
    for (uint word = 0; word < wordCount; word++)
    {
        uint lightBits = LightMasks[tileIndex].Words[word] & LightMasks[sliceIndex].Words[word];
        while (lightBits != 0)
        {
            Light light = Lights[word * 32 + firstbitlow(lightBits)];
            lightBits &= lightBits - 1;
        
            if (light.Type == 0) // Point light
            {
                lighting += CalculatePointLight(light, viewDir, worldPos, normal, albedo, metallic, roughness, specular);
            }
            else if (light.Type == 1) // Directional light
            {
                // What faces away from the sun gets nothing from it: no need to look into its shadow maps
                float3 towardSun = -normalize(light.Direction);
                [branch]
                if (dot(normal, towardSun) <= 0.0f && DebugCascades == 0)
                {
                    continue;
                }

                float shadow = 1.0f;
                if (light.ShadowMap > 0 && CascadeCount > 0)
                {
                    uint selectedCascade = 0;
                    shadow = SampleShadowCSM(worldPos, normal, viewDepth, selectedCascade);
                
                    // Store cascade debug color
                    if (DebugCascades > 0)
                    {
                        cascadeDebugColor = CASCADE_COLORS[selectedCascade];
                    }

                    [branch]
                    if (BeamPatchStrength > 0.0f && shadow < 1.0f && viewDepth < BeamRange && dot(normal, towardSun) > 0.0f)
                    {
                        shadow += (1.0f - shadow) * CanopyLightPatch(worldPos, cameraRelativePos, normal, towardSun, viewDepth, rayDx, rayDy);
                    }
                }

                // Contact shadows are applied OUTSIDE the block above on purpose. They need no shadow
                // map and no cascades, only the G-Buffer, so a scene with shadow maps off still gets
                // them. They multiply the CSM term rather than replace it: the CSM resolves the
                // large-scale occlusion, this fills in the detail it cannot.
                //
                // The term is produced full-screen by ContactShadowPass, so its texels map 1:1 to pixels
                // and the trilinear sampler at s0 is harmless here. A 1x1 white texture is bound when the
                // effect is off, so there is no branch and no permutation.
                shadow *= contactShadowTerm;

                lighting += CalculateDirectionalLight(light, viewDir, worldPos, normal, albedo, metallic, roughness, specular, shadow);
            }
            else if (light.Type == 2) // Spot light
            {
                lighting += CalculateSpotLight(light, viewDir, worldPos, normal, albedo, metallic, roughness, specular);
            }   
        }
    }
    
    // Apply cascade debug visualization
    if (DebugCascades > 0)
    {
        lighting = lerp(lighting, lighting * cascadeDebugColor, 0.3);
    }
    
    // SSAO debug visualization: show the raw AO term instead of the lit scene.
    if (SsaoDebugMode != 0)
    {
        return float4(ssao.xxx, 1.0f);
    }

    // Contact shadow debug visualization: white = unoccluded, black = fully occluded. A healthy
    // image is near-white with thin dark bands where solid objects meet surfaces; a grey wash or
    // moire on flat ground is the surface shadowing itself, and wants a higher gxContactShadowBias.
    // Grass should show nothing at all - it casts no shadows (see the stencil tag in
    // PS_ContactShadows.hlsl). If both debug modes are on, SSAO wins by being checked first.
    if (ContactShadowDebugMode != 0)
    {
        return float4(contactShadowTerm.xxx, 1.0f);
    }

    return float4(lighting, opacity);
}
