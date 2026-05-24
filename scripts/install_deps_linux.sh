#!/usr/bin/env bash
# scripts/install_deps_linux.sh
# Installs all build dependencies on Ubuntu 22.04 / Debian.
# Usage: sudo bash scripts/install_deps_linux.sh

set -euo pipefail

apt-get update
apt-get install -y \
    cmake \
    ninja-build \
    g++-12 \
    clang-15 \
    libssl-dev \
    libboost-all-dev \
    zlib1g-dev \
    valgrind \
    git

echo "==> All dependencies installed."
echo "Build with: bash scripts/build_linux.sh"
