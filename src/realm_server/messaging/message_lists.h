// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include "base/typedefs.h"
#include "binary_io/reader.h"
#include "binary_io/writer.h"

#include <cstddef>
#include <algorithm>
#include <vector>

namespace mmo
{
	/// Writes a list whose elements can write themselves.
	template<class T>
	void WriteList(io::Writer& writer, const std::vector<T>& list)
	{
		writer << io::write<uint32>(list.size());
		for (const T& element : list)
		{
			element.Write(writer);
		}
	}

	/// Calls a function with each part of a list that is too long for one message.
	/// @param send Gets a list of up to 200 elements.
	template<class T, class F>
	void ForEachPart(const std::vector<T>& list, F send)
	{
		constexpr size_t maxElements = 200;
		for (size_t i = 0; i < list.size(); i += maxElements)
		{
			const auto begin = list.begin() + static_cast<std::ptrdiff_t>(i);
			send(std::vector<T>(begin, begin + static_cast<std::ptrdiff_t>(std::min(maxElements, list.size() - i))));
		}
	}

	/// Writes a list of character ids.
	inline void WriteList(io::Writer& writer, const std::vector<uint64>& list)
	{
		writer << io::write<uint32>(list.size());
		for (const uint64 element : list)
		{
			writer << io::write<uint64>(element);
		}
	}

	/// Writes a list of numbers, map ids for example.
	inline void WriteList(io::Writer& writer, const std::vector<uint32>& list)
	{
		writer << io::write<uint32>(list.size());
		for (const uint32 element : list)
		{
			writer << io::write<uint32>(element);
		}
	}

	/// Writes a list of short texts.
	inline void WriteList(io::Writer& writer, const std::vector<String>& list)
	{
		writer << io::write<uint32>(list.size());
		for (const String& element : list)
		{
			writer << io::write_dynamic_range<uint16>(element);
		}
	}

	namespace detail
	{
		/// Reads a list. Stops at the first element that is not there, whatever the length says.
		template<class T, class ReadElement>
		[[nodiscard]] bool ReadElements(io::Reader& reader, std::vector<T>& list, const ReadElement& readElement)
		{
			uint32 size = 0;
			if (!(reader >> io::read<uint32>(size)))
			{
				return false;
			}

			list.clear();
			for (uint32 i = 0; i < size; ++i)
			{
				if (!readElement(list.emplace_back()))
				{
					return false;
				}
			}

			return true;
		}
	}

	/// Reads what WriteList wrote.
	template<class T>
	[[nodiscard]] bool ReadList(io::Reader& reader, std::vector<T>& list)
	{
		return detail::ReadElements(reader, list, [&reader](T& element) { return element.Read(reader); });
	}

	/// Reads what WriteList wrote.
	[[nodiscard]] inline bool ReadList(io::Reader& reader, std::vector<uint64>& list)
	{
		return detail::ReadElements(reader, list, [&reader](uint64& element) { return static_cast<bool>(reader >> io::read<uint64>(element)); });
	}

	/// Reads what WriteList wrote.
	[[nodiscard]] inline bool ReadList(io::Reader& reader, std::vector<uint32>& list)
	{
		return detail::ReadElements(reader, list, [&reader](uint32& element) { return static_cast<bool>(reader >> io::read<uint32>(element)); });
	}

	/// Reads what WriteList wrote.
	[[nodiscard]] inline bool ReadList(io::Reader& reader, std::vector<String>& list)
	{
		return detail::ReadElements(reader, list, [&reader](String& element) { return static_cast<bool>(reader >> io::read_container<uint16>(element)); });
	}
}
