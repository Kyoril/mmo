mmo_add_test(ui_test_tests
	base
	lua
	tex_v1_0
	zlibstatic
	binary_io_hdrs)

# ui_test is a program for Windows; these two parts of it need neither a window nor a device.
target_sources(ui_test_tests PRIVATE
	${CMAKE_CURRENT_SOURCE_DIR}/../../ui_test/lua_sandbox.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../ui_test/picture_compare.cpp)
