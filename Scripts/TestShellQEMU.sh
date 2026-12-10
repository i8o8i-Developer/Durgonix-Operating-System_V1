#!/usr/bin/env bash
set -euo pipefail

ISO_IMAGE="${1:-Build/DOSV1.iso}"
DISK_IMAGE="${2:-Build/TestDisk.img}"
LOG_FILE="${3:-Build/SerialBoot.log}"
MODE="${4:-shell}"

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
    echo "[DOS TEST] OVMF UEFI Firmware Not Found." >&2
    exit 1
fi

FIFO_IN="$(mktemp -u /tmp/dos_serial_in_XXXXXX)"
mkfifo "${FIFO_IN}"
rm -f "${LOG_FILE}"

QEMU_PID=""
cleanup() {
    exec 3>&- 2>/dev/null || true
    if [ -n "${QEMU_PID}" ] && kill -0 "${QEMU_PID}" 2>/dev/null; then
        kill "${QEMU_PID}" 2>/dev/null || true
        wait "${QEMU_PID}" 2>/dev/null || true
    fi
    rm -f "${FIFO_IN}"
}
trap cleanup EXIT

timeout 30s qemu-system-x86_64 \
    -machine q35 \
    -cpu qemu64 \
    -m 256M \
    -drive "if=pflash,format=raw,readonly=on,file=${OVMF_CODE}" \
    -cdrom "${ISO_IMAGE}" \
    -drive "file=${DISK_IMAGE},format=raw,if=none,id=dosdisk" \
    -device "ide-hd,drive=dosdisk,bus=ide.0" \
    -display none \
    -no-reboot \
    -no-shutdown \
    -serial stdio \
    <"${FIFO_IN}" >"${LOG_FILE}" 2>&1 &
QEMU_PID=$!

exec 3>"${FIFO_IN}"

wait_for_pattern() {
    local pattern="$1"
    local max_tenths="${2:-120}"
    local step=0
    while [ "${step}" -lt "${max_tenths}" ]; do
        if grep -q -E "${pattern}" "${LOG_FILE}" 2>/dev/null; then
            return 0
        fi
        if ! kill -0 "${QEMU_PID}" 2>/dev/null; then
            cat "${LOG_FILE}" >&2 || true
            echo "[DOS TEST] FAIL: QEMU Exited Before Matching Pattern: ${pattern}" >&2
            return 1
        fi
        sleep 0.1
        step=$((step + 1))
    done
    cat "${LOG_FILE}" >&2 || true
    echo "[DOS TEST] FAIL: Timed Out Waiting For Pattern: ${pattern}" >&2
    return 1
}

send_command() {
    local cmd="$1"
    local expected="$2"
    printf '%s\n' "${cmd}" >&3
    wait_for_pattern "${expected}" 100
}

wait_for_pattern "\[DOS SHELL\] Type 'help' For Commands\." 150

if [ "${MODE}" = "reboot" ]; then
    printf 'reboot\n' >&3
    wait_for_pattern "\[DOS POWER\] Reboot Requested Via System Call" 100
    wait "${QEMU_PID}" || true
    QEMU_PID=""
    echo "[DOS TEST] PASS: User-Space 'reboot' Command Triggered Clean Platform Reset."
    exit 0
fi

send_command "help" "\[DOS SHELL\] Built-In Commands:"
send_command "clear" "\[DOS SHELL\] Screen Cleared"
send_command "meminfo" "\[DOS SHELL\] Kernel Heap: MappedBytes="
send_command "ls /System" "Shell\.elf"
send_command "cat /Readme.txt" "Welcome To DOS V1"
send_command "run /System/HelloUser.elf" "\[DOS SHELL\] Child Process Exited \(PID=.*, Code=42\)"
send_command "run /System/FaultUser.elf" "\[DOS SHELL\] Child Process Faulted \(PID=.*, Vector=14\) - Shell Recovered Safely"
send_command "unknowncmd" "\[DOS SHELL\] Unknown Command: unknowncmd"
send_command "echo Milestone 10 Active" "Milestone 10 Active"
send_command "exit" "\[DOS\] Idle Halt Loop Entered"

echo "[DOS TEST] PASS: Automated User-Space Shell Interactive Verification Succeeded."
