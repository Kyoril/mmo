# Plays world nodes and clients to measure how much one realm carries, see tools/realm_load.
add_exe(realm_load)

target_link_libraries(realm_load
	base
	log
	simple_file_format_hdrs
	binary_io_hdrs
	network_hdrs
	realm_link
	auth_protocol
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

# Some game_server headers include their siblings relative to the library root.
target_include_directories(realm_load PRIVATE ${CMAKE_SOURCE_DIR}/src/shared/game_server)

set_property(TARGET realm_load PROPERTY FOLDER "tests")
