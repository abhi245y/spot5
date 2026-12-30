#ifndef SPOTIFYCLEAN_PCODE_RUNTIME_H
#define SPOTIFYCLEAN_PCODE_RUNTIME_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct clean_runtime clean_runtime;

clean_runtime *clean_open(const void *program, size_t program_size,
                          const void *memory, size_t memory_size,
                          char *error, size_t error_size);
int clean_derive(clean_runtime *runtime, const void *response, size_t response_size, uint8_t result[28]);
int clean_set_entropy(clean_runtime *runtime, const void *data, size_t size);
const char *clean_error(const clean_runtime *runtime);
void clean_close(clean_runtime *runtime);

#ifdef __cplusplus
}
#endif

#endif
