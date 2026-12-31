#!/bin/bash
# Local, ad-hoc signed output only. Never selects a team or provisions a device.
# shellcheck source=native-env.sh
source "$(dirname "$0")/native-env.sh" "$@"
host_qt=${QT_MACOS:?Set QT_MACOS to the macOS Qt 6.12.1 installation prefix}
qt="$host_qt"
name=macOS
ext=zip
if [[ $sdk == iphoneos ]]; then
    qt=${QT_IOS:?Set QT_IOS to the matching Qt iOS prefix}
    name=iOS
    ext=ipa
fi
[[ -x $qt/bin/qt-cmake && -d $host_qt/lib/cmake/Qt6 ]] || {
    echo "Missing Qt 6.12 installation for $target" >&2; exit 1;
}
[[ -f $prefix/lib/libcrypto.a ]] || {
    echo "Run $here/prepare-deps.sh $target first." >&2; exit 1;
}
"$qt/bin/qt-cmake" -S "$root" -B "$work/player" -G Xcode \
    -DQT_HOST_PATH="$host_qt" -DARRIS_QT_TRANSLATIONS="$host_qt/translations" \
    -DARRIS_APPLE_PREFIX="$prefix" -DCMAKE_OSX_ARCHITECTURES="$arch" \
    -DCMAKE_OSX_DEPLOYMENT_TARGET="$minimum" -DCMAKE_OSX_SYSROOT="$sdk_path" \
    -DCMAKE_XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED=NO \
    -DCMAKE_XCODE_ATTRIBUTE_ONLY_ACTIVE_ARCH=NO -DQT_NO_SET_XCODE_DEVELOPMENT_TEAM_ID=ON
cmake --build "$work/player" --config Release --target Arris --parallel "$jobs"
stage=$(mktemp -d "$work/package.XXXXXX")
trap 'rm -rf -- "$stage"' EXIT
container="$stage"
if [[ $sdk == iphoneos ]]; then container="$stage/Payload"; fi
cmake --install "$work/player" --config Release --prefix "$container"
app="$container/Arris.app"
exe="$app/Arris"
resources="$app"
if [[ $sdk == macosx ]]; then
    exe="$app/Contents/MacOS/Arris"
    resources="$app/Contents/Resources"
fi
mkdir -p "$resources/Licenses"
cp -R "$prefix/licenses/." "$resources/Licenses/"
if [[ $sdk == macosx ]]; then
    "$host_qt/bin/macdeployqt" "$app" -always-overwrite -codesign=-
    [[ -f "$app/Contents/PlugIns/platforms/libqcocoa.dylib" ]]
    [[ -f "$app/Contents/PlugIns/tls/libqsecuretransportbackend.dylib" ]]
    bundle="$app"
else
    [[ ! -f "$app/embedded.mobileprovision" ]]
    [[ $(/usr/libexec/PlistBuddy -c 'Print :UIBackgroundModes:0' "$app/Info.plist") == audio ]]
    bundle="$container"
fi
codesign --force --sign - --timestamp=none "$app"
codesign --verify --deep --strict --verbose=2 "$app"
xcrun lipo "$exe" -verify_arch "$arch"
xcrun vtool -show-build "$exe"
xcrun otool -L "$exe"
if xcrun otool -L "$exe" | grep -E '^[[:space:]]+/(Users/|opt/|usr/local/|private/|tmp/)'; then
    echo "Unexpected external build dependency" >&2; exit 1
fi
file="Arris-1.0.1-$name-$arch-local.$ext"
ditto -c -k --norsrc --keepParent "$bundle" "$stage/$file"
unzip -tq "$stage/$file"
mv "$stage/$file" "$work/$file"
(cd "$work" && shasum -a 256 "$file" | tee "$file.sha256")
echo "$work/$file"
