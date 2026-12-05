#!/bin/bash
# Build the OpenGL ES 3.0 executable for arm32 or arm64 Linux (MH3_ARCH,
# default arm32): $MH3_BUILD_DIR/MH3, default build/linux-$MH3_ARCH/MH3.
# MH3_EXTRA_CMAKE_ARGS adds CMake options (for example -DMH3_DEVELOPMENT=ON);
# BUILD_JOBS sets the parallelism. A render thread draws through OpenGL ES 3.0.
# Run arm32 builds inside scripts/docker-build.sh.
set -euo pipefail
cd "$(dirname "$0")/.."
source scripts/target.sh
mkdir -p logs
# Each build compiles dependencies in its own _deps directory (release objects
# are LLVM bitcode); reuse downloaded source trees from sibling builds.
dependencies=()
for dependency in sdl xxhash fmt imgui sqlite3 zstd freetype png zlib; do
  for other in build/aurora-"$MH3_ARCH" build/linux-"$MH3_ARCH" build/linux-"$MH3_ARCH"-dev build/aurora-arm64; do
    if [[ $other != "$MH3_BUILD_DIR" && -d $other/_deps/$dependency-src ]]; then
      dependencies+=("-DFETCHCONTENT_SOURCE_DIR_${dependency^^}=$PWD/$other/_deps/$dependency-src")
      break
    fi
  done
done
cmake -S runtime -B "$MH3_BUILD_DIR" -G Ninja "${MH3_CROSS_ARGS[@]}" \
  -DMH3_AURORA_ROOT="${AURORA_ROOT:-$PWD/aurora-main}" \
  -DFETCHCONTENT_BASE_DIR="$PWD/$MH3_BUILD_DIR/_deps" "${dependencies[@]}" \
  -DCMAKE_BUILD_TYPE=Release "${MH3_COMPILER_ARGS[@]}" \
  -DAURORA_SDL3_PROVIDER=auto -DAURORA_ENABLE_CARD=OFF ${MH3_EXTRA_CMAKE_ARGS:-} \
  -DCMAKE_PROJECT_aurora_INCLUDE="$PWD/scripts/aurora-compat.cmake" 2>&1 | tee logs/aurora-configure.log
cmake --build "$MH3_BUILD_DIR" --target MH3 MH3ControllerHostTest --parallel "${BUILD_JOBS:-$(getconf _NPROCESSORS_ONLN)}" -- ${MH3_NINJA_ARGS:-} 2>&1 | tee logs/aurora-build.log
echo "Built $MH3_BUILD_DIR/MH3 ($MH3_ARCH Linux, OpenGL ES 3.0)"
