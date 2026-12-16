#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd)"
OUT_DIR="${ROOT_DIR}/dist/linux"
mkdir -p "${OUT_DIR}"

rpmbuild -bb \
  --define "_sourcedir ${ROOT_DIR}" \
  --define "_rpmdir ${OUT_DIR}" \
  "${ROOT_DIR}/packaging/linux/lynxion.spec"
echo "Built RPM under ${OUT_DIR}"
