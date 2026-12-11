#include "DosUserRuntime.h"

int64_t dos_abi_version(void) {
    return user_syscall0(SYS_ABI_VERSION);
}

int64_t dos_getpid(void) {
    return user_syscall0(SYS_GETPID);
}

int64_t dos_write(uint64_t fd, const void *buf, size_t len) {
    return user_syscall3(SYS_WRITE, fd, (uint64_t)(uintptr_t)buf, (uint64_t)len);
}

int64_t dos_read(uint64_t fd, void *buf, size_t len) {
    return user_syscall3(SYS_READ, fd, (uint64_t)(uintptr_t)buf, (uint64_t)len);
}

__attribute__((noreturn))
void dos_exit(int64_t status) {
    (void)user_syscall1(SYS_EXIT, (uint64_t)status);
    for (;;) {
        __asm__ volatile("pause");
    }
}

int64_t dos_meminfo(DosMemInfo *out_info) {
    return user_syscall1(SYS_MEMINFO, (uint64_t)(uintptr_t)out_info);
}

__attribute__((noreturn))
void dos_reboot(void) {
    (void)user_syscall0(SYS_REBOOT);
    for (;;) {
        __asm__ volatile("pause");
    }
}

__attribute__((noreturn))
void dos_poweroff(void) {
    (void)user_syscall0(SYS_POWEROFF);
    for (;;) {
        __asm__ volatile("pause");
    }
}

int64_t dos_exec(const char *elf_path, DosProcessStatus *out_status) {
    return user_syscall2(SYS_EXEC,
                         (uint64_t)(uintptr_t)elf_path,
                         (uint64_t)(uintptr_t)out_status);
}

int64_t dos_fs_list(const char *dir_path, DosDirEntry *entries, size_t max_entries) {
    return user_syscall3(SYS_FS_LIST,
                         (uint64_t)(uintptr_t)dir_path,
                         (uint64_t)(uintptr_t)entries,
                         (uint64_t)max_entries);
}

int64_t dos_fs_read(const char *file_path, void *buf, size_t max_bytes) {
    return user_syscall3(SYS_FS_READ,
                         (uint64_t)(uintptr_t)file_path,
                         (uint64_t)(uintptr_t)buf,
                         (uint64_t)max_bytes);
}

int64_t dos_fs_write(const char *file_path, const void *buf, size_t len) {
    return user_syscall3(SYS_FS_WRITE,
                         (uint64_t)(uintptr_t)file_path,
                         (uint64_t)(uintptr_t)buf,
                         (uint64_t)len);
}

int64_t dos_fs_mkdir(const char *dir_path) {
    return user_syscall1(SYS_FS_MKDIR, (uint64_t)(uintptr_t)dir_path);
}

int64_t dos_fs_remove(const char *path) {
    return user_syscall1(SYS_FS_REMOVE, (uint64_t)(uintptr_t)path);
}

int64_t dos_net_info(DosNetInfo *out_info) {
    return user_syscall1(SYS_NET_INFO, (uint64_t)(uintptr_t)out_info);
}

int64_t dos_net_socket(uint32_t socket_type) {
    return user_syscall1(SYS_NET_SOCKET, (uint64_t)socket_type);
}

int64_t dos_net_connect(int64_t sock_fd, const DosNetEndpoint *endpoint) {
    return user_syscall2(SYS_NET_CONNECT, (uint64_t)sock_fd, (uint64_t)(uintptr_t)endpoint);
}

int64_t dos_net_send(int64_t sock_fd, const void *buf, size_t len, const DosNetEndpoint *opt_dest) {
    return user_syscall4(SYS_NET_SEND,
                         (uint64_t)sock_fd,
                         (uint64_t)(uintptr_t)buf,
                         (uint64_t)len,
                         (uint64_t)(uintptr_t)opt_dest);
}

int64_t dos_net_recv(int64_t sock_fd, void *buf, size_t max_len, DosNetEndpoint *opt_src) {
    return user_syscall4(SYS_NET_RECV,
                         (uint64_t)sock_fd,
                         (uint64_t)(uintptr_t)buf,
                         (uint64_t)max_len,
                         (uint64_t)(uintptr_t)opt_src);
}

int64_t dos_net_close(int64_t sock_fd) {
    return user_syscall1(SYS_NET_CLOSE, (uint64_t)sock_fd);
}

int64_t dos_net_resolve(const char *hostname, uint32_t *out_ipv4) {
    return user_syscall2(SYS_NET_RESOLVE,
                         (uint64_t)(uintptr_t)hostname,
                         (uint64_t)(uintptr_t)out_ipv4);
}

int64_t dos_net_ping(uint32_t target_ipv4, uint32_t *out_rtt_ms) {
    return user_syscall2(SYS_NET_PING,
                         (uint64_t)target_ipv4,
                         (uint64_t)(uintptr_t)out_rtt_ms);
}

int64_t dos_net_set_dns(uint32_t dns_ipv4, uint16_t dns_port) {
    return user_syscall2(SYS_NET_SET_DNS, (uint64_t)dns_ipv4, (uint64_t)dns_port);
}

int64_t dos_rtc_time(DosRtcTime *out_time) {
    return user_syscall1(SYS_RTC_TIME, (uint64_t)(uintptr_t)out_time);
}

int64_t dos_gfx_info(DosFramebufferInfo *out_info) {
    return user_syscall1(SYS_GFX_INFO, (uint64_t)(uintptr_t)out_info);
}

int64_t dos_gfx_map(DosFramebufferInfo *out_info) {
    return user_syscall1(SYS_GFX_MAP, (uint64_t)(uintptr_t)out_info);
}

int64_t dos_input_poll(DosInputEvent *out_event, uint64_t timeout_ms) {
    return user_syscall2(SYS_INPUT_POLL, (uint64_t)(uintptr_t)out_event, timeout_ms);
}

void *user_memset(void *dest, int value, size_t count) {
    uint8_t *ptr = (uint8_t *)dest;
    for (size_t i = 0U; i < count; i++) {
        ptr[i] = (uint8_t)value;
    }
    return dest;
}

void *user_memcpy(void *dest, const void *src, size_t count) {
    uint8_t *dst_bytes = (uint8_t *)dest;
    const uint8_t *src_bytes = (const uint8_t *)src;
    for (size_t i = 0U; i < count; i++) {
        dst_bytes[i] = src_bytes[i];
    }
    return dest;
}

void user_memzero(void *dest, size_t count) {
    (void)user_memset(dest, 0, count);
}

int user_memcmp(const void *left, const void *right, size_t count) {
    const uint8_t *a = (const uint8_t *)left;
    const uint8_t *b = (const uint8_t *)right;
    for (size_t i = 0U; i < count; i++) {
        if (a[i] != b[i]) {
            return (int)a[i] - (int)b[i];
        }
    }
    return 0;
}

bool user_parse_ipv4(const char *text, uint32_t *out_ipv4) {
    if (text == NULL || out_ipv4 == NULL || text[0] == '\0') {
        return false;
    }
    uint32_t octets[4] = {0U, 0U, 0U, 0U};
    uint32_t part = 0U;
    uint32_t val = 0U;
    bool have_digit = false;

    for (size_t i = 0U; text[i] != '\0'; i++) {
        char ch = text[i];
        if (ch >= '0' && ch <= '9') {
            val = (val * 10U) + (uint32_t)(ch - '0');
            if (val > 255U) {
                return false;
            }
            have_digit = true;
        } else if (ch == '.') {
            if (!have_digit || part >= 3U) {
                return false;
            }
            octets[part++] = val;
            val = 0U;
            have_digit = false;
        } else {
            return false;
        }
    }

    if (!have_digit || part != 3U) {
        return false;
    }
    octets[3] = val;
    *out_ipv4 = DOS_IPV4(octets[0], octets[1], octets[2], octets[3]);
    return true;
}

size_t user_strlen(const char *text) {
    if (text == NULL) {
        return 0U;
    }
    size_t len = 0U;
    while (text[len] != '\0') {
        len++;
    }
    return len;
}

int user_strcmp(const char *left, const char *right) {
    size_t i = 0U;
    while (left[i] != '\0' && right[i] != '\0') {
        if (left[i] != right[i]) {
            return (int)(uint8_t)left[i] - (int)(uint8_t)right[i];
        }
        i++;
    }
    return (int)(uint8_t)left[i] - (int)(uint8_t)right[i];
}

int user_strncmp(const char *left, const char *right, size_t max_chars) {
    for (size_t i = 0U; i < max_chars; i++) {
        if (left[i] != right[i] || left[i] == '\0') {
            return (int)(uint8_t)left[i] - (int)(uint8_t)right[i];
        }
    }
    return 0;
}

bool user_strcpy_bounded(char *dest, const char *src, size_t cap) {
    if (dest == NULL || src == NULL || cap == 0U) {
        return false;
    }
    size_t i = 0U;
    while (src[i] != '\0' && (i + 1U) < cap) {
        dest[i] = src[i];
        i++;
    }
    dest[i] = '\0';
    return src[i] == '\0';
}

void user_putc(char ch) {
    (void)dos_write(1ULL, &ch, 1U);
}

int64_t user_print(const char *text) {
    if (text == NULL) {
        return 0LL;
    }
    return dos_write(1ULL, text, user_strlen(text));
}

void user_println(const char *text) {
    (void)user_print(text);
    user_putc('\n');
}

void user_print_dec(uint64_t value) {
    char digits[24];
    size_t count = 0U;
    if (value == 0ULL) {
        user_putc('0');
        return;
    }
    while (value > 0ULL) {
        digits[count++] = (char)('0' + (value % 10ULL));
        value /= 10ULL;
    }
    while (count > 0U) {
        user_putc(digits[--count]);
    }
}

void user_print_signed(int64_t value) {
    if (value < 0LL) {
        user_putc('-');
        user_print_dec((uint64_t)(-(value + 1LL)) + 1ULL);
        return;
    }
    user_print_dec((uint64_t)value);
}

void user_print_hex(uint64_t value) {
    static const char HEX[] = "0123456789abcdef";
    (void)user_print("0x");
    for (int shift = 60; shift >= 0; shift -= 4) {
        user_putc(HEX[(value >> (uint32_t)shift) & 0x0FULL]);
    }
}

void user_print_ipv4(uint32_t ipv4) {
    user_print_dec((ipv4 >> 24U) & 0xFFU);
    user_putc('.');
    user_print_dec((ipv4 >> 16U) & 0xFFU);
    user_putc('.');
    user_print_dec((ipv4 >> 8U) & 0xFFU);
    user_putc('.');
    user_print_dec(ipv4 & 0xFFU);
}

size_t user_readline(char *buffer, size_t capacity) {
    if (buffer == NULL || capacity == 0U) {
        return 0U;
    }

    size_t len = 0U;
    for (;;) {
        char chunk[32];
        int64_t got = dos_read(0ULL, chunk, sizeof(chunk));
        if (got <= 0LL) {
            continue;
        }

        for (int64_t i = 0LL; i < got; i++) {
            char ch = chunk[i];
            if (ch == '\n' || ch == '\r') {
                user_putc('\n');
                buffer[len] = '\0';
                return len;
            }
            if (ch == '\b' || (uint8_t)ch == 0x7FU) {
                if (len > 0U) {
                    len--;
                    (void)user_print("\b \b");
                }
                continue;
            }
            if ((uint8_t)ch >= 0x20U && (uint8_t)ch <= 0x7EU) {
                if ((len + 1U) < capacity) {
                    buffer[len++] = ch;
                    user_putc(ch);
                }
            }
        }
    }
}
