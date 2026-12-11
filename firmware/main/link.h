/* The link task: the UART to the console, and the one task that answers it. */
#ifndef LINK_H
#define LINK_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "nesp_services.h"

#ifdef __cplusplus
extern "C" {
#endif

/* What the link has done, for the Stick's screen. */
typedef struct {
    uint32_t requests;
    uint32_t repeats;
    uint32_t noise;
    uint32_t turnaround_us;
    uint32_t turnaround_max_us;
    uint32_t last_request_ms;       /* when the console was last heard; 0 if never */
    uint32_t hunts;                 /* times the clock was changed for the other */
    uint8_t region;                 /* the console's clock (NESP_REGION_*), as heard */
    bool settled;                   /* a request has been good at it */
    /* In the last window of LINK_TIMING_MS: the slowest of the services'
     * ticks, how many took over LINK_TICK_LONG_US, and the slowest reply's
     * making; and the window's number, new each window. */
    uint32_t tick_max_us;
    uint32_t ticks_long;
    uint32_t feed_max_us;
    uint32_t timing_window;
} link_stats_t;

#define LINK_TIMING_MS 2000
#define LINK_TICK_LONG_US 2000

/* Open the UART, so that TX rests at mark, at the link's rate for a console
 * of this region (NESP_REGION_*): the one last settled on. Call it before
 * anything slow. */
void link_open(uint8_t region);

/* Start answering the console. */
void link_start(const nesp_hal_t *hal);

/* nesp_hal_t's line_rate, line_write, line_idle and line_hear: the UART
 * with framing off, for a run of RAW's. From the link task only. */
void link_line_rate(void *ctx, uint8_t period);
size_t link_line_write(void *ctx, const uint8_t *data, size_t len);
bool link_line_idle(void *ctx);
void link_line_hear(void *ctx, bool hearing);

/* Tell the console of something (NESP_EVENT_*). From any task. */
void link_event(uint8_t code, uint8_t arg);

void link_stats(link_stats_t *out);

/* The least the link task's stack has ever had free, in bytes. */
uint32_t link_stack_left(void);

#ifdef __cplusplus
}
#endif

#endif
