#!/usr/bin/env bash
set -euo pipefail

project_dir="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
output_dir="$(realpath -m "${1:-$project_dir/build-win64}")"
: "${LLVM_MINGW_ROOT:?Path to the LLVM-MinGW UCRT toolchain}"
: "${RAYLIB_ROOT:?Path to the raylib 5.5 Windows MinGW-w64 distribution}"
tool_dir="$(realpath "$LLVM_MINGW_ROOT")/bin"
raylib_dir="$(realpath "$RAYLIB_ROOT")"

python3 "$project_dir/tools/embed_assets.py" "$project_dir/assets" "$output_dir"
(
    cd "$output_dir"
    "$tool_dir/llvm-rc" /FO assets.res assets.rc
)
"$tool_dir/x86_64-w64-mingw32-clang++" -std=c++20 -O2 -Wall -Wextra \
    -isystem "$raylib_dir/include" "$project_dir"/src/*.cpp \
    "$raylib_dir/lib/libraylib.a" "$output_dir/assets.res" \
    -static -mwindows -Wl,--strip-all -lopengl32 -lgdi32 -lwinmm -lshell32 \
    -o "$output_dir/NKZ-Transit.exe"
