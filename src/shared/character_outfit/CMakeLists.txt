# Dresses characters and creatures: used by the client and by the editor, so both show the same figure.
add_lib(character_outfit)
target_link_libraries(character_outfit scene_graph game)

set_property(TARGET character_outfit PROPERTY FOLDER "shared")
