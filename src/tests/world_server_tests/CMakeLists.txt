mmo_add_test(world_server_tests
	base
	log
	game
	game_protocol
	math
	simple_file_format_hdrs
	binary_io_hdrs
	network_hdrs
	${OPENSSL_LIBRARIES})

# Only the parts under test are compiled in, which keeps the suite free of game data and Lua.
target_sources(world_server_tests PRIVATE
	${CMAKE_CURRENT_SOURCE_DIR}/../../world_server/character_workers.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../world_server/configuration.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../world_server/map_departure.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../world_server/player_server.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../world_server/prepared_characters.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../world_server/reserved_characters.cpp
)

target_include_directories(world_server_tests PRIVATE
	${CMAKE_CURRENT_SOURCE_DIR}/../..
)
