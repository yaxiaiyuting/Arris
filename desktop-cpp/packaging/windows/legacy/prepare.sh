#!/usr/bin/env bash
# Run as an ordinary user on Linux. Extract only checksum-pinned inputs to the SDK.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
mkdir -p "${1:?Pass an empty SDK directory}"
cd "$1"
[[ $PWD != *[[:space:]]* ]] || { echo 'Choose an SDK path without whitespace.' >&2; exit 1; }
mkdir -p downloads toolchain prefix/bin
while read -r component digest url; do
    archive="downloads/${component//\//-}"
    if [[ ! -f $archive ]]; then
        curl --fail --location --silent --show-error --retry 3 "$url" -o "$archive.part"
        mv "$archive.part" "$archive"
    fi
    echo "$digest  $archive" | sha256sum -c -
    if [[ $component == tools/* ]]; then
        bsdtar -xOf "$archive" 'data.tar.*' | bsdtar -xf - -C toolchain
    else
        mkdir -p "$component"
        tar -xf "$archive" -C "$component" --strip-components=1
    fi
done < "$here/sources.lock"

target=x86_64-w64-mingw32
for compiler in toolchain/usr/bin/"$target"-*-posix; do
    ln -sfn "$(basename "$compiler")" "${compiler%-posix}"
done
cp toolchain/usr/lib/gcc/"$target"/14-posix/{libgcc_s_seh-1,libstdc++-6}.dll \
   toolchain/usr/"$target"/lib/libwinpthread-1.dll prefix/bin/

# Keep an unmodified Qt source tree for the Linux host tools.
cp -a --reflink=auto qt/qtbase qt/qtwin
cp -a qt/backport/qtbase/. qt/qtwin/
# The backport disables Windows futexes. Do not import Sleep from the newer
# synchronization API set when MinGW can resolve it from kernel32.
sed -i '/^# This needs to be done before one below adds kernel32/,/^# from the wrong DLL at runtime and crash!/d
        /thread\/qwaitcondition_win.cpp/,+2 { /^    LIBRARIES$/d; /^        synchronization$/d; }' \
    qt/qtwin/src/corelib/CMakeLists.txt
cp -R deps/fastfloat/include deps/placebo/3rdparty/fast_float/
# Preserve the MSVCRT math implementation and mpv's pre-PathCch path fallback.
sed -i "/^if host_machine.system() == 'windows' and mingw32 != ''/cif false" deps/placebo/src/meson.build
sed -i "s/'pathcch': pathcch.found()/'pathcch': false/" deps/mpv/meson.build
grep -q "'pathcch': false" deps/mpv/meson.build
grep -q '^if false$' deps/placebo/src/meson.build
test -z "$(grep '^        synchronization$' qt/qtwin/src/corelib/CMakeLists.txt)"
cp "$here/sources.lock" .prepared
