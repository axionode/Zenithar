#!/usr/bin/env bash
# Cross-build Zenithar.exe on Linux with MinGW-w64 (sudo apt install g++-mingw-w64-x86-64-posix cmake ninja-build)
set -euo pipefail
cd "$(dirname "$0")"
CFG="${1:-Release}"
python3 tools/gen_strings.py > /dev/null
cmake -S . -B build/mingw -G Ninja -DCMAKE_TOOLCHAIN_FILE=cmake/mingw-w64.cmake -DCMAKE_BUILD_TYPE="$CFG" > /dev/null
cmake --build build/mingw
c++ -O2 -std=c++20 tools/check_imports.cpp -o build/check_imports
build/check_imports build/mingw/Zenithar.exe
mkdir -p dist && cp build/mingw/Zenithar.exe dist/Zenithar.exe
ls -l dist/Zenithar.exe
