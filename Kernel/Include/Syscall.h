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

#define SYSCALL_OK              0LL
#define SYSCALL_ERR_INVALID_ARG (-1LL)
#define SYSCALL_ERR_FAULT       (-2LL)
#define SYSCALL_ERR_NOSYS       (-3LL)
#define SYSCALL_ERR_NOT_FOUND   (-4LL)
#define SYSCALL_ERR_IO          (-5LL)

#define USER_SPACE_MIN_ADDR     0x0000000000001000ULL
#define USER_SPACE_MAX_ADDR     0x0000800000000000ULL

#define DOS_USER_NAME_MAX       56U
#define DOS_USER_NODE_FILE      1U
#define DOS_USER_NODE_DIR       2U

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
    uint8_t reserved[6];
} DosProcessStatus;

typedef struct DosDirEntry {
    uint64_t inode_id;
    uint32_t node_type;
    uint32_t reserved;
    char name[DOS_USER_NAME_MAX];
} DosDirEntry;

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
