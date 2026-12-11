#include "E1000Net.h"
#include "FreestandingRuntime.h"
#include "NetDevice.h"
#include "Pci.h"
#include "PhysicalMemoryManager.h"
#include "Serial.h"
#include "Spinlock.h"
#include "Timer.h"
#include "VirtualMemoryManager.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define E1000_MMIO_VIRTUAL_BASE 0xFFFFD10000000000ULL
#define E1000_MMIO_PAGE_COUNT   32ULL /* 128 KiB Register Window */

#define PCI_VENDOR_INTEL        0x8086U
#define PCI_DEV_E1000_82540EM   0x100EU
#define PCI_DEV_E1000E_82574L   0x10D3U
#define PCI_CLASS_NETWORK       0x02U
#define PCI_SUBCLASS_ETHERNET   0x00U

/* Register Offsets (Common Between 82540EM And 82574L). */
#define E1000_REG_CTRL          0x0000U
#define E1000_REG_STATUS        0x0008U
#define E1000_REG_EERD          0x0014U
#define E1000_REG_ICR           0x00C0U
#define E1000_REG_IMS           0x00D0U
#define E1000_REG_IMC           0x00D8U
#define E1000_REG_RCTL          0x0100U
#define E1000_REG_TCTL          0x0400U
#define E1000_REG_TIPG          0x0410U
#define E1000_REG_RDBAL         0x2800U
#define E1000_REG_RDBAH         0x2804U
#define E1000_REG_RDLEN         0x2808U
#define E1000_REG_RDH           0x2810U
#define E1000_REG_RDT           0x2818U
#define E1000_REG_TDBAL         0x3800U
#define E1000_REG_TDBAH         0x3804U
#define E1000_REG_TDLEN         0x3808U
#define E1000_REG_TDH           0x3810U
#define E1000_REG_TDT           0x3818U
#define E1000_REG_MTA_BASE      0x5200U
#define E1000_REG_RAL0          0x5400U
#define E1000_REG_RAH0          0x5404U

#define E1000_CTRL_FD           (1U << 0U)
#define E1000_CTRL_LRST         (1U << 3U)
#define E1000_CTRL_ASDE         (1U << 5U)
#define E1000_CTRL_SLU          (1U << 6U)
#define E1000_CTRL_ILOS         (1U << 7U)
#define E1000_CTRL_FRCSPD       (1U << 11U)
#define E1000_CTRL_RST          (1U << 26U)
#define E1000_CTRL_PHY_RST      (1U << 31U)
#define E1000_STATUS_LU         (1U << 1U)

#define E1000_RCTL_EN           (1U << 1U)
#define E1000_RCTL_UPE          (1U << 3U)
#define E1000_RCTL_MPE          (1U << 4U)
#define E1000_RCTL_BAM          (1U << 15U)
#define E1000_RCTL_BSIZE_2048   (0U << 16U)
#define E1000_RCTL_SECRC        (1U << 26U)

#define E1000_TCTL_EN           (1U << 1U)
#define E1000_TCTL_PSP          (1U << 3U)
#define E1000_TCTL_CT_SHIFT     4U
#define E1000_TCTL_COLD_SHIFT   12U

#define E1000_TXD_CMD_EOP       (1U << 0U)
#define E1000_TXD_CMD_IFCS      (1U << 1U)
#define E1000_TXD_CMD_RS        (1U << 3U)
#define E1000_TXD_STAT_DD       (1U << 0U)
#define E1000_RXD_STAT_DD       (1U << 0U)
#define E1000_RXD_STAT_EOP      (1U << 1U)

#define E1000_RX_DESC_COUNT     16U
#define E1000_TX_DESC_COUNT     8U
#define E1000_BUF_STRIDE        2048U
#define E1000_SPIN_LIMIT        2000000U

typedef struct __attribute__((packed)) E1000RxDesc {
    uint64_t addr;
    uint16_t length;
    uint16_t checksum;
    uint8_t status;
    uint8_t errors;
    uint16_t special;
} E1000RxDesc;

typedef struct __attribute__((packed)) E1000TxDesc {
    uint64_t addr;
    uint16_t length;
    uint8_t cso;
    uint8_t cmd;
    uint8_t status;
    uint8_t css;
    uint16_t special;
} E1000TxDesc;

static volatile uint8_t *g_mmio_base = NULL;
static volatile E1000RxDesc *g_rx_descs = NULL;
static volatile E1000TxDesc *g_tx_descs = NULL;
static uint8_t *g_rx_virt[E1000_RX_DESC_COUNT];
static uint8_t *g_tx_virt[E1000_TX_DESC_COUNT];
static uint32_t g_rx_cur = 0U;
static uint32_t g_tx_cur = 0U;
static NetDevice g_e1000_dev;
static bool g_is_e1000e = false;
static Spinlock g_e1000_lock = SPINLOCK_INIT;

static void e1000_free_rings(uint64_t rx_ring_phys,
                             const uint64_t *rx_buf_pages,
                             uint32_t rx_buf_count,
                             uint64_t tx_ring_phys,
                             const uint64_t *tx_buf_pages,
                             uint32_t tx_buf_count) {
    if (rx_ring_phys != 0ULL) {
        (void)pmm_free_frame(rx_ring_phys);
    }
    for (uint32_t i = 0U; i < rx_buf_count; i++) {
        if (rx_buf_pages[i] != 0ULL) {
            (void)pmm_free_frame(rx_buf_pages[i]);
        }
    }
    if (tx_ring_phys != 0ULL) {
        (void)pmm_free_frame(tx_ring_phys);
    }
    for (uint32_t i = 0U; i < tx_buf_count; i++) {
        if (tx_buf_pages[i] != 0ULL) {
            (void)pmm_free_frame(tx_buf_pages[i]);
        }
    }
}

static inline uint32_t mmio_read32(uint32_t reg) {
    return *(volatile uint32_t *)(void *)(g_mmio_base + reg);
}

static inline void mmio_write32(uint32_t reg, uint32_t value) {
    *(volatile uint32_t *)(void *)(g_mmio_base + reg) = value;
}

static uint16_t read_eeprom_word(uint8_t word_addr) {
    if (g_is_e1000e) {
        mmio_write32(E1000_REG_EERD, ((uint32_t)word_addr << 2U) | 1U);
        for (uint32_t spin = 0U; spin < E1000_SPIN_LIMIT; spin++) {
            uint32_t val = mmio_read32(E1000_REG_EERD);
            if ((val & (1U << 1U)) != 0U) {
                return (uint16_t)(val >> 16U);
            }
        }
    } else {
        mmio_write32(E1000_REG_EERD, ((uint32_t)word_addr << 8U) | 1U);
        for (uint32_t spin = 0U; spin < E1000_SPIN_LIMIT; spin++) {
            uint32_t val = mmio_read32(E1000_REG_EERD);
            if ((val & (1U << 4U)) != 0U) {
                return (uint16_t)(val >> 16U);
            }
        }
    }
    return 0U;
}

static void detect_mac_address(uint8_t out_mac[NET_MAC_ADDR_LEN]) {
    uint32_t ral = mmio_read32(E1000_REG_RAL0);
    uint32_t rah = mmio_read32(E1000_REG_RAH0);

    if ((rah & (1U << 31U)) != 0U && (ral != 0U || (rah & 0xFFFFU) != 0U)) {
        out_mac[0] = (uint8_t)(ral & 0xFFU);
        out_mac[1] = (uint8_t)((ral >> 8U) & 0xFFU);
        out_mac[2] = (uint8_t)((ral >> 16U) & 0xFFU);
        out_mac[3] = (uint8_t)((ral >> 24U) & 0xFFU);
        out_mac[4] = (uint8_t)(rah & 0xFFU);
        out_mac[5] = (uint8_t)((rah >> 8U) & 0xFFU);
        return;
    }

    uint16_t w0 = read_eeprom_word(0U);
    uint16_t w1 = read_eeprom_word(1U);
    uint16_t w2 = read_eeprom_word(2U);
    out_mac[0] = (uint8_t)(w0 & 0xFFU);
    out_mac[1] = (uint8_t)(w0 >> 8U);
    out_mac[2] = (uint8_t)(w1 & 0xFFU);
    out_mac[3] = (uint8_t)(w1 >> 8U);
    out_mac[4] = (uint8_t)(w2 & 0xFFU);
    out_mac[5] = (uint8_t)(w2 >> 8U);
}

static void write_mac_filter(const uint8_t mac[NET_MAC_ADDR_LEN]) {
    uint32_t ral = (uint32_t)mac[0] |
                   ((uint32_t)mac[1] << 8U) |
                   ((uint32_t)mac[2] << 16U) |
                   ((uint32_t)mac[3] << 24U);
    uint32_t rah = (uint32_t)mac[4] |
                   ((uint32_t)mac[5] << 8U) |
                   (1U << 31U); /* Address Valid */
    mmio_write32(E1000_REG_RAL0, ral);
    mmio_write32(E1000_REG_RAH0, rah);
}

static void e1000_refresh_link(void) {
    if (g_mmio_base != NULL) {
        g_e1000_dev.link_up = (mmio_read32(E1000_REG_STATUS) & E1000_STATUS_LU) != 0U;
    }
}

static DriverStatus e1000_transmit(NetDevice *dev, const uint8_t *frame, size_t length) {
    (void)dev;
    if (frame == NULL || length == 0U || length > NET_MAX_FRAME_SIZE) {
        return DRIVER_STATUS_INVALID_ARG;
    }

    uint64_t saved_rflags = spinlock_acquire_irqsave(&g_e1000_lock);
    e1000_refresh_link();
    uint32_t idx = g_tx_cur;
    volatile E1000TxDesc *desc = &g_tx_descs[idx];

    for (uint32_t spin = 0U; spin < E1000_SPIN_LIMIT; spin++) {
        if ((desc->status & E1000_TXD_STAT_DD) != 0U) {
            break;
        }
        if (spin + 1U == E1000_SPIN_LIMIT) {
            spinlock_release_irqrestore(&g_e1000_lock, saved_rflags);
            return DRIVER_STATUS_TIMEOUT;
        }
    }

    size_t wire_len = length;
    if (wire_len < 60U) {
        memzero(g_tx_virt[idx], 60U);
        memcpy(g_tx_virt[idx], frame, length);
        wire_len = 60U;
    } else {
        memcpy(g_tx_virt[idx], frame, length);
    }

    desc->length = (uint16_t)wire_len;
    desc->cmd = E1000_TXD_CMD_EOP | E1000_TXD_CMD_IFCS | E1000_TXD_CMD_RS;
    desc->status = 0U;

    g_tx_cur = (idx + 1U) % E1000_TX_DESC_COUNT;
    mmio_write32(E1000_REG_TDT, g_tx_cur);

    for (uint32_t spin = 0U; spin < E1000_SPIN_LIMIT; spin++) {
        if ((desc->status & E1000_TXD_STAT_DD) != 0U) {
            spinlock_release_irqrestore(&g_e1000_lock, saved_rflags);
            return DRIVER_STATUS_OK;
        }
    }

    spinlock_release_irqrestore(&g_e1000_lock, saved_rflags);
    return DRIVER_STATUS_TIMEOUT;
}

static bool e1000_poll_receive(NetDevice *dev, uint8_t *out_frame, size_t max_len, size_t *out_len) {
    uint64_t saved_rflags = spinlock_acquire_irqsave(&g_e1000_lock);
    e1000_refresh_link();
    volatile E1000RxDesc *desc = &g_rx_descs[g_rx_cur];
    if ((desc->status & E1000_RXD_STAT_DD) == 0U) {
        spinlock_release_irqrestore(&g_e1000_lock, saved_rflags);
        return false;
    }

    uint16_t pkt_len = desc->length;
    bool valid = (desc->errors == 0U) &&
                 ((desc->status & E1000_RXD_STAT_EOP) != 0U) &&
                 (pkt_len > 0U && (size_t)pkt_len <= max_len);
    if (valid) {
        memcpy(out_frame, g_rx_virt[g_rx_cur], pkt_len);
        *out_len = pkt_len;
    } else {
        dev->rx_errors++;
    }

    desc->status = 0U;
    desc->errors = 0U;
    uint32_t old_cur = g_rx_cur;
    g_rx_cur = (g_rx_cur + 1U) % E1000_RX_DESC_COUNT;
    mmio_write32(E1000_REG_RDT, old_cur);
    spinlock_release_irqrestore(&g_e1000_lock, saved_rflags);
    return valid;
}

static const PciDeviceInfo *find_intel_nic(void) {
    uint64_t count = pci_get_device_count();
    for (uint64_t i = 0ULL; i < count; i++) {
        const PciDeviceInfo *dev = pci_get_device(i);
        if (dev != NULL &&
            dev->class_code == PCI_CLASS_NETWORK &&
            dev->subclass == PCI_SUBCLASS_ETHERNET &&
            dev->vendor_id == PCI_VENDOR_INTEL &&
            (dev->device_id == PCI_DEV_E1000_82540EM || dev->device_id == PCI_DEV_E1000E_82574L)) {
            return dev;
        }
    }
    return NULL;
}

DriverStatus e1000_driver_init(void) {
    const PciDeviceInfo *pci_dev = find_intel_nic();
    if (pci_dev == NULL) {
        driver_registry_record("Intel E1000/E1000E NIC",
                               "Network",
                               DRIVER_STATUS_NOT_PRESENT,
                               "No 82540EM/82574L PCI Device Found");
        return DRIVER_STATUS_NOT_PRESENT;
    }

    g_is_e1000e = (pci_dev->device_id == PCI_DEV_E1000E_82574L);

    uint32_t bar0 = pci_dev->bar[0];
    if ((bar0 & 1U) != 0U) {
        driver_registry_record("Intel E1000/E1000E NIC", "Network", DRIVER_STATUS_INIT_FAILED, "BAR0 Is Not MMIO");
        return DRIVER_STATUS_INIT_FAILED;
    }
    uint64_t mmio_phys = (uint64_t)(bar0 & 0xFFFFFFF0U);
    if (mmio_phys == 0ULL) {
        driver_registry_record("Intel E1000/E1000E NIC", "Network", DRIVER_STATUS_INIT_FAILED, "Unassigned BAR0");
        return DRIVER_STATUS_INIT_FAILED;
    }

    /* Enable PCI Memory Space (Bit 1) And Bus Master DMA (Bit 2). */
    uint16_t cmd = pci_config_read_u16(pci_dev->bus, pci_dev->slot, pci_dev->function, 0x04U);
    pci_config_write_u16(pci_dev->bus, pci_dev->slot, pci_dev->function, 0x04U, (uint16_t)(cmd | 0x0006U));

    AddressSpace kspace = *vmm_get_kernel_address_space();
    for (uint64_t page = 0ULL; page < E1000_MMIO_PAGE_COUNT; page++) {
        uint64_t offset = page * PAGE_SIZE;
        if (!vmm_map_page(&kspace,
                          E1000_MMIO_VIRTUAL_BASE + offset,
                          mmio_phys + offset,
                          VMM_FLAG_WRITABLE | VMM_FLAG_NO_EXECUTE | VMM_FLAG_NO_CACHE)) {
            driver_registry_record("Intel E1000/E1000E NIC", "Network", DRIVER_STATUS_INIT_FAILED, "BAR0 Map Failed");
            return DRIVER_STATUS_INIT_FAILED;
        }
    }
    g_mmio_base = (volatile uint8_t *)(uintptr_t)E1000_MMIO_VIRTUAL_BASE;

    /* Read Hardware MAC Before Resetting Controller. */
    memzero(&g_e1000_dev, sizeof(g_e1000_dev));
    detect_mac_address(g_e1000_dev.mac_addr);

    /* Reset NIC And Disable Hardware Interrupts (Cooperative Polling Mode). */
    mmio_write32(E1000_REG_IMC, 0xFFFFFFFFU);
    mmio_write32(E1000_REG_CTRL, mmio_read32(E1000_REG_CTRL) | E1000_CTRL_RST);
    for (uint32_t spin = 0U; spin < 100000U; spin++) {
        if ((mmio_read32(E1000_REG_CTRL) & E1000_CTRL_RST) == 0U) {
            break;
        }
    }
    mmio_write32(E1000_REG_IMC, 0xFFFFFFFFU);
    (void)mmio_read32(E1000_REG_ICR);

    write_mac_filter(g_e1000_dev.mac_addr);
    for (uint32_t i = 0U; i < 128U; i++) {
        mmio_write32(E1000_REG_MTA_BASE + (i * 4U), 0U);
    }

    uint64_t hhdm = vmm_get_hhdm_offset();
    uint64_t rx_buf_pages[E1000_RX_DESC_COUNT / 2U];
    uint64_t tx_buf_pages[E1000_TX_DESC_COUNT / 2U];
    uint32_t rx_buf_count = 0U;
    uint32_t tx_buf_count = 0U;
    uint64_t rx_ring_phys = 0ULL;
    uint64_t tx_ring_phys = 0ULL;
    memzero(rx_buf_pages, sizeof(rx_buf_pages));
    memzero(tx_buf_pages, sizeof(tx_buf_pages));

    /* Allocate RX Descriptor Ring (16 Entries) And Packet Buffers. */
    rx_ring_phys = pmm_allocate_frame();
    if (rx_ring_phys == 0ULL) {
        driver_registry_record("Intel E1000/E1000E NIC", "Network", DRIVER_STATUS_INIT_FAILED, "RX Ring Alloc Failed");
        return DRIVER_STATUS_INIT_FAILED;
    }
    g_rx_descs = (volatile E1000RxDesc *)(uintptr_t)(hhdm + rx_ring_phys);
    memzero((void *)(uintptr_t)(hhdm + rx_ring_phys), PAGE_SIZE);

    for (uint32_t i = 0U; i < E1000_RX_DESC_COUNT; i += 2U) {
        uint64_t buf_phys = pmm_allocate_frame();
        if (buf_phys == 0ULL) {
            e1000_free_rings(rx_ring_phys, rx_buf_pages, rx_buf_count, tx_ring_phys, tx_buf_pages, tx_buf_count);
            driver_registry_record("Intel E1000/E1000E NIC", "Network", DRIVER_STATUS_INIT_FAILED, "RX Buf Alloc Failed");
            return DRIVER_STATUS_INIT_FAILED;
        }
        rx_buf_pages[rx_buf_count++] = buf_phys;
        memzero((void *)(uintptr_t)(hhdm + buf_phys), PAGE_SIZE);
        for (uint32_t half = 0U; half < 2U; half++) {
            uint32_t idx = i + half;
            uint64_t phys = buf_phys + ((uint64_t)half * E1000_BUF_STRIDE);
            g_rx_virt[idx] = (uint8_t *)(uintptr_t)(hhdm + phys);
            g_rx_descs[idx].addr = phys;
            g_rx_descs[idx].status = 0U;
        }
    }

    /* Allocate TX Descriptor Ring (8 Entries) And Packet Buffers. */
    tx_ring_phys = pmm_allocate_frame();
    if (tx_ring_phys == 0ULL) {
        e1000_free_rings(rx_ring_phys, rx_buf_pages, rx_buf_count, tx_ring_phys, tx_buf_pages, tx_buf_count);
        driver_registry_record("Intel E1000/E1000E NIC", "Network", DRIVER_STATUS_INIT_FAILED, "TX Ring Alloc Failed");
        return DRIVER_STATUS_INIT_FAILED;
    }
    g_tx_descs = (volatile E1000TxDesc *)(uintptr_t)(hhdm + tx_ring_phys);
    memzero((void *)(uintptr_t)(hhdm + tx_ring_phys), PAGE_SIZE);

    for (uint32_t i = 0U; i < E1000_TX_DESC_COUNT; i += 2U) {
        uint64_t buf_phys = pmm_allocate_frame();
        if (buf_phys == 0ULL) {
            e1000_free_rings(rx_ring_phys, rx_buf_pages, rx_buf_count, tx_ring_phys, tx_buf_pages, tx_buf_count);
            driver_registry_record("Intel E1000/E1000E NIC", "Network", DRIVER_STATUS_INIT_FAILED, "TX Buf Alloc Failed");
            return DRIVER_STATUS_INIT_FAILED;
        }
        tx_buf_pages[tx_buf_count++] = buf_phys;
        memzero((void *)(uintptr_t)(hhdm + buf_phys), PAGE_SIZE);
        for (uint32_t half = 0U; half < 2U; half++) {
            uint32_t idx = i + half;
            uint64_t phys = buf_phys + ((uint64_t)half * E1000_BUF_STRIDE);
            g_tx_virt[idx] = (uint8_t *)(uintptr_t)(hhdm + phys);
            g_tx_descs[idx].addr = phys;
            g_tx_descs[idx].status = E1000_TXD_STAT_DD;
        }
    }

    mmio_write32(E1000_REG_RDBAL, (uint32_t)(rx_ring_phys & 0xFFFFFFFFULL));
    mmio_write32(E1000_REG_RDBAH, (uint32_t)(rx_ring_phys >> 32U));
    mmio_write32(E1000_REG_RDLEN, (uint32_t)(E1000_RX_DESC_COUNT * sizeof(E1000RxDesc)));
    mmio_write32(E1000_REG_RDH, 0U);
    mmio_write32(E1000_REG_RDT, E1000_RX_DESC_COUNT - 1U);
    g_rx_cur = 0U;

    mmio_write32(E1000_REG_TDBAL, (uint32_t)(tx_ring_phys & 0xFFFFFFFFULL));
    mmio_write32(E1000_REG_TDBAH, (uint32_t)(tx_ring_phys >> 32U));
    mmio_write32(E1000_REG_TDLEN, (uint32_t)(E1000_TX_DESC_COUNT * sizeof(E1000TxDesc)));
    mmio_write32(E1000_REG_TDH, 0U);
    mmio_write32(E1000_REG_TDT, 0U);
    g_tx_cur = 0U;

    uint32_t ctrl = mmio_read32(E1000_REG_CTRL);
    ctrl &= ~(E1000_CTRL_LRST | E1000_CTRL_ILOS | E1000_CTRL_FRCSPD | E1000_CTRL_PHY_RST);
    ctrl |= E1000_CTRL_FD | E1000_CTRL_ASDE | E1000_CTRL_SLU;
    mmio_write32(E1000_REG_CTRL, ctrl);
    mmio_write32(E1000_REG_RCTL,
                 E1000_RCTL_EN | E1000_RCTL_BAM | E1000_RCTL_UPE | E1000_RCTL_MPE |
                 E1000_RCTL_BSIZE_2048 | E1000_RCTL_SECRC);
    mmio_write32(E1000_REG_TCTL,
                 E1000_TCTL_EN | E1000_TCTL_PSP |
                 (0x0FU << E1000_TCTL_CT_SHIFT) | (0x3FU << E1000_TCTL_COLD_SHIFT));
    mmio_write32(E1000_REG_TIPG, 0x00602006U);

    uint64_t wait_start = timer_get_uptime_ms();
    bool link_up = false;
    while ((timer_get_uptime_ms() - wait_start) < 600ULL) {
        if ((mmio_read32(E1000_REG_STATUS) & E1000_STATUS_LU) != 0U) {
            link_up = true;
            break;
        }
        __asm__ volatile("pause");
    }

    g_e1000_dev.name = g_is_e1000e ? "Intel E1000E (82574L)" : "Intel E1000 (82540EM)";
    g_e1000_dev.mtu = NET_MTU_DEFAULT;
    g_e1000_dev.link_up = link_up;
    g_e1000_dev.transmit = e1000_transmit;
    g_e1000_dev.poll_receive = e1000_poll_receive;

    if (!net_device_register(&g_e1000_dev)) {
        mmio_write32(E1000_REG_RCTL, 0U);
        mmio_write32(E1000_REG_TCTL, 0U);
        e1000_free_rings(rx_ring_phys, rx_buf_pages, rx_buf_count, tx_ring_phys, tx_buf_pages, tx_buf_count);
        driver_registry_record("Intel E1000/E1000E NIC", "Network", DRIVER_STATUS_INIT_FAILED, "Registry Full");
        return DRIVER_STATUS_INIT_FAILED;
    }

    serial_write_string("[DOS NET] Initialized ");
    serial_write_string(g_e1000_dev.name);
    serial_write_string(" MAC=");
    static const char HEX[] = "0123456789abcdef";
    for (size_t i = 0U; i < NET_MAC_ADDR_LEN; i++) {
        serial_write_char(HEX[(g_e1000_dev.mac_addr[i] >> 4U) & 0x0FU]);
        serial_write_char(HEX[g_e1000_dev.mac_addr[i] & 0x0FU]);
        if (i + 1U < NET_MAC_ADDR_LEN) {
            serial_write_char(':');
        }
    }
    serial_write_line(link_up ? " Link=UP" : " Link=DOWN");

    driver_registry_record("Intel E1000/E1000E NIC",
                           "Network",
                           DRIVER_STATUS_OK,
                           g_is_e1000e ? "82574L MMIO DMA Active" : "82540EM MMIO DMA Active");
    return DRIVER_STATUS_OK;
}
