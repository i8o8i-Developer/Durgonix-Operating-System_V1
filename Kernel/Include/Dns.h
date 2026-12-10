#ifndef DOS_KERNEL_DNS_H
#define DOS_KERNEL_DNS_H

#include <stdbool.h>
#include <stdint.h>

bool dns_resolve_ipv4(const char *hostname, uint32_t *out_ipv4, uint64_t timeout_ms);

#endif
