/* A track of an NSF made as it plays (nsf.c's maker), for the jukebox's
 * games from Zophar's: the hal's make_*.
 *
 * The 6502 is this task's, never the link's: a track's first pass runs the
 * song to its end twice, which takes a second or more, and each frame after
 * it some hundreds of microseconds. The link's task asks for a track
 * (make_begin), looks at how it stands (make_state), and reads what has been
 * made (make_size, make_ready, make_read); reading makes room, and wakes
 * this task to fill it.
 *
 * Two locks. `lock`, a spinlock, is round the order and the state, held for
 * a few instructions. `mutex` is round the maker itself, held by this task
 * for a frame of the 6502's or a first pass, and by the link's for a read.
 * The link's task never asks for it in a first pass: it reads only once the
 * state is READY, and the state is set after the pass. A new order or a stop
 * sets `stopping`, which the 6502 looks at every frame (nesp_nsf_t's stop),
 * so a pass that is no longer wanted ends within a frame; and stop then
 * takes the mutex, which it has once this task has let go of the file.
 *
 * The task runs at the idle task's priority, on Wi-Fi's core: a first pass
 * gives up no time of its own, and the idle task shares the core with it
 * (its watchdog would bite otherwise). Everything else comes first.
 */
#include "make.h"

#include <stdio.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#define MAKE_STACK 6144
#define MAKE_PRIORITY tskIDLE_PRIORITY
#define MAKE_CORE 0                 /* with Wi-Fi; the link has core 1 */
#define IDLE_WAIT_MS 50             /* asleep with the ring full, at most */

static const char *TAG = "make";

typedef struct {
    const uint8_t *file;
    size_t len;
    uint8_t song;
    uint32_t length, fade;
    char title[256];
} order_t;

static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static order_t waiting;             /* under lock: the next track, if `ordered` */
static bool ordered;                /* under lock */
static uint32_t serial;             /* under lock: counts orders and stops */
static uint8_t state = NESP_MAKE_IDLE;  /* under lock */
static volatile bool stopping;      /* under lock to set; read by the 6502 */

static SemaphoreHandle_t mutex;
static nesp_nsf_maker_t *maker;     /* made once, at the first order; under mutex */
static TaskHandle_t task;

/* Is the track this task is on still the one wanted, and READY? */
static bool wanted(uint32_t mine)
{
    portENTER_CRITICAL(&lock);
    bool same = serial == mine && state == NESP_MAKE_READY;
    portEXIT_CRITICAL(&lock);
    return same;
}

static void make_task(void *arg)
{
    (void)arg;
    uint32_t mine = 0;
    for (;;) {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(IDLE_WAIT_MS));
        static order_t order;       /* a quarter of a kilobyte, off the stack */
        portENTER_CRITICAL(&lock);
        bool have = ordered;
        if (have) {
            order = waiting;
            ordered = false;
            mine = serial;
            stopping = false;
        }
        portEXIT_CRITICAL(&lock);
        if (have) {
            xSemaphoreTake(mutex, portMAX_DELAY);
            bool ok = nesp_nsf_maker_begin(maker, order.file, order.len, order.song,
                                           order.length, order.fade, order.title);
            uint8_t why = maker->nsf.why;
            xSemaphoreGive(mutex);
            portENTER_CRITICAL(&lock);
            if (serial == mine) {
                state = ok ? NESP_MAKE_READY : NESP_MAKE_FAILED;
            }
            portEXIT_CRITICAL(&lock);
            if (!ok && why != NESP_NSF_STOPPED) {
                ESP_LOGW(TAG, "song %u cannot be played (%u)", (unsigned)order.song + 1u,
                         (unsigned)why);
            }
        }
        /* Frames, until the ring is full or the track is all made. */
        for (;;) {
            xSemaphoreTake(mutex, portMAX_DELAY);
            bool more = wanted(mine) && nesp_nsf_maker_make(maker);
            xSemaphoreGive(mutex);
            if (!more) {
                break;
            }
        }
    }
}

void make_start(void)
{
    mutex = xSemaphoreCreateMutex();
    xTaskCreatePinnedToCore(make_task, "make", MAKE_STACK, NULL, MAKE_PRIORITY, &task,
                            MAKE_CORE);
}

bool make_begin(void *ctx, const uint8_t *file, size_t len, uint8_t song, uint32_t length,
                uint32_t fade, const char *title)
{
    (void)ctx;
    if (task == NULL) {
        return false;
    }
    if (maker == NULL) {
        /* The 6502's memory is read and written all the time: the chip's
         * own, where there is room. Zeroed, as begin wants it first. */
        nesp_nsf_maker_t *made = heap_caps_calloc(1, sizeof(*made),
                                                  MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        if (made == NULL) {
            made = heap_caps_calloc(1, sizeof(*made), MALLOC_CAP_SPIRAM);
        }
        if (made == NULL) {
            return false;
        }
        made->stop = &stopping;
        xSemaphoreTake(mutex, portMAX_DELAY);       /* the task has never had it */
        maker = made;
        xSemaphoreGive(mutex);
    }
    /* The task reads `waiting` only under the lock with `ordered` set, so
     * with it clear the order can be written outside the spinlock, which
     * wants few instructions. */
    portENTER_CRITICAL(&lock);
    ordered = false;
    portEXIT_CRITICAL(&lock);
    waiting.file = file;
    waiting.len = len;
    waiting.song = song;
    waiting.length = length;
    waiting.fade = fade;
    snprintf(waiting.title, sizeof(waiting.title), "%s", title);
    portENTER_CRITICAL(&lock);
    ordered = true;
    serial++;
    state = NESP_MAKE_BUSY;
    stopping = true;                /* the pass under way, if any, is not wanted */
    portEXIT_CRITICAL(&lock);
    xTaskNotifyGive(task);
    return true;
}

void make_stop(void *ctx)
{
    (void)ctx;
    if (task == NULL) {
        return;
    }
    portENTER_CRITICAL(&lock);
    ordered = false;
    serial++;
    state = NESP_MAKE_IDLE;
    stopping = true;
    portEXIT_CRITICAL(&lock);
    /* Once this is had the task has let go of the file, and will not take
     * it up again: every frame it makes, it looks at the serial first. */
    xSemaphoreTake(mutex, portMAX_DELAY);
    xSemaphoreGive(mutex);
}

uint8_t make_state(void *ctx)
{
    (void)ctx;
    portENTER_CRITICAL(&lock);
    uint8_t now = state;
    portEXIT_CRITICAL(&lock);
    return now;
}

uint32_t make_size(void *ctx)
{
    if (make_state(ctx) != NESP_MAKE_READY) {
        return 0;
    }
    xSemaphoreTake(mutex, portMAX_DELAY);
    uint32_t size = nesp_nsf_maker_size(maker);
    xSemaphoreGive(mutex);
    return size;
}

size_t make_ready(void *ctx, uint32_t offset, size_t len)
{
    if (make_state(ctx) != NESP_MAKE_READY) {
        return 0;
    }
    xSemaphoreTake(mutex, portMAX_DELAY);
    size_t ready = nesp_nsf_maker_ready(maker, offset, len);
    xSemaphoreGive(mutex);
    xTaskNotifyGive(task);          /* what was read before is done with: room for more */
    return ready;
}

size_t make_read(void *ctx, uint32_t offset, uint8_t *out, size_t len)
{
    if (make_state(ctx) != NESP_MAKE_READY) {
        return 0;
    }
    xSemaphoreTake(mutex, portMAX_DELAY);
    size_t got = nesp_nsf_maker_read(maker, offset, out, len);
    xSemaphoreGive(mutex);
    xTaskNotifyGive(task);
    return got;
}

uint32_t make_stack_left(void)
{
    return task != NULL ? (uint32_t)uxTaskGetStackHighWaterMark(task) : 0;
}
