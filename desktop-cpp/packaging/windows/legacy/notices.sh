#!/usr/bin/env bash
# Run inside the SDK tree with the NSIS license as the sole argument.
set -euo pipefail
here=$(cd "$(dirname "$0")" && pwd)
out=prefix/share/licenses/arris-legacy
mkdir -p "$out"/{Qt,MinGW,NSIS}
cp "$1" "$out/NSIS/COPYING"
cp "$here/sources.lock" "$out/Sources.txt"
cat >"$out/Components.txt" <<'TEXT'
Arris Desktop Legacy 1.0.1 / Windows 7 SP1 x64
Qt 6.8.6 with crystalidea/qt6windows7 8149ae1 and MinGW synchronization adjustment.
QtBase, QtSvg, QtWebSockets, QtImageFormats, QtTranslations
FFmpeg 7.1.6, LAME 3.100, libmpv 0.39.0 (WASAPI, no PathCch or SMTC)
libass 0.17.4, FreeType 2.14.1, FriBidi 1.0.16, HarfBuzz 10.4.0
libplacebo 7.349.0 (MinGW math), fast_float 6.1.6
OpenSSL 3.5.10, TagLib 2.2.1, utf8cpp 4.0.6, libqrencode 4.1.1, zlib 1.3.1
GCC 14.2 MinGW-w64 POSIX, NSIS 3.13 (installer)
Source URLs and SHA-256 digests are listed in Sources.txt.
See packaging/windows/legacy in the Arris source tree for build options and changes.
TEXT
for dep in deps/*; do
    name=$(basename "$dep")
    mkdir -p "$out/$name"
    find "$dep" -maxdepth 1 -type f \( -iname 'licen*' -o -iname 'copy*' -o -iname 'notice*' \) -exec cp -t "$out/$name" {} +
done
cp deps/freetype/docs/FTL.TXT "$out/freetype/"
for qt in qt/qt{base,svg,websockets,imageformats,translations};do
    cp -R "$qt"/LICENSES/. "$out/Qt/"
done
for dep in qt/qtbase/src/3rdparty/{blake2,double-conversion,freetype,harfbuzz-ng,libjpeg,libpng,md4c,pcre2,sha3,tinycbor,zlib} qt/qtimageformats/src/3rdparty/libwebp; do
    dest="$out/Qt/$(basename "$dep")"
    mkdir -p "$dest"
    find "$dep" -maxdepth 1 -type f \( -iname '*licen*' -o -iname 'copy*' -o -iname 'patents*' \) -exec cp -t "$dest" {} +
done
for package in mingw-w64-common gcc-mingw-w64-base;do
    cp "toolchain/usr/share/doc/$package/copyright" "$out/MinGW/$package.txt"
done
