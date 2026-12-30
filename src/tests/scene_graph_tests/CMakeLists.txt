# Gated on a client or editor build by src/tests/CMakeLists.txt: every test here needs a
# real scene graph and a graphics device, so unlike the other suites this one cannot run on
# the headless Linux server build.
mmo_add_test(scene_graph_tests
	base
	log
	math
	character_outfit
	scene_graph
	graphics
	graphics_null
	client_data
	tex
	tex_v1_0
	binary_io_hdrs
	${OPENSSL_LIBRARIES})

if (WIN32)
	target_link_libraries(scene_graph_tests graphics_d3d11)
elseif (TARGET graphics_metal)
	target_link_libraries(scene_graph_tests graphics_metal)
endif()

# Compiled in directly rather than linking game_client: the animation layers only need the scene
# graph, see test_action_layer.cpp.
target_sources(scene_graph_tests PRIVATE
	${CMAKE_CURRENT_SOURCE_DIR}/../../shared/game_client/animation/animation_layers.cpp)

# test_world_model_portal_culling.cpp checks shipped dungeon models from data/client when the
# submodule is checked out.
target_compile_definitions(scene_graph_tests PRIVATE MMO_SOURCE_DIR="${CMAKE_SOURCE_DIR}")
