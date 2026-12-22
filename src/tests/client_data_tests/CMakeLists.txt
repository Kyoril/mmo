mmo_add_test(client_data_tests client_data base log)

# Compiled in directly rather than linking game_client with its frame_ui dependencies.
target_sources(client_data_tests PRIVATE
	${CMAKE_CURRENT_SOURCE_DIR}/../../shared/game_client/loading_tips.cpp
)
