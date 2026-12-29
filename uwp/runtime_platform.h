#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
int msr_platform_cpu_threads(void);
uint64_t msr_platform_memory_limit(void);
uint64_t msr_platform_memory_used(void);
int msr_platform_replace_file(const char *temporary, const char *destination);
#ifdef __cplusplus
}
#endif
