mmo_add_test(realm_load_tests
	base
	log
	game
	realm_link
	game_protocol
	auth_protocol
	network_hdrs
	binary_io_hdrs
	${OPENSSL_LIBRARIES})

# Only what needs no network and no game data is compiled in.
target_sources(realm_load_tests PRIVATE
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_load/hub_worker.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_load/load_identity.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_load/load_options.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_load/load_schedule.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_load/load_statistics.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/messaging/message_bus.cpp
)

# The messages of the realm include each other relative to its folder.
target_include_directories(realm_load_tests PRIVATE
	${CMAKE_CURRENT_SOURCE_DIR}/../..
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server
)
