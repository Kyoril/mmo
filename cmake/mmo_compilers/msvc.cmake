# This file, when included, does some config options for Microsoft Visual Studio.

# Suffixed for sanitizer builds -- see mmo_compiler_settings.cmake for why.
if (MMO_ENABLE_ASAN)
	set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}/bin-asan)
else()
	set(CMAKE_RUNTIME_OUTPUT_DIRECTORY ${CMAKE_SOURCE_DIR}/bin)
endif()

# Make sure Visual Studio 2017 or newer is used
if (MSVC_VERSION LESS 1910)
	message(FATAL_ERROR "Visual Studio 2017 or newer is required in order to build this project! Please upgrade.")
endif()

# Make sure 64 bit build is used
if(NOT "${CMAKE_SIZEOF_VOID_P}" STREQUAL "8")
    message(FATAL_ERROR "This project needs to be built using a 64 bit compiler! Please use Win64 Visual Studio build options.")
endif()

# Enable solution folders
set_property(GLOBAL PROPERTY USE_FOLDERS ON)

# Compiler switches are bound to C and C++: as plain definitions they also reach the resource
# compiler, which Ninja builds call directly and which rejects them (RC1106).
set(MMO_FOR_CXX "$<COMPILE_LANGUAGE:CXX>")
set(MMO_FOR_C_AND_CXX "$<OR:$<COMPILE_LANGUAGE:C>,$<COMPILE_LANGUAGE:CXX>>")

# Enable the newest C++ features
add_compile_options("$<${MMO_FOR_CXX}:/std:c++latest>")
add_compile_options("$<${MMO_FOR_C_AND_CXX}:/arch:SSE2>")

# Debug: inline functions marked inline (/Ob1) instead of none (/Ob0, CMake's default). Without
# it every Vector3 operator and one-line getter is a real call, which made math-heavy client
# code several times slower than it needs to be. Code stays unoptimized (/Od) and steppable;
# only the inlined helpers lose their own stack frame.
foreach (flagVar CMAKE_CXX_FLAGS_DEBUG CMAKE_C_FLAGS_DEBUG)
	string(REPLACE "/Ob0" "/Ob1" ${flagVar} "${${flagVar}}")
endforeach()

# If in release mode, enable optimizations and link time code generation
set(CMAKE_CXX_FLAGS_RELEASE "${CMAKE_CXX_FLAGS_RELEASE} /Zi")
set(CMAKE_EXE_LINKER_FLAGS_RELEASE "${CMAKE_EXE_LINKER_FLAGS_RELEASE} /DEBUG")

# We want to use Vista or later API since we need this for
# GetTickCount64 which is not available on XP and prior
# No WIN32_LEAN_AND_MEAN for everyone: expat gets malloc through the full windows.h.
add_definitions(-D_WIN32_WINNT=0x0A00)
add_definitions("-D_SILENCE_CXX23_ALIGNED_STORAGE_DEPRECATION_WARNING")

# Disable certain warnings and allow big object files
add_definitions(-D_CRT_SECURE_NO_WARNINGS -D_SCL_SECURE_NO_WARNINGS -D_WINSOCK_DEPRECATED_NO_WARNINGS)
foreach (compilerSwitch /wd4267 /wd4244 /wd4800 /bigobj /Gy)
	add_compile_options("$<${MMO_FOR_C_AND_CXX}:${compilerSwitch}>")
endforeach()

# Several files of one target at once. Only MSBuild needs it: Ninja runs one compiler per file itself.
if (CMAKE_GENERATOR MATCHES "Visual Studio")
	add_compile_options("$<${MMO_FOR_C_AND_CXX}:/MP>")
endif()

# Disable MIN and MAX macros for windows
add_definitions("-DNOMINMAX")

#add_compile_options(/EHs- /GR-)

# AddressSanitizer. Incompatible with incremental linking and with edit-and-continue debug
# info, so both are turned off when it is on.
if (MMO_ENABLE_ASAN)
	message(STATUS "AddressSanitizer enabled")
	add_compile_options(/fsanitize=address)
	string(REPLACE "/ZI" "/Zi" CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG}")
	add_link_options(/INCREMENTAL:NO)
endif()
