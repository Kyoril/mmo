// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "terrain/constants.h"
#include "terrain/water_lookup.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace mmo
{
	namespace terrain
	{
		/// @brief Builds the camera-centred ocean mask the GPU ocean renderer samples.
		///
		/// The mask is a square window of texels, one per water quad (water_lookup::QuadSize world
		/// units), snapped to the global quad grid so every texel covers exactly one quad. Each texel
		/// has two 8-bit channels:
		///  - R: 255 where the ocean is drawn, 0 where it is not.
		///  - G: water depth below the sea level, (seaLevel - terrainHeight) / DepthEncodeRange,
		///       clamped to [0, 1] and scaled to 255. 0 on land. Other water (a river's mouth) has
		///       R = 0 but keeps its depth, so the shore distance does not take its edge for a beach.
		///
		/// Texels are stored row by row along +Z, texels within a row along +X:
		/// `out[(tz * texelsPerSide + tx) * ChannelsPerTexel + channel]`. Texel (tx, tz) spans
		/// [originX + tx * TexelSize, originX + (tx + 1) * TexelSize) along X and likewise along Z.
		///
		/// @remark Dependency-free (base + header-only terrain constants) so terrain_tests, which links
		///			only base and math, covers it. Terrain::BuildOceanMask feeds it the live pages.
		namespace ocean_mask
		{
			/// @brief Bytes per texel (R and G).
			constexpr uint32 ChannelsPerTexel = 2;

			/// @brief Water depth, in world units, that encodes as G = 255. The renderer decodes
			///			depth = G / 255 * DepthEncodeRange.
			constexpr float DepthEncodeRange = 32.0f;

			/// @brief Water quads along one page side.
			constexpr uint32 QuadsPerPageSide = constants::TilesPerPage * water_lookup::QuadsPerTileSide;

			/// @brief World size of one texel (one water quad), in double precision so window
			///			origins snap exactly onto the quad grid.
			constexpr double TexelSize = constants::PageSize / static_cast<double>(QuadsPerPageSide);

			/// @brief R value of a texel on which the ocean is drawn.
			constexpr uint8 OceanDrawn = 255;

			/// @brief How many texels the ocean of a page the distant terrain stands in for stays away
			///			from a loaded page's quads without ocean whose ground lies below the sea level,
			///			straight across the border.
			/// @remark Nothing says where such a page has ocean, so it counts as ocean everywhere and its
			///			land hides it. But the renderer reads the mask at the vertices of its mesh, whose
			///			cells are about 2 % of the distance wide, and would carry that ocean over the
			///			border onto the low ground. Higher ground hides it, and there the ocean has to
			///			reach the border: it may be a coast.
			constexpr uint32 DistantCutTexels = 4;

			/// @brief What the terrain knows about the page under a texel.
			enum class PageState : uint8
			{
				/// @brief Off the map, or not prepared/streamed yet: treated as open ocean (the depth
				///			test against the distant terrain hides it under land).
				Unavailable,

				/// @brief Not prepared either, but the distant terrain draws its ground: open ocean, except
				///			beside low ground without ocean of a prepared page (see DistantCutTexels).
				DistantTerrain,

				/// @brief A page without a page file: open ocean everywhere.
				OceanPlaceholder,

				/// @brief A prepared page with real terrain and water data.
				Prepared
			};

			/// @brief Non-owning view of one page for the mask builder.
			struct PageSource
			{
				/// @brief The page's state.
				PageState state{ PageState::Unavailable };

				/// @brief The page's water arrays. Only read for PageState::Prepared.
				water_lookup::PageWaterView water;

				/// @brief OuterVerticesPerPageSide^2 outer terrain heights, page-local
				///			(index x + z * OuterVerticesPerPageSide). Only read for PageState::Prepared.
				///			May be null, in which case ocean quads encode full depth.
				const float* heights{ nullptr };
			};

			/// @brief Encodes the water depth below the sea level into the G channel.
			/// @param seaLevel World Y of the ocean surface.
			/// @param terrainHeight World Y of the terrain under the texel.
			/// @return 0 at or above the sea level, 255 at DepthEncodeRange or more below it.
			[[nodiscard]] inline uint8 EncodeDepth(const float seaLevel, const float terrainHeight)
			{
				const float normalized = std::clamp((seaLevel - terrainHeight) / DepthEncodeRange, 0.0f, 1.0f);
				return static_cast<uint8>(normalized * 255.0f + 0.5f);
			}

			/// @brief Computes the mask texels of one water quad of a page.
			/// @param page The page view.
			/// @param localQuadX Quad X within the page, [0, QuadsPerPageSide).
			/// @param localQuadZ Quad Z within the page, [0, QuadsPerPageSide).
			/// @param seaLevel World Y of the ocean surface.
			/// @param outR Receives the R channel.
			/// @param outG Receives the G channel.
			inline void EncodeQuad(const PageSource& page, const uint32 localQuadX, const uint32 localQuadZ, const float seaLevel, uint8& outR, uint8& outG)
			{
				if (page.state != PageState::Prepared)
				{
					// Placeholder pages are open ocean; unavailable pages are assumed to be.
					outR = OceanDrawn;
					outG = 255;
					return;
				}

				const uint32 tileX = localQuadX / water_lookup::QuadsPerTileSide;
				const uint32 tileZ = localQuadZ / water_lookup::QuadsPerTileSide;
				const uint32 qx = localQuadX % water_lookup::QuadsPerTileSide;
				const uint32 qz = localQuadZ % water_lookup::QuadsPerTileSide;

				// Presence is the quad mask; the type byte outlives erased quads (see water_lookup).
				if (!water_lookup::HasWaterAtQuad(page.water, tileX, tileZ, qx, qz))
				{
					outR = 0;
					outG = 0;
					return;
				}

				outR = water_lookup::TypeAtTile(page.water, tileX, tileZ) == WaterType::Ocean ? OceanDrawn : 0;
				if (page.heights == nullptr)
				{
					outG = 255;
					return;
				}

				// The water quad and the terrain cell share their four outer corner vertices.
				constexpr uint32 side = constants::OuterVerticesPerPageSide;
				const size_t i00 = static_cast<size_t>(localQuadX) + static_cast<size_t>(localQuadZ) * side;
				const float height = (page.heights[i00] + page.heights[i00 + 1] + page.heights[i00 + side] + page.heights[i00 + side + 1]) * 0.25f;
				outG = EncodeDepth(seaLevel, height);
			}

			/// @brief The page index a global quad index lies in, also for quads before the first page.
			[[nodiscard]] inline int64 PageOfQuad(const int64 quad)
			{
				return (quad >= 0 ? quad : quad - (QuadsPerPageSide - 1)) / QuadsPerPageSide;
			}

			/// @brief Whether any corner of a page's quad lies below the sea level.
			[[nodiscard]] inline bool IsGroundBelowSea(const PageSource& page, const uint32 localQuadX, const uint32 localQuadZ, const float seaLevel)
			{
				if (page.heights == nullptr)
				{
					return false;
				}

				constexpr uint32 side = constants::OuterVerticesPerPageSide;
				const float* corner = page.heights + localQuadX + static_cast<size_t>(localQuadZ) * side;
				return std::min({ corner[0], corner[1], corner[side], corner[side + 1] }) < seaLevel;
			}

			/// @brief Takes the ocean off the texels of DistantTerrain pages within DistantCutTexels of a page
			///			border behind which there is low ground without ocean, along one axis. Texels cut along
			///			the other axis before count as such ground too, which covers the corners.
			/// @param alongX Whether to step along X, across the borders between pages beside each other in X.
			/// @param pages The pages under the window, row by row.
			/// @param windowPagesX Pages under the window along X.
			/// @param windowPagesZ Pages under the window along Z.
			/// @param offsetX Quads from the first page's corner to the window along X.
			/// @param offsetZ Quads from the first page's corner to the window along Z.
			/// @param texelsPerSide Window size in texels.
			/// @param seaLevel World Y of the ocean surface.
			/// @param rg The mask.
			inline void CutDistantOcean(const bool alongX, const std::vector<PageSource>& pages, const uint32 windowPagesX, const uint32 windowPagesZ,
				const uint32 offsetX, const uint32 offsetZ, const uint32 texelsPerSide, const float seaLevel, std::vector<uint8>& rg)
			{
				const uint32 pageCount = alongX ? windowPagesX : windowPagesZ;
				const uint32 offset = alongX ? offsetX : offsetZ;
				const uint32 sideOffset = alongX ? offsetZ : offsetX;

				const auto oceanAt = [&rg, alongX, texelsPerSide](const uint32 along, const uint32 side) -> uint8&
				{
					const size_t texel = alongX ? along + static_cast<size_t>(side) * texelsPerSide : side + static_cast<size_t>(along) * texelsPerSide;
					return rg[texel * ChannelsPerTexel];
				};
				const auto pageAt = [&pages, alongX, windowPagesX](const uint32 along, const uint32 side) -> const PageSource&
				{
					return pages[alongX ? along + static_cast<size_t>(side) * windowPagesX : side + static_cast<size_t>(along) * windowPagesX];
				};
				const auto isLowAndDry = [&](const PageSource& page, const uint32 along, const uint32 side)
				{
					if (oceanAt(along, side) != 0)
					{
						return false;
					}

					const uint32 localAlong = (offset + along) % QuadsPerPageSide;
					const uint32 localSide = (sideOffset + side) % QuadsPerPageSide;
					return page.state == PageState::DistantTerrain
						|| IsGroundBelowSea(page, alongX ? localAlong : localSide, alongX ? localSide : localAlong, seaLevel);
				};

				for (uint32 page = 1; page < pageCount; ++page)
				{
					// The first texel behind the border.
					const uint32 border = page * QuadsPerPageSide - offset;
					if (border >= texelsPerSide)
					{
						break;
					}

					for (uint32 side = 0; side < texelsPerSide; ++side)
					{
						const uint32 sidePage = (sideOffset + side) / QuadsPerPageSide;
						const PageSource& before = pageAt(page - 1, sidePage);
						const PageSource& behind = pageAt(page, sidePage);

						if (behind.state == PageState::DistantTerrain && isLowAndDry(before, border - 1, side))
						{
							for (uint32 i = border; i < std::min(border + DistantCutTexels, texelsPerSide); ++i)
							{
								oceanAt(i, side) = 0;
							}
						}
						else if (before.state == PageState::DistantTerrain && isLowAndDry(behind, border, side))
						{
							for (uint32 i = border; i > 0 && i + DistantCutTexels > border; --i)
							{
								oceanAt(i - 1, side) = 0;
							}
						}
					}
				}
			}

			/// @brief Builds a camera-centred ocean mask window.
			/// @tparam ResolvePage Callable `PageSource(uint32 pageX, uint32 pageZ)`, invoked once per page
			///			under the window, only for page indices inside [0, pagesX) x [0, pagesZ).
			/// @param centerX World X the window is centred on.
			/// @param centerZ World Z the window is centred on.
			/// @param texelsPerSide Window size in texels (= water quads) per side.
			/// @param pagesX Terrain width in pages. Page x spans world X [(x - pagesX / 2) * PageSize, +PageSize).
			/// @param pagesZ Terrain height in pages.
			/// @param seaLevel World Y of the ocean surface.
			/// @param resolvePage Resolves a page index to its view.
			/// @param outRG Receives texelsPerSide^2 * ChannelsPerTexel bytes (resized).
			/// @param outOriginX Receives the world X of the window's minimum corner (a quad boundary).
			/// @param outOriginZ Receives the world Z of the window's minimum corner (a quad boundary).
			template <typename ResolvePage>
			void Build(const float centerX, const float centerZ, const uint32 texelsPerSide, const uint32 pagesX, const uint32 pagesZ,
				const float seaLevel, const ResolvePage& resolvePage, std::vector<uint8>& outRG, float& outOriginX, float& outOriginZ)
			{
				// Global quad indices count from the terrain's minimum corner; world 0 is a page
				// boundary, so it is also a quad boundary and the snap below is exact there.
				const int64 halfQuadsX = static_cast<int64>(pagesX / 2) * QuadsPerPageSide;
				const int64 halfQuadsZ = static_cast<int64>(pagesZ / 2) * QuadsPerPageSide;

				const int64 firstQuadX = static_cast<int64>(std::floor(static_cast<double>(centerX) / TexelSize)) + halfQuadsX - static_cast<int64>(texelsPerSide / 2);
				const int64 firstQuadZ = static_cast<int64>(std::floor(static_cast<double>(centerZ) / TexelSize)) + halfQuadsZ - static_cast<int64>(texelsPerSide / 2);

				outOriginX = static_cast<float>(static_cast<double>(firstQuadX - halfQuadsX) * TexelSize);
				outOriginZ = static_cast<float>(static_cast<double>(firstQuadZ - halfQuadsZ) * TexelSize);

				outRG.resize(static_cast<size_t>(texelsPerSide) * texelsPerSide * ChannelsPerTexel);

				// The pages under the window. Off the map: open ocean to the horizon.
				const int64 firstPageX = PageOfQuad(firstQuadX);
				const int64 firstPageZ = PageOfQuad(firstQuadZ);
				const uint32 windowPagesX = static_cast<uint32>(PageOfQuad(firstQuadX + texelsPerSide) - firstPageX) + 1;
				const uint32 windowPagesZ = static_cast<uint32>(PageOfQuad(firstQuadZ + texelsPerSide) - firstPageZ) + 1;
				std::vector<PageSource> pages(static_cast<size_t>(windowPagesX) * windowPagesZ);
				for (uint32 z = 0; z < windowPagesZ; ++z)
				{
					for (uint32 x = 0; x < windowPagesX; ++x)
					{
						const int64 pageX = firstPageX + x;
						const int64 pageZ = firstPageZ + z;
						if (pageX >= 0 && pageZ >= 0 && pageX < static_cast<int64>(pagesX) && pageZ < static_cast<int64>(pagesZ))
						{
							pages[static_cast<size_t>(z) * windowPagesX + x] = resolvePage(static_cast<uint32>(pageX), static_cast<uint32>(pageZ));
						}
					}
				}

				// Quads from the minimum corner of the first page to the window.
				const uint32 offsetX = static_cast<uint32>(firstQuadX - firstPageX * QuadsPerPageSide);
				const uint32 offsetZ = static_cast<uint32>(firstQuadZ - firstPageZ * QuadsPerPageSide);

				for (uint32 tz = 0; tz < texelsPerSide; ++tz)
				{
					const uint32 qz = offsetZ + tz;
					const PageSource* pageRow = pages.data() + static_cast<size_t>(qz / QuadsPerPageSide) * windowPagesX;
					uint8* row = outRG.data() + static_cast<size_t>(tz) * texelsPerSide * ChannelsPerTexel;

					// Most of the window is all sea or all dry, which goes by the page or the tile instead of by the quad
					uint32 tx = 0;
					while (tx < texelsPerSide)
					{
						const uint32 qx = offsetX + tx;
						const PageSource& page = pageRow[qx / QuadsPerPageSide];
						const uint32 localQuadX = qx % QuadsPerPageSide;
						const uint32 localQuadZ = qz % QuadsPerPageSide;
						uint8* texel = row + static_cast<size_t>(tx) * ChannelsPerTexel;

						const uint32 quadsLeft = page.state != PageState::Prepared ? QuadsPerPageSide - localQuadX
							: water_lookup::QuadsPerTileSide - localQuadX % water_lookup::QuadsPerTileSide;
						const uint32 count = std::min(quadsLeft, texelsPerSide - tx);
						if (page.state == PageState::Prepared && !water_lookup::HasWaterInTile(page.water, localQuadX / water_lookup::QuadsPerTileSide, localQuadZ / water_lookup::QuadsPerTileSide))
						{
							std::fill_n(texel, static_cast<size_t>(count) * ChannelsPerTexel, static_cast<uint8>(0));
						}
						else
						{
							for (uint32 i = 0; i < count; ++i)
							{
								EncodeQuad(page, localQuadX + i, localQuadZ, seaLevel, texel[i * ChannelsPerTexel], texel[i * ChannelsPerTexel + 1]);
							}
						}
						tx += count;
					}
				}

				CutDistantOcean(true, pages, windowPagesX, windowPagesZ, offsetX, offsetZ, texelsPerSide, seaLevel, outRG);
				CutDistantOcean(false, pages, windowPagesX, windowPagesZ, offsetX, offsetZ, texelsPerSide, seaLevel, outRG);
			}
		}
	}
}
