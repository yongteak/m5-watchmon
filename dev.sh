#!/usr/bin/env bash
set -euo pipefail

PROJECT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
IMAGE_NAME="m5stopwatch-dev:latest"
DOCKER_SOCK="${DOCKER_HOST:-}"
if [ -z "${DOCKER_SOCK}" ] && [ -S "${HOME}/.kiri/run/docker.sock" ]; then
  DOCKER_SOCK="unix://${HOME}/.kiri/run/docker.sock"
fi

# Project-scoped Docker config workaround when global ~/.docker/config.json references unavailable credential helpers
TMP_DOCKER_CFG="${PROJECT_DIR}/.docker-cfg"
mkdir -p "${TMP_DOCKER_CFG}"
if [ ! -f "${TMP_DOCKER_CFG}/config.json" ]; then
  echo '{}' > "${TMP_DOCKER_CFG}/config.json"
fi

run_docker() {
  if [ -n "${DOCKER_SOCK}" ]; then
    DOCKER_CONFIG="${TMP_DOCKER_CFG}" DOCKER_HOST="${DOCKER_SOCK}" docker "$@"
  else
    DOCKER_CONFIG="${TMP_DOCKER_CFG}" docker "$@"
  fi
}

ensure_usb_attached() {
  if command -v kiri >/dev/null 2>&1; then
    if ! kiri usb list | grep -q "in Kiri"; then
      LOC=$(kiri usb list | awk 'NR==2 {print $1}')
      if [ -z "${LOC:-}" ]; then
        echo "Error: No USB device found by 'kiri usb list'. Plug in M5Stack StopWatch via USB-C data cable." >&2
        exit 1
      fi
      echo "Attaching USB device at ${LOC} to Kiri..."
      kiri usb attach "${LOC}"
      sleep 1
    fi
  fi
}

CMD="${1:-help}"
shift || true

case "${CMD}" in
  image)
    run_docker build -t "${IMAGE_NAME}" "${PROJECT_DIR}"
    ;;
  attach)
    ensure_usb_attached
    kiri usb list
    ;;
  detach)
    LOC=$(kiri usb list | awk 'NR==2 {print $1}')
    if [ -n "${LOC:-}" ]; then
      kiri usb detach "${LOC}"
    fi
    kiri usb list
    ;;
  chip-id)
    ensure_usb_attached
    run_docker run --rm --device=/dev/ttyACM0 -v "${PROJECT_DIR}:/workspace" "${IMAGE_NAME}" \
      esptool --port /dev/ttyACM0 --chip esp32s3 chip-id
    ;;
  flash-id)
    ensure_usb_attached
    run_docker run --rm --device=/dev/ttyACM0 -v "${PROJECT_DIR}:/workspace" "${IMAGE_NAME}" \
      esptool --port /dev/ttyACM0 --chip esp32s3 flash-id
    ;;
  backup)
    ensure_usb_attached
    mkdir -p "${PROJECT_DIR}/backup"
    OUT="/workspace/backup/factory_16MB_$(date +%Y%m%d_%H%M%S).bin"
    run_docker run --rm --device=/dev/ttyACM0 -v "${PROJECT_DIR}:/workspace" "${IMAGE_NAME}" \
      esptool --port /dev/ttyACM0 --baud 921600 --chip esp32s3 read-flash 0x0 0x1000000 "${OUT}"
    ;;
  restore)
    FILE="${1:-}"
    if [ -z "${FILE}" ] || [ ! -f "${FILE}" ]; then
      echo "Usage: ./dev.sh restore <path/to/backup.bin>" >&2
      exit 1
    fi
    ensure_usb_attached
    REL_FILE="$(python3 -c 'import os,sys; print(os.path.relpath(sys.argv[1], sys.argv[2]))' "${FILE}" "${PROJECT_DIR}")"
    run_docker run --rm --device=/dev/ttyACM0 -v "${PROJECT_DIR}:/workspace" "${IMAGE_NAME}" \
      esptool --port /dev/ttyACM0 --baud 921600 --chip esp32s3 write-flash 0x0 "/workspace/${REL_FILE}"
    ;;
  build)
    run_docker run --rm -v "${PROJECT_DIR}:/workspace" -v m5stopwatch-pio-cache:/root/.platformio "${IMAGE_NAME}" \
      pio run -e m5stack-stopwatch "$@"
    ;;
  test)
    mkdir -p "${PROJECT_DIR}/.pio/native-test"
    c++ -std=c++17 -Wall -Wextra -Werror "${PROJECT_DIR}/test/test_game_logic.cpp" -o "${PROJECT_DIR}/.pio/native-test/run_tests"
    "${PROJECT_DIR}/.pio/native-test/run_tests"
    ;;
  flash)
    ensure_usb_attached
    run_docker run --rm --device=/dev/ttyACM0 -v "${PROJECT_DIR}:/workspace" -v m5stopwatch-pio-cache:/root/.platformio "${IMAGE_NAME}" \
      pio run -e m5stack-stopwatch -t upload --upload-port /dev/ttyACM0 "$@"
    ;;
  uploadfs)
    ensure_usb_attached
    run_docker run --rm --device=/dev/ttyACM0 -v "${PROJECT_DIR}:/workspace" -v m5stopwatch-pio-cache:/root/.platformio "${IMAGE_NAME}" \
      pio run -e m5stack-stopwatch -t uploadfs --upload-port /dev/ttyACM0 "$@"
    ;;
  assets)
    run_docker run --rm -v "${PROJECT_DIR}:/workspace" "${IMAGE_NAME}" \
      bash -c "python3 /workspace/scripts/build_assets.py && python3 /workspace/scripts/build_audio.py"
    ;;
  monitor)
    ensure_usb_attached
    run_docker run --rm -it --device=/dev/ttyACM0 -v "${PROJECT_DIR}:/workspace" -v m5stopwatch-pio-cache:/root/.platformio "${IMAGE_NAME}" \
      pio device monitor --port /dev/ttyACM0 --baud 115200 "$@"
    ;;
  log)
    ensure_usb_attached
    SECS="${1:-10}"
    run_docker run --rm --device=/dev/ttyACM0 "${IMAGE_NAME}" python3 -c "
import serial, time
s = serial.Serial('/dev/ttyACM0', 115200, timeout=0.5)
s.dtr = True
s.rts = False
t0 = time.time()
while time.time() - t0 < float(${SECS}):
    line = s.readline()
    if line:
        print(line.decode(errors='replace').rstrip(), flush=True)
"
    ;;
  shell)
    run_docker run --rm -it -v "${PROJECT_DIR}:/workspace" -v m5stopwatch-pio-cache:/root/.platformio "${IMAGE_NAME}" bash
    ;;
  *)
    cat <<EOF
Usage: ./dev.sh <command>

Commands:
  image     Build Docker dev image (${IMAGE_NAME})
  attach    Attach USB-C M5Stack StopWatch to Kiri VM
  detach    Detach USB-C device back to macOS host
  chip-id   Read ESP32-S3 chip ID & MAC via esptool
  flash-id  Read 16MB Flash ID via esptool
  backup    Backup full 16MB factory flash to ./backup/
  restore   Restore a 16MB flash backup (./dev.sh restore backup/xxx.bin)
  build     Compile firmware with PlatformIO inside Docker
  test      Run C++17 native unit tests for pure game logic (migration, balance, level)
  flash     Build & upload firmware to StopWatch (/dev/ttyACM0)
  log [s]   Print serial logs for [s] seconds (default: 10)
  monitor   Open interactive serial monitor (/dev/ttyACM0, 115200 baud)
  shell     Open bash inside dev container
EOF
    ;;
esac
