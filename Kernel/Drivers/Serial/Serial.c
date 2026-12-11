#include "Serial.h"
#include "BootConsole.h"
#include "CpuControl.h"
#include "Idt.h"
#include "Pic.h"
#include "PortIO.h"

#include <stddef.h>

#define UART_DATA_REG(base)           ((uint16_t)((base) + 0U))
#define UART_INT_ENABLE_REG(base)     ((uint16_t)((base) + 1U))
#define UART_FIFO_CTRL_REG(base)      ((uint16_t)((base) + 2U))
#define UART_LINE_CTRL_REG(base)      ((uint16_t)((base) + 3U))
#define UART_MODEM_CTRL_REG(base)     ((uint16_t)((base) + 4U))
#define UART_LINE_STATUS_REG(base)    ((uint16_t)((base) + 5U))

#define UART_LCR_DLAB                 0x80U
#define UART_LCR_8N1                  0x03U
#define UART_FCR_ENABLE_CLEAR_14B     0xC7U
#define UART_MCR_DTR_RTS_OUT2         0x0BU
#define UART_MCR_LOOPBACK_TEST        0x1EU
#define UART_LSR_DATA_READY           0x01U
#define UART_LSR_TX_EMPTY             0x20U

#define SERIAL_LOOPBACK_PROBE_BYTE    0xAEU
#define SERIAL_TX_SPIN_LIMIT          1000000U
#define SERIAL_RX_BUFFER_CAPACITY     512U
#define UART_IER_RX_DATA_AVAILABLE    0x01U

static bool g_serial_ready = false;
static bool g_serial_hw_present = false;
static char g_serial_rx_buffer[SERIAL_RX_BUFFER_CAPACITY];
static volatile size_t g_serial_rx_head = 0U;
static volatile size_t g_serial_rx_tail = 0U;

static void serial_push_rx_byte(char byte_value) {
    size_t next_head = (g_serial_rx_head + 1U) % SERIAL_RX_BUFFER_CAPACITY;
    if (next_head == g_serial_rx_tail) {
        return;
    }
    g_serial_rx_buffer[g_serial_rx_head] = byte_value;
    g_serial_rx_head = next_head;
}

static void serial_irq_handler(const InterruptFrame *frame) {
    (void)frame;
    if (!g_serial_ready) {
        return;
    }
    while ((port_in_u8(UART_LINE_STATUS_REG(COM1_BASE_PORT)) & UART_LSR_DATA_READY) != 0U) {
        char ch = (char)port_in_u8(UART_DATA_REG(COM1_BASE_PORT));
        serial_push_rx_byte(ch);
    }
}

static void serial_wait_transmit_ready(void) {
    for (uint32_t spin = 0; spin < SERIAL_TX_SPIN_LIMIT; spin++) {
        if ((port_in_u8(UART_LINE_STATUS_REG(COM1_BASE_PORT)) & UART_LSR_TX_EMPTY) != 0U) {
            return;
        }
    }
}

bool serial_initialize(void) {
    /* Disable All UART Interrupts During Configuration. */
    port_out_u8(UART_INT_ENABLE_REG(COM1_BASE_PORT), 0x00U);

    /* Enable DLAB To Program The 115200 Baud Divisor (115200 / 1 = 115200). */
    port_out_u8(UART_LINE_CTRL_REG(COM1_BASE_PORT), UART_LCR_DLAB);
    port_out_u8(UART_DATA_REG(COM1_BASE_PORT), 0x01U);
    port_out_u8(UART_INT_ENABLE_REG(COM1_BASE_PORT), 0x00U);

    /* Clear DLAB And Select 8 Data Bits, No Parity, 1 Stop Bit. */
    port_out_u8(UART_LINE_CTRL_REG(COM1_BASE_PORT), UART_LCR_8N1);

    /* Enable And Clear 14-Byte TX/RX FIFOs. */
    port_out_u8(UART_FIFO_CTRL_REG(COM1_BASE_PORT), UART_FCR_ENABLE_CLEAR_14B);

    /* Assert RTS/DSR And OUT2; Briefly Test 16550A Loopback Response. */
    port_out_u8(UART_MODEM_CTRL_REG(COM1_BASE_PORT), UART_MCR_LOOPBACK_TEST);
    port_out_u8(UART_DATA_REG(COM1_BASE_PORT), SERIAL_LOOPBACK_PROBE_BYTE);

    bool loopback_ok = (port_in_u8(UART_DATA_REG(COM1_BASE_PORT)) == SERIAL_LOOPBACK_PROBE_BYTE);

    /* Switch To Normal Operational Mode Only When UART Loopback Succeeded (Avoids 0xFF Floating Bus). */
    if (loopback_ok) {
        port_out_u8(UART_MODEM_CTRL_REG(COM1_BASE_PORT), UART_MCR_DTR_RTS_OUT2);
    }
    g_serial_rx_head = 0U;
    g_serial_rx_tail = 0U;
    g_serial_hw_present = loopback_ok;
    g_serial_ready = true;
    return loopback_ok;
}

DriverStatus serial_driver_init(void) {
    bool loopback_ok = serial_initialize();
    if (loopback_ok) {
        (void)idt_register_irq_handler(4U, serial_irq_handler);
        pic_unmask_irq(4U);
        port_out_u8(UART_INT_ENABLE_REG(COM1_BASE_PORT), UART_IER_RX_DATA_AVAILABLE);
    }
    DriverStatus status = loopback_ok ? DRIVER_STATUS_OK : DRIVER_STATUS_INIT_FAILED;
    driver_registry_record("COM1 UART",
                           "Serial",
                           status,
                           loopback_ok ? "115200 8N1 Loopback OK" : "Loopback Verification Failed");
    return status;
}

bool serial_is_initialized(void) {
    return g_serial_ready;
}

bool serial_try_read_char(char *out_char) {
    if (!g_serial_ready || !g_serial_hw_present || out_char == NULL) {
        return false;
    }

    uint64_t saved_rflags = cpu_save_and_disable_interrupts();
    if (g_serial_rx_tail != g_serial_rx_head) {
        *out_char = g_serial_rx_buffer[g_serial_rx_tail];
        g_serial_rx_tail = (g_serial_rx_tail + 1U) % SERIAL_RX_BUFFER_CAPACITY;
        cpu_restore_interrupts(saved_rflags);
        return true;
    }

    uint8_t lsr = port_in_u8(UART_LINE_STATUS_REG(COM1_BASE_PORT));
    if (lsr != 0xFFU && (lsr & UART_LSR_DATA_READY) != 0U) {
        *out_char = (char)port_in_u8(UART_DATA_REG(COM1_BASE_PORT));
        cpu_restore_interrupts(saved_rflags);
        return true;
    }

    cpu_restore_interrupts(saved_rflags);
    return false;
}

void serial_write_char(char character) {
    boot_console_write_char(character);

    if (!g_serial_ready || !g_serial_hw_present) {
        return;
    }

    if (character == '\n') {
        serial_wait_transmit_ready();
        port_out_u8(UART_DATA_REG(COM1_BASE_PORT), (uint8_t)'\r');
    }

    serial_wait_transmit_ready();
    port_out_u8(UART_DATA_REG(COM1_BASE_PORT), (uint8_t)character);
}

void serial_write_string(const char *text) {
    if (text == NULL) {
        return;
    }

    for (size_t i = 0; text[i] != '\0'; i++) {
        serial_write_char(text[i]);
    }
}

void serial_write_line(const char *text) {
    serial_write_string(text);
    serial_write_char('\n');
}

void serial_write_hex_u64(uint64_t value) {
    static const char HEX_DIGITS[] = "0123456789abcdef";
    serial_write_string("0x");

    for (int shift = 60; shift >= 0; shift -= 4) {
        uint8_t nibble = (uint8_t)((value >> (uint32_t)shift) & 0x0FULL);
        serial_write_char(HEX_DIGITS[nibble]);
    }
}

void serial_write_dec_u64(uint64_t value) {
    char digits[21];
    size_t count = 0;

    if (value == 0U) {
        serial_write_char('0');
        return;
    }

    while (value > 0U) {
        digits[count] = (char)('0' + (value % 10U));
        value /= 10U;
        count++;
    }

    while (count > 0U) {
        count--;
        serial_write_char(digits[count]);
    }
}
