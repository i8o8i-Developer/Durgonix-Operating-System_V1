#!/usr/bin/env bash
set -euo pipefail

ISO_IMAGE="${1:-Build/DOSV1.iso}"

if [ ! -f "${ISO_IMAGE}" ]; then
    echo "[DOS QEMU] Missing ISO Image: ${ISO_IMAGE}. Run 'make' First." >&2
    exit 1
fi

find_ovmf_code() {
    local candidates=(
        "${OVMF_PATH:-}"
        "/usr/share/OVMF/OVMF_CODE_4M.fd"
        "/usr/share/OVMF/OVMF_CODE.fd"
        "/usr/share/ovmf/OVMF.fd"
    )
    for path in "${candidates[@]}"; do
        if [ -n "${path}" ] && [ -f "${path}" ]; then
            echo "${path}"
            return 0
        fi
    done
    return 1
}

OVMF_CODE="$(find_ovmf_code || true)"
if [ -z "${OVMF_CODE}" ]; then
    echo "[DOS QEMU] OVMF UEFI Firmware Not Found. Install 'ovmf' Or Set OVMF_PATH." >&2
    exit 1
fi

DISK_IMAGE="${DOS_DISK_IMAGE:-Build/TestDisk.img}"

QEMU_ARGS=(
    -machine q35
    -cpu qemu64
    -m 256M
    -nic "user,model=e1000e"
    -drive "if=pflash,format=raw,readonly=on,file=${OVMF_CODE}"
    -cdrom "${ISO_IMAGE}"
    -display "${DOS_QEMU_DISPLAY:-none}"
)

if [ "${DOS_QEMU_FULLSCREEN:-0}" = "1" ]; then
    QEMU_ARGS+=(-full-screen)
fi

if [ "${DOS_QEMU_NO_REBOOT:-0}" = "1" ]; then
    QEMU_ARGS+=(-no-reboot -no-shutdown)
fi

if [ -f "${DISK_IMAGE}" ]; then
    QEMU_ARGS+=(
        -drive "file=${DISK_IMAGE},format=raw,if=none,id=dosdisk"
        -device "ide-hd,drive=dosdisk,bus=ide.0"
    )
fi

if [ -n "${DOS_SERIAL_LOG:-}" ]; then
    QEMU_ARGS+=(-serial "file:${DOS_SERIAL_LOG}")
else
    QEMU_ARGS+=(-serial stdio)
fi

if [ -n "${DOS_QEMU_TIMEOUT:-}" ]; then
    exec timeout "${DOS_QEMU_TIMEOUT}" qemu-system-x86_64 "${QEMU_ARGS[@]}"
else
    exec qemu-system-x86_64 "${QEMU_ARGS[@]}"
fi
