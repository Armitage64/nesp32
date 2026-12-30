/* Work of a service's that is too long for the link's task (nesp_hal_t's
 * work_*): the jukebox's decoding of an MP3 file. */
#ifndef WORK_H
#define WORK_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* All three are the link's task's. */
bool work_begin(void *ctx, bool (*step)(void *arg), void *arg);
void work_wake(void *ctx);
void work_end(void *ctx);

#ifdef __cplusplus
}
#endif

#endif
