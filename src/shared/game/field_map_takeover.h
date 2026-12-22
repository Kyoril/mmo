// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "field_map.h"

#include <vector>

namespace mmo
{
	/// Reads what FieldMap::SerializeComplete wrote into a map that is in use, and marks exactly the fields
	/// whose value differs from the present one as changed. Leaves the values as they are if there are too few.
	/// @param fieldMap The map to update.
	/// @param reader The reader to use.
	template<typename TFieldBase>
	io::Reader& DeserializeCompleteAsChanges(FieldMap<TFieldBase>& fieldMap, io::Reader& reader)
	{
		fieldMap.MarkAllAsUnchanged();

		std::vector<TFieldBase> values(fieldMap.GetFieldCount());
		if (!(reader >> io::read_range(values)))
		{
			return reader;
		}

		for (size_t i = 0; i < values.size(); ++i)
		{
			fieldMap.template SetFieldValue<TFieldBase>(static_cast<uint16>(i), values[i]);
		}
		return reader;
	}
}
