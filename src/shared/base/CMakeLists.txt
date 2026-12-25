
# Create a new library
add_lib(base)
set_property(TARGET base PROPERTY FOLDER "shared")

# TaskSystem needs the platform thread library on non-MSVC toolchains
find_package(Threads REQUIRED)
target_link_libraries(base Threads::Threads)

# system_locale.cpp asks CoreFoundation for the user's language
if (APPLE)
	target_link_libraries(base "-framework CoreFoundation")
endif()
