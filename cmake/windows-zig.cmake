# Cross-compiles for 64-bit Windows with Zig, which must be on PATH.
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
set(CMAKE_C_COMPILER zig cc)
set(CMAKE_C_COMPILER_TARGET x86_64-windows-gnu)
set(CMAKE_AR "${CMAKE_CURRENT_LIST_DIR}/../deps/toolchain/bin/ar" CACHE FILEPATH "")
set(CMAKE_RANLIB "${CMAKE_CURRENT_LIST_DIR}/../deps/toolchain/bin/ranlib" CACHE FILEPATH "")
