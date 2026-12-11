#include "AhciStorage.h"
#include "BlockDevice.h"
#include "FreestandingRuntime.h"
#include "Pci.h"
#include "PhysicalMemoryManager.h"
#include "Serial.h"
#include "Spinlock.h"
#include "VirtualMemoryManager.h"

static Spinlock g_ahci_lock = SPINLOCK_INIT;

#include <stddef.h>
#include <stdint.h>

#define AHCI_MMIO_VIRTUAL_BASE 0xFFFFD00000000000ULL
#define AHCI_MMIO_PAGE_COUNT   2ULL

#define PCI_CLASS_MASS_STORAGE 0x01U
#define PCI_SUBCLASS_SATA      0x06U
#define PCI_PROGIF_AHCI        0x01U

#define HBA_GHC_AE             (1U << 31U)
#define HBA_PORT_DET_PRESENT   0x03U
#define HBA_PORT_IPM_ACTIVE    0x01U
#define SATA_SIG_ATA           0x00000101U

#define HBA_PxCMD_ST           (1U << 0U)
#define HBA_PxCMD_FRE          (1U << 4U)
#define HBA_PxCMD_FR           (1U << 14U)
#define HBA_PxCMD_CR           (1U << 15U)
#define HBA_PxIS_TFES          (1U << 30U)

#define ATA_DEV_DRQ            0x08U
#define ATA_DEV_BUSY           0x80U
#define ATA_CMD_READ_DMA_EXT   0x25U
#define ATA_CMD_WRITE_DMA_EXT  0x35U
#define ATA_CMD_IDENTIFY       0xECU

#define FIS_TYPE_REG_H2D       0x27U
#define AHCI_SPIN_LIMIT        10000000U
#define AHCI_DMA_SECTORS_MAX   (PAGE_SIZE / BLOCK_SECTOR_SIZE)

typedef volatile struct __attribute__((packed)) HbaPort {
    uint32_t clb;
    uint32_t clbu;
    uint32_t fb;
    uint32_t fbu;
    uint32_t is;
    uint32_t ie;
    uint32_t cmd;
    uint32_t reserved0;
    uint32_t tfd;
    uint32_t sig;
    uint32_t ssts;
    uint32_t sctl;
    uint32_t serr;
    uint32_t sact;
    uint32_t ci;
    uint32_t sntf;
    uint32_t fbs;
    uint32_t reserved1[11];
    uint32_t vendor[4];
} HbaPort;

typedef volatile struct __attribute__((packed)) HbaMemory {
    uint32_t cap;
    uint32_t ghc;
    uint32_t is;
    uint32_t pi;
    uint32_t vs;
    uint32_t ccc_ctl;
    uint32_t ccc_pts;
    uint32_t em_loc;
    uint32_t em_ctl;
    uint32_t cap2;
    uint32_t bohc;
    uint8_t reserved[0xA0U - 0x2CU];
    uint8_t vendor[0x100U - 0xA0U];
    HbaPort ports[32];
} HbaMemory;

typedef struct __attribute__((packed)) HbaCommandHeader {
    uint8_t cfl : 5;
    uint8_t a : 1;
    uint8_t w : 1;
    uint8_t p : 1;
    uint8_t r : 1;
    uint8_t b : 1;
    uint8_t c : 1;
    uint8_t reserved0 : 1;
    uint8_t pmp : 4;
    uint16_t prdtl;
    volatile uint32_t prdbc;
    uint32_t ctba;
    uint32_t ctbau;
    uint32_t reserved1[4];
} HbaCommandHeader;

typedef struct __attribute__((packed)) HbaPrdtEntry {
    uint32_t dba;
    uint32_t dbau;
    uint32_t reserved0;
    uint32_t dbc;
} HbaPrdtEntry;

typedef struct __attribute__((packed)) HbaCommandTable {
    uint8_t cfis[64];
    uint8_t acmd[16];
    uint8_t reserved[48];
    HbaPrdtEntry prdt_entry[1];
} HbaCommandTable;

typedef struct __attribute__((packed)) FisRegH2D {
    uint8_t fis_type;
    uint8_t pmport : 4;
    uint8_t reserved0 : 3;
    uint8_t c : 1;
    uint8_t command;
    uint8_t featurel;
    uint8_t lba0;
    uint8_t lba1;
    uint8_t lba2;
    uint8_t device;
    uint8_t lba3;
    uint8_t lba4;
    uint8_t lba5;
    uint8_t featureh;
    uint8_t countl;
    uint8_t counth;
    uint8_t icc;
    uint8_t control;
    uint8_t reserved1[4];
} FisRegH2D;

_Static_assert(sizeof(HbaPort) == 0x80U, "HbaPort Must Be 128 Bytes");
_Static_assert(sizeof(HbaCommandHeader) == 32U, "HbaCommandHeader Must Be 32 Bytes");
_Static_assert(sizeof(HbaPrdtEntry) == 16U, "HbaPrdtEntry Must Be 16 Bytes");
_Static_assert(sizeof(FisRegH2D) == 20U, "FisRegH2D Must Be 20 Bytes");

typedef struct AhciPortContext {
    HbaPort *port;
    uint8_t port_index;
    uint64_t clb_fb_phys;
    uint64_t cmd_table_phys;
    uint64_t dma_bounce_phys;
    uint8_t *clb_virt;
    uint8_t *cmd_table_virt;
    uint8_t *dma_bounce_virt;
} AhciPortContext;

static AhciPortContext g_primary_port;
static uint64_t g_hhdm_offset = 0ULL;

static uint64_t hhdm_virtual_from_phys(uint64_t phys) {
    return g_hhdm_offset + phys;
}

static bool stop_port_command_engine(HbaPort *port) {
    port->cmd &= ~HBA_PxCMD_ST;
    port->cmd &= ~HBA_PxCMD_FRE;

    for (uint32_t spin = 0U; spin < AHCI_SPIN_LIMIT; spin++) {
        if ((port->cmd & (HBA_PxCMD_FR | HBA_PxCMD_CR)) == 0U) {
            return true;
        }
    }
    return false;
}

static bool start_port_command_engine(HbaPort *port) {
    for (uint32_t spin = 0U; spin < AHCI_SPIN_LIMIT; spin++) {
        if ((port->cmd & HBA_PxCMD_CR) == 0U) {
            port->cmd |= HBA_PxCMD_FRE;
            port->cmd |= HBA_PxCMD_ST;
            return true;
        }
    }
    return false;
}

static DriverStatus ahci_issue_dma_command(AhciPortContext *ctx,
                                           uint8_t ata_cmd,
                                           uint64_t lba,
                                           uint16_t sector_count,
                                           bool is_write,
                                           uint32_t byte_count) {
    HbaPort *port = ctx->port;

    for (uint32_t spin = 0U; spin < AHCI_SPIN_LIMIT; spin++) {
        if ((port->tfd & (ATA_DEV_BUSY | ATA_DEV_DRQ)) == 0U) {
            break;
        }
        if (spin + 1U == AHCI_SPIN_LIMIT) {
            return DRIVER_STATUS_TIMEOUT;
        }
    }

    port->is = 0xFFFFFFFFU;

    HbaCommandHeader *cmd_hdr = (HbaCommandHeader *)(void *)ctx->clb_virt;
    memzero(cmd_hdr, sizeof(*cmd_hdr));
    cmd_hdr->cfl = (uint8_t)(sizeof(FisRegH2D) / sizeof(uint32_t));
    cmd_hdr->w = is_write ? 1U : 0U;
    cmd_hdr->prdtl = 1U;
    cmd_hdr->prdbc = 0U;
    cmd_hdr->ctba = (uint32_t)(ctx->cmd_table_phys & 0xFFFFFFFFULL);
    cmd_hdr->ctbau = (uint32_t)(ctx->cmd_table_phys >> 32U);

    HbaCommandTable *cmd_table = (HbaCommandTable *)(void *)ctx->cmd_table_virt;
    memzero(cmd_table, sizeof(*cmd_table));
    cmd_table->prdt_entry[0].dba = (uint32_t)(ctx->dma_bounce_phys & 0xFFFFFFFFULL);
    cmd_table->prdt_entry[0].dbau = (uint32_t)(ctx->dma_bounce_phys >> 32U);
    cmd_table->prdt_entry[0].dbc = byte_count - 1U;

    FisRegH2D *fis = (FisRegH2D *)(void *)cmd_table->cfis;
    fis->fis_type = FIS_TYPE_REG_H2D;
    fis->c = 1U;
    fis->command = ata_cmd;
    fis->device = (ata_cmd == ATA_CMD_IDENTIFY) ? 0x00U : (1U << 6U);

    fis->lba0 = (uint8_t)(lba & 0xFFULL);
    fis->lba1 = (uint8_t)((lba >> 8U) & 0xFFULL);
    fis->lba2 = (uint8_t)((lba >> 16U) & 0xFFULL);
    fis->lba3 = (uint8_t)((lba >> 24U) & 0xFFULL);
    fis->lba4 = (uint8_t)((lba >> 32U) & 0xFFULL);
    fis->lba5 = (uint8_t)((lba >> 40U) & 0xFFULL);
    fis->countl = (uint8_t)(sector_count & 0xFFU);
    fis->counth = (uint8_t)((sector_count >> 8U) & 0xFFU);

    port->ci = 1U;

    for (uint32_t spin = 0U; spin < AHCI_SPIN_LIMIT; spin++) {
        if ((port->is & HBA_PxIS_TFES) != 0U) {
            return DRIVER_STATUS_IO_ERROR;
        }
        if ((port->ci & 1U) == 0U) {
            return DRIVER_STATUS_OK;
        }
    }

    return DRIVER_STATUS_TIMEOUT;
}

static DriverStatus ahci_block_read(const BlockDevice *device,
                                    uint64_t lba,
                                    uint32_t sector_count,
                                    void *buffer) {
    AhciPortContext *ctx = (AhciPortContext *)device->driver_context;
    uint8_t *dst = (uint8_t *)buffer;
    uint32_t remaining = sector_count;
    uint64_t current_lba = lba;

    uint64_t saved_rflags = spinlock_acquire_irqsave(&g_ahci_lock);
    while (remaining > 0U) {
        uint32_t chunk = (remaining > (uint32_t)AHCI_DMA_SECTORS_MAX)
            ? (uint32_t)AHCI_DMA_SECTORS_MAX
            : remaining;
        uint32_t bytes = chunk * BLOCK_SECTOR_SIZE;

        DriverStatus status = ahci_issue_dma_command(ctx,
                                                     ATA_CMD_READ_DMA_EXT,
                                                     current_lba,
                                                     (uint16_t)chunk,
                                                     false,
                                                     bytes);
        if (status != DRIVER_STATUS_OK) {
            spinlock_release_irqrestore(&g_ahci_lock, saved_rflags);
            return status;
        }

        memcpy(dst, ctx->dma_bounce_virt, bytes);
        dst += bytes;
        current_lba += chunk;
        remaining -= chunk;
    }
    spinlock_release_irqrestore(&g_ahci_lock, saved_rflags);

    return DRIVER_STATUS_OK;
}

static DriverStatus ahci_block_write(const BlockDevice *device,
                                     uint64_t lba,
                                     uint32_t sector_count,
                                     const void *buffer) {
    AhciPortContext *ctx = (AhciPortContext *)device->driver_context;
    const uint8_t *src = (const uint8_t *)buffer;
    uint32_t remaining = sector_count;
    uint64_t current_lba = lba;

    uint64_t saved_rflags = spinlock_acquire_irqsave(&g_ahci_lock);
    while (remaining > 0U) {
        uint32_t chunk = (remaining > (uint32_t)AHCI_DMA_SECTORS_MAX)
            ? (uint32_t)AHCI_DMA_SECTORS_MAX
            : remaining;
        uint32_t bytes = chunk * BLOCK_SECTOR_SIZE;

        memcpy(ctx->dma_bounce_virt, src, bytes);

        DriverStatus status = ahci_issue_dma_command(ctx,
                                                     ATA_CMD_WRITE_DMA_EXT,
                                                     current_lba,
                                                     (uint16_t)chunk,
                                                     true,
                                                     bytes);
        if (status != DRIVER_STATUS_OK) {
            spinlock_release_irqrestore(&g_ahci_lock, saved_rflags);
            return status;
        }

        src += bytes;
        current_lba += chunk;
        remaining -= chunk;
    }
    spinlock_release_irqrestore(&g_ahci_lock, saved_rflags);

    return DRIVER_STATUS_OK;
}

static void extract_ata_model(const uint16_t *identify_words, char *out_model, size_t capacity) {
    char raw[41];
    for (size_t w = 0U; w < 20U; w++) {
        uint16_t word = identify_words[27U + w];
        raw[(w * 2U) + 0U] = (char)((word >> 8U) & 0xFFU);
        raw[(w * 2U) + 1U] = (char)(word & 0xFFU);
    }
    raw[40] = '\0';

    size_t len = 40U;
    while (len > 0U && (raw[len - 1U] == ' ' || raw[len - 1U] == '\0')) {
        raw[len - 1U] = '\0';
        len--;
    }

    (void)cstr_copy_bounded(out_model, raw, capacity);
}

DriverStatus ahci_driver_init(void) {
    memzero(&g_primary_port, sizeof(g_primary_port));

    const PciDeviceInfo *ahci_dev =
        pci_find_device_by_class(PCI_CLASS_MASS_STORAGE, PCI_SUBCLASS_SATA, (int16_t)PCI_PROGIF_AHCI);
    if (ahci_dev == NULL) {
        driver_registry_record("AHCI SATA", "Block", DRIVER_STATUS_NOT_PRESENT, "No PCI AHCI Controller Found");
        return DRIVER_STATUS_NOT_PRESENT;
    }

    uint32_t bar5 = ahci_dev->bar[5];
    uint64_t abar_phys = (uint64_t)(bar5 & 0xFFFFFFF0U);
    if (abar_phys == 0ULL) {
        driver_registry_record("AHCI SATA", "Block", DRIVER_STATUS_INIT_FAILED, "BAR5 Base Address Unassigned");
        return DRIVER_STATUS_INIT_FAILED;
    }

    /* Enable PCI Bus Master And Memory Space Bits Before Touching MMIO Registers. */
    uint16_t cmd_reg = pci_config_read_u16(ahci_dev->bus, ahci_dev->slot, ahci_dev->function, 0x04U);
    pci_config_write_u16(ahci_dev->bus, ahci_dev->slot, ahci_dev->function, 0x04U, (uint16_t)(cmd_reg | 0x06U));

    AddressSpace *kernel_space = (AddressSpace *)(uintptr_t)vmm_get_kernel_address_space();
    uint64_t abar_page_base = abar_phys & ~(PAGE_SIZE - 1ULL);
    uint64_t abar_page_offset = abar_phys & (PAGE_SIZE - 1ULL);
    if (abar_page_offset + sizeof(HbaMemory) > (AHCI_MMIO_PAGE_COUNT * PAGE_SIZE)) {
        driver_registry_record("AHCI SATA", "Block", DRIVER_STATUS_INIT_FAILED, "AHCI MMIO Span Exceeds Map");
        return DRIVER_STATUS_INIT_FAILED;
    }

    for (uint64_t p = 0ULL; p < AHCI_MMIO_PAGE_COUNT; p++) {
        uint64_t vaddr = AHCI_MMIO_VIRTUAL_BASE + (p * PAGE_SIZE);
        uint64_t dummy_phys = 0ULL;
        if (!vmm_translate(kernel_space, vaddr, &dummy_phys, NULL)) {
            if (!vmm_map_page(kernel_space,
                              vaddr,
                              abar_page_base + (p * PAGE_SIZE),
                              VMM_FLAG_WRITABLE | VMM_FLAG_NO_EXECUTE | VMM_FLAG_NO_CACHE)) {
                for (uint64_t rollback = 0ULL; rollback < p; rollback++) {
                    (void)vmm_unmap_page(kernel_space, AHCI_MMIO_VIRTUAL_BASE + (rollback * PAGE_SIZE), NULL);
                }
                driver_registry_record("AHCI SATA", "Block", DRIVER_STATUS_INIT_FAILED, "MMIO Mapping Failed");
                return DRIVER_STATUS_INIT_FAILED;
            }
        }
    }

    HbaMemory *abar = (HbaMemory *)(uintptr_t)(AHCI_MMIO_VIRTUAL_BASE + abar_page_offset);
    abar->ghc |= HBA_GHC_AE;

    uint32_t pi = abar->pi;
    HbaPort *target_port = NULL;
    uint8_t target_port_idx = 0U;

    for (uint8_t idx = 0U; idx < 32U; idx++) {
        if ((pi & (1U << idx)) == 0U) {
            continue;
        }
        HbaPort *port = &abar->ports[idx];
        uint32_t ssts = port->ssts;
        uint8_t det = (uint8_t)(ssts & 0x0FU);
        uint8_t ipm = (uint8_t)((ssts >> 8U) & 0x0FU);
        if (det == HBA_PORT_DET_PRESENT && ipm == HBA_PORT_IPM_ACTIVE && port->sig == SATA_SIG_ATA) {
            target_port = port;
            target_port_idx = idx;
            break;
        }
    }

    if (target_port == NULL) {
        driver_registry_record("AHCI SATA", "Block", DRIVER_STATUS_NOT_PRESENT, "No SATA ATA Disk Attached");
        return DRIVER_STATUS_NOT_PRESENT;
    }

    if (!stop_port_command_engine(target_port)) {
        driver_registry_record("AHCI SATA", "Block", DRIVER_STATUS_TIMEOUT, "Port Stop Timeout");
        return DRIVER_STATUS_TIMEOUT;
    }

    uint64_t clb_fb_phys = pmm_allocate_frame();
    uint64_t cmd_table_phys = pmm_allocate_frame();
    uint64_t dma_bounce_phys = pmm_allocate_frame();
    if (clb_fb_phys == 0ULL || cmd_table_phys == 0ULL || dma_bounce_phys == 0ULL) {
        if (clb_fb_phys != 0ULL) {
            (void)pmm_free_frame(clb_fb_phys);
        }
        if (cmd_table_phys != 0ULL) {
            (void)pmm_free_frame(cmd_table_phys);
        }
        if (dma_bounce_phys != 0ULL) {
            (void)pmm_free_frame(dma_bounce_phys);
        }
        driver_registry_record("AHCI SATA", "Block", DRIVER_STATUS_INIT_FAILED, "DMA Frame Allocation Failed");
        return DRIVER_STATUS_INIT_FAILED;
    }

    g_hhdm_offset = vmm_get_hhdm_offset();

    g_primary_port.port = target_port;
    g_primary_port.port_index = target_port_idx;
    g_primary_port.clb_fb_phys = clb_fb_phys;
    g_primary_port.cmd_table_phys = cmd_table_phys;
    g_primary_port.dma_bounce_phys = dma_bounce_phys;
    g_primary_port.clb_virt = (uint8_t *)(uintptr_t)hhdm_virtual_from_phys(clb_fb_phys);
    g_primary_port.cmd_table_virt = (uint8_t *)(uintptr_t)hhdm_virtual_from_phys(cmd_table_phys);
    g_primary_port.dma_bounce_virt = (uint8_t *)(uintptr_t)hhdm_virtual_from_phys(dma_bounce_phys);

    memzero(g_primary_port.clb_virt, PAGE_SIZE);
    memzero(g_primary_port.cmd_table_virt, PAGE_SIZE);
    memzero(g_primary_port.dma_bounce_virt, PAGE_SIZE);

    uint64_t fb_phys = clb_fb_phys + 1024ULL;
    target_port->clb = (uint32_t)(clb_fb_phys & 0xFFFFFFFFULL);
    target_port->clbu = (uint32_t)(clb_fb_phys >> 32U);
    target_port->fb = (uint32_t)(fb_phys & 0xFFFFFFFFULL);
    target_port->fbu = (uint32_t)(fb_phys >> 32U);
    target_port->serr = 0xFFFFFFFFU;
    target_port->is = 0xFFFFFFFFU;

    if (!start_port_command_engine(target_port)) {
        (void)pmm_free_frame(clb_fb_phys);
        (void)pmm_free_frame(cmd_table_phys);
        (void)pmm_free_frame(dma_bounce_phys);
        driver_registry_record("AHCI SATA", "Block", DRIVER_STATUS_TIMEOUT, "Port Start Timeout");
        return DRIVER_STATUS_TIMEOUT;
    }

    DriverStatus id_status =
        ahci_issue_dma_command(&g_primary_port, ATA_CMD_IDENTIFY, 0ULL, 1U, false, BLOCK_SECTOR_SIZE);
    if (id_status != DRIVER_STATUS_OK) {
        (void)stop_port_command_engine(target_port);
        (void)pmm_free_frame(clb_fb_phys);
        (void)pmm_free_frame(cmd_table_phys);
        (void)pmm_free_frame(dma_bounce_phys);
        driver_registry_record("AHCI SATA", "Block", id_status, "ATA IDENTIFY Failed");
        return id_status;
    }

    const uint16_t *ident = (const uint16_t *)(const void *)g_primary_port.dma_bounce_virt;
    uint64_t sectors = 0ULL;
    if ((ident[83] & (1U << 10U)) != 0U) {
        sectors = ((uint64_t)ident[103] << 48U) |
                  ((uint64_t)ident[102] << 32U) |
                  ((uint64_t)ident[101] << 16U) |
                  (uint64_t)ident[100];
    } else {
        sectors = ((uint64_t)ident[61] << 16U) | (uint64_t)ident[60];
    }

    BlockDevice disk;
    memzero(&disk, sizeof(disk));
    (void)cstr_copy_bounded(disk.name, "ahci0", BLOCK_DEVICE_NAME_LEN);
    extract_ata_model(ident, disk.model, BLOCK_DEVICE_MODEL_LEN);
    disk.sector_size = BLOCK_SECTOR_SIZE;
    disk.sector_count = sectors;
    disk.driver_context = &g_primary_port;
    disk.read_sectors = ahci_block_read;
    disk.write_sectors = ahci_block_write;

    if (!block_device_register(&disk)) {
        (void)stop_port_command_engine(target_port);
        (void)pmm_free_frame(clb_fb_phys);
        (void)pmm_free_frame(cmd_table_phys);
        (void)pmm_free_frame(dma_bounce_phys);
        driver_registry_record("AHCI SATA", "Block", DRIVER_STATUS_INIT_FAILED, "Block Registry Full Or Invalid Disk");
        return DRIVER_STATUS_INIT_FAILED;
    }

    serial_write_string("[DOS AHCI] Port=");
    serial_write_dec_u64((uint64_t)target_port_idx);
    serial_write_string(" Model=\"");
    serial_write_string(disk.model);
    serial_write_string("\" Sectors=");
    serial_write_dec_u64(disk.sector_count);
    serial_write_string(" (");
    serial_write_dec_u64((disk.sector_count * BLOCK_SECTOR_SIZE) / (1024ULL * 1024ULL));
    serial_write_line(" MiB)");

    driver_registry_record("AHCI SATA", "Block", DRIVER_STATUS_OK, "QEMU Q35 SATA DMA Ready");
    return DRIVER_STATUS_OK;
}
