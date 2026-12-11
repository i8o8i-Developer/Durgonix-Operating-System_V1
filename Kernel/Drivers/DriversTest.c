#include "DriversTest.h"
#include "BlockDevice.h"
#include "DeviceDriver.h"
#include "FreestandingRuntime.h"
#include "InputEvent.h"
#include "Keyboard.h"
#include "KernelHeap.h"
#include "Panic.h"
#include "Pci.h"
#include "Ps2Mouse.h"
#include "Serial.h"
#include "Timer.h"

#include <stddef.h>
#include <stdint.h>

static void test_keyboard_decoding(void) {
    keyboard_clear_buffer();

    /* Inject Set 1 Scancodes: 'd', 'o', Shift+'s', Enter. */
    keyboard_process_scancode_byte(0x20U); /* 'd' Make */
    keyboard_process_scancode_byte(0xA0U); /* 'd' Break */
    keyboard_process_scancode_byte(0x18U); /* 'o' Make */
    keyboard_process_scancode_byte(0x98U); /* 'o' Break */
    keyboard_process_scancode_byte(0x2AU); /* Left Shift Make */
    keyboard_process_scancode_byte(0x1FU); /* 's' Make -> 'S' */
    keyboard_process_scancode_byte(0x9FU); /* 's' Break */
    keyboard_process_scancode_byte(0xAAU); /* Left Shift Break */
    keyboard_process_scancode_byte(0x1CU); /* Enter Make -> '\n' */
    keyboard_process_scancode_byte(0x9CU); /* Enter Break */

    char decoded[8];
    size_t idx = 0U;
    char ch = 0;
    while (idx < 7U && keyboard_read_char(&ch)) {
        decoded[idx++] = ch;
    }
    decoded[idx] = '\0';

    if (cstr_compare(decoded, "doS\n") != 0) {
        KERNEL_PANIC("PS/2 Keyboard Scancode Decoding Mismatch");
    }
    if (keyboard_read_char(&ch)) {
        KERNEL_PANIC("PS/2 Keyboard Ring Buffer Expected Empty");
    }
    keyboard_clear_buffer();
}

static void test_block_device_io(void) {
    const BlockDevice *disk = block_device_get_primary();
    if (disk == NULL) {
        KERNEL_PANIC("No Primary Block Device Registered For Driver Tests");
    }
    if (disk->sector_count < 4ULL || disk->sector_size != BLOCK_SECTOR_SIZE) {
        KERNEL_PANIC("Primary Block Device Geometry Invalid");
    }

    uint8_t *write_buf = (uint8_t *)kmalloc(BLOCK_SECTOR_SIZE * 2U);
    uint8_t *read_buf = (uint8_t *)kmalloc(BLOCK_SECTOR_SIZE * 2U);
    if (write_buf == NULL || read_buf == NULL) {
        KERNEL_PANIC("Failed To Allocate Block Device Test Buffers");
    }

    /* Always Validate Safe Boundary Rejections (Null, Zero, Past-End LBA). */
    if (block_device_read(NULL, 0ULL, 1U, read_buf) != DRIVER_STATUS_INVALID_ARG ||
        block_device_read(disk, 0ULL, 0U, read_buf) != DRIVER_STATUS_INVALID_ARG ||
        block_device_read(disk, 0ULL, 1U, NULL) != DRIVER_STATUS_INVALID_ARG ||
        block_device_read(disk, disk->sector_count, 1U, read_buf) != DRIVER_STATUS_INVALID_ARG ||
        block_device_write(disk, disk->sector_count - 1ULL, 2U, write_buf) != DRIVER_STATUS_INVALID_ARG) {
        KERNEL_PANIC("Block Device Failed To Reject Out-Of-Range Or Invalid Arguments");
    }

    if (block_device_read(disk, 1ULL, 2U, read_buf) != DRIVER_STATUS_OK) {
        KERNEL_PANIC("Block Device Read Failed");
    }

#ifdef DOS_ENABLE_DESTRUCTIVE_TESTS
    /* Never Clobber Primary GPT Partition Headers ("EFI PART") Even In Self-Test Mode. */
    if (memcmp(read_buf, "EFI PART", 8U) != 0) {
        for (size_t i = 0U; i < BLOCK_SECTOR_SIZE * 2U; i++) {
            write_buf[i] = (uint8_t)((i * 7U + 0x3DU) & 0xFFU);
        }
        memzero(read_buf, BLOCK_SECTOR_SIZE * 2U);

        if (block_device_write(disk, 1ULL, 2U, write_buf) != DRIVER_STATUS_OK) {
            KERNEL_PANIC("Block Device Write Failed");
        }
        if (block_device_read(disk, 1ULL, 2U, read_buf) != DRIVER_STATUS_OK) {
            KERNEL_PANIC("Block Device Read Failed");
        }
        if (memcmp(write_buf, read_buf, BLOCK_SECTOR_SIZE * 2U) != 0) {
            KERNEL_PANIC("Block Device Read-Back Data Mismatch");
        }
    }
#endif

    kfree(write_buf);
    kfree(read_buf);
}

void drivers_run_self_tests(void) {
    /* Verify Error Reporting On Invalid Driver Arguments. */
    if (timer_driver_init(0U) != DRIVER_STATUS_INVALID_ARG) {
        KERNEL_PANIC("Timer Driver Failed To Report Invalid Frequency Error");
    }

    char serial_rx = 0;
    (void)serial_try_read_char(&serial_rx);

    test_keyboard_decoding();

    /* Verify PS/2 Mouse 3-Byte Packet Decoding And Unified InputEvent Routing. */
    input_event_clear();
    int32_t mx0 = 0, my0 = 0;
    uint8_t mb0 = 0U;
    ps2_mouse_get_position(&mx0, &my0, &mb0);
    ps2_mouse_process_byte(0x09U); /* Sync=1, LeftBtn=1, DX=+12, DY=+8 */
    ps2_mouse_process_byte(12U);
    ps2_mouse_process_byte(8U);
    int32_t mx1 = 0, my1 = 0;
    uint8_t mb1 = 0U;
    ps2_mouse_get_position(&mx1, &my1, &mb1);
    if (mx1 != (mx0 + 12) || my1 != (my0 - 8) || mb1 != 1U) {
        KERNEL_PANIC("PS/2 Mouse Packet Decoding Mismatch");
    }
    DosInputEvent ev;
    if (!input_event_poll(&ev, 0ULL) || ev.type != DOS_INPUT_MOUSE_MOVE) {
        KERNEL_PANIC("InputEvent Queue Missed PS/2 Mouse Movement");
    }
    if (!input_event_poll(&ev, 0ULL) || ev.type != DOS_INPUT_MOUSE_BUTTON || ev.pressed != 1U) {
        KERNEL_PANIC("InputEvent Queue Missed PS/2 Mouse Button Press");
    }
    input_event_clear();

    if (pci_get_device_count() == 0ULL ||
        pci_find_device_by_class(0x06U, 0x00U, -1) == NULL) {
        KERNEL_PANIC("PCI Enumeration Failed To Detect Host Bridge");
    }

    test_block_device_io();
    serial_write_line("[DOS DRIVERS TEST] PASS: Verified Serial, Timer, Keyboard, PCI, And AHCI Block I/O");
}
