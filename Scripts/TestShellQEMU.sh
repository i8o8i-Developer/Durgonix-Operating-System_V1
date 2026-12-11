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
READY_FILE="$(mktemp -u /tmp/dos_net_srv_ready_XXXXXX)"
mkfifo "${FIFO_IN}"
rm -f "${LOG_FILE}" "${READY_FILE}"

QEMU_PID=""
NET_SRV_PID=""
cleanup() {
    exec 3>&- 2>/dev/null || true
    if [ -n "${QEMU_PID}" ] && kill -0 "${QEMU_PID}" 2>/dev/null; then
        kill "${QEMU_PID}" 2>/dev/null || true
        wait "${QEMU_PID}" 2>/dev/null || true
    fi
    if [ -n "${NET_SRV_PID}" ] && kill -0 "${NET_SRV_PID}" 2>/dev/null; then
        kill "${NET_SRV_PID}" 2>/dev/null || true
        wait "${NET_SRV_PID}" 2>/dev/null || true
    fi
    rm -f "${FIFO_IN}" "${READY_FILE}"
}
trap cleanup EXIT

if [ "${MODE}" = "shell" ]; then
    python3 - "${READY_FILE}" <<'PYEOF' &
import os, selectors, socket, struct, sys

ready_path = sys.argv[1]
sel = selectors.DefaultSelector()

udp_srv = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
udp_srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
udp_srv.bind(("127.0.0.1", 18080))
udp_srv.setblocking(False)
sel.register(udp_srv, selectors.EVENT_READ, data="udp")

dns_srv = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
dns_srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
dns_srv.bind(("127.0.0.1", 18053))
dns_srv.setblocking(False)
sel.register(dns_srv, selectors.EVENT_READ, data="dns")

tcp_srv = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
tcp_srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
tcp_srv.bind(("127.0.0.1", 18081))
tcp_srv.listen(4)
tcp_srv.setblocking(False)
sel.register(tcp_srv, selectors.EVENT_READ, data="tcp_accept")

with open(ready_path, "w") as f:
    f.write("ready\n")

while True:
    for key, _ in sel.select(timeout=0.5):
        tag = key.data
        if tag == "udp":
            data, addr = key.fileobj.recvfrom(2048)
            key.fileobj.sendto(b"ECHO:" + data, addr)
        elif tag == "dns":
            data, addr = key.fileobj.recvfrom(512)
            if len(data) >= 12:
                txid = data[:2]
                question = data[12:]
                resp = txid + struct.pack("!HHHHH", 0x8180, 1, 1, 0, 0) + question
                resp += struct.pack("!HHHIH", 0xC00C, 1, 1, 60, 4) + socket.inet_aton("10.0.2.42")
                key.fileobj.sendto(resp, addr)
        elif tag == "tcp_accept":
            conn, _ = key.fileobj.accept()
            conn.setblocking(False)
            sel.register(conn, selectors.EVENT_READ, data="tcp_client")
        elif tag == "tcp_client":
            conn = key.fileobj
            try:
                data = conn.recv(2048)
            except Exception:
                data = b""
            if not data:
                sel.unregister(conn)
                conn.close()
            else:
                conn.sendall(b"ECHO:" + data)
PYEOF
    NET_SRV_PID=$!
    for _ in $(seq 1 50); do
        if [ -f "${READY_FILE}" ]; then
            break
        fi
        sleep 0.05
    done
fi

timeout 35s qemu-system-x86_64 \
    -machine q35 \
    -cpu qemu64 \
    -m 256M \
    -nic "user,model=e1000e" \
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
    wait_for_pattern "${expected}" 120
}

wait_for_pattern "\[DOS DESKTOP\] Login Screen Ready" 180
printf 'dos\n' >&3
wait_for_pattern "\[DOS DESKTOP\] Rendered Desktop, Dock, Terminal, And Cursor \(PixelVerify=PASS\)" 100

if [ "${MODE}" = "security" ]; then
    send_command "tty-shell" "\[DOS SHELL\] Type 'help' For Commands\."
    send_command "run /System/SecurityTest.elf" "\[USER SECURITY TEST\] PASS:"
    send_command "exit" "\[DOS\] Idle Halt Loop Entered"
    echo "[DOS TEST] PASS: Ring 3 Security Boundary & Recursion Tests Verified."
    exit 0
fi

if [ "${MODE}" = "reboot" ]; then
    printf 'reboot\n' >&3
    wait_for_pattern "\[DOS POWER\] Reboot Requested Via System Call" 100
    wait "${QEMU_PID}" || true
    QEMU_PID=""
    echo "[DOS TEST] PASS: Graphical Terminal 'reboot' Command Triggered Clean Platform Reset."
    exit 0
fi

send_command "help" "\[DOS DESKTOP\] Terminal Command Executed: help"
send_command "cat Readme.txt" "\[DOS DESKTOP\] Terminal Command Executed: cat"
send_command "cd System" "\[DOS DESKTOP\] Terminal Command Executed: cd"
send_command "run HelloUser.elf" "\[DOS DESKTOP\] Terminal Command Executed: run"
send_command "cd /" "\[DOS DESKTOP\] Terminal Command Executed: cd"
send_command "logout" "\[DOS DESKTOP\] Login Screen Ready"
printf 'dos\n' >&3
wait_for_pattern "\[DOS DESKTOP\] User Authenticated: admin" 100
send_command "tty-shell" "\[DOS SHELL\] Type 'help' For Commands\."

send_command "help" "\[DOS SHELL\] Built-In Commands:"
send_command "clear" "\[DOS SHELL\] Screen Cleared"
send_command "meminfo" "\[DOS SHELL\] Kernel Heap: MappedBytes="
send_command "rtc" "\[DOS SHELL\] UTC Clock:"
send_command "netinfo" "\[DOS SHELL\] Network: Link=UP IPv4=10\.0\.2\.15"
send_command "ping 10.0.2.2" "\[DOS SHELL\] Ping Reply From 10\.0\.2\.2"
send_command "ls /System" "NetTest\.elf"
send_command "cat /Readme.txt" "Welcome To DOS V1"
send_command "run /System/HelloUser.elf" "\[DOS SHELL\] Child Process Exited \(PID=.*, Code=42\)"
send_command "run /System/NetTest.elf" "\[DOS SHELL\] Child Process Exited \(PID=.*, Code=0\)"
send_command "run /System/FaultUser.elf" "\[DOS SHELL\] Child Process Faulted \(PID=.*, Vector=14\) - Shell Recovered Safely"
send_command "unknowncmd" "\[DOS SHELL\] Unknown Command: unknowncmd"
send_command "echo Milestone 13 Active" "Milestone 13 Active"
send_command "exit" "\[DOS\] Idle Halt Loop Entered"

echo "[DOS TEST] PASS: Automated Boot Console, Splash, Graphical Terminal, And Shell Verification Succeeded."
