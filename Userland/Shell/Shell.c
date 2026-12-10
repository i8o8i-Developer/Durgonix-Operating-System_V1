#include "DosUserRuntime.h"

#define SHELL_LINE_MAX      256U
#define SHELL_DIR_LIST_MAX  16U
#define SHELL_CAT_BUF_MAX   1024U

static const char *skip_whitespace(const char *cursor) {
    while (*cursor == ' ' || *cursor == '\t') {
        cursor++;
    }
    return cursor;
}

static void split_command_and_arg(char *line, const char **out_cmd, const char **out_arg) {
    char *start = (char *)(uintptr_t)skip_whitespace(line);
    size_t len = user_strlen(start);
    while (len > 0U && (start[len - 1U] == ' ' || start[len - 1U] == '\t')) {
        start[--len] = '\0';
    }

    *out_cmd = start;
    *out_arg = "";

    char *scan = start;
    while (*scan != '\0' && *scan != ' ' && *scan != '\t') {
        scan++;
    }
    if (*scan != '\0') {
        *scan = '\0';
        scan++;
        *out_arg = skip_whitespace(scan);
    }
}

static void cmd_help(void) {
    user_println("[DOS SHELL] Built-In Commands:");
    user_println("  help        - Show Supported Shell Commands");
    user_println("  clear       - Clear Terminal Screen");
    user_println("  meminfo     - Display Physical Memory, Heap, And Uptime");
    user_println("  ls [path]   - List DFS V1 Directory Entries");
    user_println("  cat <path>  - Display File Contents From DFS V1");
    user_println("  run <path>  - Execute An ELF64 Binary In Ring 3");
    user_println("  pid         - Show Current Shell Process ID");
    user_println("  echo <text> - Print Text To Console");
    user_println("  reboot      - Reboot System Platform");
    user_println("  exit        - Exit User-Space Shell Cleanly");
}

static void cmd_clear(void) {
    (void)user_print("\x1b[2J\x1b[H");
    user_println("[DOS SHELL] Screen Cleared");
}

static void cmd_meminfo(void) {
    DosMemInfo info;
    user_memzero(&info, sizeof(info));
    if (dos_meminfo(&info) != SYSCALL_OK) {
        user_println("[DOS SHELL] Error: Unable To Query Memory Information");
        return;
    }

    uint64_t total_kib = (info.total_frames * info.page_size_bytes) / 1024ULL;
    uint64_t free_kib = (info.free_frames * info.page_size_bytes) / 1024ULL;

    (void)user_print("[DOS SHELL] Memory Info: TotalFrames=");
    user_print_dec(info.total_frames);
    (void)user_print(" (");
    user_print_dec(total_kib / 1024ULL);
    (void)user_print(" MiB) FreeFrames=");
    user_print_dec(info.free_frames);
    (void)user_print(" (");
    user_print_dec(free_kib / 1024ULL);
    (void)user_print(" MiB) AllocatedFrames=");
    user_print_dec(info.allocated_frames);
    (void)user_print(" ReservedFrames=");
    user_print_dec(info.reserved_frames);
    user_putc('\n');

    (void)user_print("[DOS SHELL] Kernel Heap: MappedBytes=");
    user_print_dec(info.heap_total_bytes);
    (void)user_print(" UsedBytes=");
    user_print_dec(info.heap_used_bytes);
    (void)user_print(" FreeBytes=");
    user_print_dec(info.heap_free_bytes);
    (void)user_print(" UptimeTicks=");
    user_print_dec(info.uptime_ticks);
    user_putc('\n');
}

static void cmd_ls(const char *arg) {
    const char *path = (arg[0] != '\0') ? arg : "/";
    DosDirEntry entries[SHELL_DIR_LIST_MAX];
    user_memzero(entries, sizeof(entries));

    int64_t count = dos_fs_list(path, entries, SHELL_DIR_LIST_MAX);
    if (count < 0LL) {
        (void)user_print("[DOS SHELL] Error Listing Directory: ");
        user_println(path);
        return;
    }

    (void)user_print("[DOS SHELL] Directory ");
    (void)user_print(path);
    (void)user_print(" (");
    user_print_dec((uint64_t)count);
    user_println(" Entries):");

    for (int64_t i = 0LL; i < count; i++) {
        (void)user_print(entries[i].node_type == DOS_USER_NODE_DIR ? "  [DIR]  " : "  [FILE] ");
        user_println(entries[i].name);
    }
}

static void cmd_cat(const char *arg) {
    if (arg[0] == '\0') {
        user_println("[DOS SHELL] Usage: cat <path>");
        return;
    }

    char buf[SHELL_CAT_BUF_MAX + 1U];
    user_memzero(buf, sizeof(buf));
    int64_t got = dos_fs_read(arg, buf, SHELL_CAT_BUF_MAX);
    if (got < 0LL) {
        (void)user_print("[DOS SHELL] Error Reading File: ");
        user_println(arg);
        return;
    }

    buf[(size_t)got] = '\0';
    (void)user_print(buf);
    if (got == 0LL || buf[(size_t)got - 1U] != '\n') {
        user_putc('\n');
    }
}

static void cmd_run(const char *arg) {
    if (arg[0] == '\0') {
        user_println("[DOS SHELL] Usage: run <elf_path>");
        return;
    }

    DosProcessStatus status;
    user_memzero(&status, sizeof(status));
    int64_t res = dos_exec(arg, &status);
    if (res != SYSCALL_OK || status.launched == 0U) {
        (void)user_print("[DOS SHELL] Failed To Execute Binary: ");
        user_println(arg);
        return;
    }

    if (status.terminated_by_fault != 0U) {
        (void)user_print("[DOS SHELL] Child Process Faulted (PID=");
        user_print_dec(status.process_id);
        (void)user_print(", Vector=");
        user_print_dec(status.fault_vector);
        user_println(") - Shell Recovered Safely");
        return;
    }

    (void)user_print("[DOS SHELL] Child Process Exited (PID=");
    user_print_dec(status.process_id);
    (void)user_print(", Code=");
    user_print_signed(status.exit_code);
    user_println(")");
}

int64_t user_main(void) {
    user_println("========================================");
    user_println("   DOS V1 User-Space Interactive Shell  ");
    user_println("========================================");

    (void)user_print("[DOS SHELL] Started In Ring 3 (PID=");
    user_print_dec((uint64_t)dos_getpid());
    (void)user_print(", ABI=");
    user_print_dec((uint64_t)dos_abi_version());
    user_println(")");
    user_println("[DOS SHELL] Type 'help' For Commands.");

    char line[SHELL_LINE_MAX];
    for (;;) {
        (void)user_print("dos> ");
        (void)user_readline(line, sizeof(line));

        const char *cmd = "";
        const char *arg = "";
        split_command_and_arg(line, &cmd, &arg);

        if (cmd[0] == '\0') {
            continue;
        }
        if (user_strcmp(cmd, "help") == 0) {
            cmd_help();
        } else if (user_strcmp(cmd, "clear") == 0) {
            cmd_clear();
        } else if (user_strcmp(cmd, "meminfo") == 0) {
            cmd_meminfo();
        } else if (user_strcmp(cmd, "ls") == 0) {
            cmd_ls(arg);
        } else if (user_strcmp(cmd, "cat") == 0) {
            cmd_cat(arg);
        } else if (user_strcmp(cmd, "run") == 0) {
            cmd_run(arg);
        } else if (user_strcmp(cmd, "pid") == 0) {
            (void)user_print("[DOS SHELL] Shell Process ID: ");
            user_print_dec((uint64_t)dos_getpid());
            user_putc('\n');
        } else if (user_strcmp(cmd, "echo") == 0) {
            user_println(arg);
        } else if (user_strcmp(cmd, "reboot") == 0) {
            user_println("[DOS SHELL] Initiating System Reboot...");
            dos_reboot();
        } else if (user_strcmp(cmd, "exit") == 0) {
            user_println("[DOS SHELL] Exiting User-Space Shell...");
            return 0;
        } else {
            (void)user_print("[DOS SHELL] Unknown Command: ");
            (void)user_print(cmd);
            user_println(" (Type 'help' For Commands)");
        }
    }
}
