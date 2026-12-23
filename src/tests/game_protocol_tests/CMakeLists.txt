mmo_add_test(game_protocol_tests
	base
	log
	game_protocol
	game
	binary_io_hdrs
	network_hdrs
	zlibstatic
	${OPENSSL_LIBRARIES})

# The opcode table is compared with the enumerators in the header.
target_compile_definitions(game_protocol_tests PRIVATE
	MMO_GAME_PROTOCOL_HEADER="${CMAKE_SOURCE_DIR}/src/shared/game_protocol/game_protocol.h")
