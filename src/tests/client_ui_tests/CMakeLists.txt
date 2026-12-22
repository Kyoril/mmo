mmo_add_test(client_ui_tests lua)

# The suite runs the shipped UI scripts themselves, so it needs to find them in the
# data/client submodule. Passing the directory in keeps the tests independent of the
# working directory ctest happens to start them in. The client source directory comes
# along for the tests which check that a client side error reaches the UI at all.
target_compile_definitions(client_ui_tests PRIVATE
	MMO_UI_SCRIPT_DIR="${CMAKE_SOURCE_DIR}/data/client/Interface/GameUI"
	MMO_CLIENT_LOCALES_DIR="${CMAKE_SOURCE_DIR}/data/client/Locales"
	MMO_CLIENT_SOURCE_DIR="${CMAKE_SOURCE_DIR}/src/mmo_client")

# The attribute effect test reads the client copy of the class data, whose library is only built
# alongside the client or the editor.
if (MMO_BUILD_CLIENT OR MMO_BUILD_EDITOR)
	target_link_libraries(client_ui_tests client_data)
else()
	set_source_files_properties(${CMAKE_CURRENT_SOURCE_DIR}/test_attribute_effect.cpp PROPERTIES HEADER_FILE_ONLY TRUE)
endif()
