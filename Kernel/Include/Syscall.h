#ifndef DOS_KERNEL_SYSCALL_H
#define DOS_KERNEL_SYSCALL_H

#include "VirtualMemoryManager.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define DOS_SYSCALL_ABI_VERSION 1U

#define SYS_ABI_VERSION 0ULL
#define SYS_GETPID      1ULL
#define SYS_WRITE       2ULL
#define SYS_EXIT        3ULL
#define SYS_READ        4ULL
#define SYS_MEMINFO     5ULL
#define SYS_REBOOT      6ULL
#define SYS_EXEC        7ULL
#define SYS_FS_LIST     8ULL
#define SYS_FS_READ     9ULL
#define SYS_NET_INFO    10ULL
#define SYS_NET_SOCKET  11ULL
#define SYS_NET_CONNECT 12ULL
#define SYS_NET_SEND    13ULL
#define SYS_NET_RECV    14ULL
#define SYS_NET_CLOSE   15ULL
#define SYS_NET_RESOLVE 16ULL
#define SYS_NET_PING    17ULL
#define SYS_NET_SET_DNS 18ULL
#define SYS_RTC_TIME    19ULL
#define SYS_GFX_INFO    20ULL
#define SYS_GFX_MAP     21ULL
#define SYS_INPUT_POLL  22ULL
#define SYS_POWEROFF    23ULL
#define SYS_FS_WRITE    24ULL
#define SYS_FS_MKDIR    25ULL
#define SYS_FS_REMOVE   26ULL

#define SYSCALL_OK              0LL
#define SYSCALL_ERR_INVALID_ARG (-1LL)
#define SYSCALL_ERR_FAULT       (-2LL)
#define SYSCALL_ERR_NOSYS       (-3LL)
#define SYSCALL_ERR_NOT_FOUND   (-4LL)
#define SYSCALL_ERR_IO          (-5LL)
#define SYSCALL_ERR_EXISTS      (-6LL)

#define USER_SPACE_MIN_ADDR     0x0000000000001000ULL
#define USER_SPACE_MAX_ADDR     0x0000800000000000ULL

#define DOS_USER_NAME_MAX       56U
#define DOS_USER_NODE_FILE      1U
#define DOS_USER_NODE_DIR       2U

#define DOS_SOCK_DGRAM          1U
#define DOS_SOCK_STREAM         2U
#define DOS_PROCESS_OUTPUT_MAX  512U

typedef struct DosMemInfo {
    uint64_t total_frames;
    uint64_t free_frames;
    uint64_t allocated_frames;
    uint64_t reserved_frames;
    uint64_t page_size_bytes;
    uint64_t heap_total_bytes;
    uint64_t heap_used_bytes;
    uint64_t heap_free_bytes;
    uint64_t uptime_ticks;
    uint64_t uptime_ms;
} DosMemInfo;

typedef struct DosProcessStatus {
    uint64_t process_id;
    int64_t exit_code;
    uint64_t fault_vector;
    uint8_t launched;
    uint8_t terminated_by_fault;
    uint8_t reserved[2];
    uint32_t output_length;
    char output[DOS_PROCESS_OUTPUT_MAX];
} DosProcessStatus;

typedef struct DosDirEntry {
    uint64_t inode_id;
    uint32_t node_type;
    uint32_t size_bytes;
    char name[DOS_USER_NAME_MAX];
} DosDirEntry;

typedef struct DosNetInfo {
    uint32_t local_ip;
    uint32_t subnet_mask;
    uint32_t gateway_ip;
    uint32_t dns_ip;
    uint16_t dns_port;
    uint8_t link_up;
    uint8_t mac[6];
    uint8_t reserved[3];
    uint64_t tx_packets;
    uint64_t rx_packets;
} DosNetInfo;

typedef struct DosNetEndpoint {
    uint32_t ipv4;
    uint16_t port;
    uint16_t reserved;
} DosNetEndpoint;

typedef struct DosRtcTime {
    uint16_t year;
    uint8_t month;
    uint8_t day;
    uint8_t hour;
    uint8_t minute;
    uint8_t second;
    uint8_t reserved;
} DosRtcTime;

typedef struct DosFramebufferInfo {
    uint64_t mapped_address;
    uint64_t width;
    uint64_t height;
    uint64_t pitch;
    uint64_t size_bytes;
    uint16_t bpp;
    uint8_t red_shift;
    uint8_t green_shift;
    uint8_t blue_shift;
    uint8_t available;
    uint8_t reserved[2];
} DosFramebufferInfo;

/* Must Match Exact Register Push Order In UserEntry.asm (syscall_entry). */
typedef struct SyscallFrame {
    uint64_t rax;
    uint64_t rbx;
    uint64_t rcx;
    uint64_t rdx;
    uint64_t rsi;
    uint64_t rdi;
    uint64_t rbp;
    uint64_t r8;
    uint64_t r9;
    uint64_t r10;
    uint64_t r11;
    uint64_t r12;
    uint64_t r13;
    uint64_t r14;
    uint64_t r15;
    uint64_t user_rip;
    uint64_t user_rflags;
    uint64_t user_rsp;
} SyscallFrame;

void syscall_initialize(void);
void syscall_dispatch(SyscallFrame *frame);
bool syscall_validate_user_buffer(const AddressSpace *space,
                                  uint64_t user_ptr,
                                  uint64_t byte_length,
                                  bool require_writable);

#endif
