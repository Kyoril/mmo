
# Add shared directory as include directory as well as subdirectory for project parsing
include_directories(shared)
add_subdirectory(shared)

# Add login server directory
add_subdirectory(login_server)
add_subdirectory(realm_server)
add_subdirectory(world_server)


if (APPLE AND (MMO_BUILD_CLIENT OR MMO_BUILD_EDITOR))
	add_subdirectory(hlsl2msl)
endif()

if (MMO_BUILD_CLIENT)
	add_subdirectory(mmo_client)
	add_subdirectory(graphics_test)
	if (WIN32)
		add_subdirectory(ui_test)
	endif()
endif()
if (MMO_BUILD_EDITOR)
	if (ASSIMPSDK_FOUND)
		add_subdirectory(mmo_edit)
	else()
		message(STATUS "ASSIMP SDK not properly installed, so model_editor won't be included in project files!")
	endif()
endif()

if ((WIN32 OR APPLE) AND MMO_BUILD_LAUNCHER)
	add_subdirectory(launcher)
endif()

if (MMO_BUILD_TOOLS)
	add_subdirectory(hpak_tool)
	add_subdirectory(update_compiler)
	add_subdirectory(nav_builder)
	add_subdirectory(terrain_tool)
	add_subdirectory(nav_query)
	
	if (WIN32)
		add_subdirectory(mmo_error)
	endif()
endif()

# The client CI jobs build mmo_cook next to the client to cook their platform's shaders.
if (MMO_BUILD_TOOLS OR MMO_BUILD_CLIENT)
	add_subdirectory(mmo_cook)
endif()

if (MMO_BUILD_TESTS)
	add_subdirectory(tests)
endif()

if (MMO_BUILD_BOTS)
	add_subdirectory(e2e_client)
	add_subdirectory(realm_load)
endif()
