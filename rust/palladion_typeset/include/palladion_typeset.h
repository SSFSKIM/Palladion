/* C interface of rust/palladion_typeset (owner K3, C1 FD13). A stub from K0. */
#pragma once
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

uint32_t pld_typeset_abi_version(void);
int64_t pld_typeset_utf8_len(const uint8_t* ptr, size_t len);

#ifdef __cplusplus
}
#endif
