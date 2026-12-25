# Links between the processes of a realm: hub, workers and world nodes
add_lib(realm_link)

# Settings
target_link_libraries(realm_link auth_protocol game_protocol base log binary_io_hdrs network_hdrs)
set_property(TARGET realm_link PROPERTY FOLDER "shared")
