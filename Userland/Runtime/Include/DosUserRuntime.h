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

#define DOS_USER_NAME_MAX       56U
#define DOS_USER_NODE_FILE      1U
#define DOS_USER_NODE_DIR       2U

#define DOS_SOCK_DGRAM          1U
#define DOS_SOCK_STREAM         2U

#define DOS_INPUT_NONE          0U
#define DOS_INPUT_KEY           1U
#define DOS_INPUT_MOUSE_MOVE    2U
#define DOS_INPUT_MOUSE_BUTTON  3U
#define DOS_PROCESS_OUTPUT_MAX  512U

#define DOS_IPV4(a, b, c, d) \
    ((((uint32_t)(a) & 0xFFU) << 24U) | \
     (((uint32_t)(b) & 0xFFU) << 16U) | \
     (((uint32_t)(c) & 0xFFU) << 8U)  | \
     ((uint32_t)(d) & 0xFFU))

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

typedef struct DosInputEvent {
    uint32_t type;
    int32_t dx;
    int32_t dy;
    int32_t x;
    int32_t y;
    uint8_t ascii;
    uint8_t scancode;
    uint8_t pressed;
    uint8_t buttons;
} DosInputEvent;

extern int64_t user_syscall0(uint64_t num);
extern int64_t user_syscall1(uint64_t num, uint64_t arg0);
extern int64_t user_syscall2(uint64_t num, uint64_t arg0, uint64_t arg1);
extern int64_t user_syscall3(uint64_t num, uint64_t arg0, uint64_t arg1, uint64_t arg2);
extern int64_t user_syscall4(uint64_t num, uint64_t arg0, uint64_t arg1, uint64_t arg2, uint64_t arg3);

int64_t dos_abi_version(void);
int64_t dos_getpid(void);
int64_t dos_write(uint64_t fd, const void *buf, size_t len);
int64_t dos_read(uint64_t fd, void *buf, size_t len);
__attribute__((noreturn))
void dos_exit(int64_t status);
int64_t dos_meminfo(DosMemInfo *out_info);
__attribute__((noreturn))
void dos_reboot(void);
__attribute__((noreturn))
void dos_poweroff(void);
int64_t dos_exec(const char *elf_path, DosProcessStatus *out_status);
int64_t dos_fs_list(const char *dir_path, DosDirEntry *entries, size_t max_entries);
int64_t dos_fs_read(const char *file_path, void *buf, size_t max_bytes);
int64_t dos_fs_write(const char *file_path, const void *buf, size_t len);
int64_t dos_fs_mkdir(const char *dir_path);
int64_t dos_fs_remove(const char *path);

int64_t dos_net_info(DosNetInfo *out_info);
int64_t dos_net_socket(uint32_t socket_type);
int64_t dos_net_connect(int64_t sock_fd, const DosNetEndpoint *endpoint);
int64_t dos_net_send(int64_t sock_fd, const void *buf, size_t len, const DosNetEndpoint *opt_dest);
int64_t dos_net_recv(int64_t sock_fd, void *buf, size_t max_len, DosNetEndpoint *opt_src);
int64_t dos_net_close(int64_t sock_fd);
int64_t dos_net_resolve(const char *hostname, uint32_t *out_ipv4);
int64_t dos_net_ping(uint32_t target_ipv4, uint32_t *out_rtt_ms);
int64_t dos_net_set_dns(uint32_t dns_ipv4, uint16_t dns_port);
int64_t dos_rtc_time(DosRtcTime *out_time);
int64_t dos_gfx_info(DosFramebufferInfo *out_info);
int64_t dos_gfx_map(DosFramebufferInfo *out_info);
int64_t dos_input_poll(DosInputEvent *out_event, uint64_t timeout_ms);

void *user_memset(void *dest, int value, size_t count);
void *user_memcpy(void *dest, const void *src, size_t count);
void user_memzero(void *dest, size_t count);
int user_memcmp(const void *left, const void *right, size_t count);
size_t user_strlen(const char *text);
int user_strcmp(const char *left, const char *right);
int user_strncmp(const char *left, const char *right, size_t max_chars);
bool user_strcpy_bounded(char *dest, const char *src, size_t cap);
bool user_parse_ipv4(const char *text, uint32_t *out_ipv4);

void user_putc(char ch);
int64_t user_print(const char *text);
void user_println(const char *text);
void user_print_dec(uint64_t value);
void user_print_signed(int64_t value);
void user_print_hex(uint64_t value);
void user_print_ipv4(uint32_t ipv4);
size_t user_readline(char *buffer, size_t capacity);

#endif
