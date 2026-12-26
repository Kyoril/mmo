// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// Accumulates the smoothed froxels front to back along each grid column. Texel z holds the light
// scattered toward the camera and the transmittance from the near plane to the END of slice z.
//
// The sun's scattering arrives without its phase function (t1, see CS_FogInject) and gets it here, for
// this frame's view ray: the phase is the only view-dependent part of the sun term, and the temporal
// history must not hold it or the sun glow and shafts trail every camera move.

#include "VolumetricFogCommon.hlsli"

Texture3D<float4> ScatteringVolume : register(t0);
Texture3D<float4> SunScatteringVolume : register(t1);
RWTexture3D<float4> IntegratedOutput : register(u0);

[numthreads(8, 8, 1)]
void main(uint3 id : SV_DispatchThreadID)
{
    if (id.x >= GridWidth || id.y >= GridHeight)
    {
        return;
    }

    float2 uv = (float2(id.xy) + 0.5f) / float2(GridWidth, GridHeight);
    float3 ray = FogWorldRay(uv);
    float pathScale = 1.0f / max(dot(ray, CameraForward), 1e-4f);
    float cosSun = dot(ray, SunDirection);
    float3 sunRadiance = FogSource(cosSun, 1.0f) - FogTint;

    // The beams have a strength of their own, so the shaft strength does not apply. Half the phase function keeps them
    // visible from the side and still brighter against the sun. Their tint is half as saturated as the haze: a dim,
    // orange beam in front of a dark forest reads as brown dirt, a pale one as light.
    float3 beamTint = lerp(SunScatterColor, max(SunScatterColor.r, max(SunScatterColor.g, SunScatterColor.b)).xxx, 0.5f);
    float3 beamRadiance = beamTint * SunColor * SunIntensity * lerp(1.0f, ScatterPhase(cosSun), 0.5f);

    float3 scattered = float3(0.0f, 0.0f, 0.0f);
    float transmittance = 1.0f;
    float previousDepth = SliceToDepth(0.0f);

    [loop]
    for (uint z = 0; z < GridDepth; ++z)
    {
        float4 cell = ScatteringVolume.Load(int4(id.xy, z, 0));
        float sigma = max(cell.a, 0.0f);

        float nextDepth = SliceToDepth(float(z + 1) / float(GridDepth));
        float thickness = (nextDepth - previousDepth) * pathScale;
        float opticalDepth = sigma * thickness;
        float sliceTransmittance = exp(-opticalDepth);
        float4 sun = SunScatteringVolume.Load(int4(id.xy, z, 0));
        float3 inScattered = cell.rgb + sun.rgb * sunRadiance + sun.a * beamRadiance;

        // Length of the slice as dimmed by the slice itself, (1 - exp(-opticalDepth)) / sigma. That quotient runs out
        // of digits in thin air, where beams still have to show; the first terms of its series do not.
        float dimmedLength = opticalDepth < 1e-2f ? thickness * (1.0f - 0.5f * opticalDepth) : (1.0f - sliceTransmittance) / sigma;

        scattered += transmittance * inScattered * dimmedLength;
        transmittance *= sliceTransmittance;
        previousDepth = nextDepth;

        IntegratedOutput[uint3(id.xy, z)] = float4(scattered, transmittance);
    }
}
