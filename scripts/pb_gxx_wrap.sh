#!/usr/bin/env bash
ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
SDK_B288="${PB_SDK_B288:-${ROOT_DIR}/sdk/SDK_6.3.0/SDK-B288}"
export LD_LIBRARY_PATH="${SDK_B288}/usr/lib${LD_LIBRARY_PATH:+:${LD_LIBRARY_PATH}}"
exec "${SDK_B288}/usr/bin/arm-obreey-linux-gnueabi-g++" "$@"
