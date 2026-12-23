# worklog - CMake build for Windows (MSVC or MinGW) and anywhere else.
# The Makefile is the reference build on Linux; this one exists so the
# project also opens in Visual Studio / CLion and builds with MSVC.
#
#   cmake -S . -B build-cmake
#   cmake --build build-cmake --config Release
#   ctest --test-dir build-cmake -C Release --output-on-failure
cmake_minimum_required(VERSION 3.10)
project(worklog VERSION 1.0.0 LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)

option(WORKLOG_WERROR "Treat warnings as errors (GCC/Clang only)" OFF)

# Everything except main(), shared by the program and the tests.
set(WORKLOG_CORE_SOURCES
	src/cli.c
	src/commands.c
	src/csv.c
	src/date.c
	src/menu.c
	src/platform.c
	src/report.c
	src/store.c
	src/ticket.c
	src/todo.c
	src/util.c
	src/worklog.c
)

add_library(worklog_core STATIC ${WORKLOG_CORE_SOURCES})
target_include_directories(worklog_core PUBLIC include)

add_executable(worklog src/main.c)
target_link_libraries(worklog PRIVATE worklog_core)

if(MSVC)
	# /W4 is MSVC's "-Wall -Wextra"; /utf-8 makes string literals UTF-8;
	# the _CRT_ define silences "fopen is unsafe" advice we cannot act on
	# in portable C.
	target_compile_options(worklog_core PUBLIC /W4 /utf-8)
	target_compile_definitions(worklog_core PUBLIC _CRT_SECURE_NO_WARNINGS)
else()
	target_compile_options(worklog_core PUBLIC
		-Wall -Wextra -Wpedantic -Wshadow -Wconversion
		-Wstrict-prototypes)
	if(WORKLOG_WERROR)
		target_compile_options(worklog_core PUBLIC -Werror)
	endif()
	if(MINGW)
		# MinGW's default printf lacks %zu; use its ISO-conforming one.
		target_compile_definitions(worklog_core PUBLIC
			__USE_MINGW_ANSI_STDIO=1)
	endif()
endif()

# ---- tests -------------------------------------------------------------------
enable_testing()

file(GLOB WORKLOG_TEST_SOURCES tests/*.c)
add_executable(test_runner ${WORKLOG_TEST_SOURCES})
target_link_libraries(test_runner PRIVATE worklog_core)
target_include_directories(test_runner PRIVATE tests)

# The tests create scratch files in the working directory.
add_test(NAME unit
	COMMAND test_runner
	WORKING_DIRECTORY ${CMAKE_CURRENT_BINARY_DIR})
