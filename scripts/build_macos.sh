#!/usr/bin/env bash
# scripts/build_macos.sh
# Configures and builds the project on macOS (Apple Silicon or Intel).
# Usage: bash scripts/build_macos.sh [Debug|Release]

set -euo pipefail

BUILD_TYPE="${1:-Release}"
BUILD_DIR="build"

echo "==> Build type: $BUILD_TYPE"

# ---- Detect Homebrew prefix (works on both Apple Silicon and Intel) -----
BREW_PREFIX="$(brew --prefix)"

# ---- Prefer Homebrew LLVM clang for full C++17 support -----------------
LLVM_PREFIX="${BREW_PREFIX}/opt/llvm"
if [ -f "${LLVM_PREFIX}/bin/clang++" ]; then
    export CC="${LLVM_PREFIX}/bin/clang"
    export CXX="${LLVM_PREFIX}/bin/clang++"
    echo "==> Using Homebrew LLVM clang++ at ${CXX}"
else
    echo "==> Using system clang++ (Xcode Command Line Tools)"
    export CC="clang"
    export CXX="clang++"
fi

# ---- OpenSSL (Homebrew) — must be told explicitly on macOS --------------
OPENSSL_ROOT="${BREW_PREFIX}/opt/openssl@3"

# ---- Boost (Homebrew) --------------------------------------------------
BOOST_ROOT="${BREW_PREFIX}/opt/boost"

echo "==> Configuring..."
cmake -B "${BUILD_DIR}" -G Ninja \
    -DCMAKE_BUILD_TYPE="${BUILD_TYPE}" \
    -DCMAKE_C_COMPILER="${CC}" \
    -DCMAKE_CXX_COMPILER="${CXX}" \
    -DCMAKE_CXX_FLAGS="-Wall -Wextra -O2" \
    -DOPENSSL_ROOT_DIR="${OPENSSL_ROOT}" \
    -DBOOST_ROOT="${BOOST_ROOT}" \
    -DBoost_NO_SYSTEM_PATHS=ON

echo "==> Building..."
cmake --build "${BUILD_DIR}" --parallel

echo ""
echo "==> Build complete. Binary at: ./${BUILD_DIR}/binance_capture"
echo ""
echo "Quick test run (30 seconds, BTCUSDT spot):"
echo "  ./${BUILD_DIR}/binance_capture --venue spot --symbols BTCUSDT --duration 30 --output-dir ./output"
