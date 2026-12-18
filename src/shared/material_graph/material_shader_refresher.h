// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include <filesystem>
#include <memory>
#include <span>

#include "base/typedefs.h"
#include "material_graph/material_shader_cache.h"

namespace mmo
{
	class Material;
	class ShaderCompiler;

	/// @brief Keeps the shaders of loaded materials up to date with their graph and the material compiler.
	/// @remarks Used as MaterialManager's post load hook by development clients and the editor. Fresh
	///          shaders are kept in a local cache; the repository's data is never written.
	class MaterialShaderRefresher final
	{
	public:
		/// @brief Creates a refresher for the active graphics device.
		/// @param dataPath The client data directory. Shaders are cached under Cache/Shaders in it.
		explicit MaterialShaderRefresher(const std::filesystem::path& dataPath);

		~MaterialShaderRefresher();

	public:
		/// @brief Replaces the material's shaders of the current platform if they are missing or stale,
		///        from the cache if possible and by compiling them otherwise.
		/// @param material The deserialized material.
		/// @param fileBytes Content of the .hmat file the material was loaded from.
		void Refresh(Material& material, std::span<const uint8> fileBytes);

	private:
		MaterialShaderCache m_cache;
		std::unique_ptr<ShaderCompiler> m_compiler;
	};
}
