// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "water_flow.h"

#include "terrain/constants.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace mmo
{
	namespace terrain_io
	{
		namespace water_flow
		{
			PathSpline ToSpline(const FlowPath& path)
			{
				PathSpline spline;
				spline.closed = false;
				spline.interpolation = SplineInterpolation::Linear;
				spline.points.reserve(path.size());
				for (const FlowPoint& point : path)
				{
					spline.points.push_back({ point.x, point.z, point.halfWidth });
				}
				return spline;
			}

			FlowPath FromSpline(const PathSpline& spline)
			{
				FlowPath path;
				path.reserve(spline.points.size());
				for (const SplinePoint& point : spline.points)
				{
					FlowPoint flowPoint;
					flowPoint.x = point.x;
					flowPoint.z = point.z;
					flowPoint.halfWidth = point.width;
					path.push_back(flowPoint);
				}
				return path;
			}

			namespace
			{
				constexpr uint32 OuterSide = terrain::constants::OuterVerticesPerPageSide;

				// Three separable box blurs of radius 3 approximate a Gaussian of about 3 vertices (12 m).
				constexpr int32 BlurRadius = 3;
				constexpr int32 BlurPasses = 3;

				// Every pass spreads by the radius, so this border makes a page's vertices independent of
				// where the computed grid ends.
				constexpr int32 Border = BlurRadius * BlurPasses;

				void Blur(std::vector<float>& values, const uint32 side)
				{
					std::vector<float> scratch(values.size());
					for (int32 pass = 0; pass < BlurPasses; ++pass)
					{
						for (uint32 z = 0; z < side; ++z)
						{
							for (uint32 x = 0; x < side; ++x)
							{
								float sum = 0.0f;
								for (int32 k = -BlurRadius; k <= BlurRadius; ++k)
								{
									const int32 sx = std::clamp(static_cast<int32>(x) + k, 0, static_cast<int32>(side) - 1);
									sum += values[static_cast<size_t>(z) * side + sx];
								}
								scratch[static_cast<size_t>(z) * side + x] = sum / static_cast<float>(BlurRadius * 2 + 1);
							}
						}
						for (uint32 z = 0; z < side; ++z)
						{
							for (uint32 x = 0; x < side; ++x)
							{
								float sum = 0.0f;
								for (int32 k = -BlurRadius; k <= BlurRadius; ++k)
								{
									const int32 sz = std::clamp(static_cast<int32>(z) + k, 0, static_cast<int32>(side) - 1);
									sum += scratch[static_cast<size_t>(sz) * side + x];
								}
								values[static_cast<size_t>(z) * side + x] = sum / static_cast<float>(BlurRadius * 2 + 1);
							}
						}
					}
				}
			}

			FlowCoordinate ProjectOntoFlowPath(const FlowPath& path, const float x, const float z)
			{
				FlowCoordinate best;
				float bestDistance = std::numeric_limits<float>::max();
				float start = 0.0f;
				for (size_t i = 0; i + 1 < path.size(); ++i)
				{
					const FlowPoint& a = path[i];
					const FlowPoint& b = path[i + 1];
					const float dx = b.x - a.x;
					const float dz = b.z - a.z;
					const float length = std::sqrt(dx * dx + dz * dz);
					if (length <= 0.0f)
					{
						continue;
					}

					const float t = std::clamp(((x - a.x) * dx + (z - a.z) * dz) / (length * length), 0.0f, 1.0f);
					const float px = a.x + dx * t;
					const float pz = a.z + dz * t;
					const float distance = std::hypot(x - px, z - pz);
					if (distance < bestDistance)
					{
						bestDistance = distance;
						best.along = start + t * length;
						// Left of the flow direction (dx, dz) is (-dz, dx): for flow along +X that is +Z,
						// matching v = z of the world mapping.
						best.across = ((x - px) * -dz + (z - pz) * dx) / length;
						best.halfWidth = a.halfWidth + (b.halfWidth - a.halfWidth) * t;
						best.distance = distance;
					}
					start += length;
				}

				return best;
			}

			std::vector<FlowOffset> AlignFlowPaths(const std::vector<FlowPath>& paths)
			{
				const size_t count = paths.size();
				std::vector<FlowOffset> offsets(count);
				std::vector<float> lengths(count, 0.0f);
				std::vector<float> widths(count, 0.0f);
				std::vector<size_t> order;
				for (size_t i = 0; i < count; ++i)
				{
					for (size_t k = 0; k < paths[i].size(); ++k)
					{
						widths[i] = std::max(widths[i], paths[i][k].halfWidth);
						lengths[i] += k > 0 ? std::hypot(paths[i][k].x - paths[i][k - 1].x, paths[i][k].z - paths[i][k - 1].z) : 0.0f;
					}
					if (paths[i].size() >= 2)
					{
						order.push_back(i);
					}
				}
				// Wide rivers first: a path only follows ones that are already lined up.
				std::stable_sort(order.begin(), order.end(), [&widths](const size_t a, const size_t b) { return widths[a] > widths[b]; });

				for (size_t n = 1; n < order.size(); ++n)
				{
					const FlowPath& path = paths[order[n]];
					float at[2] = { 0.0f, 0.0f };
					bool found[2] = { false, false };
					for (int side = 0; side < 2; ++side)
					{
						const FlowPoint& tip = side == 0 ? path.front() : path.back();
						float best = std::numeric_limits<float>::max();
						for (size_t m = 0; m < n; ++m)
						{
							const size_t other = order[m];
							const FlowCoordinate c = ProjectOntoFlowPath(paths[other], tip.x, tip.z);
							// Beyond an end of the other path the distance across says nothing, so measure to its line.
							float x = paths[other].back().x;
							float z = paths[other].back().z;
							float start = 0.0f;
							for (size_t k = 0; k + 1 < paths[other].size(); ++k)
							{
								const FlowPoint& a = paths[other][k];
								const FlowPoint& b = paths[other][k + 1];
								const float length = std::hypot(b.x - a.x, b.z - a.z);
								if (length > 0.0f && c.along <= start + length)
								{
									const float t = std::clamp((c.along - start) / length, 0.0f, 1.0f);
									x = a.x + (b.x - a.x) * t;
									z = a.z + (b.z - a.z) * t;
									break;
								}
								start += length;
							}
							const float distance = std::hypot(tip.x - x, tip.z - z);
							if (distance <= c.halfWidth && distance < best)
							{
								best = distance;
								at[side] = offsets[other].start + c.along * offsets[other].scale;
								found[side] = true;
							}
						}
					}

					FlowOffset& offset = offsets[order[n]];
					const float length = lengths[order[n]];
					if (found[0])
					{
						offset.start = at[0];
						// An arm that comes back: stretched or squeezed, but never beyond what still looks like the same water.
						if (found[1] && length > 0.0f)
						{
							offset.scale = std::clamp((at[1] - at[0]) / length, 0.5f, 2.0f);
						}
					}
					else if (found[1])
					{
						offset.start = at[1] - length;
					}
				}
				return offsets;
			}

			bool HasUsablePath(const std::vector<FlowPath>& paths)
			{
				return std::any_of(paths.begin(), paths.end(), [](const FlowPath& path) { return path.size() >= 2; });
			}

			bool IsRectInReach(const std::vector<FlowPath>& paths, const FlowSettings& settings, const float minX, const float minZ, const float maxX, const float maxZ)
			{
				for (const FlowPath& path : paths)
				{
					if (path.size() < 2)
					{
						continue;
					}

					// Conservative: a segment is in reach if its bounds, grown by the widest channel plus
					// the falloff, touch the rectangle.
					for (size_t i = 0; i + 1 < path.size(); ++i)
					{
						const FlowPoint& a = path[i];
						const FlowPoint& b = path[i + 1];
						const float reach = std::max(a.halfWidth, b.halfWidth) + settings.falloff;
						const float segMinX = std::min(a.x, b.x) - reach;
						const float segMaxX = std::max(a.x, b.x) + reach;
						const float segMinZ = std::min(a.z, b.z) - reach;
						const float segMaxZ = std::max(a.z, b.z) + reach;
						if (segMaxX >= minX && segMinX <= maxX && segMaxZ >= minZ && segMinZ <= maxZ)
						{
							return true;
						}
					}
				}

				return false;
			}

			namespace
			{
				/// Indices of the paths that can be the nearest one to some point of the rectangle, in their order. Every point
				/// is at most as far from a path as the centre of the rectangle plus half its diagonal, so a path that stays
				/// farther away than the smallest of those distances never wins.
				std::vector<size_t> CollectNearestCandidates(const std::vector<FlowPath>& paths, const float minX, const float minZ, const float maxX, const float maxZ)
				{
					// Keeps rounding from deciding: a path this close to the limit stays in.
					constexpr float tolerance = 1.0f;

					const float centerX = (minX + maxX) * 0.5f;
					const float centerZ = (minZ + maxZ) * 0.5f;
					const float halfDiagonal = std::hypot(maxX - minX, maxZ - minZ) * 0.5f;

					float limit = std::numeric_limits<float>::max();
					for (const FlowPath& path : paths)
					{
						if (path.size() >= 2)
						{
							limit = std::min(limit, ProjectOntoFlowPath(path, centerX, centerZ).distance + halfDiagonal + tolerance);
						}
					}

					std::vector<size_t> candidates;
					for (size_t n = 0; n < paths.size(); ++n)
					{
						const FlowPath& path = paths[n];
						for (size_t i = 0; i + 1 < path.size(); ++i)
						{
							const FlowPoint& a = path[i];
							const FlowPoint& b = path[i + 1];
							const float dx = std::max({ 0.0f, std::min(a.x, b.x) - maxX, minX - std::max(a.x, b.x) });
							const float dz = std::max({ 0.0f, std::min(a.z, b.z) - maxZ, minZ - std::max(a.z, b.z) });
							if (std::hypot(dx, dz) - std::max(a.halfWidth, b.halfWidth) <= limit)
							{
								candidates.push_back(n);
								break;
							}
						}
					}
					return candidates;
				}
			}

			void ComputePageFlow(const std::vector<FlowPath>& paths, const FlowSettings& settings, const float pageOriginX, const float pageOriginZ,
				std::vector<float>& outUVs, std::vector<uint8>& outSpeeds)
			{
				const float vertexSpacing = static_cast<float>(terrain::constants::PageSize) / static_cast<float>(OuterSide - 1);
				const uint32 side = OuterSide + Border * 2;
				const size_t count = static_cast<size_t>(side) * side;

				std::vector<float> along(count);
				std::vector<float> across(count);
				std::vector<float> speed(count);
				const std::vector<FlowOffset> offsets = AlignFlowPaths(paths);
				const float border = static_cast<float>(Border) * vertexSpacing;
				const float pageSize = static_cast<float>(terrain::constants::PageSize);
				const std::vector<size_t> candidates = CollectNearestCandidates(paths, pageOriginX - border, pageOriginZ - border,
					pageOriginX + pageSize + border, pageOriginZ + pageSize + border);
				for (uint32 z = 0; z < side; ++z)
				{
					for (uint32 x = 0; x < side; ++x)
					{
						const float wx = pageOriginX + (static_cast<float>(x) - Border) * vertexSpacing;
						const float wz = pageOriginZ + (static_cast<float>(z) - Border) * vertexSpacing;

						// The nearest path by its real distance: a river's line runs on beyond its end, and by the
						// distance across it a river would take the water of others far away.
						FlowCoordinate c;
						float nearest = std::numeric_limits<float>::max();
						for (const size_t n : candidates)
						{
							FlowCoordinate p = ProjectOntoFlowPath(paths[n], wx, wz);
							p.along = offsets[n].start + p.along * offsets[n].scale;
							const float pd = std::max(0.0f, p.distance - p.halfWidth);
							if (pd < nearest || (pd == nearest && p.distance < c.distance))
							{
								c = p;
								nearest = pd;
							}
						}
						const float distance = std::max(0.0f, std::abs(c.across) - c.halfWidth);

						const size_t i = static_cast<size_t>(z) * side + x;
						along[i] = c.along;
						across[i] = c.across;
						speed[i] = std::clamp(1.0f - distance / std::max(settings.falloff, 1.0f), settings.minSpeed, 1.0f);
					}
				}

				Blur(along, side);
				Blur(across, side);
				Blur(speed, side);

				outUVs.assign(static_cast<size_t>(OuterSide) * OuterSide * 2, 0.0f);
				outSpeeds.assign(static_cast<size_t>(OuterSide) * OuterSide, 0);
				for (uint32 vz = 0; vz < OuterSide; ++vz)
				{
					for (uint32 vx = 0; vx < OuterSide; ++vx)
					{
						const size_t g = static_cast<size_t>(vz + Border) * side + (vx + Border);
						const size_t index = static_cast<size_t>(vz) * OuterSide + vx;
						outUVs[index * 2] = along[g] * settings.uvScale;
						outUVs[index * 2 + 1] = across[g] * settings.uvScale;
						outSpeeds[index] = static_cast<uint8>(std::lround(std::clamp(speed[g], 0.0f, 1.0f) * 255.0f));
					}
				}
			}
		}
	}
}
