#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
OUT_DIR="${ROOT_DIR}/dist/linux"
PKG_DIR="${OUT_DIR}/deb_stage"
VER="0.2.0"
ARCH="$(dpkg --print-architecture 2>/dev/null || echo amd64)"

mkdir -p "${OUT_DIR}"
cmake -S "${ROOT_DIR}" -B "${ROOT_DIR}/build-linux" -DCMAKE_BUILD_TYPE=Release
cmake --build "${ROOT_DIR}/build-linux" -j"$(nproc)"

rm -rf "${PKG_DIR}"
mkdir -p "${PKG_DIR}/DEBIAN"
DESTDIR="${PKG_DIR}" cmake --install "${ROOT_DIR}/build-linux" --prefix /usr

cat > "${PKG_DIR}/DEBIAN/control" <<EOF
Package: lynxion
Version: ${VER}
Section: web
Priority: optional
Architecture: ${ARCH}
Depends: libgtk-3-0, libwebkit2gtk-4.1-0, libstdc++6
Maintainer: Nebulynx Technologies <support@nebulynx.example.com>
Description: Nebulynx Lynxion WebKit Browser (Developer Alpha)
 Privacy-focused WebKit browser with Shields adblock, Incognito mode,
 encrypted vaults, and Linux desktop integration using assets/icon.png.
EOF

dpkg-deb --build "${PKG_DIR}" "${OUT_DIR}/lynxion_${VER}_${ARCH}.deb"
echo "Built: ${OUT_DIR}/lynxion_${VER}_${ARCH}.deb"
