#!/usr/bin/env bash
# Shared by the audio and Qt builds.
set -euo pipefail
source "$(dirname "$0")/env.sh"

build_library() {
    local lib=$1
    shift
    cmake -S "deps/$lib" -B "b/$lib" "${cross[@]}" -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
        -DCMAKE_INSTALL_PREFIX="$PREFIX" -DCMAKE_CXX_FLAGS="-D_WIN32_WINNT=0x0601 -DWINVER=0x0601" \
        -DCMAKE_C_FLAGS="-D_WIN32_WINNT=0x0601 -DWINVER=0x0601" "$@"
    cmake --build "b/$lib" --parallel "$jobs"
    cmake --install "b/$lib"
}
build_library zlib -DZLIB_BUILD_EXAMPLES=OFF
ln -sfn libzlib.dll.a "$PREFIX/lib/libz.dll.a"
build_library qrencode -DWITH_TOOLS=OFF -DWITH_TESTS=OFF -DWITHOUT_PNG=ON -DBUILD_SHARED_LIBS=OFF
mkdir -p "$PREFIX/include/utf8cpp"
cp -R deps/utfcpp/source/. "$PREFIX/include/utf8cpp/"
build_library taglib -DBUILD_TESTING=OFF -DBUILD_EXAMPLES=OFF -DBUILD_SHARED_LIBS=ON \
    -Dutf8cpp_INCLUDE_DIR="$PREFIX/include/utf8cpp" -DCMAKE_INCLUDE_PATH="$PREFIX/include/utf8cpp"

mkdir -p b/ssl
cd b/ssl
perl ../../deps/openssl/Configure mingw64 shared no-tests no-docs no-legacy no-module no-engine \
    --cross-compile-prefix="$TARGET-" --prefix="$PREFIX" --openssldir='/Program Files/Common Files/SSL' \
    --libdir=lib -D_WIN32_WINNT=0x0601 -DWINVER=0x0601 -O2
make -j"$jobs"
make install_sw
