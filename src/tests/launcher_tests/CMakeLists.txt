mmo_add_test(launcher_tests base log)
target_sources(launcher_tests PRIVATE
	${PROJECT_SOURCE_DIR}/src/launcher/game_language.cpp
	${PROJECT_SOURCE_DIR}/src/launcher/launcher_strings.cpp
	${PROJECT_SOURCE_DIR}/src/launcher/launcher_content.cpp
	${PROJECT_SOURCE_DIR}/src/launcher/launcher_model.cpp)

target_sources(launcher_tests PRIVATE
	${PROJECT_SOURCE_DIR}/src/launcher/launcher_content_service.cpp
	${PROJECT_SOURCE_DIR}/src/launcher/bitmap.cpp
	${PROJECT_SOURCE_DIR}/src/launcher/stb_impl.cpp)
target_link_libraries(launcher_tests updater ${OPENSSL_LIBRARIES})
target_include_directories(launcher_tests PRIVATE ${PROJECT_SOURCE_DIR}/src/launcher)
if (MSVC)
	target_compile_options(launcher_tests PRIVATE /utf-8)
endif()
if (WIN32)
	target_sources(launcher_tests PRIVATE ${PROJECT_SOURCE_DIR}/src/launcher/update_worker.cpp)
endif()
