#!/usr/bin/env bash
set -euo pipefail

# Build Debian (.deb) and RPM (.rpm) packages from an already-built desktop-cpp tree.
# Usage:
#   ./packaging/linux/build-deb-rpm.sh [build_dir] [out_dir]

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT_DIR="$(cd "${SCRIPT_DIR}/../.." && pwd)"
BUILD_DIR="${1:-${ROOT_DIR}/build}"
OUT_DIR="${2:-${ROOT_DIR}/dist}"

VERSION="$(sed -n 's/^project(arris-desktop VERSION \([0-9.]*\).*/\1/p' "${ROOT_DIR}/CMakeLists.txt" | head -n1)"
if [[ -z "${VERSION}" ]]; then
    echo "ERROR: Could not determine project version from CMakeLists.txt" >&2
    exit 1
fi
RELEASE="1"

if [[ ! -x "${BUILD_DIR}/arris-desktop" ]]; then
    echo "Building arris-desktop in ${BUILD_DIR}..."
    cmake -B "${BUILD_DIR}" -S "${ROOT_DIR}" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr
    cmake --build "${BUILD_DIR}" -j"$(nproc)"
fi

WORK_DIR="$(mktemp -d)"
trap 'rm -rf "${WORK_DIR}"' EXIT
mkdir -p "${OUT_DIR}"

STAGE="${WORK_DIR}/stage"
DESTDIR="${STAGE}" cmake --install "${BUILD_DIR}" --prefix /usr
if command -v strip >/dev/null 2>&1; then
    strip --strip-unneeded "${STAGE}/usr/bin/arris-desktop" || true
fi

# --- Build Debian package (.deb) ---
if command -v dpkg-deb >/dev/null 2>&1; then
    DEB_ROOT="${WORK_DIR}/deb"
    mkdir -p "${DEB_ROOT}/DEBIAN"
    cp -a "${STAGE}/." "${DEB_ROOT}/"
    INSTALLED_SIZE="$(du -sk "${DEB_ROOT}" | awk '{print $1}')"

    cat > "${DEB_ROOT}/DEBIAN/control" <<EOF
Package: arris-desktop
Version: ${VERSION}-${RELEASE}
Section: sound
Priority: optional
Architecture: amd64
Installed-Size: ${INSTALLED_SIZE}
Maintainer: yaxiaiyuting <jiangtianyou189@qq.com>
Homepage: https://github.com/yaxiaiyuting/Arris
Depends: libc6, libstdc++6, libqt6core6, libqt6gui6, libqt6widgets6, libqt6svg6, libqt6network6, libqt6websockets6, libmpv2, libtag2 | libtag1v5, libssl3, zlib1g, libqrencode4, hicolor-icon-theme
Recommends: pipewire-pulse | pulseaudio-utils, ffmpeg
Description: Native C++20 / Qt6 multi-source music player for Linux (Arris)
 Arris Desktop brings NetEase Cloud Music, QQ Music, and Bilibili into one
 restrained Qt6 / libmpv desktop client with word-by-word lyrics, offline
 caching, song recognition, and Listen Together (Relay & LAN).
EOF

    cat > "${DEB_ROOT}/DEBIAN/postinst" <<'EOF'
#!/bin/sh
set -e
if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database -q /usr/share/applications || true
fi
if command -v gtk-update-icon-cache >/dev/null 2>&1; then
    gtk-update-icon-cache -q -t -f /usr/share/icons/hicolor || true
fi
EOF
    cat > "${DEB_ROOT}/DEBIAN/postrm" <<'EOF'
#!/bin/sh
set -e
if command -v update-desktop-database >/dev/null 2>&1; then
    update-desktop-database -q /usr/share/applications || true
fi
if command -v gtk-update-icon-cache >/dev/null 2>&1; then
    gtk-update-icon-cache -q -t -f /usr/share/icons/hicolor || true
fi
EOF
    chmod 0755 "${DEB_ROOT}/DEBIAN" "${DEB_ROOT}/DEBIAN/postinst" "${DEB_ROOT}/DEBIAN/postrm"
    DEB_OUT="${OUT_DIR}/arris-desktop_${VERSION}-${RELEASE}_amd64.deb"
    dpkg-deb --root-owner-group --build "${DEB_ROOT}" "${DEB_OUT}"
    echo "Built: ${DEB_OUT}"
else
    echo "SKIP: dpkg-deb not found"
fi

# --- Build RPM package (.rpm) ---
if command -v rpmbuild >/dev/null 2>&1; then
    RPM_TOP="${WORK_DIR}/rpmbuild"
    mkdir -p "${RPM_TOP}"/{BUILD,RPMS,SOURCES,SPECS,SRPMS}
    SPEC="${RPM_TOP}/SPECS/arris-desktop.spec"

    cat > "${SPEC}" <<EOF
%global debug_package %{nil}
%define _build_id_links none

Name:           arris-desktop
Version:        ${VERSION}
Release:        ${RELEASE}
Summary:        Native C++20 / Qt6 multi-source music player for Linux (Arris)
License:        GPL-3.0-or-later
URL:            https://github.com/yaxiaiyuting/Arris
BuildArch:      x86_64
AutoReqProv:    no
Requires:       qt6-qtbase, qt6-qtsvg, qt6-qtwebsockets, mpv-libs, taglib, openssl-libs, zlib, qrencode-libs, hicolor-icon-theme
Recommends:     pipewire-pulseaudio, ffmpeg

%description
Arris Desktop brings NetEase Cloud Music, QQ Music, and Bilibili into one
restrained Qt6 / libmpv desktop client with word-by-word lyrics, offline
caching, song recognition, and Listen Together (Relay & LAN).

%install
rm -rf %{buildroot}
mkdir -p %{buildroot}
cp -a "${STAGE}/." %{buildroot}/

%post
/usr/bin/update-desktop-database -q /usr/share/applications >/dev/null 2>&1 || :
/usr/bin/gtk-update-icon-cache -q -t -f /usr/share/icons/hicolor >/dev/null 2>&1 || :

%postun
/usr/bin/update-desktop-database -q /usr/share/applications >/dev/null 2>&1 || :
/usr/bin/gtk-update-icon-cache -q -t -f /usr/share/icons/hicolor >/dev/null 2>&1 || :

%files
/usr/bin/arris-desktop
/usr/share/applications/arris-desktop.desktop
/usr/share/icons/hicolor/scalable/apps/arris-desktop.svg
/usr/share/licenses/arris-desktop/LICENSE
/usr/share/licenses/arris-desktop/THIRD_PARTY_NOTICES.md
EOF

    rpmbuild --define "_topdir ${RPM_TOP}" -bb "${SPEC}"
    RPM_FILE="$(find "${RPM_TOP}/RPMS" -name '*.rpm' | head -n1)"
    RPM_OUT="${OUT_DIR}/$(basename "${RPM_FILE}")"
    cp -f "${RPM_FILE}" "${RPM_OUT}"
    echo "Built: ${RPM_OUT}"
else
    echo "SKIP: rpmbuild not found"
fi
