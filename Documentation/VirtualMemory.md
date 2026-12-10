# DOS V1 Virtual Memory And 4-Level Paging

## Active Paging Mode (`x86_64`)

**DOS V1** Operates In 64-Bit Long Mode With 4-Level Hardware Paging Active (`CR0.PG = 1`, `CR4.PAE = 1`, `CR4.LA57 = 0`, `IA32_EFER.LME = 1`, `IA32_EFER.LMA = 1`). When Supported By CPUID (`NX`), `IA32_EFER.NXE` (Bit `11`) Is Enabled During `vmm_initialize()` So Non-Executable (`NX`, Bit `63`) Page Permissions Function Without Triggering Reserved-Bit Faults.

## Canonical Virtual Addresses

With 4-Level Paging, Hardware Translates 48-Bit Virtual Addresses (`Bits 0..47`), And Bits `48..63` Must Equal Bit `47`:

- **Lower Half (User / Process Space):** `0x0000000000000000` To `0x00007FFFFFFFFFFF`
- **Non-Canonical Hole (Hardware `#GP` On Access):** `0x0000800000000000` To `0xFFFF7FFFFFFFFFFF`
- **Higher Half (Kernel & HHDM Space):** `0xFFFF800000000000` To `0xFFFFFFFFFFFFFFFF`

## 4-Level Page-Table Structure

Each Virtual Address Splits Into Four `9`-Bit Table Indices (`512` `8`-Byte Entries Per `4 KiB` Table) Plus A `12`-Bit Page Offset:

```text
[63..48 Sign Ext] [47..39 PML4] [38..30 PDPT] [29..21 PD] [20..12 PT] [11..0 Offset]
```

| Entry Bit | Name | Meaning |
|---|---|---|
| `0` | `P` (Present) | Entry Is Valid For Translation |
| `1` | `R/W` (Writable) | `1` Allows Writes, `0` Enforces Read-Only |
| `2` | `U/S` (User) | `1` Allows Ring 3 Access, `0` Restricts To Ring 0 |
| `3` | `PWT` | Page-Level Write-Through |
| `4` | `PCD` | Page-Level Cache Disable |
| `7` | `PS` (Page Size) | `1` Indicates `1 GiB` (PDPT) Or `2 MiB` (PD) Huge Page |
| `63` | `NX` (No-Execute) | `1` Prohibits Instruction Fetch (Requires `IA32_EFER.NXE = 1`) |

## Kernel Address-Space Sharing Policy

All Kernel Code, Kernel Data, Kernel Stack, And The HHDM (`BootInformation.hhdm_offset`) Reside In Higher-Half `PML4` Slots `256..511`. Whenever `vmm_create_address_space()` Creates A New Address Space, It Zeroes Lower-Half Slots `0..255` And Copies Kernel Higher-Half Slots `256..511` From `g_kernel_address_space`, Guaranteeing That Kernel Mappings Remain Valid Across `CR3` Address-Space Switches.

## Page-Fault (`#PF`, Vector `14`) Diagnostics

On Any Invalid Virtual Memory Access, The CPU Loads The Faulting Address Into `CR2` And Pushes A `5`-Bit Error Code:

- `Bit 0 (P)`: `0` = Non-Present Page, `1` = Protection Violation
- `Bit 1 (W/R)`: `0` = Read Access, `1` = Write Access
- `Bit 2 (U/S)`: `0` = Supervisor Mode (Ring 0), `1` = User Mode (Ring 3)
- `Bit 3 (RSVD)`: `1` = Reserved Bit Set In A Page-Table Entry
- `Bit 4 (I/D)`: `1` = Instruction Fetch Violation (`NX`)
