function(mmo_deploy_runtime_dependencies target_name)
	if (NOT WIN32)
		return()
	endif()

	foreach(runtime_dll IN LISTS MMO_WINDOWS_RUNTIME_DLLS)
		if (EXISTS "${runtime_dll}")
			add_custom_command(TARGET ${target_name} POST_BUILD
				COMMAND ${CMAKE_COMMAND} -E copy_if_different
				"${runtime_dll}"
				$<TARGET_FILE_DIR:${target_name}>
				COMMENT "Copying ${runtime_dll} for ${target_name}"
			)
		endif()
	endforeach()

	# Config-dependent DLLs (e.g., assimp release vs debug).
	# These contain generator expressions so we cannot use if(EXISTS) here.
	foreach(runtime_dll_genex IN LISTS MMO_WINDOWS_RUNTIME_DLLS_GENEX)
		add_custom_command(TARGET ${target_name} POST_BUILD
			COMMAND ${CMAKE_COMMAND} -E copy_if_different
			"${runtime_dll_genex}"
			$<TARGET_FILE_DIR:${target_name}>
			COMMENT "Copying config-specific DLL for ${target_name}"
		)
	endforeach()
endfunction()

macro(add_lib name)
	file(GLOB sources "*.cpp" "*.c" "*.mm" "*.m")
	file(GLOB headers "*.h" "*.hpp")
	#remove_pch_cpp(sources "${CMAKE_CURRENT_SOURCE_DIR}/pch.cpp")
	add_library(${name} ${headers} ${sources})
	#add_precompiled_header(${name} "${CMAKE_CURRENT_SOURCE_DIR}/pch.h")
	source_group(src FILES ${headers} ${sources})
	
	if(${CMAKE_CXX_COMPILER_ID} STREQUAL "GNU")
		target_link_libraries(${name} stdc++fs)
		target_link_libraries(${name} ${OPENSSL_LIBRARIES})
	endif()
endmacro()

macro(add_lib_recurse name)
    # Recursively gather source files
    file(GLOB_RECURSE sources
        CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/*.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/*.mm"
        "${CMAKE_CURRENT_SOURCE_DIR}/*.m"
    )

    # Recursively gather header files
    file(GLOB_RECURSE headers
        CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/*.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/*.hpp"
    )


    add_library(${name} ${headers} ${sources})

    # This tells CMake to preserve the folder structure you have on disk
    source_group(
        TREE "${CMAKE_CURRENT_SOURCE_DIR}"
    	PREFIX "src"
        FILES ${headers} ${sources}
    )

    # Example linking on GNU
    if(${CMAKE_CXX_COMPILER_ID} STREQUAL "GNU")
        target_link_libraries(${name} stdc++fs)
        target_link_libraries(${name} ${OPENSSL_LIBRARIES})
    endif()
endmacro()

macro(add_exe name)
	file(GLOB sources "*.cpp" "*.mm" "*.m")
	file(GLOB headers "*.h" "*.hpp")
	#remove_pch_cpp(sources "${CMAKE_CURRENT_SOURCE_DIR}/pch.cpp")
	add_executable(${name} ${headers} ${sources})
	mmo_deploy_runtime_dependencies(${name})
	#add_precompiled_header(${name} "${CMAKE_CURRENT_SOURCE_DIR}/pch.h")
	source_group(src FILES ${headers} ${sources})
	if(${CMAKE_CXX_COMPILER_ID} STREQUAL "GNU")
		target_link_libraries(${name} stdc++fs)
		target_link_libraries(${name} ${OPENSSL_LIBRARIES})
	endif()
endmacro()

macro(add_gui_exe name)
	set (add_sources ${ARGN})

	file(GLOB sources "*.cpp" "*.m" "*.mm")
	file(GLOB headers "*.h" "*.hpp")
	file(GLOB resources "*.rc")
	
	source_group(src FILES ${headers} ${sources})
	
	# Append additional sources if any
	list(LENGTH add_sources num_add_sources)
    if (${num_add_sources} GREATER 0)
		list(APPEND additionalSources ${add_sources})
	endif()
	
	#remove_pch_cpp(sources "${CMAKE_CURRENT_SOURCE_DIR}/pch.cpp")
	
	add_executable(${name} WIN32 MACOSX_BUNDLE ${resources} ${headers} ${sources} ${additionalSources})
	mmo_deploy_runtime_dependencies(${name})
	#add_precompiled_header(${name} "${CMAKE_CURRENT_SOURCE_DIR}/pch.h")
	if(${CMAKE_CXX_COMPILER_ID} STREQUAL "GNU")
		target_link_libraries(${name} stdc++fs)
	endif()
endmacro()

# Recursively add an executable target, respecting platform-specific folders
macro(add_exe_recurse name)
    # Gather all source files recursively
    file(GLOB_RECURSE sources
        CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/*.c"
        "${CMAKE_CURRENT_SOURCE_DIR}/*.mm"
        "${CMAKE_CURRENT_SOURCE_DIR}/*.m"
    )
    # Gather all header files recursively
    file(GLOB_RECURSE headers
        CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/*.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/*.hpp"
    )
    # Filter out platform-specific folders
    set(filtered_sources)
    set(filtered_headers)
    foreach(f ${sources})
        if(f MATCHES "/macos/" AND NOT APPLE)
            continue()
        endif()
        if(f MATCHES "/win/" AND NOT WIN32)
            continue()
        endif()
        list(APPEND filtered_sources ${f})
    endforeach()
    foreach(f ${headers})
        if(f MATCHES "/macos/" AND NOT APPLE)
            continue()
        endif()
        if(f MATCHES "/win/" AND NOT WIN32)
            continue()
        endif()
        list(APPEND filtered_headers ${f})
    endforeach()
    add_executable(${name} ${filtered_headers} ${filtered_sources})
    mmo_deploy_runtime_dependencies(${name})
    source_group(
        TREE "${CMAKE_CURRENT_SOURCE_DIR}"
        PREFIX "src"
        FILES ${filtered_headers} ${filtered_sources}
    )
    if(${CMAKE_CXX_COMPILER_ID} STREQUAL "GNU")
        target_link_libraries(${name} stdc++fs)
        target_link_libraries(${name} ${OPENSSL_LIBRARIES})
    endif()
endmacro()

# Recursively add a GUI executable target, respecting platform-specific folders
function(filter_files_under_dir out_var dir)
    set(result)
    foreach(f ${ARGN})
        file(TO_CMAKE_PATH "${f}" f_norm)
        string(FIND "${f_norm}" "${dir}" pos)
        if(pos EQUAL 0)
            list(APPEND result "${f}")
        endif()
    endforeach()
    set(${out_var} ${result} PARENT_SCOPE)
endfunction()

macro(add_gui_exe_recurse name)
    set(add_sources ${ARGN})
    file(GLOB_RECURSE sources
        CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/*.m"
        "${CMAKE_CURRENT_SOURCE_DIR}/*.mm"
    )
    file(GLOB_RECURSE headers
        CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/*.h"
        "${CMAKE_CURRENT_SOURCE_DIR}/*.hpp"
    )
    file(GLOB_RECURSE resources
        CONFIGURE_DEPENDS
        "${CMAKE_CURRENT_SOURCE_DIR}/*.rc"
    )
    # Filter out platform-specific folders
    set(filtered_sources)
    set(filtered_headers)
    set(filtered_resources)
    foreach(f ${sources})
        if(f MATCHES "/macos/" AND NOT APPLE)
            continue()
        endif()
        if(f MATCHES "/win/" AND NOT WIN32)
            continue()
        endif()
        list(APPEND filtered_sources ${f})
    endforeach()
    foreach(f ${headers})
        if(f MATCHES "/macos/" AND NOT APPLE)
            continue()
        endif()
        if(f MATCHES "/win/" AND NOT WIN32)
            continue()
        endif()
        list(APPEND filtered_headers ${f})
    endforeach()
    foreach(f ${resources})
        if(f MATCHES "/macos/" AND NOT APPLE)
            continue()
        endif()
        if(f MATCHES "/win/" AND NOT WIN32)
            continue()
        endif()
        list(APPEND filtered_resources ${f})
    endforeach()
    list(LENGTH add_sources num_add_sources)
    if (${num_add_sources} GREATER 0)
        list(APPEND filtered_sources ${add_sources})
    endif()
    add_executable(${name} WIN32 MACOSX_BUNDLE ${filtered_resources} ${filtered_headers} ${filtered_sources})
    mmo_deploy_runtime_dependencies(${name})
    # Only group files under the current source dir as a tree
    filter_files_under_dir(tree_files "${CMAKE_CURRENT_SOURCE_DIR}" ${filtered_headers} ${filtered_sources} ${filtered_resources})
    source_group(
        TREE "${CMAKE_CURRENT_SOURCE_DIR}"
        PREFIX "src"
        FILES ${tree_files}
    )
    # Group extra files (e.g. from deps) in a flat group
    set(extra_files)
    foreach(f ${filtered_headers} ${filtered_sources} ${filtered_resources})
        list(FIND tree_files "${f}" idx)
        if(idx EQUAL -1)
            list(APPEND extra_files "${f}")
        endif()
    endforeach()
    if(extra_files)
        source_group("external" FILES ${extra_files})
    endif()
    if(${CMAKE_CXX_COMPILER_ID} STREQUAL "GNU")
        target_link_libraries(${name} stdc++fs)
    endif()
endmacro()

# mmo_add_test(<name> [<library>...] [SHARDS <count>] [TIMEOUT <seconds>])
#
# Declares a test executable built from every source file in the current directory, linked
# against Catch2's shared main plus the given libraries. Registers it with CTest and with
# the all_tests aggregate target, so a new suite costs one folder and one call.
#
# Sources are gathered recursively, which is what lets a suite keep its fixtures in a
# test_helpers/ subdirectory. That also means one folder is one suite: do not nest a
# suite inside another. Note also that, unlike add_exe_recurse, this does not filter
# win/ or macos/ subdirectories -- no suite has needed platform-specific sources yet.
#
# SHARDS registers the suite as that many CTest tests (<name>_1, <name>_2, ...), each running its
# share of the test cases (deps/catch/catch_main.cpp), so `ctest --parallel` can run them side by
# side. For suites that spend their time waiting. TIMEOUT is per CTest test, 120 s by default.
function(mmo_add_test name)
	cmake_parse_arguments(TEST "" "SHARDS;TIMEOUT" "" ${ARGN})
	if (NOT TEST_SHARDS)
		set(TEST_SHARDS 1)
	endif()
	if (NOT TEST_TIMEOUT)
		set(TEST_TIMEOUT 120)
	endif()

	file(GLOB_RECURSE sources
		CONFIGURE_DEPENDS
		"${CMAKE_CURRENT_SOURCE_DIR}/*.cpp"
		"${CMAKE_CURRENT_SOURCE_DIR}/*.c"
	)
	file(GLOB_RECURSE headers
		CONFIGURE_DEPENDS
		"${CMAKE_CURRENT_SOURCE_DIR}/*.h"
		"${CMAKE_CURRENT_SOURCE_DIR}/*.hpp"
	)

	# An empty suite links, runs and reports success without executing a single assertion.
	# That is the one failure mode a green build cannot show you, so refuse it outright.
	if (NOT sources)
		message(FATAL_ERROR "mmo_add_test(${name}): no source files in ${CMAKE_CURRENT_SOURCE_DIR}")
	endif()

	add_executable(${name} ${headers} ${sources})
	mmo_deploy_runtime_dependencies(${name})

	target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
	target_link_libraries(${name} catch_main ${TEST_UNPARSED_ARGUMENTS})

	source_group(
		TREE "${CMAKE_CURRENT_SOURCE_DIR}"
		PREFIX "src"
		FILES ${headers} ${sources}
	)
	set_property(TARGET ${name} PROPERTY FOLDER "tests")

	if(${CMAKE_CXX_COMPILER_ID} STREQUAL "GNU")
		target_link_libraries(${name} stdc++fs)
	endif()

	# A hung test has to fail the run rather than block it forever, hence the timeouts.
	if (TEST_SHARDS GREATER 1)
		foreach(shard RANGE 1 ${TEST_SHARDS})
			math(EXPR shard_index "${shard} - 1")
			add_test(NAME ${name}_${shard} COMMAND ${name} --shard-count ${TEST_SHARDS} --shard-index ${shard_index})
			set_tests_properties(${name}_${shard} PROPERTIES TIMEOUT ${TEST_TIMEOUT})
		endforeach()
	else()
		add_test(NAME ${name} COMMAND ${name})
		set_tests_properties(${name} PROPERTIES TIMEOUT ${TEST_TIMEOUT})
	endif()

	if (TARGET all_tests)
		add_dependencies(all_tests ${name})
	endif()
endfunction()

MACRO(ADD_PRECOMPILED_HEADER _targetName _input)
	GET_FILENAME_COMPONENT(_name ${_input} NAME)
	get_filename_component(_name_no_ext ${_name} NAME_WE)
	if(MSVC)
		set_target_properties(${_targetName} PROPERTIES COMPILE_FLAGS "/Yu${_name}")
		set_source_files_properties("${_name_no_ext}.cpp" PROPERTIES COMPILE_FLAGS "/Yc${_name}")
	else()
		IF(APPLE)
			set_target_properties(
        		    ${_targetName} 
        		    PROPERTIES
        		    XCODE_ATTRIBUTE_GCC_PREFIX_HEADER "${CMAKE_CURRENT_SOURCE_DIR}/${_name_no_ext}.h"
        		    XCODE_ATTRIBUTE_GCC_PRECOMPILE_PREFIX_HEADER "YES"
        		)
		ELSE()
			if(UNIX)
				GET_FILENAME_COMPONENT(_path ${_input} PATH)
				SET(_outdir "${CMAKE_CURRENT_BINARY_DIR}")
				SET(_output "${_input}.gch")

				set_directory_properties(PROPERTY ADDITIONAL_MAKE_CLEAN_FILES _output)

				STRING(TOUPPER "CMAKE_CXX_FLAGS_${CMAKE_BUILD_TYPE}" _flags_var_name)
				SET(_compile_FLAGS ${${_flags_var_name}})

				GET_DIRECTORY_PROPERTY(_directory_flags INCLUDE_DIRECTORIES)
				list(REMOVE_ITEM _directory_flags /usr/include) #/usr/include is not needed in this list and can cause problems with gcc
				foreach(d ${_directory_flags})
                                        #-isystem to ignore warnings in foreign headers
					list(APPEND _compile_FLAGS "-isystem${d}")
				endforeach()

				GET_DIRECTORY_PROPERTY(_directory_flags COMPILE_DEFINITIONS)
				LIST(APPEND defines ${_directory_flags})

				string(TOUPPER "COMPILE_DEFINITIONS_${CMAKE_BUILD_TYPE}" defines_for_build_name)
				get_directory_property(defines_build ${defines_for_build_name})
				list(APPEND defines ${defines_build})

				foreach(item ${defines})
					list(APPEND _compile_FLAGS "-D${item}")
				endforeach()

				LIST(APPEND _compile_FLAGS ${CMAKE_CXX_FLAGS})

				SEPARATE_ARGUMENTS(_compile_FLAGS)
				ADD_CUSTOM_COMMAND(
					OUTPUT ${_output}
					COMMAND ${CMAKE_CXX_COMPILER}
					${_compile_FLAGS}
					-x c++-header
					-fPIC
					-o ${_output}
					${_input}
					DEPENDS ${_input} #${CMAKE_CURRENT_BINARY_DIR}/${_name}
				)
				ADD_CUSTOM_TARGET(${_targetName}_gch
					DEPENDS	${_output}
				)
				ADD_DEPENDENCIES(${_targetName} ${_targetName}_gch)
			endif()
		ENDIF()
	endif()
ENDMACRO()

MACRO(remove_pch_cpp sources pch_cpp)
	if(UNIX)
		list(REMOVE_ITEM ${sources} ${pch_cpp})
	endif()
ENDMACRO()


# Converts HLSL shaders into Metal shader blobs (macOS only). Each shader becomes a header
# <Name>.metal.h in the target's binary dir holding the array g_<Name>, the same symbol fxc
# generates for the D3D11 build, so code includes either header under one name. The stage is
# taken from the file name prefix (VS_, PS_ or CS_).
function(mmo_add_metal_shaders target)
	set(outDir "${CMAKE_CURRENT_BINARY_DIR}/metal_shaders")
	set(outputs "")
	foreach(shader ${ARGN})
		get_filename_component(shaderName ${shader} NAME_WE)
		get_filename_component(shaderDir ${shader} DIRECTORY)
		string(SUBSTRING ${shaderName} 0 3 prefix)
		if (prefix STREQUAL "VS_")
			set(stage vs)
		elseif (prefix STREQUAL "PS_")
			set(stage ps)
		elseif (prefix STREQUAL "CS_")
			set(stage cs)
		else()
			message(FATAL_ERROR "Unable to tell the stage of shader ${shader}")
		endif()

		file(GLOB shaderIncludes "${shaderDir}/*.hlsli")
		set(outFile "${outDir}/${shaderName}.metal.h")
		add_custom_command(
			OUTPUT ${outFile}
			COMMAND $<TARGET_FILE:hlsl2msl> ${shader} ${stage} ${outFile} g_${shaderName}
			DEPENDS hlsl2msl ${shader} ${shaderIncludes}
			COMMENT "Converting ${shaderName} to Metal"
			VERBATIM
		)
		list(APPEND outputs ${outFile})
	endforeach()

	target_sources(${target} PRIVATE ${outputs})
	target_include_directories(${target} PRIVATE ${outDir})
endfunction()
