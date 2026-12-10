#!/usr/bin/env bash
set -euo pipefail

ISO_IMAGE="${1:-Build/DOSV1.iso}"

if [ ! -f "${ISO_IMAGE}" ]; then
    echo "[DOS DEBUG] Missing ISO image: ${ISO_IMAGE}. Run 'make' first." >&2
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
    echo "[DOS DEBUG] OVMF UEFI firmware not found. Install 'ovmf' or set OVMF_PATH." >&2
    exit 1
fi

echo "[DOS DEBUG] Starting QEMU paused with GDB stub on localhost:1234"
echo "[DOS DEBUG] In another terminal, run: gdb -x .gdbinit Build/Kernel.elf"

exec qemu-system-x86_64 \
    -machine q35 \
    -cpu qemu64 \
    -m 256M \
    -drive "if=pflash,format=raw,readonly=on,file=${OVMF_CODE}" \
    -cdrom "${ISO_IMAGE}" \
    -display none \
    -serial stdio \
    -no-reboot \
    -no-shutdown \
    -s -S
