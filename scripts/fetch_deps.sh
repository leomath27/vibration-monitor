#!/usr/bin/env bash
# Fetch pinned third-party sources into third_party/ (not committed).
set -euo pipefail
cd "$(dirname "$0")/.."
mkdir -p third_party
fetch() { # name url tag
  if [ ! -d "third_party/$1" ]; then
    git -c advice.detachedHead=false clone -q --depth 1 --branch "$3" "$2" "third_party/$1"
    echo "fetched $1 @ $3"
  fi
}
fetch FreeRTOS-Kernel https://github.com/FreeRTOS/FreeRTOS-Kernel.git V11.1.0
fetch cmsis_device_f4 https://github.com/STMicroelectronics/cmsis_device_f4.git v2.6.10
fetch CMSIS_5 https://github.com/ARM-software/CMSIS_5.git 5.9.0
fetch Unity https://github.com/ThrowTheSwitch/Unity.git v2.6.0
