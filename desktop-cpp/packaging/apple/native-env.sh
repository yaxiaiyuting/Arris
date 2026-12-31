#!/bin/bash
# Sourced by the two native build steps. Compatible with macOS Bash 3.2.
set -euo pipefail
here=$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd -P)
root=$(cd "$here/../.." && pwd -P)
target=${1:-}
case "$target" in
    macos-x86_64|macos-arm64)
        sdk=macosx
        arch=${target#macos-}
        minimum=14.4
        export MACOSX_DEPLOYMENT_TARGET=$minimum
        ;;
    ios-arm64)
        sdk=iphoneos
        arch=arm64
        minimum=18.0
        export IPHONEOS_DEPLOYMENT_TARGET=$minimum
        ;;
    *) echo "Usage: $0 macos-x86_64 | macos-arm64 | ios-arm64" >&2; exit 2 ;;
esac
if [[ $(uname -s) != Darwin ]] || ! command -v xcodebuild >/dev/null; then
    echo "Native builds need macOS and Xcode with the $sdk SDK." >&2
    exit 1
fi
xcodebuild -version
sdk_path=$(xcrun --sdk "$sdk" --show-sdk-path)
[[ -d $sdk_path ]] || exit 1
command -v cmake >/dev/null
base=${ARRIS_APPLE_BUILD:-"$root/build/apple"}
mkdir -p "$base"
base=$(cd "$base" && pwd -P)
work="$base/$target"
prefix="$work/deps"
jobs=${JOBS:-2}
readonly arch sdk_path minimum prefix jobs
printf '%s %s, minimum %s, %s jobs, dependencies in %s\n' "$sdk" "$arch" "$minimum" "$jobs" "$prefix"
mkdir -p "$work"
