#!/usr/bin/env bash
# Build a software decoder and a WASAPI-only libmpv, without WinRT, UCRT or GPU drivers.
set -euo pipefail
source "$(dirname "$0")/env.sh"
mkdir -p b/lame b/ff
(
    cd b/lame
    ../../deps/lame/configure --host="$TARGET" --prefix="$PREFIX" --disable-shared --enable-static \
        --disable-decoder --disable-frontend --disable-gtktest --disable-nasm --disable-analyzer-hooks \
        --disable-cpml CFLAGS="-O2 -D_WIN32_WINNT=0x0601 -DWINVER=0x0601 -Wno-error=implicit-function-declaration"
    make -j"$jobs"
    make install
)

cat > b/meson-win7.ini <<EOF
[binaries]
c = '$TARGET-gcc'
cpp = '$TARGET-g++'
ar = '$TARGET-ar'
strip = '$TARGET-strip'
windres = '$TARGET-windres'
pkg-config = 'pkg-config'
nasm = '$TC/bin/nasm'
[host_machine]
system = 'windows'
cpu_family = 'x86_64'
cpu = 'x86_64'
endian = 'little'
[properties]
needs_exe_wrapper = true
pkg_config_libdir = ['$PREFIX/lib/pkgconfig', '$PREFIX/share/pkgconfig']
[built-in options]
c_args = ['-I$PREFIX/include']
cpp_args = ['-I$PREFIX/include']
c_link_args = ['-L$PREFIX/lib']
cpp_link_args = ['-L$PREFIX/lib']
EOF

build_meson() {
    local lib=$1 type=static flags="-D_WIN32_WINNT=0x0601 -DWINVER=0x0601"
    shift
    # mpv declares its own SDK macros for optional APIs resolved with GetProcAddress.
    if [[ $lib == mpv ]]; then type=shared; flags=; fi
    meson setup --reconfigure --cross-file "$SDK/b/meson-win7.ini" --prefix "$PREFIX" \
        --libdir lib --buildtype=release -Doptimization=2 --default-library="$type" \
        --wrap-mode=nofallback -Dauto_features=disabled \
        -Dc_args="$flags -I$PREFIX/include" -Dcpp_args="$flags -I$PREFIX/include" \
        "b/$lib" "deps/$lib" "$@"
    ninja -C "b/$lib" -j"$jobs"
    meson install -C "b/$lib" --no-rebuild
}
# libplacebo's Vulkan stubs still include the SDK types. No Vulkan DLL is linked.
cp -R "${VULKAN_INCLUDE_DIR:-/usr/include}"/{vulkan,vk_video} "$PREFIX/include/"
build_meson placebo -Ddemos=false
build_meson freetype -Dzlib=internal -Dharfbuzz=disabled
build_meson fribidi -Dbin=false -Dtests=false -Ddocs=false
build_meson harfbuzz -Dtests=disabled -Dutilities=disabled
# libmpv uses a C linker, but the static HarfBuzz archive contains C++.
sed -i '/^Libs: /{/-lstdc++/!s/$/ -lstdc++/;}' "$PREFIX/lib/pkgconfig/harfbuzz.pc"
build_meson ass -Ddirectwrite=enabled -Dasm=enabled
(
    cd b/ff
    ../../deps/ffmpeg/configure --prefix="$PREFIX" --enable-cross-compile --cross-prefix="$TARGET-" \
        --arch=x86_64 --cpu=x86-64 --target-os=mingw32 --pkg-config=pkg-config --enable-shared \
        --disable-static --disable-doc --disable-debug --disable-autodetect --disable-ffplay \
        --disable-ffprobe --disable-devices --enable-indev=lavfi --disable-hwaccels --disable-dxva2 \
        --disable-d3d11va --disable-d3d12va --disable-vulkan --enable-zlib --enable-version3 \
        --enable-openssl --enable-libmp3lame --disable-encoders --disable-stripping \
        --enable-encoder=libmp3lame,flac,png,mjpeg,pcm_f32le,pcm_s16le,aac,alac,wavpack,mp2,vorbis,opus,pcm_s24le,pcm_s32le \
        --extra-cflags="-D_WIN32_WINNT=0x0601 -DWINVER=0x0601 -I$PREFIX/include -O2 -ffile-prefix-map=$SDK=." \
        --extra-ldflags="-L$PREFIX/lib"
    make -j"$jobs"
    make install
)
build_meson mpv -Dwin32-threads=enabled -Dwasapi=enabled -Dlibmpv=true -Dcplayer=false \
    -Dbuild-date=false -Dlua=disabled -Dwin32-smtc=disabled -Dgpl=false -Dgl=disabled
