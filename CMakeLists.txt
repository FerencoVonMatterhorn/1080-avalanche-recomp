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

# The game runner is optional: it needs your own main.dol, which must match
# GTEE01 revision 0. Everything generated from it stays in the build directory.
set(GAME_DOL "" CACHE FILEPATH "main.dol from GTEE01 revision 0")
if(GAME_DOL)
    set(DOLRECOMP_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/deps/DolRecomp"
        CACHE PATH "DolRecomp checkout directory")
    set(game_dir "${CMAKE_CURRENT_BINARY_DIR}/game")
    file(MAKE_DIRECTORY "${game_dir}")
    set(trace_script "${CMAKE_CURRENT_SOURCE_DIR}/tools/trace_entries.py")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
                 "${GAME_DOL}" "${trace_script}" "${DOLRECOMP_EXECUTABLE}")
    # Chunk names depend on the DOL, so generate them while configuring.
    execute_process(
        COMMAND "${DOLRECOMP_EXECUTABLE}" --gamecube "${GAME_DOL}" "${game_dir}/recomp"
        OUTPUT_FILE "${game_dir}/dolrecomp.log" COMMAND_ERROR_IS_FATAL ANY)
    execute_process(
        COMMAND "${Python3_EXECUTABLE}" "${trace_script}" "${GAME_DOL}"
                "${game_dir}/recomp/generated" "${game_dir}/traced"
        COMMAND_ERROR_IS_FATAL ANY)
    file(GLOB game_chunks "${game_dir}/traced/chunks/*.c")

    # GXRuntime's devices, built on DolRecomp's CPU runtime (see src/game/shim).
    set(game_runtime_sources
        aram audio_dma boot cp di efb_access exi gap_report headless_backend
        interrupts loader mi mmio_bus pe platform si)
    list(TRANSFORM game_runtime_sources REPLACE "(.+)" "${GXRUNTIME_SOURCE_DIR}/src/\\1.c")

    add_executable(gtee01-headless
        src/game/main.c src/game/disc.c src/game/dsp.c src/game/machine.c src/game/trace.c
        "${DOLRECOMP_SOURCE_DIR}/src/cpu/cpu.c" ${game_runtime_sources} ${game_chunks})
    target_include_directories(gtee01-headless PRIVATE
        src src/game/shim "${DOLRECOMP_SOURCE_DIR}/src" "${GXRUNTIME_SOURCE_DIR}/include"
        "${game_dir}/traced")
    set_target_properties(gtee01-headless PROPERTIES C_EXTENSIONS ON)
    # The chunks are huge; -O1 keeps the build short.
    target_compile_options(gtee01-headless PRIVATE -O1 -fno-strict-aliasing)
    set_source_files_properties(${game_chunks} PROPERTIES COMPILE_OPTIONS "-w")
    target_link_libraries(gtee01-headless PRIVATE m)
endif()
