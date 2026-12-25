mmo_add_test(realm_link_tests
	realm_link
	auth_protocol
	game_protocol
	base
	log
	math
	network_hdrs
	binary_io_hdrs
	${OPENSSL_LIBRARIES})

# The tests include each other's helpers and the libraries by their path below src.
target_include_directories(realm_link_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/../..)
