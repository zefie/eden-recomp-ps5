#!/bin/bash
# Configures the PS5 build of the ReXGlue libraries into build/ps5-rex.
P=$(cd "$(dirname "$0")/.." && pwd)
export PS5_PAYLOAD_SDK=${PS5_PAYLOAD_SDK:-$P/../super-odyssey-ps5/.deps/ps5/sdk-with-platform}
cmake -S $P/rexglue-sdk -B $P/build/ps5-rex -G Ninja -DCMAKE_TOOLCHAIN_FILE=$P/ps5/toolchain.cmake -DCMAKE_BUILD_TYPE=Release \
  -DREXGLUE_BUILD_TESTS=OFF -DREXGLUE_ENABLE_TRACY=OFF -DREXGLUE_ENABLE_PERF_COUNTERS=ON "$@"
