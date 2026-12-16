#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
OUT_DIR="${ROOT_DIR}/dist/linux"
APP_DIR="${OUT_DIR}/Lynxion.AppDir"
VER="0.2.0"

mkdir -p "${OUT_DIR}"
cmake -S "${ROOT_DIR}" -B "${ROOT_DIR}/build-linux" -DCMAKE_BUILD_TYPE=Release
cmake --build "${ROOT_DIR}/build-linux" -j"$(nproc)"

rm -rf "${APP_DIR}"
mkdir -p "${APP_DIR}/usr/bin"
DESTDIR="${APP_DIR}" cmake --install "${ROOT_DIR}/build-linux" --prefix /usr
cp "${ROOT_DIR}/assets/icon.png" "${APP_DIR}/lynxion.png"
cp "${ROOT_DIR}/packaging/linux/lynxion.desktop" "${APP_DIR}/lynxion.desktop"

cat > "${APP_DIR}/AppRun" <<'EOF'
#!/usr/bin/env bash
HERE="$(dirname "$(readlink -f "${0}")")"
exec "${HERE}/usr/bin/lynxion" "$@"
EOF
chmod +x "${APP_DIR}/AppRun"

ARCH=x86_64 appimagetool "${APP_DIR}" "${OUT_DIR}/Lynxion-${VER}-x86_64.AppImage"
echo "Built: ${OUT_DIR}/Lynxion-${VER}-x86_64.AppImage"
