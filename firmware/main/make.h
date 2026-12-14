/* The jukebox's track of an NSF, made as it plays by a task of its own
 * (nesp_hal_t's make_*). */
#ifndef MAKE_H
#define MAKE_H

#include "nesp_services.h"

#ifdef __cplusplus
extern "C" {
#endif

void make_start(void);

bool make_begin(void *ctx, const uint8_t *file, size_t len, uint8_t song, uint32_t length,
                uint32_t fade, const char *title);
void make_stop(void *ctx);
uint8_t make_state(void *ctx);
uint32_t make_size(void *ctx);
size_t make_ready(void *ctx, uint32_t offset, size_t len);
size_t make_read(void *ctx, uint32_t offset, uint8_t *out, size_t len);

/* For the report of how the tasks' stacks stand. */
uint32_t make_stack_left(void);

#ifdef __cplusplus
}
#endif

#endif
