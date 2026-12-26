// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include <filesystem>
#include <istream>
#include <optional>
#include <vector>

#include "cook_report.h"

namespace mmo
{
	/// @brief The largest texture side a release ships, per folder or texture.
	class TextureLimits final
	{
	public:
		/// @brief One line of the limits file.
		struct Rule
		{
			/// @brief A texture, or a folder if it ends in '/'. Relative to the data directory.
			String path;

			/// @brief The largest allowed side in pixels.
			uint32 limit { 0 };
		};

		/// @brief Reads "<limit> <path>" lines. Empty lines and lines starting with '#' are skipped.
		/// @param in The text.
		/// @param error Receives the reason if the text is malformed.
		/// @return false if a line is malformed; the limits are unchanged then.
		bool Load(std::istream& in, String& error);

		/// @brief Gets the limit of the longest rule matching a texture.
		/// @param texturePath Path relative to the data directory, with forward slashes.
		/// @return The limit in pixels, or nothing if no rule matches.
		[[nodiscard]] std::optional<uint32> GetLimit(const String& texturePath) const;

		/// @brief Gets the rules in file order.
		[[nodiscard]] const std::vector<Rule>& GetRules() const { return m_rules; }

	private:
		std::vector<Rule> m_rules;
	};

	/// @brief What LimitTexture did.
	enum class TextureLimitResult : uint8
	{
		/// @brief The texture is within the limit already.
		Unchanged,

		/// @brief The output holds a smaller texture.
		Reduced,

		/// @brief The texture is too large but stores no mip level which fits.
		NoSmallerMip,

		/// @brief The bytes are no valid texture file.
		Invalid
	};

	/// @brief Drops the largest mip levels of a texture file until it fits a limit. The levels which stay
	///        are copied byte for byte, nothing is compressed again.
	/// @param content The bytes of a .htex file.
	/// @param limit The largest allowed side in pixels.
	/// @param output Receives the bytes of the smaller file, only if the result is Reduced.
	TextureLimitResult LimitTexture(const std::vector<char>& content, uint32 limit, std::vector<char>& output);

	/// @brief Writes a smaller copy of every texture above its limit into an overlay directory.
	/// @param dataDir The data directory.
	/// @param limits The limits.
	/// @param overlayDir The overlay directory to write to.
	/// @param report Receives textures which can't be reduced and rules which match no file.
	/// @return false only on I/O errors.
	bool CookTextures(const std::filesystem::path& dataDir, const TextureLimits& limits, const std::filesystem::path& overlayDir, CookReport& report);
}
