// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "foliage_lod_builder.h"

#include "base/macros.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <numbers>
#include <numeric>
#include <queue>
#include <tuple>
#include <unordered_map>

namespace mmo
{
	namespace
	{
		constexpr uint32 InvalidIndex = std::numeric_limits<uint32>::max();

		/// Edges at the open end of a tube resist being pulled inwards by this factor.
		constexpr double BorderWeight = 4.0;

		/// No piece is reduced below this many triangles, however small it is: a crown of tiny leaves
		/// would vanish.
		constexpr uint32 MinPieceTriangles = 2;

		/// A trunk moves by no more than this share of its thickness, however large the tolerance is. A round
		/// trunk ends up with four or five sides, never flat.
		constexpr float MaxShareOfThickness = 0.14f;

		/// What is thinner than this share of the tolerance has no shape worth keeping: about half a pixel.
		constexpr float InvisibleShareOfTolerance = 0.3f;

		/// How see-through a leaf card is on average, see EstimateCoverage.
		constexpr float CardOpacity = 0.5f;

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

		/// A position in space together with one on the texture. The latter is scaled to the size the texture has
		/// on the surface, so distances in both parts mean the same.
		using SurfacePoint = std::array<double, 5>;

		/// Sum of squared distances to a set of triangle planes, in space and on the texture at once (Garland and
		/// Heckbert, "Simplifying Surfaces with Color and Texture using Quadric Error Metrics").
		struct Quadric final
		{
			std::array<double, 15> a{}; // Upper triangle of a symmetric matrix
			std::array<double, 5> b{};
			double c = 0.0;
			double weight = 0.0;

			/// Adds the plane through a point that is spanned by one or two directions of unit length at right
			/// angles to each other. A direction of zero length spans nothing.
			void AddPlane(const SurfacePoint& point, const SurfacePoint& u, const SurfacePoint& v, const double planeWeight)
			{
				const double pu = Dot(point, u), pv = Dot(point, v);
				size_t entry = 0;
				for (size_t row = 0; row < 5; ++row)
				{
					for (size_t column = row; column < 5; ++column)
					{
						a[entry++] += planeWeight * ((row == column ? 1.0 : 0.0) - u[row] * u[column] - v[row] * v[column]);
					}
					b[row] += planeWeight * (pu * u[row] + pv * v[row] - point[row]);
				}
				c += planeWeight * (Dot(point, point) - pu * pu - pv * pv);
				weight += planeWeight;
			}

			/// Adds a plane in space, given by its normal of unit length.
			void AddPlaneInSpace(const Vector3& normal, const Vector3& point, const double planeWeight)
			{
				const SurfacePoint n = { normal.x, normal.y, normal.z, 0.0, 0.0 };
				const double d = -(n[0] * point.x + n[1] * point.y + n[2] * point.z);
				size_t entry = 0;
				for (size_t row = 0; row < 5; ++row)
				{
					for (size_t column = row; column < 5; ++column)
					{
						a[entry++] += planeWeight * n[row] * n[column];
					}
					b[row] += planeWeight * d * n[row];
				}
				c += planeWeight * d * d;
			}

			void Add(const Quadric& other)
			{
				for (size_t i = 0; i < a.size(); ++i)
				{
					a[i] += other.a[i];
				}
				for (size_t i = 0; i < b.size(); ++i)
				{
					b[i] += other.b[i];
				}
				c += other.c;
				weight += other.weight;
			}

			/// The mean squared distance of a point to the planes.
			[[nodiscard]] double Evaluate(const SurfacePoint& p) const
			{
				double sum = c;
				size_t entry = 0;
				for (size_t row = 0; row < 5; ++row)
				{
					sum += a[entry++] * p[row] * p[row] + 2.0 * b[row] * p[row];
					for (size_t column = row + 1; column < 5; ++column)
					{
						sum += 2.0 * a[entry++] * p[row] * p[column];
					}
				}
				return weight > 0.0 ? std::max(sum, 0.0) / weight : 0.0;
			}

			static double Dot(const SurfacePoint& p, const SurfacePoint& q)
			{
				return p[0] * q[0] + p[1] * q[1] + p[2] * q[2] + p[3] * q[3] + p[4] * q[4];
			}
		};

		/// Collapses the edges of a surface one after the other, cheapest first.
		class EdgeCollapser final
		{
		public:
			/// @param texCoords Scaled texture coordinates, see SurfacePoint. Empty = the texture does not count.
			/// @param pieces The triangles of the corners' loose pieces, as numbers into the corners.
			/// @param tolerances How far the surface may move at each vertex.
			EdgeCollapser(const std::vector<Vector3>& positions, const std::vector<Vector2>& texCoords, const std::vector<uint32>& welded,
				std::vector<uint32> corners, const std::vector<std::vector<uint32>>& pieces, const std::vector<float>& tolerances)
				: m_positions(positions)
				, m_texCoords(texCoords)
				, m_tolerances(tolerances)
				, m_welded(welded)
				, m_corners(std::move(corners))
				, m_alive(m_corners.size() / 3, true)
				, m_pieceOfTriangle(m_corners.size() / 3, 0)
				, m_liveTriangles(pieces.size(), 0)
			{
				for (uint32 piece = 0; piece < pieces.size(); ++piece)
				{
					for (const uint32 t : pieces[piece])
					{
						m_pieceOfTriangle[t] = piece;
						++m_liveTriangles[piece];
					}
				}
				for (uint32 t = 0; t < m_alive.size(); ++t)
				{
					if (IsDegenerate(t))
					{
						m_alive[t] = false;
						--m_liveTriangles[m_pieceOfTriangle[t]];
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

			/// Collapses edges until every other one would move the surface further than the tolerances allow.
			void Run()
			{
				while (!m_queue.empty() && m_queue.top().cost <= 1.0)
				{
					const Candidate candidate = m_queue.top();
					m_queue.pop();
					if (m_version[candidate.from] != candidate.fromVersion || m_version[candidate.to] != candidate.toVersion)
					{
						continue;
					}
					if (!Flips(candidate.from, candidate.to) && !EmptiesPiece(candidate.from, candidate.to))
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
				double cost; // Squared movement of the surface, 1 = as much as the tolerance allows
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

			[[nodiscard]] SurfacePoint PointOf(const uint32 vertex) const
			{
				const Vector3& p = m_positions[vertex];
				const Vector2 t = m_texCoords.empty() ? Vector2() : m_texCoords[vertex];
				return { p.x, p.y, p.z, t.x, t.y };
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

					const SurfacePoint origin = PointOf(m_corners[t * 3]);
					SurfacePoint u = PointOf(m_corners[t * 3 + 1]);
					SurfacePoint v = PointOf(m_corners[t * 3 + 2]);
					for (size_t i = 0; i < origin.size(); ++i)
					{
						u[i] -= origin[i];
						v[i] -= origin[i];
					}
					MakeUnit(u);
					const double along = Quadric::Dot(u, v);
					for (size_t i = 0; i < origin.size(); ++i)
					{
						v[i] -= along * u[i];
					}
					MakeUnit(v);

					const float area = TriangleNormal(m_positions[Welded(t, 0)], m_positions[Welded(t, 1)], m_positions[Welded(t, 2)]).GetLength();
					for (uint32 c = 0; c < 3; ++c)
					{
						m_quadrics[Welded(t, c)].AddPlane(origin, u, v, area);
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
						m_quadrics[edge.first].AddPlaneInSpace(normal, a, weight);
						m_quadrics[edge.second].AddPlaneInSpace(normal, a, weight);
					}
				}
			}

			static void MakeUnit(SurfacePoint& direction)
			{
				const double length = std::sqrt(Quadric::Dot(direction, direction));
				for (double& component : direction)
				{
					component = length > 1e-12 ? component / length : 0.0;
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
				const double tolerance = std::max(std::min(m_tolerances[from], m_tolerances[to]), 1e-5f);
				m_queue.push({ (sum.Evaluate(PointOf(to)) + 1e-6 * length) / (tolerance * tolerance), from, to, m_version[from], m_version[to] });
			}

			/// Whether collapsing an edge would leave too little of a piece.
			[[nodiscard]] bool EmptiesPiece(const uint32 from, const uint32 to)
			{
				uint32 vanishing = 0, piece = 0;
				for (const uint32 t : m_triangles[from])
				{
					if (m_alive[t] && (Welded(t, 0) == to || Welded(t, 1) == to || Welded(t, 2) == to))
					{
						++vanishing;
						piece = m_pieceOfTriangle[t];
					}
				}
				return m_liveTriangles[piece] < vanishing + MinPieceTriangles;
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
						--m_liveTriangles[m_pieceOfTriangle[t]];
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
			const std::vector<Vector2>& m_texCoords;
			const std::vector<float>& m_tolerances;
			const std::vector<uint32>& m_welded;
			std::vector<uint32> m_corners;
			std::vector<bool> m_alive;
			std::vector<uint32> m_pieceOfTriangle;
			std::vector<uint32> m_liveTriangles; // Per piece
			std::map<uint32, std::vector<uint32>> m_triangles;
			std::unordered_map<uint32, Quadric> m_quadrics;
			std::unordered_map<uint32, uint32> m_version;
			std::priority_queue<Candidate> m_queue;
		};

		float TriangleListArea(const std::vector<Vector3>& positions, const std::vector<uint32>& indices, const std::vector<uint32>& triangles)
		{
			float area = 0.0f;
			for (const uint32 t : triangles)
			{
				area += TriangleNormal(positions[indices[t * 3]], positions[indices[t * 3 + 1]], positions[indices[t * 3 + 2]]).GetLength() * 0.5f;
			}
			return area;
		}

		/// Where a line that starts in a triangle's plane or above hits it, as a distance along the line.
		/// Negative = not at all.
		float IntersectTriangle(const Vector3& origin, const Vector3& direction, const Vector3& a, const Vector3& b, const Vector3& c)
		{
			const Vector3 ab = b - a, ac = c - a;
			const Vector3 p = direction.Cross(ac);
			const float determinant = ab.Dot(p);
			if (std::abs(determinant) < 1e-12f)
			{
				return -1.0f;
			}
			const Vector3 offset = origin - a;
			const float u = offset.Dot(p) / determinant;
			const Vector3 q = offset.Cross(ab);
			const float v = direction.Dot(q) / determinant;
			return u < 0.0f || v < 0.0f || u + v > 1.0f ? -1.0f : ac.Dot(q) / determinant;
		}

		/// How thick a trunk or branch is at each of its vertices: the way from there through the inside to the
		/// other side. Vertices of open surfaces without another side get the largest number.
		std::vector<float> MeasureThickness(const std::vector<Vector3>& positions, const std::vector<uint32>& welded,
			const std::vector<uint32>& corners, const std::vector<std::vector<uint32>>& pieces)
		{
			std::vector<Vector3> normals(positions.size());
			for (size_t i = 0; i + 2 < corners.size(); i += 3)
			{
				const Vector3 normal = TriangleNormal(positions[corners[i]], positions[corners[i + 1]], positions[corners[i + 2]]);
				for (size_t c = 0; c < 3; ++c)
				{
					normals[welded[corners[i + c]]] += normal;
				}
			}

			std::vector<float> thickness(positions.size(), std::numeric_limits<float>::max());
			for (const std::vector<uint32>& piece : pieces)
			{
				for (const uint32 own : piece)
				{
					for (uint32 c = 0; c < 3; ++c)
					{
						const uint32 vertex = welded[corners[own * 3 + c]];
						const float length = normals[vertex].GetLength();
						if (thickness[vertex] != std::numeric_limits<float>::max() || length <= 0.0f)
						{
							continue;
						}

						// The winding may be either way round, so look to both sides
						const Vector3 direction = normals[vertex] / length;
						for (const uint32 t : piece)
						{
							const uint32 p = welded[corners[t * 3]], q = welded[corners[t * 3 + 1]], r = welded[corners[t * 3 + 2]];
							if (p == vertex || q == vertex || r == vertex)
							{
								continue;
							}
							for (const float side : { 1.0f, -1.0f })
							{
								const float distance = IntersectTriangle(positions[vertex], direction * side, positions[p], positions[q], positions[r]);
								if (distance > 1e-4f)
								{
									thickness[vertex] = std::min(thickness[vertex], distance);
								}
							}
						}
					}
				}
			}

			// At an open end the way across runs along the very edge and may miss it: such a vertex is as thick
			// as its neighbours
			const std::vector<float> measured = thickness;
			for (size_t i = 0; i + 2 < corners.size(); i += 3)
			{
				const std::array<uint32, 3> triangle = { welded[corners[i]], welded[corners[i + 1]], welded[corners[i + 2]] };
				const float thinnest = std::min({ measured[triangle[0]], measured[triangle[1]], measured[triangle[2]] });
				for (const uint32 vertex : triangle)
				{
					if (measured[vertex] == std::numeric_limits<float>::max())
					{
						thickness[vertex] = std::min(thickness[vertex], thinnest);
					}
				}
			}
			return thickness;
		}

		/// How far the surface may move at every vertex: as far as the tolerance allows, but less where it is thin.
		std::vector<float> LimitByThickness(const float tolerance, const std::vector<Vector3>& positions, const std::vector<uint32>& welded,
			const std::vector<uint32>& corners, const std::vector<std::vector<uint32>>& pieces)
		{
			std::vector<float> limits = MeasureThickness(positions, welded, corners, pieces);
			for (float& limit : limits)
			{
				limit = limit < tolerance * InvisibleShareOfTolerance ? tolerance : std::min(limit * MaxShareOfThickness, tolerance);
			}
			return limits;
		}

		/// Scales the texture coordinates of every piece to the size its texture has in space.
		std::vector<Vector2> ScaleTexCoords(const std::vector<Vector3>& positions, const std::vector<Vector2>& texCoords,
			const std::vector<uint32>& indices, const std::vector<std::vector<uint32>>& pieces)
		{
			std::vector<Vector2> scaled = texCoords;
			for (const std::vector<uint32>& piece : pieces)
			{
				float textureArea = 0.0f;
				for (const uint32 t : piece)
				{
					const Vector2& a = texCoords[indices[t * 3]];
					const Vector2& b = texCoords[indices[t * 3 + 1]];
					const Vector2& c = texCoords[indices[t * 3 + 2]];
					textureArea += std::abs((b.x - a.x) * (c.y - a.y) - (c.x - a.x) * (b.y - a.y)) * 0.5f;
				}
				const float scale = textureArea > 0.0f ? std::sqrt(TriangleListArea(positions, indices, piece) / textureArea) : 0.0f;
				for (const uint32 t : piece)
				{
					for (uint32 c = 0; c < 3; ++c)
					{
						const uint32 vertex = indices[t * 3 + c];
						scaled[vertex] = Vector2(texCoords[vertex].x * scale, texCoords[vertex].y * scale);
					}
				}
			}
			return scaled;
		}

		/// One loose piece of a crown.
		struct Card
		{
			std::vector<uint32> triangles;
			Vector3 center;
			uint32 order = 0;
			float weight = 1.0f;
		};

		/// Writes the given cards, enlarged around their centres and moved towards the middle of the crown by as much
		/// as they grew outwards.
		FoliageLodGeometry WriteCards(const FoliageLodGeometry& crown, const std::vector<const Card*>& cards, const Vector3& middle, const float scale)
		{
			FoliageLodGeometry result;
			for (const Card* const card : cards)
			{
				Vector3 outwards = card->center - middle;
				const float distance = outwards.GetLength();
				Vector3 shift = Vector3::Zero;
				if (distance > 0.0f)
				{
					outwards = outwards / distance;
					float reach = 0.0f;
					for (const uint32 t : card->triangles)
					{
						for (uint32 c = 0; c < 3; ++c)
						{
							reach = std::max(reach, (crown.positions[crown.indices[t * 3 + c]] - card->center).Dot(outwards));
						}
					}
					shift = outwards * -std::min(reach * (scale - 1.0f), distance);
				}

				std::unordered_map<uint32, uint32> added;
				for (const uint32 t : card->triangles)
				{
					for (uint32 c = 0; c < 3; ++c)
					{
						const uint32 vertex = crown.indices[t * 3 + c];
						const auto [it, isNew] = added.emplace(vertex, static_cast<uint32>(result.positions.size()));
						if (isNew)
						{
							result.sourceVertices.push_back(crown.sourceVertices[vertex]);
							result.positions.push_back(card->center + shift + (crown.positions[vertex] - card->center) * scale);
						}
						result.indices.push_back(it->second);
					}
				}
			}
			return result;
		}
	}

	size_t CountPieces(const FoliageLodGeometry& geometry)
	{
		return FindPieces(WeldPositions(geometry.positions), geometry.indices).size();
	}

	float EstimateCoverage(const std::vector<Vector3>& positions, const std::vector<uint32>& indices)
	{
		constexpr int Views = 6;
		constexpr int Resolution = 160;

		if (indices.empty())
		{
			return 0.0f;
		}

		Vector3 minimum = positions[indices[0]], maximum = minimum;
		for (const uint32 index : indices)
		{
			const Vector3& p = positions[index];
			minimum = Vector3(std::min(minimum.x, p.x), std::min(minimum.y, p.y), std::min(minimum.z, p.z));
			maximum = Vector3(std::max(maximum.x, p.x), std::max(maximum.y, p.y), std::max(maximum.z, p.z));
		}
		const Vector3 middle = (minimum + maximum) * 0.5f;
		const float halfSize = std::max((maximum - minimum).GetLength() * 0.5f, 0.0001f);
		const float cell = 2.0f * halfSize / Resolution;

		float covered = 0.0f;
		std::vector<float> open(Resolution * Resolution);
		for (int view = 0; view < Views; ++view)
		{
			// From around the plant and slightly above, like a player sees it
			const float angle = std::numbers::pi_v<float> * static_cast<float>(view) / Views;
			const Vector3 right(std::cos(angle), 0.0f, std::sin(angle));
			const Vector3 up = Vector3(0.2f * right.z, 1.0f, -0.2f * right.x).NormalizedCopy();

			std::fill(open.begin(), open.end(), 1.0f);
			for (size_t i = 0; i + 2 < indices.size(); i += 3)
			{
				std::array<float, 3> x, y;
				for (size_t c = 0; c < 3; ++c)
				{
					const Vector3 p = positions[indices[i + c]] - middle;
					x[c] = (p.Dot(right) + halfSize) / cell;
					y[c] = (p.Dot(up) + halfSize) / cell;
				}
				const float area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
				if (std::abs(area) < 1e-6f)
				{
					continue;
				}

				const int left = std::max(0, static_cast<int>(std::min({ x[0], x[1], x[2] })));
				const int last = std::min(Resolution - 1, static_cast<int>(std::max({ x[0], x[1], x[2] })));
				const int bottom = std::max(0, static_cast<int>(std::min({ y[0], y[1], y[2] })));
				const int top = std::min(Resolution - 1, static_cast<int>(std::max({ y[0], y[1], y[2] })));
				for (int row = bottom; row <= top; ++row)
				{
					for (int column = left; column <= last; ++column)
					{
						const float px = static_cast<float>(column) + 0.5f, py = static_cast<float>(row) + 0.5f;
						const float a = ((x[1] - px) * (y[2] - py) - (x[2] - px) * (y[1] - py)) / area;
						const float b = ((x[2] - px) * (y[0] - py) - (x[0] - px) * (y[2] - py)) / area;
						if (a >= 0.0f && b >= 0.0f && a + b <= 1.0f)
						{
							open[row * Resolution + column] *= 1.0f - CardOpacity;
						}
					}
				}
			}
			for (const float share : open)
			{
				covered += 1.0f - share;
			}
		}
		return covered * cell * cell / Views;
	}

	FoliageLodGeometry SimplifyCards(const std::vector<Vector3>& positions, const std::vector<Vector2>& texCoords, const std::vector<uint32>& indices, const float tolerance)
	{
		ASSERT(texCoords.size() == positions.size());

		const std::vector<uint32> welded = WeldPositions(positions);
		const std::vector<std::vector<uint32>> pieces = FindPieces(welded, indices);
		const std::vector<Vector2> scaledTexCoords = ScaleTexCoords(positions, texCoords, indices, pieces);

		// Cards have no thickness, but the stems of flowers do
		const std::vector<float> tolerances = LimitByThickness(tolerance, positions, welded, indices, pieces);
		EdgeCollapser collapser(positions, scaledTexCoords, welded, indices, pieces, tolerances);
		collapser.Run();

		FoliageLodGeometry result;
		collapser.Write(result);
		return result;
	}

	FoliageLodGeometry ThinOutCards(const FoliageLodGeometry& crown, const float keepShare)
	{
		ASSERT(keepShare > 0.0f && keepShare <= 1.0f);

		std::vector<Card> cards;
		Vector3 minimum(std::numeric_limits<float>::max(), std::numeric_limits<float>::max(), std::numeric_limits<float>::max());
		Vector3 maximum = minimum * -1.0f;
		for (std::vector<uint32>& piece : FindPieces(WeldPositions(crown.positions), crown.indices))
		{
			Card card;
			for (const uint32 t : piece)
			{
				for (uint32 c = 0; c < 3; ++c)
				{
					card.center += crown.positions[crown.indices[t * 3 + c]];
				}
			}
			card.center = card.center / static_cast<float>(piece.size() * 3);
			card.triangles = std::move(piece);
			minimum = Vector3(std::min(minimum.x, card.center.x), std::min(minimum.y, card.center.y), std::min(minimum.z, card.center.z));
			maximum = Vector3(std::max(maximum.x, card.center.x), std::max(maximum.y, card.center.y), std::max(maximum.z, card.center.z));
			cards.push_back(std::move(card));
		}
		if (cards.empty())
		{
			return {};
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
		const float shareOfWeight = keepShare * static_cast<float>(cards.size()) / weightSum;
		float share = 0.5f;
		std::vector<const Card*> kept;
		for (const Card& card : cards)
		{
			share += card.weight * shareOfWeight;
			if (share >= 1.0f)
			{
				share -= 1.0f;
				kept.push_back(&card);
			}
		}

		// Cards in front of each other hide each other, so growing by the lost area would be too much
		const float wanted = EstimateCoverage(crown.positions, crown.indices);
		float low = 1.0f, high = std::sqrt(1.0f / keepShare);
		for (int step = 0; step < 6; ++step)
		{
			const float scale = (low + high) * 0.5f;
			const FoliageLodGeometry attempt = WriteCards(crown, kept, middle, scale);
			(EstimateCoverage(attempt.positions, attempt.indices) < wanted ? low : high) = scale;
		}
		return WriteCards(crown, kept, middle, (low + high) * 0.5f);
	}

	FoliageLodGeometry SimplifySurface(const std::vector<Vector3>& positions, const std::vector<uint32>& indices, const float tolerance, const float twigThickness)
	{
		const std::vector<uint32> welded = WeldPositions(positions);
		std::vector<std::vector<uint32>> pieces = FindPieces(welded, indices);

		// The surface of a twig is about its length times pi times its thickness
		const auto thickness = [&](const std::vector<uint32>& piece)
		{
			Vector3 minimum = positions[indices[piece[0] * 3]], maximum = minimum;
			for (const uint32 t : piece)
			{
				for (uint32 c = 0; c < 3; ++c)
				{
					const Vector3& p = positions[indices[t * 3 + c]];
					minimum = Vector3(std::min(minimum.x, p.x), std::min(minimum.y, p.y), std::min(minimum.z, p.z));
					maximum = Vector3(std::max(maximum.x, p.x), std::max(maximum.y, p.y), std::max(maximum.z, p.z));
				}
			}
			const float length = std::max((maximum - minimum).GetLength(), 0.0001f);
			return TriangleListArea(positions, indices, piece) / (length * std::numbers::pi_v<float>);
		};

		std::vector<float> thicknesses;
		for (const std::vector<uint32>& piece : pieces)
		{
			thicknesses.push_back(thickness(piece));
		}
		const float thickest = thicknesses.empty() ? 0.0f : *std::max_element(thicknesses.begin(), thicknesses.end());

		std::vector<uint32> corners;
		std::vector<std::vector<uint32>> keptPieces;
		for (size_t i = 0; i < pieces.size(); ++i)
		{
			if (thicknesses[i] < twigThickness && thicknesses[i] < thickest)
			{
				continue;
			}
			std::vector<uint32>& kept = keptPieces.emplace_back();
			for (const uint32 t : pieces[i])
			{
				kept.push_back(static_cast<uint32>(corners.size() / 3));
				corners.insert(corners.end(), { indices[t * 3], indices[t * 3 + 1], indices[t * 3 + 2] });
			}
		}

		const std::vector<float> tolerances = LimitByThickness(tolerance, positions, welded, corners, keptPieces);
		const std::vector<Vector2> withoutTexture;
		EdgeCollapser collapser(positions, withoutTexture, welded, std::move(corners), keptPieces, tolerances);
		collapser.Run();

		FoliageLodGeometry result;
		collapser.Write(result);
		return result;
	}
}
