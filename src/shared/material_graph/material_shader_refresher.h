// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#pragma once

#include <condition_variable>
#include <deque>
#include <filesystem>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <span>
#include <thread>
#include <utility>
#include <vector>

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

		/// @brief Gets a material's shaders ready ahead of its load: if they are missing or stale, starts compiling
		///        them on background threads. The result goes into the cache, where Refresh finds it. Main thread only.
		/// @param materialPath Asset path of the .hmat file.
		void Warm(const String& materialPath);

		/// @brief Stores what the background threads have finished. Main thread only.
		/// @return Whether anything was finished.
		bool Update();

		/// @brief Whether a material passed to Warm is still being compiled.
		[[nodiscard]] bool IsCompiling(const String& materialPath) const { return m_builds.contains(materialPath); }

		/// @brief Number of materials being compiled in the background.
		[[nodiscard]] size_t GetCompilingCount() const { return m_builds.size(); }

	private:
		struct BackgroundBuild;

		/// What Refresh and Warm need to know about a material file.
		struct Check;

		/// @brief Loads the graph of a material and finds out which build it needs.
		/// @return false if there is nothing to build, or the material's shaders are up to date already.
		bool CheckMaterial(const Material& material, std::span<const uint8> fileBytes, Check& check);

		/// @brief Body of the background threads: compiles queued variants until told to stop.
		void CompileQueued();

	private:
		MaterialShaderCache m_cache;
		std::unique_ptr<ShaderCompiler> m_compiler;

		/// Materials being compiled in the background, by asset path.
		std::map<String, std::unique_ptr<BackgroundBuild>> m_builds;
		/// Materials Warm has looked at in this session.
		std::set<String> m_warmed;

		std::vector<std::thread> m_threads;
		std::mutex m_queueMutex;
		std::condition_variable m_queueChanged;
		/// Variants to compile: the build (owned by m_builds, which keeps it until all of them are compiled) and the
		/// index of the variant.
		std::deque<std::pair<BackgroundBuild*, size_t>> m_queue;
		bool m_stopping { false };
	};
}
