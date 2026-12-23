#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${ROOT_DIR}/build_pb618"
DIST_DIR="${ROOT_DIR}/dist/pb618"
SDK_B288="${ROOT_DIR}/sdk/SDK_6.3.0/SDK-B288"

if [ ! -d "${SDK_B288}" ]; then
    echo "SDK-B288 not found at ${SDK_B288}. Run scripts/fetch_sdk.sh first." >&2
    exit 1
fi

cmake -S "${ROOT_DIR}" -B "${BUILD_DIR}" -G Ninja \
    -DCMAKE_TOOLCHAIN_FILE="${ROOT_DIR}/cmake/pocketbook_b288.cmake" \
    -DCMAKE_BUILD_TYPE=Release \
    -DPOCKETMANGA_PLATFORM=PB618 \
    -DPOCKETMANGA_BUILD_TESTS=OFF

cmake --build "${BUILD_DIR}" -j"$(nproc)"

rm -rf "${DIST_DIR}"
mkdir -p "${DIST_DIR}/applications"
mkdir -p "${DIST_DIR}/PocketManga/fonts"
mkdir -p "${DIST_DIR}/PocketManga/locales"
mkdir -p "${DIST_DIR}/PocketManga/extensions"

cp "${BUILD_DIR}/PocketManga.app" "${DIST_DIR}/applications/PocketManga.app"
STRIP="${SDK_B288}/usr/bin/arm-obreey-linux-gnueabi-strip"
if [ -x "${STRIP}" ]; then
    "${STRIP}" "${DIST_DIR}/applications/PocketManga.app"
fi
chmod +x "${DIST_DIR}/applications/PocketManga.app"
cp "${ROOT_DIR}/assets/cacert.pem" "${DIST_DIR}/PocketManga/cacert.pem"
cp "${ROOT_DIR}/assets/fonts/"* "${DIST_DIR}/PocketManga/fonts/"
cp "${ROOT_DIR}/assets/locales/"* "${DIST_DIR}/PocketManga/locales/"
cp "${ROOT_DIR}/assets/extensions/"* "${DIST_DIR}/PocketManga/extensions/"

echo "=== Verification ==="
file "${DIST_DIR}/applications/PocketManga.app"
READELF="${SDK_B288}/usr/bin/arm-obreey-linux-gnueabi-readelf"
if [ ! -x "${READELF}" ]; then
    READELF="readelf"
fi
echo "--- ELF Attributes ---"
"${READELF}" -A "${DIST_DIR}/applications/PocketManga.app" | head -n 30 || true
echo "--- NEEDED libraries ---"
"${READELF}" -d "${DIST_DIR}/applications/PocketManga.app" | grep NEEDED || true
echo "Packaged at ${DIST_DIR}"
