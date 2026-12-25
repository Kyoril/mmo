mmo_add_test(realm_server_tests
	base
	log
	game
	game_server
	realm_link
	simple_file_format_hdrs
	game_protocol
	auth_protocol
	math
	network_hdrs
	binary_io_hdrs
	proto_data
	${OPENSSL_LIBRARIES})

# Only the subsystems under test are compiled in. player.cpp, mysql_database.cpp,
# program.cpp and world*.cpp are deliberately left out to keep the suite headless and free
# of MySQL and network link-time requirements.
target_sources(realm_server_tests PRIVATE
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/configuration.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/database.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/messaging/message_bus.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/messaging/bus_link.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/messaging/hub_server.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/messaging/hub_connector.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/messaging/peer_links.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/nodes/node_server.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/sessions/node_links.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/services/directory/directory_service.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/services/administration/account_deletion_service.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/services/directory/account_registry.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/services/directory/character_registry.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/services/gate/gate_service.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/services/channels/channel_rooms.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/services/friends/friend_service.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/services/groups/group.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/services/groups/group_service.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/services/guilds/guild.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/services/guilds/guild_service.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/services/placement/social_relations.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/services/placement/group_placement.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/services/placement/placement_service.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/services/channels/channel_service.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/sessions/channel_sessions.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/sessions/guild_sessions.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/sessions/group_sessions.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/sessions/session_presence.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/sessions/character_claims.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/sessions/character_writer.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/sessions/character_administration.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/sessions/follow_links.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/sessions/whisper.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/sessions/realm_state.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/sessions/dungeon_exit.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/sessions/player_manager.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/services/operations/motd_manager.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/services/operations/time_of_day_manager.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/services/operations/shutdown_manager.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/services/operations/operations_service.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/sessions/character_spell_cache.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/sessions/character_snapshot.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/services/placement/shard_assignment.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/services/placement/shard_directory.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/services/placement/shard_closing.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/services/placement/login_queue.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/services/placement/dungeon_entrances.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/services/placement/dungeon_places.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/services/placement/shard_service.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/cluster_report.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/rest_forms.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/server_login.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/services/placement/cluster_description.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/sessions/character_name.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/sessions/character_order.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/sessions/join_callback_registry.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/sessions/world_entry.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/sessions/shard_change.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/sessions/character_order_journal.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/modules/pet_module.cpp
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server/modules/tutorial_module.cpp
)

# The realm sources include each other by their plain names ("database.h"), from subfolders too.
target_include_directories(realm_server_tests PRIVATE
	${CMAKE_CURRENT_SOURCE_DIR}/../..
	${CMAKE_CURRENT_SOURCE_DIR}/../../realm_server
)
