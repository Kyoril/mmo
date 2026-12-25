mmo_add_test(nav_mesh_tests
	base
	log
	math
	nav_mesh)

# test_path_heights reads the nav mesh of a real map; it skips where data/editor is absent
target_compile_definitions(nav_mesh_tests PRIVATE MMO_TEST_NAV_DIR="${CMAKE_SOURCE_DIR}/data/editor/nav")
