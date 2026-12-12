cmake_minimum_required(VERSION 3.18)
project(SerendipityNative LANGUAGES CXX ASM)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(NNUE_FILE "" CACHE FILEPATH "Official Serendipity net2.nnue network to embed")

add_executable(serendipity
    serendipity/main.cpp
    serendipity/chess.cpp
    serendipity/nnue.cpp
    serendipity/search.cpp)

target_include_directories(serendipity PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/serendipity)
target_compile_options(serendipity PRIVATE -O3 -Wall -Wextra -Wno-unused-parameter)
if(ANDROID AND ANDROID_ABI STREQUAL "arm64-v8a")
    # ARMv8-A AArch64 mandates Advanced SIMD (NEON).
    target_compile_options(serendipity PRIVATE -march=armv8-a+simd -mtune=cortex-a76)
endif()

if(NNUE_FILE)
    if(NOT EXISTS "${NNUE_FILE}")
        message(FATAL_ERROR "NNUE_FILE does not exist: ${NNUE_FILE}")
    endif()
    get_filename_component(SERENDIPITY_NET_ABS "${NNUE_FILE}" REALPATH)
    configure_file(serendipity/network_blob.S.in ${CMAKE_CURRENT_BINARY_DIR}/network_blob.S @ONLY)
    target_sources(serendipity PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/network_blob.S)
    target_compile_definitions(serendipity PRIVATE SERENDIPITY_EMBEDDED_NET=1)
endif()

if(CMAKE_BUILD_TYPE STREQUAL "Release")
    target_compile_definitions(serendipity PRIVATE NDEBUG)
endif()

enable_testing()
add_test(NAME serendipity_native_perft COMMAND serendipity --selftest)
