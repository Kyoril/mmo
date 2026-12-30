mmo_add_test(editor_capture_tests
	game
	game_common
	proto_data
	base
	log
	math
	binary_io_hdrs)

# Compiled in directly: the editor is an executable. None of these needs a graphics device.
target_sources(editor_capture_tests PRIVATE
	${CMAKE_CURRENT_SOURCE_DIR}/../../mmo_edit/figure_look.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../shared/character_outfit/outfit_display.cpp
)
