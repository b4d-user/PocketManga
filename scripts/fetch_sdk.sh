#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SDK_DIR="${ROOT_DIR}/sdk/SDK_6.3.0"

if [ -d "${SDK_DIR}/SDK-B288" ]; then
    echo "SDK-B288 already exists at ${SDK_DIR}/SDK-B288"
else
    mkdir -p "${ROOT_DIR}/sdk"
    echo "Cloning pocketbook/SDK_6.3.0 (branch 6.5, shallow)..."
    git clone --branch 6.5 --depth 1 https://github.com/pocketbook/SDK_6.3.0.git "${SDK_DIR}"
fi

if [ -x "${SDK_DIR}/SDK-B288/bin/update_path.sh" ] || [ -f "${SDK_DIR}/SDK-B288/bin/update_path.sh" ]; then
    echo "Running update_path.sh..."
    (cd "${SDK_DIR}/SDK-B288" && bash ./bin/update_path.sh) || true
fi

echo "Checking cross-compilers..."
for bin in arm-obreey-linux-gnueabi-clang++ arm-obreey-linux-gnueabi-g++ arm-obreey-linux-gnueabi-gcc; do
    path="${SDK_DIR}/SDK-B288/usr/bin/${bin}"
    if [ -x "${path}" ]; then
        echo "  Testing ${bin}:"
        "${path}" --version | head -n 2 || echo "  WARNING: failed to run ${bin}"
    else
        echo "  Missing: ${path}"
    fi
done
