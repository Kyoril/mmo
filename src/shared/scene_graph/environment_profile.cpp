// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "environment_profile.h"

namespace mmo
{
	ColorCurve MakeEnvironmentCurve(const std::initializer_list<std::pair<float, Vector4>> keys)
	{
		ColorCurve curve;
		curve.Clear();

		for (const auto& [time, color] : keys)
		{
			curve.AddKey(time, color);
		}

		curve.CalculateTangents();
		return curve;
	}

	EnvironmentProfile EnvironmentProfile::MakeDefault()
	{
		EnvironmentProfile profile;

		// Seeded from Models/HorizonColor.hccv.
		profile.skyHorizon = MakeEnvironmentCurve({
			{ 0.1501f, Vector4(0.0076f, 0.0082f, 0.0120f, 1.0f) },
			{ 0.2468f, Vector4(0.4745f, 0.1373f, 0.1137f, 1.0f) },
			{ 0.2975f, Vector4(0.9964f, 0.6000f, 0.2000f, 1.0f) },
			{ 0.3762f, Vector4(0.9964f, 0.6039f, 0.3000f, 1.0f) },
			{ 0.4426f, Vector4(0.6980f, 0.9451f, 1.0000f, 1.0f) },
			{ 0.5074f, Vector4(0.4834f, 0.8898f, 1.0000f, 1.0f) },
			{ 0.8072f, Vector4(0.0464f, 0.1636f, 0.2796f, 1.0f) },
			{ 0.9688f, Vector4(0.0078f, 0.0078f, 0.0118f, 1.0f) },
		});

		// Seeded from Models/ZenithColor.hccv.
		profile.skyZenith = MakeEnvironmentCurve({
			{ 0.0000f, Vector4(0.0000f, 0.0000f, 0.0000f, 1.0f) },
			{ 0.0533f, Vector4(0.0000f, 0.0000f, 0.0000f, 1.0f) },
			{ 0.1882f, Vector4(0.0784f, 0.0627f, 0.0784f, 1.0f) },
			{ 0.2337f, Vector4(0.2235f, 0.0980f, 0.0941f, 1.0f) },
			{ 0.2856f, Vector4(0.2902f, 0.1412f, 0.1176f, 1.0f) },
			{ 0.3453f, Vector4(0.0980f, 0.1373f, 0.1804f, 1.0f) },
			{ 0.4321f, Vector4(0.0431f, 0.0863f, 0.2039f, 1.0f) },
			{ 0.7243f, Vector4(0.0235f, 0.0471f, 0.1216f, 1.0f) },
			{ 0.9893f, Vector4(0.0000f, 0.0000f, 0.0000f, 1.0f) },
		});

		// Seeded from Models/AmbientColor.hccv.
		profile.ambient = MakeEnvironmentCurve({
			{ 0.1029f, Vector4(0.0140f, 0.0140f, 0.0140f, 0.9973f) },
			{ 0.1707f, Vector4(0.0237f, 0.0163f, 0.0094f, 1.0000f) },
			{ 0.2159f, Vector4(0.0427f, 0.0345f, 0.0224f, 1.0000f) },
			{ 0.3617f, Vector4(0.0330f, 0.0370f, 0.0430f, 0.9973f) },
			// Daylight ambient lifted and de-blued a little: shadowed ground under the canopy read as
			// murky blue-green next to the sunlit meadow.
			{ 0.5003f, Vector4(0.0360f, 0.0455f, 0.0610f, 0.9990f) },
			{ 1.0000f, Vector4(0.0157f, 0.0157f, 0.0157f, 0.9961f) },
		});

		// Lit side of the cloud layer. Symmetric warm keys around sunrise (0.2) and sunset (0.8): the
		// CloudColor.hccv seed had a dark brown-orange dawn and no dusk key at all, so dusk clouds
		// just faded from white to grey against a bright sunset sky.
		profile.clouds = MakeEnvironmentCurve({
			{ 0.1500f, Vector4(0.0550f, 0.0580f, 0.0850f, 1.0f) },
			{ 0.2100f, Vector4(0.8500f, 0.4500f, 0.3200f, 1.0f) },
			{ 0.2600f, Vector4(1.0000f, 0.7200f, 0.5400f, 1.0f) },
			{ 0.3400f, Vector4(0.9700f, 0.9500f, 0.9300f, 1.0f) },
			{ 0.5003f, Vector4(0.9479f, 0.9479f, 0.9479f, 1.0f) },
			{ 0.6600f, Vector4(0.9700f, 0.9500f, 0.9300f, 1.0f) },
			{ 0.7400f, Vector4(1.0000f, 0.7000f, 0.5200f, 1.0f) },
			{ 0.7900f, Vector4(0.8500f, 0.4300f, 0.3200f, 1.0f) },
			{ 0.8500f, Vector4(0.0550f, 0.0580f, 0.0850f, 1.0f) },
		});

		// Formerly hardcoded in SkyComponent::UpdateLighting. SkyComponent still blends sun and
		// moon by the sun's height.
		profile.sun = MakeEnvironmentCurve({ { 0.0f, Vector4(1.0f, 0.95f, 0.9f, 1.0f) }, { 1.0f, Vector4(1.0f, 0.95f, 0.9f, 1.0f) } });
		profile.moon = MakeEnvironmentCurve({ { 0.0f, Vector4(0.3f, 0.4f, 0.65f, 0.12f) }, { 1.0f, Vector4(0.3f, 0.4f, 0.65f, 0.12f) } });

		// rgb = fog ambient radiance, a = density multiplier. The dawn and dusk keys stay well below
		// the sky's own warmth: fog this bright washes the whole scene to flat sepia and hides the sky,
		// and it only takes a hint of warmth for the haze to read as low sun. The neighbouring morning
		// and afternoon keys pull the tint back to daylight quickly, so the warm cast stays an event.
		profile.fog = MakeEnvironmentCurve({
			{ 0.0f, Vector4(0.02f, 0.035f, 0.07f, 1.0f) },  // Night
			{ 0.2f, Vector4(0.06f, 0.07f, 0.11f, 1.05f) },  // Pre-dawn
			{ 0.27f, Vector4(0.6f, 0.45f, 0.36f, 1.15f) },  // Dawn
			{ 0.35f, Vector4(0.58f, 0.65f, 0.8f, 1.0f) },   // Morning
			{ 0.5f, Vector4(0.55f, 0.7f, 0.9f, 0.9f) },     // Midday
			{ 0.65f, Vector4(0.58f, 0.65f, 0.8f, 1.0f) },   // Afternoon
			{ 0.73f, Vector4(0.6f, 0.43f, 0.34f, 1.15f) },  // Dusk
			{ 0.8f, Vector4(0.06f, 0.07f, 0.11f, 1.05f) },  // After dusk
			{ 1.0f, Vector4(0.02f, 0.035f, 0.07f, 1.0f) },  // Night
		});

		// rgb = sun colour inside the fog, a = shaft multiplier. Low-sun keys are strongly saturated
		// on purpose: the shaft core is bright enough for ACES to push it toward white, so a pale
		// tint would read as plain white light.
		profile.sunScatter = MakeEnvironmentCurve({
			{ 0.0f, Vector4(0.3f, 0.4f, 0.65f, 0.3f) },     // Night (moon)
			{ 0.2f, Vector4(0.3f, 0.4f, 0.65f, 0.3f) },     // Pre-dawn (moon)
			{ 0.23f, Vector4(1.0f, 0.42f, 0.18f, 0.8f) },   // Sunrise
			{ 0.3f, Vector4(1.0f, 0.62f, 0.32f, 1.0f) },    // Morning
			{ 0.5f, Vector4(1.0f, 0.93f, 0.8f, 0.35f) },    // Midday
			{ 0.7f, Vector4(1.0f, 0.58f, 0.28f, 1.0f) },    // Evening
			{ 0.77f, Vector4(1.0f, 0.4f, 0.16f, 0.8f) },    // Sunset
			{ 0.8f, Vector4(0.3f, 0.4f, 0.65f, 0.3f) },     // After dusk (moon)
			{ 1.0f, Vector4(0.3f, 0.4f, 0.65f, 0.3f) },     // Night (moon)
		});

		// rgb = distance fog colour, a = opacity. Off by default (end <= start); when a profile turns it
		// on without authoring a curve, distant geometry fades into the horizon colour.
		profile.distanceFog = profile.skyHorizon;

		// rgb = radiance of the haze in canopy shade, a = density multiplier. Always cooler than the sunlit haze next
		// to it: the contrast of the two is what separates near trees from far ones.
		profile.canopyHaze = MakeEnvironmentCurve({
			{ 0.0f, Vector4(0.012f, 0.022f, 0.045f, 1.0f) },  // Night
			{ 0.2f, Vector4(0.02f, 0.032f, 0.06f, 1.2f) },    // Pre-dawn
			{ 0.28f, Vector4(0.07f, 0.11f, 0.20f, 1.4f) },    // Dawn
			{ 0.38f, Vector4(0.07f, 0.17f, 0.28f, 1.1f) },    // Morning
			{ 0.5f, Vector4(0.07f, 0.19f, 0.29f, 0.9f) },     // Midday
			{ 0.64f, Vector4(0.07f, 0.17f, 0.28f, 1.1f) },    // Afternoon
			{ 0.73f, Vector4(0.08f, 0.11f, 0.21f, 1.4f) },    // Dusk
			{ 0.8f, Vector4(0.02f, 0.032f, 0.06f, 1.2f) },    // After dusk
			{ 1.0f, Vector4(0.012f, 0.022f, 0.045f, 1.0f) },  // Night
		});

		return profile;
	}

	const std::shared_ptr<const EnvironmentProfile>& EnvironmentProfile::GetDefault()
	{
		static const std::shared_ptr<const EnvironmentProfile> s_default = std::make_shared<const EnvironmentProfile>(MakeDefault());
		return s_default;
	}
}
