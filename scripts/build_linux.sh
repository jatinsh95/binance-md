#!/usr/bin/env bash
# scripts/build_linux.sh
# Usage: bash scripts/build_linux.sh [Debug|Release]

set -euo pipefail

BUILD_TYPE="${1:-Release}"
BUILD_DIR="build"

echo "==> Build type: $BUILD_TYPE"
echo "==> Configuring..."

cmake -B "${BUILD_DIR}" -G Ninja \
    -DCMAKE_BUILD_TYPE="${BUILD_TYPE}" \
    -DCMAKE_CXX_COMPILER=g++-12 \
    -DCMAKE_CXX_FLAGS="-Wall -Wextra -O2"

echo "==> Building..."
cmake --build "${BUILD_DIR}" --parallel

echo ""
echo "==> Build complete. Binary at: ./${BUILD_DIR}/binance_capture"
