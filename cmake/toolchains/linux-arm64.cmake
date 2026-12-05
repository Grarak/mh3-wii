# Cross-compile MH3 for arm64 (aarch64) Linux with Clang.
# Usage: cmake -DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/linux-arm64.cmake ...
# Set MH3_SYSROOT to a target root filesystem (Vulkan/X11/Wayland/ALSA headers
# and libraries); without it the host's multiarch cross packages are used.
set(CMAKE_SYSTEM_NAME Linux)
set(CMAKE_SYSTEM_PROCESSOR aarch64)
set(mh3_triple aarch64-linux-gnu)
if(DEFINED ENV{MH3_CLANG} AND NOT "$ENV{MH3_CLANG}" STREQUAL "")
  set(mh3_clang "$ENV{MH3_CLANG}")
else()
  find_program(mh3_clang NAMES clang-21 clang REQUIRED)
endif()
string(REGEX REPLACE "clang([^/]*)$" "clang++\\1" mh3_clangxx "${mh3_clang}")
set(CMAKE_C_COMPILER "${mh3_clang}")
set(CMAKE_CXX_COMPILER "${mh3_clangxx}")
set(CMAKE_ASM_COMPILER "${mh3_clang}")
set(CMAKE_C_COMPILER_TARGET ${mh3_triple})
set(CMAKE_CXX_COMPILER_TARGET ${mh3_triple})
set(CMAKE_ASM_COMPILER_TARGET ${mh3_triple})
set(CMAKE_LIBRARY_ARCHITECTURE ${mh3_triple})
set(CMAKE_EXE_LINKER_FLAGS_INIT "-fuse-ld=lld")
set(CMAKE_SHARED_LINKER_FLAGS_INIT "-fuse-ld=lld")

if(DEFINED ENV{MH3_SYSROOT})
  set(CMAKE_SYSROOT "$ENV{MH3_SYSROOT}")
endif()

set(ENV{PKG_CONFIG_LIBDIR} "${CMAKE_SYSROOT}/usr/lib/${mh3_triple}/pkgconfig:${CMAKE_SYSROOT}/usr/share/pkgconfig")
set(ENV{PKG_CONFIG_SYSROOT_DIR} "${CMAKE_SYSROOT}")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
