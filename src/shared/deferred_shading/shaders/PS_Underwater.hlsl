// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

// Underwater post-process. Runs after the forward/translucent pass, over the finished scene
// colour, and is skipped entirely while the camera is dry - so out of water this shader does not
// execute at all and every consumer of GetFinalRenderTarget() pays nothing.
//
// After surfacing it runs on until the water has run off the lens; everything that belongs to the
// water around the camera is scaled to nothing by then.
//
// Six effects, each independently gated by a uniform so a disabled one costs a scalar branch:
//
//   1. Depth fog and colour tint. Beer-Lambert extinction over the distance each view ray actually
//      travels through water, tinted by the liquid's absorption colour. This is the effect that
//      actually reads as "underwater"; everything below is garnish on top of it.
//   2. Screen distortion. Two low-frequency warps at different rates, strongest just below the
//      surface.
//   3. Caustics. The caustics texture projected in world space, masked to upward-facing surfaces
//      below the waterline.
//   4. Sun shafts. A short radial blur from the sun's screen position, masked to shallow depths.
//   5. Bubbles. A few small ones rising around the camera, fixed in the world's directions so that
//      turning the camera passes them.
//   6. Water on the lens. A film which rises from the bottom of the screen when going under and
//      runs down with a few trails after surfacing. Below its edge the picture is slightly soft.

struct PS_INPUT
{
    float4 Position : SV_POSITION;
    float4 Color : COLOR0;
    float2 TexCoord : TEXCOORD0;
};

// The finished scene colour from the forward pass.
Texture2D SceneTexture : register(t0);

// G-Buffer normal target: rgb = worldNormal * 0.5 + 0.5, a = linear RADIAL depth (length(viewPos)).
Texture2D NormalTexture : register(t1);

// Tiling caustics texture. Read through SampleWrappedRed, never through LinearSampler.
Texture2D CausticsTexture : register(t2);

SamplerState LinearSampler : register(s0);

cbuffer UnderwaterBuffer : register(b2)
{
    // Linear RGB fog colour, and density per world unit in w.
    float4 FogColorAndDensity;

    // Beer-Lambert absorption per channel. w unused.
    float4 AbsorptionColor;

    float2 ScreenSize;
    float2 InvScreenSize;

    // How far the camera is below the surface, in world units.
    float SubmersionDepth;
    // Crossing progress in [0,1]. Scales every effect so breaking the surface does not flash a
    // full-strength filter over a single frame.
    float TransitionPhase;
    // Seconds, for the distortion and caustic scroll.
    float Time;
    float DistortionStrength;

    float CausticsStrength;
    // Non-zero enables the sun shafts.
    float GodRaysEnabled;
    // Sun position in screen UV space. Off-screen values simply produce no shafts.
    float2 SunScreenPos;

    // World Y of the water surface above the camera.
    float SurfaceHeight;
    // Share of the screen covered by the film of water on the lens, from the bottom up.
    float LensCoverage;
    // Non-zero enables the bubbles.
    float BubblesEnabled;
    float UnderwaterPadding;
};

cbuffer ViewMatrices : register(b12)
{
    column_major matrix matView;
    column_major matrix matProj;
    column_major matrix matInvView;
    column_major matrix InverseProjection;
};

// Reconstructs a view-space position from a screen UV and the RADIAL depth in the normal target's
// alpha. Mirrors PS_ContactShadows.hlsl and PS_DeferredLighting.hlsl so the three cannot disagree.
float3 ReconstructViewPos(float2 uv, float radialDepth)
{
    float2 ndc = float2(uv.x * 2.0f - 1.0f, 1.0f - uv.y * 2.0f);
    float4 viewH = mul(float4(ndc, 1.0f, 1.0f), InverseProjection);
    float3 viewRay = normalize(viewH.xyz / viewH.w);
    return viewRay * radialDepth;
}

// Bilinear fetch of the red channel that wraps. The pass sets a clamped sampler, because every
// other texture here is a screen-sized target, and a clamped lookup smears a tiling texture into
// edge-texel streaks as soon as the UV leaves [0,1] - which for a world-space projection is
// everywhere but one small patch of the map.
float SampleWrappedRed(Texture2D tex, float2 uv)
{
    uint width;
    uint height;
    tex.GetDimensions(width, height);

    int2 size = int2((int)width, (int)height);

    // Wrap before scaling to texels, so a position far from the world origin does not cost the
    // bilinear weights their precision.
    float2 texel = frac(uv) * float2(size) - 0.5f;
    float2 cell = floor(texel);
    float2 blend = texel - cell;

    // After frac() the cell is always in [-1, size - 1], so a single fold at each end wraps it
    // without integer modulus, which is slow on the GPU.
    int2 p0 = (int2)cell;
    p0 += size * (int2)(p0 < 0);
    int2 p1 = p0 + 1;
    p1 -= size * (int2)(p1 >= size);

    float s00 = tex.Load(int3(p0.x, p0.y, 0)).r;
    float s10 = tex.Load(int3(p1.x, p0.y, 0)).r;
    float s01 = tex.Load(int3(p0.x, p1.y, 0)).r;
    float s11 = tex.Load(int3(p1.x, p1.y, 0)).r;

    return lerp(lerp(s00, s10, blend.x), lerp(s01, s11, blend.x), blend.y);
}

// Interleaved gradient noise (Jimenez 2014): a cheap per-pixel value in [0,1) with no visible
// repeating pattern, well suited to dithering.
float InterleavedGradientNoise(float2 pixel)
{
    return frac(52.9829189f * frac(dot(pixel, float2(0.06711056f, 0.00583715f))));
}

// Triangular-distributed noise in (-1, 1). Two uniform samples summed rather than one: a uniform
// dither removes the steps but leaves the noise level varying with the value being dithered,
// which itself reads as faint banding.
float TriangularDither(float2 pixel)
{
    return InterleavedGradientNoise(pixel) + InterleavedGradientNoise(pixel + float2(5.588238f, 5.588238f)) - 1.0f;
}

float Hash21(float2 p)
{
    float3 p3 = frac(float3(p.xyx) * 0.1031f);
    p3 += dot(p3, p3.yzx + 33.33f);
    return frac((p3.x + p3.y) * p3.z);
}

// Smooth noise along one axis, in [0,1].
float SmoothNoise(float x, float seed)
{
    float cell = floor(x);
    float t = x - cell;
    t = t * t * (3.0f - 2.0f * t);
    return lerp(Hash21(float2(cell, seed)), Hash21(float2(cell + 1.0f, seed)), t);
}

// Screen height (0 = top) of the upper edge of the film of water in the given column. Some columns
// lag behind while it runs down, which leaves trails; while it rises the edge is almost straight.
float GetLensEdge(float u)
{
    float aspect = ScreenSize.x * InvScreenSize.y;
    float x = u * aspect;
    float trail = SmoothNoise(x * 11.0f, 3.0f);
    trail = trail * trail;
    float lag = saturate(SmoothNoise(x * 3.0f, 1.0f) * 0.6f + trail * 0.4f);

    float amplitude = lerp(0.55f, 0.12f, saturate(TransitionPhase));
    return (1.0f - LensCoverage) * (1.06f + amplitude) - amplitude * lag;
}

// One layer of rising bubbles. x = how much of the pixel a bubble's rim covers, y = its highlight.
float2 BubbleLayer(float3 rayDir, float cameraHeight, float columns, float distance, float seed)
{
    // Around the camera in columns of equal width, so the pattern closes behind it
    float flat = max(length(rayDir.xz), 0.0001f);
    float scale = columns / 6.2831853f;
    float2 p = float2((atan2(rayDir.x, rayDir.z) / 6.2831853f + 0.5f) * columns, (rayDir.y / flat + cameraHeight / distance) * scale);

    float column = floor(p.x);
    float speed = 0.5f + 0.5f * Hash21(float2(column, seed));
    p.y -= Time * speed * scale / distance;

    float2 cell = float2(column, floor(p.y));
    float chance = Hash21(cell + seed * 17.0f);
    if (chance > 0.09f)
    {
        return float2(0.0f, 0.0f);
    }

    float size = lerp(0.035f, 0.1f, Hash21(cell + seed * 5.0f));
    float2 center = 0.3f + 0.4f * float2(Hash21(cell + seed * 7.0f), Hash21(cell + seed * 11.0f));
    center.x += sin(Time * 2.3f + chance * 100.0f) * 0.07f;

    float2 offset = (p - floor(p) - center) / size;
    float radius = length(offset);
    float inside = 1.0f - smoothstep(0.85f, 1.0f, radius);
    float rim = inside * (0.15f + 0.85f * smoothstep(0.45f, 0.95f, radius));
    float highlight = 1.0f - smoothstep(0.1f, 0.4f, length(offset - float2(-0.35f, 0.4f)));

    // The columns get narrow straight above and below
    float steep = 1.0f - smoothstep(0.65f, 0.85f, abs(rayDir.y));
    return float2(rim, highlight) * steep;
}

float4 main(PS_INPUT input) : SV_TARGET
{
    float2 uv = input.TexCoord;

    // --- Water on the lens --------------------------------------------------------------
    float film = 0.0f;
    float filmEdge = 0.0f;
    float2 filmOffset = float2(0.0f, 0.0f);
    if (LensCoverage > 0.0f)
    {
        float edge = GetLensEdge(uv.x);
        film = smoothstep(edge - 0.08f, edge + 0.04f, uv.y);
        filmEdge = film * (1.0f - smoothstep(edge, edge + 0.1f, uv.y));

        // The covered lens has no edge, it lies just above the screen
        filmEdge *= saturate((1.0f - LensCoverage) * 10.0f);

        // The thick lower side of the film bends the picture, and so do the streaks running down it.
        // Under water there is no air in front of the lens and nothing bends.
        float slope = GetLensEdge(uv.x + 0.004f) - edge;
        float running = film * (1.0f - saturate(TransitionPhase));
        float streak = SmoothNoise(uv.x * 40.0f, 9.0f) - 0.5f;
        filmOffset = float2(streak * 0.006f * running + slope * 0.12f * filmEdge, -0.012f * filmEdge);
    }

    // Everything scales by the crossing phase, so entering and leaving the water ramps.
    float strength = saturate(TransitionPhase);

    // --- Distortion ---------------------------------------------------------------------
    // Applied to the lookup UV, so it warps the scene rather than compositing over it. Falls off
    // with depth: the surface churn that causes it is above you, not around you.
    float2 distortedUv = clamp(uv + filmOffset, InvScreenSize, 1.0f - InvScreenSize);
    if (DistortionStrength > 0.0f)
    {
        float depthFalloff = saturate(1.0f - SubmersionDepth / 12.0f);
        float amplitude = DistortionStrength * strength * depthFalloff * 0.004f;

        distortedUv.x += sin(uv.y * 24.0f + Time * 1.6f) * amplitude;
        distortedUv.y += cos(uv.x * 19.0f + Time * 1.1f) * amplitude * 0.75f;
        distortedUv = clamp(distortedUv, InvScreenSize, 1.0f - InvScreenSize);
    }

    // Colour and depth are both point-fetched from the same pixel, never filtered.
    //  - Depth does not interpolate across a silhouette: halfway between a tree 150 units away and
    //    the sky (stored as 0) is not an object 75 units away, and such an in-between value can
    //    land close enough to the camera to escape the fog almost entirely.
    //  - A filtered colour beside a point-fetched depth is just as wrong: the pixel on a
    //    character's edge takes the character's near depth, and so almost no fog, while its colour
    //    already blends in the bright surface overhead - a thin white outline around every
    //    silhouette seen against the surface.
    int2 scenePixel = clamp((int2)(distortedUv * ScreenSize), int2(0, 0), (int2)ScreenSize - 1);
    float3 color = SceneTexture.Load(int3(scenePixel, 0)).rgb;
    float4 normalData = NormalTexture.Load(int3(scenePixel, 0));
    float sceneDepth = normalData.a;

    // The sky, and anything else the opaque pass never wrote, reads as depth 0.
    bool isSky = sceneDepth <= 0.0f;

    // Slightly soft where the film is. Only neighbours at about the same distance count, for the
    // same reason the colour is not filtered above: a bright background would bleed into the edge of
    // whatever stands in front of it and then escape the fog there.
    if (film > 0.0f)
    {
        static const float2 Taps[8] =
        {
            float2(1.0f, 0.0f), float2(0.707f, 0.707f), float2(0.0f, 1.0f), float2(-0.707f, 0.707f),
            float2(-1.0f, 0.0f), float2(-0.707f, -0.707f), float2(0.0f, -1.0f), float2(0.707f, -0.707f)
        };

        float centerDistance = isSky ? 400.0f : sceneDepth;
        float blurRadius = ScreenSize.y * lerp(0.0032f, 0.0016f, saturate(TransitionPhase));
        float3 sum = color;
        float weight = 1.0f;

        [unroll]
        for (int tapIndex = 0; tapIndex < 8; ++tapIndex)
        {
            float2 tapOffset = Taps[tapIndex] * blurRadius * ((tapIndex & 1) ? 1.0f : 0.55f);
            int2 tapPixel = clamp(scenePixel + (int2)round(tapOffset), int2(0, 0), (int2)ScreenSize - 1);
            float tapDepth = NormalTexture.Load(int3(tapPixel, 0)).a;
            float tapDistance = tapDepth <= 0.0f ? 400.0f : tapDepth;
            float tapWeight = saturate(1.0f - abs(tapDistance - centerDistance) / (centerDistance * 0.15f + 0.1f));
            sum += SceneTexture.Load(int3(tapPixel, 0)).rgb * tapWeight;
            weight += tapWeight;
        }

        color = lerp(color, sum / weight, film * 0.85f);
    }

    // --- Water path length --------------------------------------------------------------
    // Fog only the part of each view ray that is actually under water. Fogging by the full scene
    // depth instead treats everything seen up through the surface - the sky, a tree on the shore -
    // as if it lay hundreds of units deep, and the surface overhead turns into a flat wall of fog
    // colour instead of a bright ceiling that fades out with distance.
    float3 cameraPos = mul(float4(0.0f, 0.0f, 0.0f, 1.0f), matInvView).xyz;
    float3 viewRay = ReconstructViewPos(distortedUv, 1.0f);
    float3 rayDir = normalize(mul(float4(viewRay, 0.0f), matInvView).xyz);

    // Sky seen sideways or downward never leaves the water, so it still has to fade out fully.
    float sceneDistance = isSky ? 400.0f : sceneDepth;

    // Clamped to the surface: while surfacing the camera is already above the water but the
    // crossing is still ramping out, and measuring from above the surface would count air as water.
    float eyeDepth = max(SurfaceHeight - cameraPos.y, 0.0f);

    float fogDistance = sceneDistance;
    if (rayDir.y > 0.0001f)
    {
        fogDistance = min(sceneDistance, eyeDepth / rayDir.y);
    }

    // What the surface itself looks like from below - the world above showing through it, darkened
    // toward the water colour at grazing angles - is the water material's job, not this pass's.
    // An earlier full-screen internal-reflection ceiling here hid everything above the water behind
    // a flat lid, most visibly when swimming just under the surface.

    // --- Caustics -----------------------------------------------------------------------
    // Projected in world space so the pattern sticks to the seabed instead of swimming with the
    // camera. Two layers scrolling against each other avoid an obvious repeating loop.
    if (CausticsStrength > 0.0f && !isSky)
    {
        float3 viewPos = ReconstructViewPos(distortedUv, sceneDepth);
        float3 worldPos = mul(float4(viewPos, 1.0f), matInvView).xyz;
        float3 worldNormal = normalize(normalData.rgb * 2.0f - 1.0f);

        // Only surfaces facing up receive light focused through the surface above them.
        float upFacing = saturate(worldNormal.y);

        // Caustics are focused by the surface above the lit point, so they fade with that point's
        // own depth - not the camera's - and do not exist at all above the waterline.
        float pointDepth = SurfaceHeight - worldPos.y;
        float depthFade = saturate(1.0f - pointDepth / 30.0f) * step(0.0f, pointDepth);

        float2 causticUv0 = worldPos.xz * 0.08f + float2(Time * 0.035f, Time * 0.021f);
        float2 causticUv1 = worldPos.xz * 0.13f - float2(Time * 0.026f, Time * 0.038f);

        float caustic0 = SampleWrappedRed(CausticsTexture, causticUv0);
        float caustic1 = SampleWrappedRed(CausticsTexture, causticUv1);

        // min() of two layers keeps the bright filaments thin and sharp; adding them would wash
        // the whole seabed out.
        float caustic = min(caustic0, caustic1);

        // Scales the light already on the surface rather than adding a fixed amount, so the
        // pattern follows the time of day and a seabed at night does not glow.
        color *= 1.0f + caustic * CausticsStrength * 2.0f * upFacing * depthFade * strength;
    }

    // --- Fog and tint -------------------------------------------------------------------
    // Beer-Lambert extinction per channel: red dies first, then green, leaving the deep blue-green
    // that reads as depth. The density term additionally thickens the further down you are.
    float density = FogColorAndDensity.w * (1.0f + SubmersionDepth * 0.02f);

    float3 extinction = exp(-AbsorptionColor.rgb * fogDistance * density);
    color *= lerp(float3(1.0f, 1.0f, 1.0f), extinction, strength);

    float fogFactor = saturate(1.0f - exp(-fogDistance * density));
    color = lerp(color, FogColorAndDensity.rgb, fogFactor * strength);

    // --- Sun shafts ---------------------------------------------------------------------
    // A short radial blur from the sun toward this pixel, accumulating only the bright fragments
    // the scene already has. Masked to shallow water, where light actually still penetrates, and
    // to a sun that is on or near the screen. The renderer parks a sun that is behind the camera
    // at (-1, -1); blurring toward that point dragged every bright edge in the frame across the
    // whole screen as stacks of parallel bands.
    if (GodRaysEnabled > 0.0f && strength > 0.0f)
    {
        float shaftDepthFade = saturate(1.0f - SubmersionDepth / 25.0f);

        // 1 while the sun is on screen, fading to 0 a quarter of a screen past the edge.
        float2 sunOutside = max(abs(SunScreenPos - 0.5f) - 0.5f, 0.0f);
        float sunOnScreen = saturate(1.0f - length(sunOutside) * 4.0f);

        float shaftStrength = shaftDepthFade * sunOnScreen;
        if (shaftStrength > 0.0f)
        {
            const int SampleCount = 16;
            float2 delta = (uv - SunScreenPos) / (float)SampleCount * 0.6f;

            // Every pixel starts its march at a different fraction of a step. With all taps on the
            // same fixed offsets, each bright edge was copied SampleCount times at exactly those
            // offsets - sharp parallel bands. Jittered, the copies smear into a continuous streak
            // and the remaining noise is too fine to see.
            float2 sampleUv = uv - delta * InterleavedGradientNoise(input.Position.xy);
            float decay = 1.0f;
            float3 shaft = float3(0.0f, 0.0f, 0.0f);

            [unroll]
            for (int i = 0; i < SampleCount; ++i)
            {
                sampleUv -= delta;
                float2 clamped = clamp(sampleUv, 0.0f, 1.0f);
                float3 tap = SceneTexture.SampleLevel(LinearSampler, clamped, 0).rgb;

                // Only genuinely bright fragments contribute, so shafts form from the lit surface
                // above rather than smearing the whole scene toward the sun.
                float luminance = dot(tap, float3(0.2126f, 0.7152f, 0.0722f));
                shaft += tap * saturate(luminance - 0.6f) * decay;
                decay *= 0.92f;
            }

            shaft /= (float)SampleCount;
            color += shaft * shaftStrength * strength * 1.5f;
        }
    }

    // --- Bubbles ------------------------------------------------------------------------
    // Lit by the water around them: the fog colour carries the time of day.
    if (BubblesEnabled > 0.0f && strength > 0.0f)
    {
        static const float3 Layers[3] =
        {
            // columns, distance, seed
            float3(34.0f, 2.5f, 1.0f), float3(58.0f, 4.5f, 2.0f), float3(96.0f, 8.0f, 3.0f)
        };

        [unroll]
        for (int layerIndex = 0; layerIndex < 3; ++layerIndex)
        {
            float bubbleDistance = Layers[layerIndex].y;

            // Behind something, or already above the surface
            if (sceneDistance < bubbleDistance || rayDir.y * bubbleDistance > eyeDepth)
            {
                continue;
            }

            float2 bubble = BubbleLayer(rayDir, cameraPos.y, Layers[layerIndex].x, bubbleDistance, Layers[layerIndex].z);
            float fade = strength * (1.0f - 0.22f * layerIndex);
            float3 light = FogColorAndDensity.rgb * 0.9f + color * 0.5f;
            color += light * (bubble.x * 0.32f + bubble.y * 0.55f) * fade;
        }
    }

    // --- Film ---------------------------------------------------------------------------
    // Faintly washed out, with a thin line of light where the water ends.
    if (film > 0.0f)
    {
        float grey = dot(color, float3(0.2126f, 0.7152f, 0.0722f));
        float3 washed = lerp(color, grey.xxx, 0.12f) * 0.97f + 0.012f * saturate(grey * 4.0f);
        // In the air the film carries a hint of the water's colour, so that one sees it run off
        washed *= lerp(float3(0.9f, 0.97f, 0.96f), float3(1.0f, 1.0f, 1.0f), strength);
        color = lerp(color, washed, film);

        // Hardly anything in front of a bright sky, which would glare
        color *= 1.0f + filmEdge * 0.2f * saturate(1.0f - grey);
    }

    // --- Dither -------------------------------------------------------------------------
    // Underwater the frame is dominated by broad, dark, low-contrast gradients: the ceiling beyond
    // Snell's window and the fog toward the horizon. Rendered at 16 bits they are smooth, but the
    // frame ends up on an 8-bit display, where such a gradient spans only a dozen steps per channel
    // across hundreds of pixels - clearly visible bands, tinted because each channel steps on a
    // different row. A triangular noise of one step breaks every edge into grain too fine to see.
    color += TriangularDither(input.Position.xy) * (strength / 255.0f);

    return float4(color, 1.0f);
}
