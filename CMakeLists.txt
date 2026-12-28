cmake_minimum_required(VERSION 3.20)
project(GameCubeHeadless LANGUAGES C)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)

find_package(Python3 REQUIRED COMPONENTS Interpreter)
find_program(DOLRECOMP_EXECUTABLE NAMES dolrecomp REQUIRED)
set(GXRUNTIME_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/deps/GXRuntime"
    CACHE PATH "GXRuntime checkout directory")

option(GAME_WINDOW "Build the game with a window; needs the patched GXRuntime" OFF)
set(GXRUNTIME_ENABLE_AURORA ${GAME_WINDOW})
set(GXRUNTIME_ENABLE_AURORA_RECOMP ${GAME_WINDOW})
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
add_test(NAME list-disc COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tests/list_disc_test.py")

set(DOLRECOMP_SOURCE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/deps/DolRecomp"
    CACHE PATH "DolRecomp checkout directory")
if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|AMD64)$")
    # PowerPC code uses fused multiply-add all the time. Without the
    # processor's own instruction, fma() is slow, and inexact on Windows.
    set(game_cpu_options -mavx2 -mfma)
endif()

# The inline CPU helpers must give the same results as DolRecomp's functions.
add_executable(fast-cpu-test tests/fast_cpu_test.c "${DOLRECOMP_SOURCE_DIR}/src/cpu/cpu.c")
target_include_directories(fast-cpu-test PRIVATE src "${DOLRECOMP_SOURCE_DIR}/src")
target_compile_options(fast-cpu-test PRIVATE -O1 -fno-strict-aliasing ${game_cpu_options})
set_target_properties(fast-cpu-test PROPERTIES C_EXTENSIONS ON)
if(NOT WIN32)
    target_link_libraries(fast-cpu-test PRIVATE m)
endif()
add_test(NAME fast-cpu COMMAND fast-cpu-test)

# The memory card must keep saves intact.
add_executable(memory-card-test tests/memory_card_test.c src/game/exi.c src/game/net_adapter.c
    "${DOLRECOMP_SOURCE_DIR}/src/cpu/cpu.c" "${GXRUNTIME_SOURCE_DIR}/src/exi.c"
    "${GXRUNTIME_SOURCE_DIR}/src/gap_report.c")
target_include_directories(memory-card-test PRIVATE
    src src/game/shim "${DOLRECOMP_SOURCE_DIR}/src" "${GXRUNTIME_SOURCE_DIR}/include")
target_compile_options(memory-card-test PRIVATE -O1 -fno-strict-aliasing ${game_cpu_options})
set_target_properties(memory-card-test PROPERTIES C_EXTENSIONS ON)
if(NOT WIN32)
    target_link_libraries(memory-card-test PRIVATE m)
endif()
add_test(NAME memory-card COMMAND memory-card-test)

add_executable(pauses-test tests/pauses_test.c src/game/pauses.c)
target_include_directories(pauses-test PRIVATE
    src src/game/shim "${DOLRECOMP_SOURCE_DIR}/src" "${GXRUNTIME_SOURCE_DIR}/include")
set_target_properties(pauses-test PROPERTIES C_EXTENSIONS ON)
add_test(NAME pauses COMMAND pauses-test)

# The broadband adapter must deliver frames whole, once and to the right copy.
add_executable(net-adapter-test tests/net_adapter_test.c src/game/exi.c src/game/net_adapter.c src/game/net_link.c
    "${DOLRECOMP_SOURCE_DIR}/src/cpu/cpu.c" "${GXRUNTIME_SOURCE_DIR}/src/exi.c"
    "${GXRUNTIME_SOURCE_DIR}/src/gap_report.c")
target_include_directories(net-adapter-test PRIVATE
    src src/game/shim "${DOLRECOMP_SOURCE_DIR}/src" "${GXRUNTIME_SOURCE_DIR}/include")
target_compile_options(net-adapter-test PRIVATE -O1 -fno-strict-aliasing ${game_cpu_options})
set_target_properties(net-adapter-test PROPERTIES C_EXTENSIONS ON)
if(WIN32)
    target_link_libraries(net-adapter-test PRIVATE ws2_32)
else()
    target_link_libraries(net-adapter-test PRIVATE m)
endif()
add_test(NAME net-adapter COMMAND net-adapter-test)

# Where --wide puts the parts of the race display.
add_executable(wide-test tests/wide_test.c src/game/wide.c)
target_include_directories(wide-test PRIVATE
    src src/game/shim "${DOLRECOMP_SOURCE_DIR}/src" "${GXRUNTIME_SOURCE_DIR}/include")
target_compile_options(wide-test PRIVATE ${game_cpu_options})
if(NOT WIN32)
    target_link_libraries(wide-test PRIVATE m)
endif()
add_test(NAME wide COMMAND wide-test)

# The disc tools must reject damaged input and never overwrite the disc image.
if(NOT CMAKE_CROSSCOMPILING)
    add_test(NAME tools COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/tests/tools_test.py")
    set_tests_properties(tools PROPERTIES ENVIRONMENT "CC=${CMAKE_C_COMPILER}")
endif()

# The game runner is optional: it needs your own main.dol, which must match
# GTEE01 revision 0. Everything generated from it stays in the build directory.
set(GAME_DOL "" CACHE FILEPATH "main.dol from GTEE01 revision 0")
if(GAME_DOL)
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
        aram audio_dma ax_host boot cp di efb_access exi gap_report headless_backend
        interrupts loader mi mmio_bus pe platform si)
    list(TRANSFORM game_runtime_sources REPLACE "(.+)" "${GXRUNTIME_SOURCE_DIR}/src/\\1.c")

    add_library(gtee01-game OBJECT
        src/game/audio.c src/game/disc.c src/game/dsp.c src/game/exi.c src/game/machine.c src/game/net_adapter.c
        src/game/net_link.c src/game/pad.c src/game/pauses.c src/game/trace.c src/game/wide.c
        "${DOLRECOMP_SOURCE_DIR}/src/cpu/cpu.c" ${game_runtime_sources} ${game_chunks})
    target_include_directories(gtee01-game PUBLIC
        src src/game/shim "${DOLRECOMP_SOURCE_DIR}/src" "${GXRUNTIME_SOURCE_DIR}/include"
        "${game_dir}/traced")
    set_target_properties(gtee01-game PROPERTIES C_EXTENSIONS ON)
    if(WIN32)
        target_link_libraries(gtee01-game INTERFACE ws2_32)
    endif()
    if(MINGW)
        # Windows gives a program 1 MB of stack, Linux 8 MB; calls nest deeply here.
        target_link_options(gtee01-game INTERFACE -Wl,--stack,16777216)
    endif()
    # The chunks are huge; -O1 keeps the build short.
    target_compile_options(gtee01-game PUBLIC -O1 -fno-strict-aliasing)
    target_compile_options(gtee01-game PUBLIC ${game_cpu_options})
    set_source_files_properties("${DOLRECOMP_SOURCE_DIR}/src/cpu/cpu.c" PROPERTIES COMPILE_OPTIONS "-O3")
    set_source_files_properties(${game_chunks} PROPERTIES COMPILE_OPTIONS "-w")

    add_executable(gtee01-headless src/game/main.c)
    set_target_properties(gtee01-headless PROPERTIES C_EXTENSIONS ON)
    target_link_libraries(gtee01-headless PRIVATE gtee01-game m)

    if(GAME_WINDOW)
        enable_language(CXX)
        add_executable(gtee01 src/game/main.c src/game/video.c)
        set_target_properties(gtee01 PROPERTIES C_EXTENSIONS ON LINKER_LANGUAGE CXX)
        target_compile_definitions(gtee01 PRIVATE GAME_WINDOW)
        target_link_libraries(gtee01 PRIVATE gtee01-game GXRuntime::aurora)
        # The prebuilt Dawn needs GCC's C++ library, which Zig and Clang with
        # libc++ do not link. The two have different symbols and can coexist.
        set(GAME_LIBSTDCXX "" CACHE FILEPATH "libstdc++.so.6, when the compiler uses libc++")
        if(GAME_LIBSTDCXX)
            target_link_libraries(gtee01 PRIVATE "${GAME_LIBSTDCXX}")
        endif()
    endif()
endif()
