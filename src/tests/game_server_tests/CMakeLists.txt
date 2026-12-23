mmo_add_test(game_server_tests
	base
	base64
	log
	simple_file_format_hdrs
	binary_io_hdrs
	network_hdrs
	sql_wrapper
	mysql_wrapper
	auth_protocol
	game_protocol
	hpak
	hpak_v1_0
	math
	game
	game_server
	http_client
	https_client
	${OPENSSL_LIBRARIES}
	# The pet, projectile and periodic-aura tests drive the io service in real time (RunFor/RunUntil):
	# in one process the suite waits for 4 to 8 minutes, in eight for about one.
	SHARDS 8
	TIMEOUT 600)

# The world server is an executable; its self-contained bug report pieces are compiled in here.
target_sources(game_server_tests PRIVATE
	${CMAKE_SOURCE_DIR}/src/world_server/bug_report_uploader.cpp
	${CMAKE_SOURCE_DIR}/src/world_server/bug_report_transport.cpp
	${CMAKE_SOURCE_DIR}/src/world_server/bug_report_document.cpp
)

# warrior_paths_test, attribute_stage_bonus_test and the users of real_data_fixture.h read the real talent and spell data; they skip where data/editor is absent
# (the Linux gate copies the source tree without data/).
target_compile_definitions(game_server_tests PRIVATE MMO_TEST_EDITOR_DATA_DIR="${CMAKE_SOURCE_DIR}/data/editor/data")
