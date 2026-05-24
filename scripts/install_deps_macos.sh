#!/usr/bin/env bash
# scripts/install_deps_macos.sh
# Installs all build dependencies on macOS via Homebrew.
# Usage: bash scripts/install_deps_macos.sh

set -euo pipefail

echo "==> Checking for Homebrew..."
if ! command -v brew &>/dev/null; then
    echo "Homebrew not found. Installing..."
    /bin/bash -c "$(curl -fsSL https://raw.githubusercontent.com/Homebrew/install/HEAD/install.sh)"
fi

echo "==> Installing build tools and dependencies..."
brew update
brew install \
    cmake \
    ninja \
    llvm \
    openssl@3 \
    boost \
    zlib

echo ""
echo "==> All dependencies installed."
echo ""
echo "To build the project, run:"
echo ""
echo "  bash scripts/build_macos.sh"
echo ""
echo "NOTE: If 'brew install llvm' installs clang to a non-standard path,"
echo "the build script sets CC/CXX automatically."
