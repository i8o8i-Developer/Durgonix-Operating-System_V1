#!/usr/bin/env bash
set -euo pipefail

TARGET=""
KERNEL_ELF="Build/Kernel.elf"
BOOT_EFI="Build/BOOTX64.EFI"
DFS_IMG="Build/TestDisk.img"
CONFIRM_DISPOSABLE=0
CONFIRM_TARGET=""

while [ "$#" -gt 0 ]; do
    case "$1" in
        --target)
            TARGET="${2:-}"
            shift 2
            ;;
        --kernel)
            KERNEL_ELF="${2:-}"
            shift 2
            ;;
        --efi)
            BOOT_EFI="${2:-}"
            shift 2
            ;;
        --dfs)
            DFS_IMG="${2:-}"
            shift 2
            ;;
        --confirm-target)
            CONFIRM_TARGET="${2:-}"
            shift 2
            ;;
        --confirm-disposable-file)
            CONFIRM_DISPOSABLE=1
            shift
            ;;
        *)
            echo "[DOS INSTALL] Unknown Argument: $1" >&2
            exit 1
            ;;
    esac
done

if [ -z "${TARGET}" ]; then
    echo "[DOS INSTALL] Usage: $0 --target <ImageOrDevice> [--confirm-disposable-file | --confirm-target <Target>]" >&2
    exit 1
fi

if [ ! -f "${KERNEL_ELF}" ] || [ ! -f "${BOOT_EFI}" ] || [ ! -f "${DFS_IMG}" ]; then
    echo "[DOS INSTALL] Missing Build Artifact(s): ${BOOT_EFI}, ${KERNEL_ELF}, Or ${DFS_IMG}" >&2
    exit 1
fi

# Strict Safety Guard: Never Touch Any Block Device Or Real Disk Without Explicit Interactive Confirmation.
if [ -b "${TARGET}" ] || [[ "${TARGET}" == /dev/* ]]; then
    if mount | grep -q "^${TARGET}"; then
        echo "[DOS INSTALL] REFUSED: Target Device ${TARGET} Has Mounted Partitions." >&2
        exit 1
    fi
    if [ "${CONFIRM_TARGET}" != "${TARGET}" ]; then
        echo "[DOS INSTALL] REFUSED: Pass --confirm-target ${TARGET} To Confirm Target Selection." >&2
        exit 1
    fi
    if [ ! -t 0 ]; then
        echo "[DOS INSTALL] REFUSED: Real Block Device Installation Requires Interactive Terminal Confirmation." >&2
        exit 1
    fi
    echo "[DOS INSTALL] WARNING: About To Overwrite Partition Table And Data On ${TARGET}."
    printf "Type 'CONFIRM INSTALL TO %s' To Proceed: " "${TARGET}"
    read -r REPLY
    if [ "${REPLY}" != "CONFIRM INSTALL TO ${TARGET}" ]; then
        echo "[DOS INSTALL] Cancelled By User." >&2
        exit 1
    fi
else
    if [ "${CONFIRM_DISPOSABLE}" -ne 1 ] && [ "${CONFIRM_TARGET}" != "${TARGET}" ]; then
        if [ ! -t 0 ]; then
            echo "[DOS INSTALL] REFUSED: Pass --confirm-disposable-file Or --confirm-target ${TARGET}." >&2
            exit 1
        fi
        printf "Type 'CONFIRM INSTALL TO %s' To Proceed: " "${TARGET}"
        read -r REPLY
        if [ "${REPLY}" != "CONFIRM INSTALL TO ${TARGET}" ]; then
            echo "[DOS INSTALL] Cancelled By User." >&2
            exit 1
        fi
    fi
fi

# Build Standalone 16 MiB FAT16 ESP Partition Image Containing BOOTX64.EFI, Kernel.elf, And Kernel.bak.
ESP_PART="$(mktemp /tmp/dos_esp_part_XXXXXX.img)"
trap 'rm -f "${ESP_PART}"' EXIT

dd if=/dev/zero of="${ESP_PART}" bs=1M count=16 status=none
mkfs.fat -F 16 -n "DOS_ESP" "${ESP_PART}" >/dev/null
mmd -i "${ESP_PART}" ::/EFI ::/EFI/BOOT ::/boot
mcopy -i "${ESP_PART}" "${BOOT_EFI}" ::/EFI/BOOT/BOOTX64.EFI
mcopy -i "${ESP_PART}" "${KERNEL_ELF}" ::/boot/Kernel.elf
mcopy -i "${ESP_PART}" "${KERNEL_ELF}" ::/boot/Kernel.bak
mdir -i "${ESP_PART}" ::/EFI/BOOT ::/boot >/dev/null

# Partition 1 = 16 MiB ESP At Sector 2048; Partition 2 = 16 MiB DFS V1 At Sector 34816.
if [ ! -b "${TARGET}" ]; then
    rm -f "${TARGET}"
    dd if=/dev/zero of="${TARGET}" bs=1M count=34 status=none
fi

sgdisk --zap-all "${TARGET}" >/dev/null
sgdisk -n 1:2048:34815 -t 1:EF00 -c 1:"DOS EFI System Partition" "${TARGET}" >/dev/null
sgdisk -n 2:34816:+16M -t 2:8300 -c 2:"Durgonix File System Root" "${TARGET}" >/dev/null

dd if="${ESP_PART}" of="${TARGET}" bs=512 seek=2048 conv=notrunc status=none
dd if="${DFS_IMG}" of="${TARGET}" bs=512 seek=34816 conv=notrunc status=none

echo "[DOS INSTALL] Installed Custom UEFI Bootloader, Recovery Kernel.bak, And DFS V1 To ${TARGET}"
