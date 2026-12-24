// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "foliage_lod_builder.h"

#include "base/macros.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <numeric>
#include <queue>
#include <tuple>
#include <unordered_map>

namespace mmo
{
	namespace
	{
		constexpr uint32 InvalidIndex = std::numeric_limits<uint32>::max();

		/// Loose twigs that together make up no more than this share of the dropped area are removed
		/// before any edge is collapsed: many tiny pieces cannot be reduced below a few triangles each.
		constexpr float LooseAreaShare = 0.2f;

		/// Edges at the open end of a tube resist being pulled inwards by this factor.
		constexpr double BorderWeight = 4.0;

		/// Maps every vertex to the first vertex at the same position.
		std::vector<uint32> WeldPositions(const std::vector<Vector3>& positions)
		{
			std::map<std::tuple<int64, int64, int64>, uint32> seen;
			std::vector<uint32> welded(positions.size());
			for (uint32 i = 0; i < positions.size(); ++i)
			{
				const Vector3& p = positions[i];
				const auto key = std::make_tuple(std::llround(p.x * 10000.0), std::llround(p.y * 10000.0), std::llround(p.z * 10000.0));
				welded[i] = seen.emplace(key, i).first->second;
			}
			return welded;
		}

		/// The connected pieces of a triangle list as lists of triangle numbers.
		std::vector<std::vector<uint32>> FindPieces(const std::vector<uint32>& welded, const std::vector<uint32>& indices)
		{
			std::vector<uint32> parent(welded.size());
			std::iota(parent.begin(), parent.end(), 0);
			const auto find = [&parent](uint32 v)
			{
				while (parent[v] != v)
				{
					parent[v] = parent[parent[v]];
					v = parent[v];
				}
				return v;
			};

			for (size_t i = 0; i + 2 < indices.size(); i += 3)
			{
				const uint32 a = find(welded[indices[i]]);
				parent[find(welded[indices[i + 1]])] = a;
				parent[find(welded[indices[i + 2]])] = a;
			}

			std::unordered_map<uint32, size_t> pieceOfRoot;
			std::vector<std::vector<uint32>> pieces;
			for (uint32 t = 0; t < indices.size() / 3; ++t)
			{
				const uint32 root = find(welded[indices[t * 3]]);
				const auto [it, isNew] = pieceOfRoot.emplace(root, pieces.size());
				if (isNew)
				{
					pieces.emplace_back();
				}
				pieces[it->second].push_back(t);
			}
			return pieces;
		}

		Vector3 TriangleNormal(const Vector3& a, const Vector3& b, const Vector3& c)
		{
			return (b - a).Cross(c - a);
		}

		/// Adds a source vertex to the result once and returns its new index.
		class VertexCollector final
		{
		public:
			explicit VertexCollector(FoliageLodGeometry& target)
				: m_target(target)
			{
			}

			uint32 Add(const uint32 source, const Vector3& position)
			{
				const auto [it, isNew] = m_added.emplace(source, static_cast<uint32>(m_target.sourceVertices.size()));
				if (isNew)
				{
					m_target.sourceVertices.push_back(source);
					m_target.positions.push_back(position);
				}
				return it->second;
			}

		private:
			FoliageLodGeometry& m_target;
			std::unordered_map<uint32, uint32> m_added;
		};

		/// Interleaves the bits of a position within the bounds, so that neighbours in space are mostly
		/// neighbours in the resulting order.
		uint32 MortonCode(const Vector3& position, const Vector3& minimum, const Vector3& size)
		{
			uint32 code = 0;
			const std::array<float, 3> relative = {
				size.x > 0.0f ? (position.x - minimum.x) / size.x : 0.0f,
				size.y > 0.0f ? (position.y - minimum.y) / size.y : 0.0f,
				size.z > 0.0f ? (position.z - minimum.z) / size.z : 0.0f };
			for (uint32 axis = 0; axis < 3; ++axis)
			{
				const uint32 cell = static_cast<uint32>(std::clamp(relative[axis], 0.0f, 1.0f) * 1023.0f);
				for (uint32 bit = 0; bit < 10; ++bit)
				{
					code |= ((cell >> bit) & 1u) << (bit * 3 + axis);
				}
			}
			return code;
		}

		/// Sum of squared distances to a set of planes (Garland and Heckbert).
		struct Quadric final
		{
			std::array<double, 10> m{};

			void AddPlane(const Vector3& normal, const Vector3& point, const double weight)
			{
				const double a = normal.x, b = normal.y, c = normal.z;
				const double d = -(a * point.x + b * point.y + c * point.z);
				const std::array<double, 10> plane = { a * a, a * b, a * c, a * d, b * b, b * c, b * d, c * c, c * d, d * d };
				for (size_t i = 0; i < m.size(); ++i)
				{
					m[i] += plane[i] * weight;
				}
			}

			void Add(const Quadric& other)
			{
				for (size_t i = 0; i < m.size(); ++i)
				{
					m[i] += other.m[i];
				}
			}

			[[nodiscard]] double Evaluate(const Vector3& p) const
			{
				const double x = p.x, y = p.y, z = p.z;
				return m[0] * x * x + 2 * m[1] * x * y + 2 * m[2] * x * z + 2 * m[3] * x
					+ m[4] * y * y + 2 * m[5] * y * z + 2 * m[6] * y
					+ m[7] * z * z + 2 * m[8] * z + m[9];
			}
		};

		/// Collapses the edges of a surface one after the other, cheapest first.
		class EdgeCollapser final
		{
		public:
			EdgeCollapser(const std::vector<Vector3>& positions, const std::vector<uint32>& welded, std::vector<uint32> corners)
				: m_positions(positions)
				, m_welded(welded)
				, m_corners(std::move(corners))
				, m_alive(m_corners.size() / 3, true)
				, m_liveTriangles(m_corners.size() / 3)
			{
				for (uint32 t = 0; t < m_alive.size(); ++t)
				{
					if (IsDegenerate(t))
					{
						m_alive[t] = false;
						--m_liveTriangles;
						continue;
					}
					for (uint32 c = 0; c < 3; ++c)
					{
						m_triangles[Welded(t, c)].push_back(t);
					}
				}
				BuildQuadrics();
				for (const auto& [vertex, triangles] : m_triangles)
				{
					PushEdges(vertex);
				}
			}

			void Run(const size_t targetTriangles)
			{
				while (m_liveTriangles > targetTriangles && !m_queue.empty())
				{
					const Candidate candidate = m_queue.top();
					m_queue.pop();
					if (m_version[candidate.from] != candidate.fromVersion || m_version[candidate.to] != candidate.toVersion)
					{
						continue;
					}
					if (!Flips(candidate.from, candidate.to))
					{
						Collapse(candidate.from, candidate.to);
					}
				}
			}

			void Write(FoliageLodGeometry& target) const
			{
				VertexCollector vertices(target);
				for (uint32 t = 0; t < m_alive.size(); ++t)
				{
					if (!m_alive[t])
					{
						continue;
					}
					for (uint32 c = 0; c < 3; ++c)
					{
						const uint32 source = m_corners[t * 3 + c];
						target.indices.push_back(vertices.Add(source, m_positions[source]));
					}
				}
			}

		private:
			struct Candidate
			{
				double cost;
				uint32 from;
				uint32 to;
				uint32 fromVersion;
				uint32 toVersion;

				bool operator<(const Candidate& other) const
				{
					return std::tie(cost, from, to) > std::tie(other.cost, other.from, other.to);
				}
			};

			[[nodiscard]] uint32 Welded(const uint32 triangle, const uint32 corner) const
			{
				return m_welded[m_corners[triangle * 3 + corner]];
			}

			[[nodiscard]] bool IsDegenerate(const uint32 triangle) const
			{
				const uint32 a = Welded(triangle, 0), b = Welded(triangle, 1), c = Welded(triangle, 2);
				return a == b || b == c || a == c;
			}

			void BuildQuadrics()
			{
				std::map<std::pair<uint32, uint32>, std::pair<uint32, uint32>> edges; // edge -> number of triangles, one of them
				for (uint32 t = 0; t < m_alive.size(); ++t)
				{
					if (!m_alive[t])
					{
						continue;
					}
					const Vector3& a = m_positions[Welded(t, 0)];
					Vector3 normal = TriangleNormal(a, m_positions[Welded(t, 1)], m_positions[Welded(t, 2)]);
					const float area = normal.GetLength();
					if (area > 0.0f)
					{
						normal = normal / area;
					}
					for (uint32 c = 0; c < 3; ++c)
					{
						m_quadrics[Welded(t, c)].AddPlane(normal, a, area);
						const auto edge = std::minmax(Welded(t, c), Welded(t, (c + 1) % 3));
						auto& entry = edges[edge];
						++entry.first;
						entry.second = t;
					}
				}

				for (const auto& [edge, use] : edges)
				{
					if (use.first != 1)
					{
						continue;
					}
					// A plane through the open edge, upright on its triangle, holds the edge in place
					const Vector3& a = m_positions[edge.first];
					const Vector3 along = m_positions[edge.second] - a;
					const Vector3 face = TriangleNormal(m_positions[Welded(use.second, 0)], m_positions[Welded(use.second, 1)], m_positions[Welded(use.second, 2)]);
					Vector3 normal = along.Cross(face);
					const float length = normal.GetLength();
					if (length > 0.0f)
					{
						normal = normal / length;
						const double weight = BorderWeight * along.GetSquaredLength();
						m_quadrics[edge.first].AddPlane(normal, a, weight);
						m_quadrics[edge.second].AddPlane(normal, a, weight);
					}
				}
			}

			void PushEdges(const uint32 vertex)
			{
				for (const uint32 t : m_triangles[vertex])
				{
					if (!m_alive[t])
					{
						continue;
					}
					for (uint32 c = 0; c < 3; ++c)
					{
						const uint32 other = Welded(t, c);
						if (other != vertex)
						{
							Push(vertex, other);
							Push(other, vertex);
						}
					}
				}
			}

			void Push(const uint32 from, const uint32 to)
			{
				Quadric sum = m_quadrics[from];
				sum.Add(m_quadrics[to]);
				// The length term decides between edges on a flat or straight part, where the shape allows all
				const double length = (m_positions[from] - m_positions[to]).GetSquaredLength();
				m_queue.push({ sum.Evaluate(m_positions[to]) + 1e-6 * length, from, to, m_version[from], m_version[to] });
			}

			/// Whether moving a vertex would turn one of its triangles over.
			[[nodiscard]] bool Flips(const uint32 from, const uint32 to)
			{
				for (const uint32 t : m_triangles[from])
				{
					if (!m_alive[t])
					{
						continue;
					}
					std::array<Vector3, 3> before, after;
					bool vanishes = false;
					for (uint32 c = 0; c < 3; ++c)
					{
						const uint32 vertex = Welded(t, c);
						vanishes = vanishes || vertex == to;
						before[c] = m_positions[vertex];
						after[c] = m_positions[vertex == from ? to : vertex];
					}
					if (!vanishes && TriangleNormal(before[0], before[1], before[2]).Dot(TriangleNormal(after[0], after[1], after[2])) <= 0.0f)
					{
						return true;
					}
				}
				return false;
			}

			void Collapse(const uint32 from, const uint32 to)
			{
				// Where the texture has a seam, a position has several vertices. The vanishing triangles
				// show which one at the target continues which one at the origin.
				std::unordered_map<uint32, uint32> successor;
				uint32 anySuccessor = InvalidIndex;
				for (const uint32 t : m_triangles[from])
				{
					uint32 origin = InvalidIndex, target = InvalidIndex;
					for (uint32 c = 0; m_alive[t] && c < 3; ++c)
					{
						origin = Welded(t, c) == from ? m_corners[t * 3 + c] : origin;
						target = Welded(t, c) == to ? m_corners[t * 3 + c] : target;
					}
					if (origin != InvalidIndex && target != InvalidIndex)
					{
						successor.emplace(origin, target);
						anySuccessor = target;
					}
				}
				ASSERT(anySuccessor != InvalidIndex);

				std::vector<uint32> moved;
				for (const uint32 t : m_triangles[from])
				{
					if (!m_alive[t])
					{
						continue;
					}
					for (uint32 c = 0; c < 3; ++c)
					{
						uint32& corner = m_corners[t * 3 + c];
						if (m_welded[corner] == from)
						{
							const auto it = successor.find(corner);
							corner = it != successor.end() ? it->second : anySuccessor;
						}
					}
					if (IsDegenerate(t))
					{
						m_alive[t] = false;
						--m_liveTriangles;
					}
					else
					{
						moved.push_back(t);
					}
				}

				auto& triangles = m_triangles[to];
				triangles.insert(triangles.end(), moved.begin(), moved.end());
				std::erase_if(triangles, [this](const uint32 t) { return !m_alive[t]; });
				m_triangles[from].clear();
				m_quadrics[to].Add(m_quadrics[from]);
				++m_version[from];
				++m_version[to];
				PushEdges(to);
			}

		private:
			const std::vector<Vector3>& m_positions;
			const std::vector<uint32>& m_welded;
			std::vector<uint32> m_corners;
			std::vector<bool> m_alive;
			size_t m_liveTriangles;
			std::map<uint32, std::vector<uint32>> m_triangles;
			std::unordered_map<uint32, Quadric> m_quadrics;
			std::unordered_map<uint32, uint32> m_version;
			std::priority_queue<Candidate> m_queue;
		};
	}

	FoliageLodGeometry ThinOutCards(const std::vector<Vector3>& positions, const std::vector<uint32>& indices, const float keepShare)
	{
		ASSERT(keepShare > 0.0f && keepShare <= 1.0f);

		struct Card
		{
			std::vector<uint32> triangles;
			Vector3 center;
			uint32 order = 0;
			float weight = 1.0f;
		};

		const std::vector<uint32> welded = WeldPositions(positions);
		std::vector<Card> cards;
		Vector3 minimum(std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max());
		Vector3 maximum = minimum * -1.0f;
		for (std::vector<uint32>& piece : FindPieces(welded, indices))
		{
			Card card;
			for (const uint32 t : piece)
			{
				for (uint32 c = 0; c < 3; ++c)
				{
					card.center += positions[indices[t * 3 + c]];
				}
			}
			card.center = card.center / static_cast<float>(piece.size() * 3);
			card.triangles = std::move(piece);
			minimum = Vector3(std::min(minimum.x, card.center.x), std::min(minimum.y, card.center.y), std::min(minimum.z, card.center.z));
			maximum = Vector3(std::max(maximum.x, card.center.x), std::max(maximum.y, card.center.y), std::max(maximum.z, card.center.z));
			cards.push_back(std::move(card));
		}

		FoliageLodGeometry result;
		if (cards.empty())
		{
			return result;
		}

		const Vector3 size = maximum - minimum;
		const Vector3 middle = (minimum + maximum) * 0.5f;
		const float reach = std::max(size.GetLength() * 0.5f, 0.0001f);
		float weightSum = 0.0f;
		for (Card& card : cards)
		{
			card.order = MortonCode(card.center, minimum, size);
			card.weight = 0.5f + (card.center - middle).GetLength() / reach;
			weightSum += card.weight;
		}
		std::stable_sort(cards.begin(), cards.end(), [](const Card& a, const Card& b) { return a.order < b.order; });

		// Walking through the cards in spatial order and taking one whenever a full share has built up
		// spreads the kept ones evenly over the crown
		const float scale = std::sqrt(1.0f / keepShare);
		const float shareOfWeight = keepShare * static_cast<float>(cards.size()) / weightSum;
		float share = 0.5f;
		for (const Card& card : cards)
		{
			share += card.weight * shareOfWeight;
			if (share < 1.0f)
			{
				continue;
			}
			share -= 1.0f;

			VertexCollector vertices(result);
			for (const uint32 t : card.triangles)
			{
				for (uint32 c = 0; c < 3; ++c)
				{
					const uint32 source = indices[t * 3 + c];
					result.indices.push_back(vertices.Add(source, card.center + (positions[source] - card.center) * scale));
				}
			}
		}
		return result;
	}

	FoliageLodGeometry SimplifySurface(const std::vector<Vector3>& positions, const std::vector<uint32>& indices, const float keepShare)
	{
		ASSERT(keepShare > 0.0f && keepShare <= 1.0f);

		const std::vector<uint32> welded = WeldPositions(positions);
		std::vector<std::pair<float, std::vector<uint32>>> pieces;
		float totalArea = 0.0f;
		for (std::vector<uint32>& piece : FindPieces(welded, indices))
		{
			float area = 0.0f;
			for (const uint32 t : piece)
			{
				area += TriangleNormal(positions[indices[t * 3]], positions[indices[t * 3 + 1]], positions[indices[t * 3 + 2]]).GetLength();
			}
			totalArea += area;
			pieces.emplace_back(area, std::move(piece));
		}
		std::stable_sort(pieces.begin(), pieces.end(), [](const auto& a, const auto& b) { return a.first < b.first; });

		float droppable = totalArea * (1.0f - keepShare) * LooseAreaShare;
		std::vector<uint32> corners;
		for (size_t i = 0; i < pieces.size(); ++i)
		{
			droppable -= pieces[i].first;
			if (droppable > 0.0f && i + 1 < pieces.size())
			{
				continue;
			}
			for (const uint32 t : pieces[i].second)
			{
				corners.insert(corners.end(), { indices[t * 3], indices[t * 3 + 1], indices[t * 3 + 2] });
			}
		}

		EdgeCollapser collapser(positions, welded, std::move(corners));
		collapser.Run(static_cast<size_t>(std::ceil(static_cast<float>(indices.size() / 3) * keepShare)));

		FoliageLodGeometry result;
		collapser.Write(result);
		return result;
	}
}
