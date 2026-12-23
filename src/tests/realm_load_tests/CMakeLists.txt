mmo_add_test(realm_load_tests base log)

# Only what needs no network and no game data is compiled in.
target_sources(realm_load_tests PRIVATE
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_load/load_options.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_load/load_schedule.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_load/load_statistics.cpp
)

target_include_directories(realm_load_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../..)
