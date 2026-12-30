#!/usr/bin/env bash
set -euo pipefail
source "$(dirname "$0")/env.sh"

# Qt's code generators must run on Linux and match the Windows libraries.
(
    unset PKG_CONFIG_LIBDIR PKG_CONFIG_PATH
    cmake -S qt/qtbase -B hostbuild -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$SDK/host" \
        -DCMAKE_CXX_COMPILER=clang++ -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_FLAGS_RELEASE="-O1 -DNDEBUG" \
        -DCMAKE_C_FLAGS_RELEASE="-O1 -DNDEBUG" -DQT_BUILD_EXAMPLES=OFF -DQT_BUILD_TESTS=OFF \
        -DQT_FEATURE_gui=OFF -DQT_FEATURE_network=OFF -DQT_FEATURE_dbus=OFF -DQT_FEATURE_sql=OFF \
        -DQT_FEATURE_concurrent=OFF -DQT_FEATURE_icu=OFF -DQT_FEATURE_printsupport=OFF \
        -DQT_FEATURE_widgets=OFF -DQT_FEATURE_testlib=OFF -DQT_FEATURE_glib=OFF -DQT_FEATURE_openssl=OFF
    ninja -C hostbuild -j"$jobs"
    cmake --install hostbuild
)

qt_module() {
    local name=$1
    shift
    local flags="-O2 -DNDEBUG -ffile-prefix-map=$SDK=."
    cmake -S "qt/$name" -B "b/$name" "${cross[@]}" -DCMAKE_INSTALL_PREFIX="$PREFIX" \
        -DQT_HOST_PATH="$SDK/host" -DQT_QMAKE_TARGET_MKSPEC=win32-g++ \
        -DCMAKE_CXX_FLAGS_RELEASE="$flags" -DCMAKE_C_FLAGS_RELEASE="$flags" \
        -DQT_BUILD_TESTS=OFF -DQT_BUILD_EXAMPLES=OFF -DQT_BUILD_TOOLS_BY_DEFAULT=OFF "$@"
    ninja -C "b/$name" -j"$jobs"
    cmake --install "b/$name"
}
qt_module qtwin -DQT_BUILD_BENCHMARKS=OFF -DQT_FEATURE_dbus=OFF -DQT_FEATURE_sql=OFF \
    -DQT_FEATURE_icu=OFF -DQT_FEATURE_printsupport=OFF -DQT_FEATURE_vulkan=OFF \
    -DQT_FEATURE_concurrent=ON -DQT_FEATURE_testlib=ON -DQT_FEATURE_widgets=ON \
    -DQT_FEATURE_gui=ON -DQT_FEATURE_network=ON -DINPUT_opengl=no -DINPUT_openssl=runtime \
    -DOPENSSL_INCLUDE_DIR="$PREFIX/include" -DOPENSSL_ROOT_DIR="$PREFIX" -DQT_FEATURE_schannel=ON \
    -DINPUT_freetype=qt -DINPUT_harfbuzz=qt -DINPUT_pcre=qt -DINPUT_libpng=qt \
    -DINPUT_libjpeg=qt -DINPUT_zlib=qt -DQT_FEATURE_system_zlib=OFF -DQT_FEATURE_system_freetype=OFF \
    -DQT_FEATURE_system_harfbuzz=OFF -DQT_FEATURE_system_png=OFF -DQT_FEATURE_system_jpeg=OFF \
    -DQT_FEATURE_system_pcre2=OFF -DQT_FEATURE_system_doubleconversion=OFF \
    -DQT_FEATURE_zstd=OFF -DQT_FEATURE_brotli=OFF -DQT_FEATURE_direct2d=ON \
    -DQT_FEATURE_opengl=OFF -DQT_FEATURE_opengl_dynamic=OFF -DQT_FEATURE_opengl_desktop=OFF \
    -DQT_FEATURE_d3d12=OFF
qt_module qtwebsockets
# The private zlib symbols in QtCore are not exported by the MinGW DLL.
qt_module qtsvg -DCMAKE_CXX_STANDARD_LIBRARIES="$PREFIX/lib/libzlib.dll.a"
qt_module qtimageformats -DINPUT_webp=qt -DINPUT_tiff=no -DQT_FEATURE_system_webp=OFF
mkdir -p "$PREFIX/translations"
"${LRELEASE:-lrelease6}" qt/qttranslations/translations/qtbase_zh_CN.ts \
    -qm "$PREFIX/translations/qtbase_zh_CN.qm"
