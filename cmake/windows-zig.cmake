# Cross-compiles for 64-bit Windows with the Zig toolchain in deps/toolchain.
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR AMD64) # what Windows calls it; picks the prebuilt libraries
set(_bin "${CMAKE_CURRENT_LIST_DIR}/../deps/toolchain/bin")
# Wrapper scripts, because some libraries drop the "cc" of "zig cc".
set(CMAKE_C_COMPILER "${_bin}/cc")
set(CMAKE_CXX_COMPILER "${_bin}/c++")
set(CMAKE_C_COMPILER_TARGET x86_64-windows-gnu)
set(CMAKE_CXX_COMPILER_TARGET x86_64-windows-gnu)
set(CMAKE_ASM_COMPILER_TARGET x86_64-windows-gnu)
set(CMAKE_AR "${_bin}/ar" CACHE FILEPATH "")
set(CMAKE_RANLIB "${_bin}/ranlib" CACHE FILEPATH "")
# Abseil wants windows.globalization.h from this version on; Zig does not ship it.
set(CMAKE_C_FLAGS_INIT "-DNTDDI_VERSION=0x0A00000B")
set(CMAKE_CXX_FLAGS_INIT "-DNTDDI_VERSION=0x0A00000B")
# Zig's resource compiler takes Microsoft's options, not those of windres.
set(CMAKE_RC_COMPILER "${_bin}/zig")
set(CMAKE_RC_COMPILE_OBJECT
    "<CMAKE_RC_COMPILER> rc /:output-format coff /:target x64 <DEFINES> <INCLUDES> /fo <OBJECT> -- <SOURCE>")
