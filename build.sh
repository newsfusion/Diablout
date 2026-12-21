#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")"
cmake -S src -B build -DNONET=ON -DUSE_SDL1=OFF -DCMAKE_BUILD_TYPE=Release \
  -DBUILD_TESTING=OFF -DBUILD_ASSETS_MPQ=OFF -DDISCORD_INTEGRATION=OFF "$@"
cmake --build build --parallel "${JOBS:-6}"
