# Plays world nodes and clients to measure how much one realm carries, see tools/realm_load.
add_exe(realm_load)

# Played workers talk to a hub with the real message bus.
target_sources(realm_load PRIVATE
	${CMAKE_SOURCE_DIR}/src/realm_server/messaging/bus_link.cpp
	${CMAKE_SOURCE_DIR}/src/realm_server/messaging/hub_connector.cpp
	${CMAKE_SOURCE_DIR}/src/realm_server/messaging/message_bus.cpp
)

target_link_libraries(realm_load
	base
	log
	simple_file_format_hdrs
	binary_io_hdrs
	network_hdrs
	realm_link
	auth_protocol
	bot_core
	game_protocol
	game
	game_common
	game_server
	math
	assets
	proto_data
	virtual_dir
	libprotobuf
	zlibstatic
	${OPENSSL_LIBRARIES}
)

# Some headers include their siblings relative to the folder of the library or server.
target_include_directories(realm_load PRIVATE ${CMAKE_SOURCE_DIR}/src/shared/game_server ${CMAKE_SOURCE_DIR}/src/realm_server)

set_property(TARGET realm_load PROPERTY FOLDER "tests")
