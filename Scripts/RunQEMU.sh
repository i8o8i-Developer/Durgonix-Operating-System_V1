#!/usr/bin/env bash
set -euo pipefail

ISO_IMAGE="${1:-Build/DOSV1.iso}"

if [ ! -f "${ISO_IMAGE}" ]; then
    echo "[DOS QEMU] Missing ISO image: ${ISO_IMAGE}. Run 'make' first." >&2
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
    echo "[DOS QEMU] OVMF UEFI firmware not found. Install 'ovmf' or set OVMF_PATH." >&2
    exit 1
fi

QEMU_ARGS=(
    -machine q35
    -cpu qemu64
    -m 256M
    -drive "if=pflash,format=raw,readonly=on,file=${OVMF_CODE}"
    -cdrom "${ISO_IMAGE}"
    -display none
    -no-reboot
    -no-shutdown
)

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
