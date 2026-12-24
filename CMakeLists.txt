# We want a kind-of modern cmake
cmake_minimum_required(VERSION 3.12)

# Generate a solution file
project(mmo)

if(CMAKE_VERSION VERSION_GREATER_EQUAL "3.30")
    cmake_policy(SET CMP0169 OLD)
endif()

# Add cmake directory to the list of paths
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/cmake")

# Add project options early so they can affect dependencies
include(mmo_options)

include(FetchContent)

FetchContent_Declare(
  protobuf
  GIT_REPOSITORY https://github.com/protocolbuffers/protobuf.git
  GIT_TAG        v3.21.12
)

FetchContent_GetProperties(protobuf)
if(NOT protobuf_POPULATED)
  FetchContent_Populate(protobuf)

  # Set the build options for Protobuf
  set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
  set(protobuf_BUILD_TESTS OFF CACHE BOOL "" FORCE)
  set(protobuf_MSVC_STATIC_RUNTIME OFF CACHE BOOL "" FORCE)
  set(protobuf_BUILD_PROTOC_BINARIES ON CACHE BOOL "" FORCE)
  set(ABSL_PROPAGATE_CXX_STD ON CACHE BOOL "" FORCE)

  # Add the fetched Google Protobuf as a subdirectory
  add_subdirectory(${protobuf_SOURCE_DIR} ${protobuf_BINARY_DIR})
    # Apply iterator debug settings to protobuf targets if disabled
  if (MSVC AND MMO_DISABLE_ITERATOR_DEBUG)
    apply_iterator_debug_to_target(libprotobuf)
    apply_iterator_debug_to_target(libprotobuf-lite)
    apply_iterator_debug_to_target(libprotoc)
    apply_iterator_debug_to_target(protoc)
  endif()
  
  set_property(TARGET libprotobuf PROPERTY FOLDER "deps")
  set_property(TARGET libprotobuf-lite PROPERTY FOLDER "deps")
  set_property(TARGET libprotoc PROPERTY FOLDER "deps")
  set_property(TARGET protoc PROPERTY FOLDER "deps")
endif()

# Add the JSON library (header-only)
# Only build the library, not the tests or examples
set(JSON_BuildTests OFF CACHE BOOL "Build the JSON tests" FORCE)
set(JSON_MultipleHeaders OFF CACHE BOOL "Use non-amalgamated version of the library" FORCE)
add_subdirectory(deps/json)
include_directories(deps/json/include)

set(Protobuf_INCLUDE_DIR ${protobuf_SOURCE_DIR}/src)

# Include output directory which will contain auto generated header files
include_directories(${PROJECT_BINARY_DIR})
include_directories(${PROJECT_BINARY_DIR}/src)
include_directories(${CMAKE_CURRENT_SOURCE_DIR})
include_directories(${Protobuf_INCLUDE_DIR})

# Add cmake directory to the list of paths
list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_LIST_DIR}/cmake")

# Include compiler-specific settings and options
include(mmo_compiler_settings)

# Look for external dependencies
include(mmo_external_dependencies)

# Include cmake macros
include(mmo_macros)

# Include the commit version info generation
include(mmo_version)

# Add include directories
include_directories(deps)
include_directories(${CMAKE_CURRENT_BINARY_DIR}/deps/zlib)
include_directories(src)

add_definitions("-DDT_POLYREF64")
add_definitions("-DXML_STATIC")
add_definitions("-DUUID_SYSTEM_GENERATOR")

# Enabled here rather than per test directory, which is where the call used to live. Once
# every suite is a one-line mmo_add_test() call there is nowhere else for it to go, and
# testing no longer depends on which subdirectory happens to be added first.
if (MMO_BUILD_TESTS)
	enable_testing()

	# Aggregate target so the whole suite can be built with one target name. mmo_add_test()
	# adds every test executable to it, which is what keeps the gate and CI free of a
	# hand-maintained list.
	add_custom_target(all_tests)
	set_property(TARGET all_tests PROPERTY FOLDER "tests")
endif()

# Add source directory
add_subdirectory(deps)

# Apply iterator debug settings to all dependency targets
if (MSVC AND MMO_DISABLE_ITERATOR_DEBUG)
	# Get all targets in the deps directory
	get_property(all_targets DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}/deps PROPERTY BUILDSYSTEM_TARGETS)
	foreach(target ${all_targets})
		apply_iterator_debug_to_target(${target})
	endforeach()
endif()

add_subdirectory(src)

# Precompiled headers for the heavy targets, once all of them exist
include(mmo_precompiled_headers)

foreach(externalProject IN LISTS MMO_EXTERNAL_PROJECTS)
	get_filename_component(externalName "${externalProject}" NAME)
	add_subdirectory("${externalProject}" "${CMAKE_BINARY_DIR}/external/${externalName}")
endforeach()
