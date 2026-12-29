#!/bin/bash
# Builds and runs shared_memory_test.cpp, after the Linux build
set -e
cd "$(dirname "$0")/.."
B=build/linux O=$(mktemp -d)
trap 'rm -rf "$O"' EXIT
clang++-22 -std=c++23 -O1 -fno-char8_t -msse4.1 -mcmodel=medium -DREX_BUILDING_GPU_XENOS -DREX_PHYSICAL_OFFSET_IN_CODE=0 -DREXGLUE_BUILD_CONFIG='"Release"' -Irexglue-sdk/src -Irexglue-sdk/include -Irexglue-sdk \
  -I$B/rexglue-sdk/include -Irexglue-sdk/thirdparty/simde $(find rexglue-sdk/thirdparty/spdlog/include rexglue-sdk/thirdparty/fmt/include -maxdepth 0 2>/dev/null | sed 's/^/-I/') \
  tests/shared_memory_test.cpp $B/rexglue-sdk/src/gpu/xenos/CMakeFiles/rexgpu-xenos-base.dir/shared_memory.cpp.o \
  $B/librexbase.so -lpthread -ldl -Wl,-rpath,$PWD/$B -o "$O/test"
REX_PAGE_LOG2=14 "$O/test"
