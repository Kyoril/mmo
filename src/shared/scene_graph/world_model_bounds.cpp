// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "world_model_bounds.h"

#include "math/placement_bounds.h"
#include "world_model.h"

namespace mmo
{
	namespace
	{
		using FindModel = std::function<const WorldModel*(const String& path)>;

		// The same depth limit WorldModelInstance uses for nested children.
		constexpr int maxDepth = 8;

		AABB getBounds(const String& path, const FindModel& findModel, const int depth)
		{
			const WorldModel* model = findModel(path);
			if (!model)
			{
				return AABB();
			}

			// Loading a model does not set the bounds of the model itself, only those of its groups
			AABB bounds;
			for (size_t i = 0; i < model->GetGroupCount(); ++i)
			{
				const WorldModelGroup* group = model->GetGroup(i);
				if (group && !group->GetBoundingBox().IsNull())
				{
					bounds.Combine(group->GetBoundingBox());
				}
			}

			if (depth >= maxDepth)
			{
				return bounds;
			}

			for (const WorldModelChildRef& childRef : model->GetChildRefs())
			{
				if (!childRef.visible || childRef.wmoPath.empty() || childRef.wmoPath == path)
				{
					continue;
				}
				bounds = CombineChildBounds(bounds, getBounds(childRef.wmoPath, findModel, depth + 1), childRef.position, childRef.rotation, childRef.scale);
			}
			return bounds;
		}
	}

	AABB GetWorldModelBounds(const String& path, const FindModel& findModel)
	{
		return getBounds(path, findModel, 0);
	}
}
