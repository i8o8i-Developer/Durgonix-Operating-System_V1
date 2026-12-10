#ifndef DOS_USER_RUNTIME_H
#define DOS_USER_RUNTIME_H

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

extern int64_t user_syscall0(uint64_t num);
extern int64_t user_syscall1(uint64_t num, uint64_t arg0);
extern int64_t user_syscall2(uint64_t num, uint64_t arg0, uint64_t arg1);
extern int64_t user_syscall3(uint64_t num, uint64_t arg0, uint64_t arg1, uint64_t arg2);

int64_t dos_abi_version(void);
int64_t dos_getpid(void);
int64_t dos_write(uint64_t fd, const void *buf, size_t len);
int64_t dos_read(uint64_t fd, void *buf, size_t len);
__attribute__((noreturn))
void dos_exit(int64_t status);
int64_t dos_meminfo(DosMemInfo *out_info);
__attribute__((noreturn))
void dos_reboot(void);
int64_t dos_exec(const char *elf_path, DosProcessStatus *out_status);
int64_t dos_fs_list(const char *dir_path, DosDirEntry *entries, size_t max_entries);
int64_t dos_fs_read(const char *file_path, void *buf, size_t max_bytes);

void *user_memset(void *dest, int value, size_t count);
void *user_memcpy(void *dest, const void *src, size_t count);
void user_memzero(void *dest, size_t count);
size_t user_strlen(const char *text);
int user_strcmp(const char *left, const char *right);
int user_strncmp(const char *left, const char *right, size_t max_chars);
bool user_strcpy_bounded(char *dest, const char *src, size_t cap);

void user_putc(char ch);
int64_t user_print(const char *text);
void user_println(const char *text);
void user_print_dec(uint64_t value);
void user_print_signed(int64_t value);
void user_print_hex(uint64_t value);
size_t user_readline(char *buffer, size_t capacity);

#endif
