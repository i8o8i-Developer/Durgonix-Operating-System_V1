#!/usr/bin/env bash
set -euo pipefail

ISO_IMAGE="${1:-Build/DOSV1.iso}"

if [ ! -f "${ISO_IMAGE}" ]; then
    echo "[DOS DEBUG] Missing ISO Image: ${ISO_IMAGE}. Run 'make' First." >&2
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
    echo "[DOS DEBUG] OVMF UEFI Firmware Not Found. Install 'ovmf' Or Set OVMF_PATH." >&2
    exit 1
fi

DISK_IMAGE="${DOS_DISK_IMAGE:-Build/TestDisk.img}"
DISK_ARGS=()
if [ -f "${DISK_IMAGE}" ]; then
    DISK_ARGS=(
        -drive "file=${DISK_IMAGE},format=raw,if=none,id=dosdisk"
        -device "ide-hd,drive=dosdisk,bus=ide.0"
    )
fi

echo "[DOS DEBUG] Starting QEMU Paused With GDB Stub On localhost:1234"
echo "[DOS DEBUG] In Another Terminal, Run: gdb -x .gdbinit Build/Kernel.elf"

exec qemu-system-x86_64 \
    -machine q35 \
    -cpu qemu64 \
    -m 256M \
    -nic "user,model=e1000e" \
    -drive "if=pflash,format=raw,readonly=on,file=${OVMF_CODE}" \
    -cdrom "${ISO_IMAGE}" \
    "${DISK_ARGS[@]}" \
    -display none \
    -serial stdio \
    -no-reboot \
    -no-shutdown \
    -s -S
