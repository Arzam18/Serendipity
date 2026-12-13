cmake_minimum_required(VERSION 3.18)
project(SerendipityNative LANGUAGES CXX ASM)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(NNUE_FILE "" CACHE FILEPATH "Official Serendipity net2.nnue network to embed")

# Locate the native source directory. The repository currently stores the
# native files beside the original Maven/Java project under `Serendipity/`
# (capital S). Also accept the lowercase folder and a flat source layout so
# that case-sensitive Linux runners and local builds behave consistently.
set(SERENDIPITY_NATIVE_DIR "")
foreach(_candidate
    "${CMAKE_CURRENT_SOURCE_DIR}/Serendipity"
    "${CMAKE_CURRENT_SOURCE_DIR}/serendipity"
    "${CMAKE_CURRENT_SOURCE_DIR}")
    if(EXISTS "${_candidate}/main.cpp"
       AND EXISTS "${_candidate}/engine.hpp"
       AND EXISTS "${_candidate}/chess.cpp"
       AND EXISTS "${_candidate}/nnue.cpp"
       AND EXISTS "${_candidate}/search.cpp")
        set(SERENDIPITY_NATIVE_DIR "${_candidate}")
        break()
    endif()
endforeach()

if(NOT SERENDIPITY_NATIVE_DIR)
    message(FATAL_ERROR
        "Cannot locate Serendipity native sources. Checked these locations: "
        "'${CMAKE_CURRENT_SOURCE_DIR}/Serendipity/', "
        "'${CMAKE_CURRENT_SOURCE_DIR}/serendipity/', and "
        "'${CMAKE_CURRENT_SOURCE_DIR}/'. Required files: main.cpp, engine.hpp, "
        "chess.cpp, nnue.cpp, and search.cpp.")
endif()
message(STATUS "Serendipity native sources: ${SERENDIPITY_NATIVE_DIR}")

add_executable(serendipity
    "${SERENDIPITY_NATIVE_DIR}/main.cpp"
    "${SERENDIPITY_NATIVE_DIR}/chess.cpp"
    "${SERENDIPITY_NATIVE_DIR}/nnue.cpp"
    "${SERENDIPITY_NATIVE_DIR}/search.cpp"
    "${SERENDIPITY_NATIVE_DIR}/pesto.cpp"
    "${SERENDIPITY_NATIVE_DIR}/compat.cpp"
    "${SERENDIPITY_NATIVE_DIR}/move_list.cpp"
    "${SERENDIPITY_NATIVE_DIR}/chess_api.cpp"
    "${SERENDIPITY_NATIVE_DIR}/uci_compat.cpp")

target_include_directories(serendipity PRIVATE "${SERENDIPITY_NATIVE_DIR}")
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
    configure_file("${SERENDIPITY_NATIVE_DIR}/network_blob.S.in" "${CMAKE_CURRENT_BINARY_DIR}/network_blob.S" @ONLY)
    target_sources(serendipity PRIVATE ${CMAKE_CURRENT_BINARY_DIR}/network_blob.S)
    target_compile_definitions(serendipity PRIVATE SERENDIPITY_EMBEDDED_NET=1)
endif()

if(CMAKE_BUILD_TYPE STREQUAL "Release")
    target_compile_definitions(serendipity PRIVATE NDEBUG)
endif()

enable_testing()
add_test(NAME serendipity_native_perft COMMAND serendipity --selftest)
