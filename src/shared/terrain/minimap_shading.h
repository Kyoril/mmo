// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "terrain/constants.h"
#include "terrain/water_lookup.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <limits>
#include <optional>
#include <vector>

namespace mmo
{
	namespace terrain
	{
		/// @brief Pure colour and water-field maths for baking minimap tiles.
		///
		/// @remark Deliberately free of any dependency on the terrain library itself (only base, math and
		///			header-only terrain helpers) so it compiles into the headless terrain_tests target.
		///
		/// @remark The minimap baker renders a page top-down into a G-buffer and shades it on the CPU: land
		///			gets fixed relief lighting from the G-buffer normals, water is drawn analytically from the
		///			page's water data rather than rendered, which is what lets it have depth-dependent colour,
		///			rounded shorelines and foam instead of a flat, 4 m-blocky placeholder.
		namespace minimap_shading
		{
			/// @brief A linear RGB colour.
			struct Rgb
			{
				float r{ 0.0f };
				float g{ 0.0f };
				float b{ 0.0f };
			};

			inline float Clamp01(const float value)
			{
				return std::clamp(value, 0.0f, 1.0f);
			}

			inline float Smoothstep(const float edge0, const float edge1, const float value)
			{
				const float t = Clamp01((value - edge0) / (edge1 - edge0));
				return t * t * (3.0f - 2.0f * t);
			}

			inline Rgb Lerp(const Rgb& a, const Rgb& b, const float t)
			{
				return Rgb{ a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t };
			}

			inline Rgb Scale(const Rgb& c, const float s)
			{
				return Rgb{ c.r * s, c.g * s, c.b * s };
			}

			inline Rgb Multiply(const Rgb& a, const Rgb& b)
			{
				return Rgb{ a.r * b.r, a.g * b.g, a.b * b.b };
			}

			/// @brief Gamma 2.2 decode, matching the rest of the bake code.
			inline float SrgbToLinear(const float value)
			{
				return std::pow(Clamp01(value), 2.2f);
			}

			/// @brief Gamma 2.2 encode, matching the rest of the bake code.
			inline float LinearToSrgb(const float value)
			{
				return std::pow(Clamp01(value), 1.0f / 2.2f);
			}

			/// @brief Builds a linear colour from 8-bit sRGB components, the way palettes are written below.
			inline Rgb FromSrgb8(const uint8 r, const uint8 g, const uint8 b)
			{
				return Rgb{ SrgbToLinear(r / 255.0f), SrgbToLinear(g / 255.0f), SrgbToLinear(b / 255.0f) };
			}

			/// @brief Deterministic hash of an integer lattice point to [0, 1).
			inline float Hash2(const int32 x, const int32 z)
			{
				uint32 h = static_cast<uint32>(x) * 0x8da6b343u ^ static_cast<uint32>(z) * 0xd8163841u;
				h ^= h >> 13;
				h *= 0x5bd1e995u;
				h ^= h >> 15;
				return static_cast<float>(h & 0x00ffffffu) / static_cast<float>(0x01000000u);
			}

			/// @brief Smooth value noise in [0, 1], continuous across page borders (world coordinates).
			inline float ValueNoise(const float x, const float z)
			{
				const float fx = std::floor(x);
				const float fz = std::floor(z);
				const int32 ix = static_cast<int32>(fx);
				const int32 iz = static_cast<int32>(fz);
				const float tx = x - fx;
				const float tz = z - fz;
				const float sx = tx * tx * (3.0f - 2.0f * tx);
				const float sz = tz * tz * (3.0f - 2.0f * tz);

				const float a = Hash2(ix, iz);
				const float b = Hash2(ix + 1, iz);
				const float c = Hash2(ix, iz + 1);
				const float d = Hash2(ix + 1, iz + 1);
				return (a + (b - a) * sx) + ((c + (d - c) * sx) - (a + (b - a) * sx)) * sz;
			}

			/// @brief Fractal value noise in [0, 1].
			inline float Fbm(float x, float z, const int32 octaves)
			{
				float sum = 0.0f;
				float amplitude = 0.5f;
				float total = 0.0f;
				for (int32 i = 0; i < octaves; ++i)
				{
					sum += ValueNoise(x, z) * amplitude;
					total += amplitude;
					amplitude *= 0.5f;
					// Rotate a little per octave so lattice axes do not line up into a grid look.
					const float rx = x * 1.6f + z * 1.2f;
					const float rz = -x * 1.2f + z * 1.6f;
					x = rx + 17.3f;
					z = rz - 9.1f;
				}

				return sum / total;
			}

			/// @brief How a liquid type looks on the minimap.
			struct WaterLook
			{
				/// @brief Colour of the liquid body where it is very shallow.
				Rgb shallow;
				/// @brief Colour of the liquid body where it is deep.
				Rgb deep;
				/// @brief Colour of the shoreline foam (or, for lava, the glowing rim).
				Rgb foam;
				/// @brief Depth in world units at which the body is ~63% of the way to the deep colour.
				float depthScale{ 4.0f };
				/// @brief How much of the floor shows through very shallow liquid, [0, 1].
				float clarity{ 0.5f };
				/// @brief Water depth (world units) over which the foam fades out.
				float foamDepth{ 0.4f };
				/// @brief Distance from the shoreline (world units) over which the foam fades out.
				float foamDistance{ 1.2f };
				/// @brief Strength of the ripple brightness variation, [0, 1].
				float rippleStrength{ 0.08f };
				/// @brief Distance on land (world units) over which the wet/scorched bank fades out.
				float bankDistance{ 1.6f };
				/// @brief Brightness factor of the bank right at the shoreline.
				float bankDarkening{ 0.7f };
				/// @brief Tint added to the bank right at the shoreline (lava glow); black for none.
				Rgb bankTint;
			};

			/// @brief The minimap look of a liquid type. None falls back to plain water.
			inline WaterLook LookFor(const WaterType type)
			{
				WaterLook look;
				switch (type)
				{
				case WaterType::Ocean:
					look.shallow = FromSrgb8(70, 176, 178);
					look.deep = FromSrgb8(14, 46, 98);
					look.foam = FromSrgb8(226, 242, 240);
					look.depthScale = 7.0f;
					look.clarity = 0.4f;
					look.foamDepth = 0.6f;
					look.foamDistance = 2.2f;
					look.rippleStrength = 0.1f;
					look.bankDistance = 2.4f;
					look.bankDarkening = 0.74f;
					break;
				case WaterType::Lava:
					look.shallow = FromSrgb8(255, 184, 52);
					look.deep = FromSrgb8(196, 44, 8);
					look.foam = FromSrgb8(255, 236, 140);
					look.depthScale = 1.5f;
					look.clarity = 0.0f;
					look.foamDepth = 0.3f;
					look.foamDistance = 1.6f;
					look.rippleStrength = 0.0f;
					look.bankDistance = 3.5f;
					look.bankDarkening = 0.35f;
					look.bankTint = FromSrgb8(120, 30, 0);
					break;
				case WaterType::Slime:
					look.shallow = FromSrgb8(150, 206, 62);
					look.deep = FromSrgb8(44, 104, 26);
					look.foam = FromSrgb8(206, 246, 128);
					look.depthScale = 2.5f;
					look.clarity = 0.25f;
					look.foamDepth = 0.3f;
					look.foamDistance = 1.0f;
					look.rippleStrength = 0.05f;
					look.bankDistance = 1.6f;
					look.bankDarkening = 0.72f;
					look.bankTint = FromSrgb8(20, 40, 0);
					break;
				case WaterType::None:
				case WaterType::Water:
				default:
					look.shallow = FromSrgb8(76, 164, 170);
					look.deep = FromSrgb8(24, 70, 120);
					look.foam = FromSrgb8(214, 236, 234);
					look.depthScale = 3.5f;
					look.clarity = 0.55f;
					look.foamDepth = 0.35f;
					look.foamDistance = 1.2f;
					look.rippleStrength = 0.08f;
					look.bankDistance = 1.6f;
					look.bankDarkening = 0.7f;
					break;
				}

				return look;
			}

			/// @brief Shades a pixel of liquid.
			/// @param look The liquid's look.
			/// @param floor The (already shaded) colour of whatever lies under the liquid.
			/// @param type The liquid type (lava and slime get their own surface pattern).
			/// @param depth Liquid depth over the floor in world units (0 at the shoreline).
			/// @param shoreDistance Distance to the nearest dry pixel in world units.
			/// @param worldX World X of the pixel, for the surface pattern.
			/// @param worldZ World Z of the pixel, for the surface pattern.
			inline Rgb ShadeWater(const WaterLook& look, const Rgb& floor, const WaterType type, const float depth,
				const float shoreDistance, const float worldX, const float worldZ)
			{
				const float d = std::max(depth, 0.0f);
				const float t = 1.0f - std::exp(-d / look.depthScale);

				Rgb body = Lerp(look.shallow, look.deep, t);

				// Very shallow liquid shows the floor, mostly desaturated and tinted by the liquid, so grass
				// under a flooded bank reads as a shallow, not as green patches in the water.
				const float floorLuminance = floor.r * 0.2126f + floor.g * 0.7152f + floor.b * 0.0722f;
				const Rgb mutedFloor = Lerp(floor, Rgb{ floorLuminance, floorLuminance, floorLuminance }, 0.65f);
				const float seeThrough = look.clarity * (1.0f - t) * (1.0f - t);
				body = Lerp(body, Multiply(mutedFloor, Scale(look.shallow, 1.7f)), seeThrough);

				if (type == WaterType::Lava)
				{
					// Dark cooling crust plates with glowing cracks between them; the crust thins toward
					// the rim where the lava is hottest.
					const float plates = Fbm(worldX * 0.16f, worldZ * 0.16f, 4);
					const float cracks = 1.0f - std::abs(Fbm(worldX * 0.11f + 40.0f, worldZ * 0.11f, 3) * 2.0f - 1.0f);
					const float crust = Smoothstep(0.42f, 0.62f, plates) * (1.0f - Smoothstep(0.82f, 0.95f, cracks));
					const float rim = 1.0f - Smoothstep(0.0f, 3.0f, shoreDistance);
					body = Lerp(body, FromSrgb8(46, 22, 18), crust * 0.85f * (1.0f - rim));
				}
				else if (type == WaterType::Slime)
				{
					const float bubbles = Smoothstep(0.72f, 0.8f, ValueNoise(worldX * 0.9f, worldZ * 0.9f));
					body = Lerp(body, look.foam, bubbles * 0.35f);
				}

				// Gentle ripples, stretched a little so open water does not look like noise.
				if (look.rippleStrength > 0.0f)
				{
					const float ripple = Fbm(worldX * 0.22f, worldZ * 0.45f, 3) * 2.0f - 1.0f;
					body = Scale(body, 1.0f + ripple * look.rippleStrength);
				}

				// Foam hugging the shoreline, broken up so it does not read as a stroked outline.
				const float byDepth = 1.0f - Smoothstep(0.0f, look.foamDepth, d);
				const float byDistance = 1.0f - Smoothstep(0.0f, look.foamDistance, shoreDistance);
				const float breakup = Smoothstep(0.25f, 0.65f, Fbm(worldX * 0.35f, worldZ * 0.35f, 2));
				const float wash = Clamp01(std::max(byDepth * 0.8f, byDistance) * (0.45f + 0.55f * breakup));
				// Plus a thin, nearly solid line right at the waterline, which is what makes the shore
				// read crisply at minimap scale.
				const float line = 1.0f - Smoothstep(0.35f, 1.0f, shoreDistance);
				const float foam = std::max(wash * 0.8f, line * 0.9f);
				return Lerp(body, look.foam, foam);
			}

			/// @brief Darkens (wet sand) or scorches (lava) land right next to the liquid.
			/// @param land The shaded land colour.
			/// @param look The look of the nearest liquid.
			/// @param distanceToWater Distance to the nearest liquid pixel in world units.
			inline Rgb ShadeBank(const Rgb& land, const WaterLook& look, const float distanceToWater)
			{
				const float s = 1.0f - Smoothstep(0.0f, look.bankDistance, distanceToWater);
				if (s <= 0.0f)
				{
					return land;
				}

				const Rgb darkened = Scale(land, 1.0f + (look.bankDarkening - 1.0f) * s);
				return Rgb{ darkened.r + look.bankTint.r * s, darkened.g + look.bankTint.g * s, darkened.b + look.bankTint.b * s };
			}

			/// @brief Fixed relief lighting: a sun from the north-west, normalised so flat ground keeps its
			///			albedo exactly. Slopes facing the sun brighten, slopes facing away darken.
			/// @param nx World-space normal X.
			/// @param ny World-space normal Y (up).
			/// @param nz World-space normal Z (south; north is -Z).
			/// @return The brightness factor to multiply the albedo with.
			inline float ReliefLight(const float nx, const float ny, const float nz)
			{
				constexpr float ambient = 0.32f;
				constexpr float diffuse = 0.68f;

				// Normalised (-1, 1.5, -1): north-west, about 47 degrees up.
				constexpr float lx = -0.5145f;
				constexpr float ly = 0.7717f;
				constexpr float lz = -0.5145f;

				const float length = std::sqrt(nx * nx + ny * ny + nz * nz);
				if (length < 1.0e-4f)
				{
					return 1.0f;
				}

				const float nDotL = std::max((nx * lx + ny * ly + nz * lz) / length, 0.0f);
				const float factor = (ambient + diffuse * nDotL) / (ambient + diffuse * ly);
				return std::clamp(factor, 0.45f, 1.3f);
			}

			/// @brief Makes slopes stand out more than they do in the world: seen from straight above and a metre
			///			per pixel, a bank of a few metres would otherwise be hardly visible.
			/// @param nx World-space normal X.
			/// @param ny World-space normal Y (up).
			/// @param nz World-space normal Z (south; north is -Z).
			/// @return The brightness factor of ReliefLight for ground that is TerrainExaggeration times as high.
			inline float TerrainReliefLight(const float nx, const float ny, const float nz)
			{
				constexpr float TerrainExaggeration = 1.7f;
				return ReliefLight(nx * TerrainExaggeration, ny, nz * TerrainExaggeration);
			}

			/// @brief The crown of a tree as seen from above, in page-local world units.
			struct TreeCrown
			{
				/// @brief Page-local X of the trunk.
				float x{ 0.0f };
				/// @brief Page-local Z of the trunk.
				float z{ 0.0f };
				/// @brief Radius of the crown.
				float radius{ 0.0f };
				/// @brief Height of the tree.
				float height{ 0.0f };
			};

			/// @brief Where a page is covered by trees.
			struct Woodland
			{
				/// @brief How much of the sky the crowns above a pixel hide, [0, 1]. Empty for a page without trees.
				std::vector<float> cover;
				/// @brief Height of the crowns' upper side in world units, 0 beside them.
				std::vector<float> top;
			};

			/// @brief Lays the crowns of all trees over a page.
			/// @param crowns The trees in and around the page; those beyond its edges reach into it with their crowns.
			/// @param size Edge length of the image in pixels.
			/// @param metresPerPixel World units per pixel.
			/// @remark Each crown is a dome that thins out towards its rim, so a group of trees becomes one soft shape.
			inline Woodland CoverWithTrees(const std::vector<TreeCrown>& crowns, const uint32 size, const float metresPerPixel)
			{
				Woodland result;
				if (crowns.empty())
				{
					return result;
				}

				const size_t pixelCount = static_cast<size_t>(size) * size;
				std::vector<float> open(pixelCount, 1.0f);
				result.top.assign(pixelCount, 0.0f);

				for (const TreeCrown& crown : crowns)
				{
					if (crown.radius <= 0.0f)
					{
						continue;
					}

					const auto toPixel = [size, metresPerPixel](const float position)
					{
						return static_cast<int32>(std::floor(std::clamp(position / metresPerPixel, -1.0f, static_cast<float>(size))));
					};
					const int32 minX = std::max(toPixel(crown.x - crown.radius), 0);
					const int32 maxX = std::min(toPixel(crown.x + crown.radius), static_cast<int32>(size) - 1);
					const int32 minZ = std::max(toPixel(crown.z - crown.radius), 0);
					const int32 maxZ = std::min(toPixel(crown.z + crown.radius), static_cast<int32>(size) - 1);
					for (int32 pz = minZ; pz <= maxZ; ++pz)
					{
						for (int32 px = minX; px <= maxX; ++px)
						{
							const float dx = (static_cast<float>(px) + 0.5f) * metresPerPixel - crown.x;
							const float dz = (static_cast<float>(pz) + 0.5f) * metresPerPixel - crown.z;
							const float inside = 1.0f - (dx * dx + dz * dz) / (crown.radius * crown.radius);
							if (inside <= 0.0f)
							{
								continue;
							}

							const size_t i = static_cast<size_t>(pz) * size + static_cast<size_t>(px);
							open[i] *= 1.0f - 0.85f * Smoothstep(0.0f, 0.55f, inside);
							result.top[i] = std::max(result.top[i], crown.height * (0.55f + 0.45f * std::sqrt(inside)));
						}
					}
				}

				result.cover.resize(pixelCount);
				std::transform(open.begin(), open.end(), result.cover.begin(), [](const float value) { return 1.0f - value; });
				return result;
			}

			/// @brief Tints ground below trees and gives the wood a soft relief, without hiding what lies below.
			///
			/// @remark The map shows no single trees on purpose: they would cover the ways and places below them. A wood
			///			is a deeper green through which the ground stays visible, so the open rooms between the trees and
			///			the way through them can be told apart.
			/// @param land The shaded colour of the ground.
			/// @param woodland The trees of the page.
			/// @param size Edge length of the image in pixels.
			/// @param px Column of the pixel.
			/// @param pz Row of the pixel.
			/// @param metresPerPixel World units per pixel.
			inline Rgb ShadeWoodland(const Rgb& land, const Woodland& woodland, const uint32 size, const uint32 px, const uint32 pz, const float metresPerPixel)
			{
				if (woodland.cover.empty())
				{
					return land;
				}

				const auto index = [size](const int32 x, const int32 z)
				{
					const int32 last = static_cast<int32>(size) - 1;
					return static_cast<size_t>(std::clamp(z, 0, last)) * size + static_cast<size_t>(std::clamp(x, 0, last));
				};
				const int32 x = static_cast<int32>(px);
				const int32 z = static_cast<int32>(pz);
				const float cover = woodland.cover[index(x, z)];

				// The sun stands in the north-west: the wood throws a narrow shade on the open ground south-east of it.
				const int32 reach = std::max(static_cast<int32>(std::lround(2.5f / metresPerPixel)), 1);
				const float shade = std::max(woodland.cover[index(x - reach, z - reach)] - cover, 0.0f);
				const Rgb open = Scale(land, 1.0f - 0.3f * shade);
				if (cover <= 0.0f)
				{
					return open;
				}

				// Crowns bulge: brighter on their north-western side, darker on the other.
				const int32 step = std::max(static_cast<int32>(std::lround(1.0f / metresPerPixel)), 1);
				const float run = 2.0f * static_cast<float>(step) * metresPerPixel;
				const float slopeX = (woodland.top[index(x + step, z)] - woodland.top[index(x - step, z)]) / run;
				const float slopeZ = (woodland.top[index(x, z + step)] - woodland.top[index(x, z - step)]) / run;
				const float light = std::clamp(1.0f + 0.10f * (slopeX + slopeZ), 0.80f, 1.22f);

				constexpr Rgb leaves{ 0.50f, 0.66f, 0.44f };
				return Lerp(open, Scale(Multiply(land, leaves), light), cover);
			}

			/// @brief The vertex shading a whole page was filled with, as opposed to shading painted on it.
			///
			/// @remark Some areas were authored on a grey fill, which halves the brightness of every page
			///			in them. On the map that shows as a hard-edged dark block, so the bake divides the
			///			terrain by this and keeps only what was painted on top.
			/// @param colors Packed vertex colours of the page (0xAARRGGBB).
			/// @return The colour which more than half of the vertices share, or white when there is no such fill.
			///         Villages and farms are painted over a good part of their page, so do not ask for more.
			inline Rgb BaseShade(std::vector<uint32> colors)
			{
				constexpr Rgb white{ 1.0f, 1.0f, 1.0f };
				if (colors.empty())
				{
					return white;
				}

				// A colour held by most of the vertices is always the median one.
				const auto middle = colors.begin() + static_cast<std::ptrdiff_t>(colors.size() / 2);
				std::nth_element(colors.begin(), middle, colors.end());
				const uint32 fill = *middle;
				const auto count = std::count(colors.begin(), colors.end(), fill);
				if (static_cast<double>(count) < static_cast<double>(colors.size()) * 0.5)
				{
					return white;
				}

				// Never brighten by more than four times: a black page is meant to be black.
				const auto channel = [fill](const uint32 shift)
				{
					return std::max(static_cast<float>((fill >> shift) & 0xffu) / 255.0f, 0.25f);
				};
				return Rgb{ channel(16), channel(8), channel(0) };
			}

			/// @brief The vertex shading below everything painted on a page, which may fade from one fill to another.
			struct PageFill
			{
				Rgb from{ 1.0f, 1.0f, 1.0f };
				Rgb to{ 1.0f, 1.0f, 1.0f };

				/// @brief The fill below a point of the page.
				/// @param color The vertex colour of the page at that point.
				/// @return The colour between both fills which comes closest to the given one. Paint that is darker or
				///			brighter than both of them stands out, a shade between them counts as part of the fade.
				Rgb At(const Rgb& color) const
				{
					const Rgb span{ to.r - from.r, to.g - from.g, to.b - from.b };
					const float squaredLength = span.r * span.r + span.g * span.g + span.b * span.b;
					if (squaredLength < 1.0e-6f)
					{
						return from;
					}

					const float along = (color.r - from.r) * span.r + (color.g - from.g) * span.g + (color.b - from.b) * span.b;
					return Lerp(from, to, std::clamp(along / squaredLength, 0.0f, 1.0f));
				}
			};

			/// @brief Finds the fill of a page. A page at the end of a region that was filled with a shade fades to
			///			the fill of the pages beyond, and that one covers a whole edge of the page.
			/// @param colors Packed vertex colours of the page (0xAARRGGBB), row by row.
			/// @param side Number of vertices per row and column.
			/// @param colorsAround Gives the vertex colours of the pages at a distance (in pages), in any order. Only asked when
			///			the page is painted so completely that nothing of its own fill is left: then it has the fill of its
			///			neighbours, or of the pages behind them when those are painted as well.
			/// @return Both ends of the fade, or the same shade twice when the page has only one fill.
			inline PageFill FindPageFill(const std::vector<uint32>& colors, const uint32 side, const std::function<std::vector<uint32>(uint32)>& colorsAround = {})
			{
				const Rgb base = BaseShade(colors);
				PageFill result{ base, base };
				if (side < 2 || colors.size() != static_cast<size_t>(side) * side)
				{
					return result;
				}

				// The most frequent colour, if the given share of the list comes close to it. A page that is painted from
				// edge to edge keeps next to nothing of its fill, but the paint is shaded a little around it.
				const auto findFill = [](std::vector<uint32> list, const double share, const int32 tolerance) -> std::optional<uint32>
				{
					std::sort(list.begin(), list.end());
					uint32 fill = 0;
					std::ptrdiff_t best = 0;
					for (auto first = list.begin(); first != list.end();)
					{
						const auto last = std::upper_bound(first, list.end(), *first);
						if (last - first > best)
						{
							best = last - first;
							fill = *first;
						}
						first = last;
					}

					const auto isClose = [fill, tolerance](const uint32 color)
					{
						for (const uint32 shift : { 16u, 8u, 0u })
						{
							if (std::abs(static_cast<int32>((color >> shift) & 0xffu) - static_cast<int32>((fill >> shift) & 0xffu)) > tolerance)
							{
								return false;
							}
						}
						return true;
					};
					if (static_cast<double>(std::count_if(list.begin(), list.end(), isClose)) < static_cast<double>(list.size()) * share)
					{
						return std::nullopt;
					}
					return fill;
				};

				// In the corner of a region the fade leaves a fifth of the page to the fill itself.
				constexpr double fillShare = 0.1;
				constexpr int32 fillTolerance = 6;
				constexpr double edgeShare = 0.9;
				const std::optional<uint32> fill = findFill(colors, fillShare, fillTolerance);
				if (!fill)
				{
					// Far enough for a region of five by five pages, and every step further out costs more pages to load.
					constexpr uint32 maxDistance = 3;
					for (uint32 distance = 1; colorsAround && distance <= maxDistance; ++distance)
					{
						std::vector<uint32> around = colorsAround(distance);
						const std::optional<uint32> fillAround = around.empty() ? std::nullopt : findFill(std::move(around), fillShare, fillTolerance);
						if (fillAround)
						{
							result.from = BaseShade({ *fillAround });
							result.to = result.from;
							break;
						}
					}
					return result;
				}

				for (uint32 edge = 0; edge < 4; ++edge)
				{
					std::vector<uint32> line;
					line.reserve(side);
					for (uint32 i = 0; i < side; ++i)
					{
						const uint32 fixed = edge % 2 == 0 ? 0 : side - 1;
						line.push_back(edge < 2 ? colors[static_cast<size_t>(i) * side + fixed] : colors[static_cast<size_t>(fixed) * side + i]);
					}

					const std::optional<uint32> beyond = findFill(std::move(line), edgeShare, 0);
					if (beyond && *beyond != *fill)
					{
						result.from = BaseShade({ *fill });
						result.to = BaseShade({ *beyond });
						return result;
					}
				}

				// No fade. Paint in many tones can cover most of a page, its fill is still the colour that stands out.
				result.from = BaseShade({ *fill });
				result.to = result.from;
				return result;
			}

			/// @brief The water-quad grid coordinate (0..127 per page axis) of a quad as mask lookup input.
			inline bool QuadHasWater(const water_lookup::PageWaterView& view, const int32 gx, const int32 gz)
			{
				constexpr int32 quadsPerSide = static_cast<int32>(constants::TilesPerPage * water_lookup::QuadsPerTileSide);
				const int32 cx = std::clamp(gx, 0, quadsPerSide - 1);
				const int32 cz = std::clamp(gz, 0, quadsPerSide - 1);
				return water_lookup::HasWaterAtQuad(view,
					static_cast<uint32>(cx) / water_lookup::QuadsPerTileSide, static_cast<uint32>(cz) / water_lookup::QuadsPerTileSide,
					static_cast<uint32>(cx) % water_lookup::QuadsPerTileSide, static_cast<uint32>(cz) % water_lookup::QuadsPerTileSide);
			}

			/// @brief Smoothed water presence at a page-local position: the quad mask bilinearly
			///			interpolated between quad centres. Its 0.5 iso-line runs along straight mask edges
			///			exactly and cuts the stair-step corners of diagonal edges, which is what turns the
			///			4 m-blocky mask into a rounded shoreline.
			/// @return Presence in [0, 1]; 0.5 is the shoreline.
			inline float WaterPresence(const water_lookup::PageWaterView& view, const float localX, const float localZ)
			{
				const float u = localX / water_lookup::QuadSize - 0.5f;
				const float v = localZ / water_lookup::QuadSize - 0.5f;
				const float fu = std::floor(u);
				const float fv = std::floor(v);
				const int32 gx = static_cast<int32>(fu);
				const int32 gz = static_cast<int32>(fv);
				const float tx = u - fu;
				const float tz = v - fv;

				const float a = QuadHasWater(view, gx, gz) ? 1.0f : 0.0f;
				const float b = QuadHasWater(view, gx + 1, gz) ? 1.0f : 0.0f;
				const float c = QuadHasWater(view, gx, gz + 1) ? 1.0f : 0.0f;
				const float d = QuadHasWater(view, gx + 1, gz + 1) ? 1.0f : 0.0f;
				return (a + (b - a) * tx) + ((c + (d - c) * tx) - (a + (b - a) * tx)) * tz;
			}

			/// @brief Water surface height at a page-local position, bilinear over the page's water vertex grid.
			/// @remark Only meaningful where WaterPresence says there is water: the grid is zero elsewhere.
			inline float WaterSurfaceHeight(const water_lookup::PageWaterView& view, const float localX, const float localZ)
			{
				if (view.vertexHeights == nullptr)
				{
					return 0.0f;
				}

				constexpr int32 verticesPerSide = static_cast<int32>(constants::OuterVerticesPerPageSide);
				const float u = std::clamp(localX / water_lookup::QuadSize, 0.0f, static_cast<float>(verticesPerSide - 1));
				const float v = std::clamp(localZ / water_lookup::QuadSize, 0.0f, static_cast<float>(verticesPerSide - 1));
				const int32 x0 = std::min(static_cast<int32>(u), verticesPerSide - 2);
				const int32 z0 = std::min(static_cast<int32>(v), verticesPerSide - 2);
				const float tx = u - static_cast<float>(x0);
				const float tz = v - static_cast<float>(z0);

				const auto at = [&](const int32 x, const int32 z)
				{
					return view.vertexHeights[x + z * verticesPerSide];
				};

				const float top = at(x0, z0) + (at(x0 + 1, z0) - at(x0, z0)) * tx;
				const float bottom = at(x0, z0 + 1) + (at(x0 + 1, z0 + 1) - at(x0, z0 + 1)) * tx;
				return top + (bottom - top) * tz;
			}

			/// @brief Water surface height at a page-local position, averaged over only the water-carrying
			///			vertices around it. Use this near the shoreline: the plain bilinear blend pulls in the
			///			zero heights of dry vertices and sinks the surface along every mask edge.
			inline float WaterSurfaceHeightNearShore(const water_lookup::PageWaterView& view, const float localX, const float localZ)
			{
				if (view.vertexHeights == nullptr)
				{
					return 0.0f;
				}

				constexpr int32 verticesPerSide = static_cast<int32>(constants::OuterVerticesPerPageSide);
				const float u = std::clamp(localX / water_lookup::QuadSize, 0.0f, static_cast<float>(verticesPerSide - 1));
				const float v = std::clamp(localZ / water_lookup::QuadSize, 0.0f, static_cast<float>(verticesPerSide - 1));
				const int32 x0 = std::min(static_cast<int32>(u), verticesPerSide - 2);
				const int32 z0 = std::min(static_cast<int32>(v), verticesPerSide - 2);
				const float tx = u - static_cast<float>(x0);
				const float tz = v - static_cast<float>(z0);

				// A vertex carries water when any of the (up to four) quads sharing it does.
				const auto wet = [&](const int32 x, const int32 z)
				{
					return QuadHasWater(view, x - 1, z - 1) || QuadHasWater(view, x, z - 1) ||
						QuadHasWater(view, x - 1, z) || QuadHasWater(view, x, z);
				};

				float sum = 0.0f;
				float weightSum = 0.0f;
				const int32 xs[2] = { x0, x0 + 1 };
				const int32 zs[2] = { z0, z0 + 1 };
				const float wx[2] = { 1.0f - tx, tx };
				const float wz[2] = { 1.0f - tz, tz };
				for (int32 j = 0; j < 2; ++j)
				{
					for (int32 i = 0; i < 2; ++i)
					{
						if (!wet(xs[i], zs[j]))
						{
							continue;
						}

						// Keep a small floor on the weight so a corner sample still averages its wet neighbours.
						const float w = std::max(wx[i] * wz[j], 1.0e-3f);
						sum += view.vertexHeights[xs[i] + zs[j] * verticesPerSide] * w;
						weightSum += w;
					}
				}

				return weightSum > 0.0f ? sum / weightSum : WaterSurfaceHeight(view, localX, localZ);
			}

			/// @brief Distance in pixels from every pixel to the nearest pixel where `target` is true
			///			(0 on target pixels), using a two-pass 3-4 chamfer transform. Pixels that cannot reach
			///			any target get std::numeric_limits<float>::max().
			/// @param target size*size flags, row-major.
			/// @param size Edge length of the square image.
			/// @param nearest Optional: receives, per pixel, the index of the nearest target pixel (or -1).
			inline std::vector<float> ChamferDistance(const std::vector<uint8>& target, const uint32 size, std::vector<int32>* nearest = nullptr)
			{
				constexpr float infinity = std::numeric_limits<float>::max();
				std::vector<float> dist(static_cast<size_t>(size) * size, infinity);
				std::vector<int32> source(static_cast<size_t>(size) * size, -1);

				for (size_t i = 0; i < dist.size(); ++i)
				{
					if (target[i])
					{
						dist[i] = 0.0f;
						source[i] = static_cast<int32>(i);
					}
				}

				const auto relax = [&](const int32 x, const int32 y, const int32 nx, const int32 ny, const float cost)
				{
					if (nx < 0 || ny < 0 || nx >= static_cast<int32>(size) || ny >= static_cast<int32>(size))
					{
						return;
					}

					const size_t from = static_cast<size_t>(ny) * size + nx;
					const size_t to = static_cast<size_t>(y) * size + x;
					if (dist[from] != infinity && dist[from] + cost < dist[to])
					{
						dist[to] = dist[from] + cost;
						source[to] = source[from];
					}
				};

				// 3-4 chamfer weights scaled to pixel units.
				constexpr float straight = 1.0f;
				constexpr float diagonal = 4.0f / 3.0f;

				for (int32 y = 0; y < static_cast<int32>(size); ++y)
				{
					for (int32 x = 0; x < static_cast<int32>(size); ++x)
					{
						relax(x, y, x - 1, y, straight);
						relax(x, y, x, y - 1, straight);
						relax(x, y, x - 1, y - 1, diagonal);
						relax(x, y, x + 1, y - 1, diagonal);
					}
				}

				for (int32 y = static_cast<int32>(size) - 1; y >= 0; --y)
				{
					for (int32 x = static_cast<int32>(size) - 1; x >= 0; --x)
					{
						relax(x, y, x + 1, y, straight);
						relax(x, y, x, y + 1, straight);
						relax(x, y, x + 1, y + 1, diagonal);
						relax(x, y, x - 1, y + 1, diagonal);
					}
				}

				if (nearest)
				{
					*nearest = std::move(source);
				}

				return dist;
			}
		}
	}
}
