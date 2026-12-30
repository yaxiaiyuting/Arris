#!/usr/bin/env bash
# shellcheck disable=SC2034
set -euo pipefail
# Sourced by the build scripts. The SDK lives outside the source checkout.
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)
cd "${1:?Pass the SDK directory created by prepare.sh}"
cmp "$here/sources.lock" .prepared
export SDK=$PWD TARGET=x86_64-w64-mingw32 PREFIX=$PWD/prefix TC=$PWD/toolchain/usr
export PATH="$TC/bin:$PATH" PKG_CONFIG_PATH="" PKG_CONFIG_LIBDIR="$PREFIX/lib/pkgconfig:$PREFIX/share/pkgconfig"
jobs=${CMAKE_BUILD_PARALLEL_LEVEL:-5}
cross=(-G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_TOOLCHAIN_FILE="$here/toolchain.cmake")
