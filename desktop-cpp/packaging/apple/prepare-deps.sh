#!/bin/bash
# Prepare only the dependencies for the chosen SDK and CPU. SDK provides zlib.
# shellcheck source=native-env.sh
source "$(dirname "$0")/native-env.sh" "$@"
cache=${ARRIS_ARCHIVE_CACHE:-"$base/downloads"}
lock="$root/packaging/windows/legacy/sources.lock"
mkdir -p "$cache" "$prefix/lib" "$prefix/include" "$prefix/licenses" "$base/sources"
prepare_source() {
    local dep="$1" record sha url archive src staging f
    record=$(awk -v dep="deps/$dep" '$1 == dep {print $2, $3}' "$lock")
    read -r sha url <<< "$record"
    [[ ${#sha} == 64 && $url == https://* ]] || exit 1
    archive="$cache/deps-$dep"
    src="$base/sources/$dep-$sha"
    if [[ ! -d $src ]]; then
        if [[ ! -f $archive ]]; then
            curl -fL --retry 2 --proto '=https' --proto-redir '=https' -o "$archive.part" "$url"
            [[ $(shasum -a 256 "$archive.part" | awk '{print $1}') == "$sha" ]] || exit 1
            mv "$archive.part" "$archive"
        fi
        if [[ $(shasum -a 256 "$archive" | awk '{print $1}') != "$sha" ]]; then
            echo "SHA-256 mismatch in $archive" >&2
            exit 1
        fi
        staging=$(mktemp -d "$base/sources/.extract.XXXXXX")
        tar -xf "$archive" -C "$staging" --strip-components 1
        mv "$staging" "$src"
    fi
    for f in "$src"/LICENSE* "$src"/COPYING*; do
        if [[ -f $f ]]; then cp "$f" "$prefix/licenses/$dep-$(basename "$f")"; fi
    done
    dep_source=$src
}

build_library() {
    local name=$1
    shift
    if [[ $sdk == iphoneos ]]; then set -- -DCMAKE_SYSTEM_NAME=iOS "$@"; fi
    cmake -S "$dep_source" -B "$work/$name" -G Xcode \
        -DCMAKE_OSX_SYSROOT="$sdk_path" -DCMAKE_OSX_ARCHITECTURES="$arch" \
        -DCMAKE_OSX_DEPLOYMENT_TARGET="$minimum" -DCMAKE_INSTALL_PREFIX="$prefix" \
        -DCMAKE_INSTALL_LIBDIR=lib -DCMAKE_POLICY_VERSION_MINIMUM=3.5 \
        -DCMAKE_XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED=NO -DBUILD_SHARED_LIBS=OFF \
        "$@"
    cmake --build "$work/$name" --config Release --parallel "$jobs"
    cmake --install "$work/$name" --config Release
}

prepare_source utfcpp
utfcpp="$dep_source/source"
prepare_source taglib
build_library taglib -DBUILD_BINDINGS=OFF -DBUILD_TESTING=OFF -DBUILD_EXAMPLES=OFF \
    -DBUILD_FRAMEWORK=OFF -DCMAKE_DISABLE_FIND_PACKAGE_utf8cpp=ON -Dutf8cpp_INCLUDE_DIR="$utfcpp"
if [[ $sdk == macosx ]]; then
    prepare_source qrencode
    build_library qrencode -DWITH_TOOLS=OFF -DWITH_TESTS=OFF -DWITHOUT_PNG=ON -DCMAKE_DISABLE_FIND_PACKAGE_PNG=ON
fi
prepare_source openssl
openssl_target="darwin64-$arch"
if [[ $sdk == iphoneos ]]; then openssl_target=ios64-xcrun; fi
mkdir -p "$work/crypto" "$prefix/include/openssl"
(
    cd "$work/crypto"
    export SDKROOT="$sdk_path"
    if [[ ! -f Makefile ]]; then
        perl "$dep_source/Configure" "$openssl_target" -Os no-shared no-tests no-docs \
            no-legacy no-module no-engine no-dso no-apps no-autoload-config \
            --prefix=/usr/local --libdir=lib --openssldir=/etc/ssl
    fi
    make -j"$jobs" build_generated
    make -j"$jobs" libcrypto.a
    cp libcrypto.a "$prefix/lib/"
    cp "$dep_source"/include/openssl/*.h "$prefix/include/openssl/"
    cp include/openssl/*.h "$prefix/include/openssl/"
)
for lib in "$prefix"/lib/*.a; do xcrun lipo "$lib" -verify_arch "$arch"; done
echo "Built dependencies in $prefix"
