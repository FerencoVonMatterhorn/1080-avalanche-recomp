cmake_minimum_required(VERSION 3.20)
project(GameCubeHeadless LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

find_package(Python3 REQUIRED COMPONENTS Interpreter)
find_program(DOLRECOMP_EXECUTABLE NAMES dolrecomp REQUIRED)
set(GXRUNTIME_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/deps/GXRuntime"
    CACHE PATH "GXRuntime checkout directory")

set(GXRUNTIME_ENABLE_AURORA OFF)
set(GXRUNTIME_ENABLE_AURORA_RECOMP OFF)
set(BUILD_TESTING OFF)
add_subdirectory("${GXRUNTIME_SOURCE_DIR}" gxruntime EXCLUDE_FROM_ALL)

set(fixture_dol "${CMAKE_CURRENT_BINARY_DIR}/smoke.dol")
set(generated_dir "${CMAKE_CURRENT_BINARY_DIR}/guest/generated")
# DolRecomp emits one chunk for the test's text section at 0x80003100.
set(guest_chunk "${generated_dir}/chunks/chunk_0000_text0_80003100.c")
set(fixture_generator "${CMAKE_CURRENT_SOURCE_DIR}/tools/make_smoke_dol.py")
set(fixture_map "${CMAKE_CURRENT_SOURCE_DIR}/tools/smoke.map")

add_custom_command(
    OUTPUT "${fixture_dol}" "${generated_dir}/generated.h"
           "${generated_dir}/generated.c" "${generated_dir}/generated_symbols.h"
           "${guest_chunk}"
    COMMAND Python3::Interpreter "${fixture_generator}" "${fixture_dol}"
    COMMAND "${DOLRECOMP_EXECUTABLE}" --gamecube --map "${fixture_map}"
            "${fixture_dol}" "${CMAKE_CURRENT_BINARY_DIR}/guest"
    DEPENDS "${fixture_generator}" "${fixture_map}" "${DOLRECOMP_EXECUTABLE}"
    VERBATIM
)

add_executable(gx-headless src/headless.c "${generated_dir}/generated.c" "${guest_chunk}")
target_compile_definitions(gx-headless PRIVATE SMOKE_DOL_PATH="${fixture_dol}")
target_include_directories(gx-headless PRIVATE "${generated_dir}")
target_link_libraries(gx-headless PRIVATE GXRuntime::runtime)

enable_testing()
add_test(NAME gx-headless-smoke COMMAND gx-headless)
