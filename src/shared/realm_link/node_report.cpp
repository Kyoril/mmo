// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "node_report.h"

#include <algorithm>
#include <iterator>

namespace mmo
{
	namespace
	{
		/// Writes a list: how many entries, then each of them.
		template<class T, class F>
		void WriteList(io::Writer& writer, const std::vector<T>& list, F writeEntry)
		{
			writer << io::write<uint32>(static_cast<uint32>(list.size()));
			for (const T& entry : list)
			{
				writeEntry(entry);
			}
		}

		template<class T, class F>
		[[nodiscard]] bool ReadList(io::Reader& reader, std::vector<T>& list, F readEntry)
		{
			uint32 count = 0;
			reader >> io::read<uint32>(count);
			for (uint32 i = 0; i < count && reader; ++i)
			{
				readEntry(list.emplace_back());
			}
			return static_cast<bool>(reader);
		}

		/// Copies up to MaxEntries entries from one list to the other.
		template<class T>
		void Take(const std::vector<T>& from, size_t& begin, std::vector<T>& to)
		{
			const size_t end = std::min(from.size(), begin + NodeReport::MaxEntries);
			to.assign(from.begin() + static_cast<std::ptrdiff_t>(begin), from.begin() + static_cast<std::ptrdiff_t>(end));
			begin = end;
		}

		template<class T>
		void AppendTo(std::vector<T>& list, std::vector<T>&& more)
		{
			list.insert(list.end(), std::make_move_iterator(more.begin()), std::make_move_iterator(more.end()));
		}
	}

	std::vector<NodeReport> NodeReport::Split() const
	{
		std::vector<NodeReport> parts;
		size_t character = 0;
		size_t stay = 0;
		do
		{
			NodeReport& part = parts.emplace_back();
			if (parts.size() == 1)
			{
				part.links = links;
				part.instances = instances;
			}
			Take(characters, character, part.characters);
			Take(kept, stay, part.kept);
		} while (character < characters.size() || stay < kept.size());
		parts.back().isLast = true;
		return parts;
	}

	void NodeReport::Append(NodeReport part)
	{
		AppendTo(links, std::move(part.links));
		AppendTo(instances, std::move(part.instances));
		AppendTo(characters, std::move(part.characters));
		AppendTo(kept, std::move(part.kept));
		isLast = part.isLast;
	}

	void NodeReport::Write(io::Writer& writer) const
	{
		writer << io::write<uint8>(isLast);
		WriteList(writer, links, [&writer](const Link& entry) { writer << io::write<uint16>(entry.worker) << io::write<uint64>(entry.link) << io::write_range(entry.secret); });
		WriteList(writer, instances, [&writer](const Instance& entry) { writer << entry.id << io::write<uint32>(entry.map); });
		WriteList(writer, characters, [&writer](const Character& entry)
		{
			writer << io::write<uint64>(entry.character) << io::write<uint16>(entry.worker);
			entry.stay.Write(writer);
		});
		WriteList(writer, kept, [&writer](const std::pair<uint64, CharacterStay>& entry)
		{
			writer << io::write<uint64>(entry.first);
			entry.second.Write(writer);
		});
	}

	bool NodeReport::Read(io::Reader& reader)
	{
		uint8 readLast = 0;
		reader >> io::read<uint8>(readLast);
		isLast = readLast != 0;
		return ReadList(reader, links, [&reader](Link& entry) { reader >> io::read<uint16>(entry.worker) >> io::read<uint64>(entry.link) >> io::read_range(entry.secret); }) &&
			ReadList(reader, instances, [&reader](Instance& entry) { reader >> entry.id >> io::read<uint32>(entry.map); }) &&
			ReadList(reader, characters, [&reader](Character& entry)
			{
				reader >> io::read<uint64>(entry.character) >> io::read<uint16>(entry.worker);
				(void)entry.stay.Read(reader);
			}) &&
			ReadList(reader, kept, [&reader](std::pair<uint64, CharacterStay>& entry)
			{
				reader >> io::read<uint64>(entry.first);
				(void)entry.second.Read(reader);
			});
	}
}
