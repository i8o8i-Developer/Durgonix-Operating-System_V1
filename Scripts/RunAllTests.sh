#!/usr/bin/env bash
set -euo pipefail

REPORT_DIR="Build/Reports"
LOG_DIR="${REPORT_DIR}/SerialLogs"
SUMMARY_FILE="${REPORT_DIR}/TestSummary.md"
mkdir -p "${LOG_DIR}"

COMMIT_HASH="$(git rev-parse --short HEAD 2>/dev/null || echo 'Unknown')"
QEMU_VER="$(qemu-system-x86_64 --version | head -n1 || echo 'Unknown')"
TIMESTAMP="$(date -u '+%Y-%m-%d %H:%M:%S UTC')"

PASS_COUNT=0
FAIL_COUNT=0
RESULTS_ROWS=""

run_suite() {
    local name="$1"
    local cmd="$2"
    local log_path="${LOG_DIR}/${name}.log"
    local start_ts
    local end_ts
    local elapsed

    echo "[DOS SUITE] Running ${name}..."
    start_ts="$(date +%s)"
    if bash -c "${cmd}" >"${log_path}" 2>&1; then
        end_ts="$(date +%s)"
        elapsed=$((end_ts - start_ts))
        PASS_COUNT=$((PASS_COUNT + 1))
        RESULTS_ROWS="${RESULTS_ROWS}| \`${name}\` | PASS | ${elapsed}s | \`${log_path}\` |\n"
        echo "[DOS SUITE] PASS: ${name} (${elapsed}s)"
    else
        end_ts="$(date +%s)"
        elapsed=$((end_ts - start_ts))
        FAIL_COUNT=$((FAIL_COUNT + 1))
        RESULTS_ROWS="${RESULTS_ROWS}| \`${name}\` | **FAIL** | ${elapsed}s | \`${log_path}\` |\n"
        echo "[DOS SUITE] FAIL: ${name} (${elapsed}s)"
        tail -n 30 "${log_path}" || true
    fi
}

run_suite "test-unit" "make test-unit"
run_suite "test" "make test"
run_suite "test-security" "make test-security"
run_suite "test-stress" "make test-stress"
run_suite "test-bench" "make test-bench"
run_suite "test-disk-boot" "make test-disk-boot"
run_suite "test-boot-fail" "make test-boot-fail"
run_suite "test-reboot" "make test-reboot"
run_suite "test-pagefault" "make test-pagefault"
run_suite "test-exception" "make test-exception"

# Ensure Final Clean Non-Destructive Default Artifacts Are Left On Disk.
make clean >/dev/null 2>&1
make >/dev/null 2>&1

cat >"${SUMMARY_FILE}" <<EOF
# DOS V1 Automated Test Execution Summary

- **Commit:** \`${COMMIT_HASH}\`
- **Timestamp:** \`${TIMESTAMP}\`
- **Emulator:** \`${QEMU_VER}\`
- **Passed Suites:** \`${PASS_COUNT}\`
- **Failed Suites:** \`${FAIL_COUNT}\`

| Suite Target | Status | Duration | Archived Log |
| :--- | :--- | :--- | :--- |
$(printf '%b' "${RESULTS_ROWS}")
EOF

cat "${SUMMARY_FILE}"
if [ "${FAIL_COUNT}" -ne 0 ]; then
    exit 1
fi
