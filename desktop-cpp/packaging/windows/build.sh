#!/usr/bin/env bash
# Run in an MSYS2 CLANG64 terminal from any working directory.
set -euo pipefail
if [[ ${MSYSTEM:-} != CLANG64 ]]; then
    echo 'Open the MSYS2 CLANG64 terminal first.' >&2
    exit 1
fi
cd "$(dirname "$0")/../.."
build=build/windows
prefix=$(cygpath -m "$MINGW_PREFIX")
export QT_PLUGIN_PATH="$prefix/share/qt6/plugins"
command -v ffmpeg >/dev/null || { echo 'Install the CLANG64 ffmpeg package first.' >&2; exit 1; }
cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON \
    -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_RC_COMPILER=llvm-windres -DCMAKE_PREFIX_PATH="$prefix"
cmake --build "$build" --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-4}"
ctest --test-dir "$build" --output-on-failure
python packaging/windows/package.py --build "$build" --prefix "$prefix" "$@"
