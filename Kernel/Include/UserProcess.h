#ifndef DOS_KERNEL_USER_PROCESS_H
#define DOS_KERNEL_USER_PROCESS_H

#include "VirtualMemoryManager.h"

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define DOS_PROCESS_OUTPUT_CAP 512U

typedef struct UserProcessResult {
    bool launched;
    bool terminated_by_fault;
    uint64_t fault_vector;
    int64_t exit_code;
    uint32_t output_length;
    char output[DOS_PROCESS_OUTPUT_CAP];
} UserProcessResult;

typedef struct ActiveUserProcess {
    uint64_t process_id;
    AddressSpace address_space;
    uint64_t kernel_return_rsp;
    bool terminated_by_fault;
    uint64_t fault_vector;
    uint32_t output_length;
    char output[DOS_PROCESS_OUTPUT_CAP];
} ActiveUserProcess;

UserProcessResult user_process_run_from_vfs(const char *elf_path, uint64_t process_id);
const ActiveUserProcess *user_process_get_active(void);
void user_process_capture_output(const char *bytes, size_t length);
__attribute__((noreturn))
void user_process_exit_to_kernel(int64_t exit_code);
__attribute__((noreturn))
void user_process_abort_from_fault(uint64_t vector);

#endif
