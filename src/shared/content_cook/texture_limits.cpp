// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "texture_limits.h"

#include <algorithm>
#include <fstream>
#include <iterator>
#include <set>
#include <sstream>

#include "binary_io/memory_source.h"
#include "binary_io/reader.h"
#include "binary_io/vector_sink.h"
#include "binary_io/writer.h"
#include "log/default_log_levels.h"
#include "tex/pre_header.h"
#include "tex/pre_header_load.h"
#include "tex_v1_0/header.h"
#include "tex_v1_0/header_load.h"
#include "tex_v1_0/header_save.h"

namespace mmo
{
	namespace
	{
		bool IsFolder(const String& path)
		{
			return !path.empty() && path.back() == '/';
		}

		bool IsBlockCompressed(const tex::v1_0::PixelFormat format)
		{
			return format == tex::v1_0::DXT1 || format == tex::v1_0::DXT5 || format == tex::v1_0::BC4 || format == tex::v1_0::BC5;
		}

		/// Lists all textures below a data directory, sorted, as paths relative to it.
		bool ListTextures(const std::filesystem::path& dataDir, std::vector<String>& out)
		{
			std::error_code error;
			for (auto it = std::filesystem::recursive_directory_iterator(dataDir, error); !error && it != std::filesystem::recursive_directory_iterator(); it.increment(error))
			{
				if (it->is_regular_file() && it->path().extension() == ".htex")
				{
					out.push_back(it->path().lexically_relative(dataDir).generic_string());
				}
			}

			std::sort(out.begin(), out.end());
			return !error;
		}
	}

	bool TextureLimits::Load(std::istream& in, String& error)
	{
		std::vector<Rule> rules;
		std::set<String> paths;

		String line;
		for (uint32 number = 1; std::getline(in, line); ++number)
		{
			line.erase(line.find_last_not_of(" \t\r") + 1);
			if (line.empty() || line.front() == '#')
			{
				continue;
			}

			std::istringstream stream(line);
			Rule rule;
			if (!(stream >> rule.limit) || rule.limit == 0 || !std::getline(stream >> std::ws, rule.path) || rule.path.empty())
			{
				error = "line " + std::to_string(number) + ": expected \"<limit> <path>\"";
				return false;
			}

			if (!paths.insert(rule.path).second)
			{
				error = "line " + std::to_string(number) + ": second limit for " + rule.path;
				return false;
			}

			rules.push_back(std::move(rule));
		}

		m_rules = std::move(rules);
		return true;
	}

	std::optional<uint32> TextureLimits::GetLimit(const String& texturePath) const
	{
		const Rule* best = nullptr;
		for (const Rule& rule : m_rules)
		{
			const bool matches = IsFolder(rule.path)
				? texturePath.compare(0, rule.path.size(), rule.path) == 0
				: texturePath == rule.path;
			if (matches && (!best || rule.path.size() > best->path.size()))
			{
				best = &rule;
			}
		}

		return best ? std::optional(best->limit) : std::nullopt;
	}

	TextureLimitResult LimitTexture(const std::vector<char>& content, const uint32 limit, std::vector<char>& output)
	{
		io::MemorySource source(content.data(), content.data() + content.size());
		io::Reader reader(source);

		tex::PreHeader preHeader;
		if (!tex::loadPreHeader(preHeader, reader) || preHeader.version != tex::Version_1_0)
		{
			return TextureLimitResult::Invalid;
		}

		tex::v1_0::Header header(preHeader.version);
		if (!tex::v1_0::loadHeader(header, reader))
		{
			return TextureLimitResult::Invalid;
		}

		size_t mipCount = 0;
		for (; mipCount < header.mipmapLengths.size() && header.mipmapLengths[mipCount] != 0; ++mipCount)
		{
			if (static_cast<uint64>(header.mipmapOffsets[mipCount]) + header.mipmapLengths[mipCount] > content.size())
			{
				return TextureLimitResult::Invalid;
			}
		}

		if (mipCount == 0 || header.width == 0 || header.height == 0)
		{
			return TextureLimitResult::Invalid;
		}

		size_t firstMip = 0;
		while (std::max(header.width >> firstMip, header.height >> firstMip) > static_cast<int32>(limit))
		{
			++firstMip;
		}

		if (firstMip == 0)
		{
			return TextureLimitResult::Unchanged;
		}

		// A level can only become the largest one if it is a valid texture of its own: halved without
		// a remainder and, if compressed, made of whole blocks.
		const int32 divisor = (1 << firstMip) * (IsBlockCompressed(header.format) ? 4 : 1);
		if (firstMip >= mipCount || header.width % divisor != 0 || header.height % divisor != 0)
		{
			return TextureLimitResult::NoSmallerMip;
		}

		tex::v1_0::Header reduced(preHeader.version);
		reduced.format = header.format;
		reduced.hasMips = header.hasMips;
		reduced.width = static_cast<uint16>(header.width >> firstMip);
		reduced.height = static_cast<uint16>(header.height >> firstMip);

		output.clear();
		io::VectorSink<char> sink(output);
		tex::v1_0::HeaderSaver saver(sink, reduced);
		for (size_t mip = firstMip; mip < mipCount; ++mip)
		{
			reduced.mipmapOffsets[mip - firstMip] = static_cast<uint32>(sink.Position());
			reduced.mipmapLengths[mip - firstMip] = header.mipmapLengths[mip];
			sink.Write(content.data() + header.mipmapOffsets[mip], header.mipmapLengths[mip]);
		}
		saver.finish();

		return TextureLimitResult::Reduced;
	}

	bool CookTextures(const std::filesystem::path& dataDir, const TextureLimits& limits, const std::filesystem::path& overlayDir, CookReport& report)
	{
		std::vector<String> textures;
		if (!ListTextures(dataDir, textures))
		{
			ELOG("Unable to list the textures of " << dataDir);
			return false;
		}

		// A misspelled exception would silently ship the smaller texture.
		for (const TextureLimits::Rule& rule : limits.GetRules())
		{
			if (!IsFolder(rule.path) && !std::binary_search(textures.begin(), textures.end(), rule.path))
			{
				report.Warn(rule.path, "has a texture limit but does not exist");
			}
		}

		uint32 reducedCount = 0;
		uint64 bytesBefore = 0, bytesAfter = 0;
		for (const String& texture : textures)
		{
			const std::optional<uint32> limit = limits.GetLimit(texture);
			if (!limit)
			{
				continue;
			}

			std::ifstream file(dataDir / texture, std::ios::binary);
			const std::vector<char> content { std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>() };

			std::vector<char> output;
			switch (LimitTexture(content, *limit, output))
			{
			case TextureLimitResult::Unchanged:
				continue;
			case TextureLimitResult::NoSmallerMip:
				report.Warn(texture, "is larger than " + std::to_string(*limit) + " pixels and has no smaller mip level; ships in full size");
				continue;
			case TextureLimitResult::Invalid:
				report.Warn(texture, "unreadable texture file; ships unchanged");
				continue;
			case TextureLimitResult::Reduced:
				break;
			}

			const std::filesystem::path target = overlayDir / texture;
			std::error_code error;
			std::filesystem::create_directories(target.parent_path(), error);
			std::ofstream outFile(target, std::ios::binary | std::ios::trunc);
			outFile.write(output.data(), static_cast<std::streamsize>(output.size()));
			outFile.close();
			if (!outFile)
			{
				ELOG("Unable to write " << target);
				return false;
			}

			++reducedCount;
			bytesBefore += content.size();
			bytesAfter += output.size();
		}

		ILOG("Reduced " << reducedCount << " textures from " << (bytesBefore >> 20) << " MB to " << (bytesAfter >> 20) << " MB");
		return true;
	}
}
