// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "shipped_collision.h"

#include "base/chunk_writer.h"
#include "math/aabb_tree.h"

#include "binary_io/memory_source.h"
#include "binary_io/reader.h"

#include <cstring>
#include <fstream>
#include <iterator>
#include <vector>

namespace mmo
{
	bool AddShippedCollision(const String& path, const AABB& region, TriangleCollidable& target, const Matrix4& transform)
	{
		std::ifstream file(MMO_SOURCE_DIR "/data/client/" + path, std::ios::binary);
		if (!file)
		{
			return false;
		}

		const std::vector<char> buffer{ std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };

		// Only the collision chunk is read: a full mesh load would need the mesh's real materials,
		// which a headless test cannot compile.
		const uint32 collisionMagic = *MakeChunkMagic('COLL');
		size_t offset = 0;
		while (offset + 8 <= buffer.size())
		{
			uint32 magic = 0;
			uint32 size = 0;
			std::memcpy(&magic, &buffer[offset], 4);
			std::memcpy(&size, &buffer[offset + 4], 4);
			const size_t body = offset + 8;
			if (body + size > buffer.size())
			{
				return false;
			}

			if (magic == collisionMagic)
			{
				AABBTree tree;
				io::MemorySource source{ buffer.data() + body, buffer.data() + body + size };
				io::Reader reader{ source };
				if (!(reader >> tree))
				{
					return false;
				}

				const auto& vertices = tree.GetVertices();
				const auto& indices = tree.GetIndices();
				for (size_t i = 0; i + 2 < indices.size(); i += 3)
				{
					const Vector3 a = transform * vertices[indices[i]];
					const Vector3 b = transform * vertices[indices[i + 1]];
					const Vector3 c = transform * vertices[indices[i + 2]];
					const AABB bounds(TakeMinimum(TakeMinimum(a, b), c), TakeMaximum(TakeMaximum(a, b), c));
					if (bounds.Intersects(region))
					{
						target.AddTriangle(a, b, c);
					}
				}

				return !tree.IsEmpty();
			}

			offset = body + size;
		}

		return false;
	}
}
