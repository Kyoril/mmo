mmo_add_test(frame_ui_tests
	base)

# These files are compiled in directly rather than linking frame_ui, which drags in the
# graphics device and freetype. Their logic needs neither, so this keeps it covered on the
# headless server build.
target_sources(frame_ui_tests PRIVATE
	${CMAKE_CURRENT_SOURCE_DIR}/../../shared/frame_ui/text_wrap.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../shared/frame_ui/stage_projection.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../shared/frame_ui/frame_sound_queue.cpp
)
