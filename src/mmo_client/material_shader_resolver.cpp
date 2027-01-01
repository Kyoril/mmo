// Copyright (C) 2019 - 2025, Kyoril. All rights reserved.

#include "material_shader_resolver.h"

#include <cstdlib>
#include <memory>

#include "startup_error.h"
#include "base/profiler.h"
#include "graphics/material.h"
#include "log/default_log_levels.h"
#include "scene_graph/material_manager.h"

#ifdef MMO_MATERIAL_RUNTIME_COMPILE
#	include "material_graph/material_shader_refresher.h"
#endif

namespace mmo
{
#ifdef MMO_MATERIAL_RUNTIME_COMPILE
	namespace
	{
		std::unique_ptr<MaterialShaderRefresher> s_refresher;
	}

	void InstallMaterialShaderResolver(const std::filesystem::path& dataPath)
	{
		s_refresher = std::make_unique<MaterialShaderRefresher>(dataPath);
		MaterialManager::Get().SetPostLoadHook([](Material& material, const std::span<const uint8> fileBytes)
		{
			// Only development clients do this; players get cooked shaders
			PROFILE_SCOPE("Load: Material shader check");
			s_refresher->Refresh(material, fileBytes);
		});
	}

	void UninstallMaterialShaderResolver()
	{
		MaterialManager::Get().SetPostLoadHook(nullptr);
		s_refresher.reset();
	}
#else
	void InstallMaterialShaderResolver(const std::filesystem::path& /*dataPath*/)
	{
		// Release clients run on cooked shaders and never compile. A missing variant is broken game
		// data: say which material it is instead of silently drawing nothing.
		Material::SetMissingShaderHandler([](const String& materialName, const std::string_view variant)
		{
			const std::string details = "Material " + materialName + " has no " + std::string(variant) + " shader for this platform.";
			ELOG(details);
			ShowStartupError(details, "Game data error",
				"Repairing the game in the launcher usually fixes this. If it keeps happening, please report it together with the material name.");
			std::exit(1);
		});
	}

	void UninstallMaterialShaderResolver()
	{
		Material::SetMissingShaderHandler(nullptr);
	}
#endif
}
