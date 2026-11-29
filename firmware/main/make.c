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
 * The task runs on Wi-Fi's core, a priority above its idle task, below
 * every other task: everything else comes first, and it has the rest of
 * the core. A first pass is a run of the 6502 through a whole song, a
 * second and more, so the 6502 calls back every NESP_NSF_PACE frames
 * (pace), and every REST_EVERY_US the task rests a tick, for the idle
 * task, whose watchdog would bite otherwise. At the idle task's own
 * priority it shared the core with it half and half: on a StickC Plus2 a
 * track took 7 to 11 s to begin.
 */
#include "make.h"

#include <stdio.h>
#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#define MAKE_STACK 6144
#define MAKE_PRIORITY (tskIDLE_PRIORITY + 1)
#define REST_EVERY_US 200000        /* run this long, then rest a tick */
#define INTERNAL_SPARE (32 * 1024)  /* the chip's own RAM left free, or the 6502 is in PSRAM */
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
static int64_t rested_at;           /* the task's alone */

/* The 6502, every NESP_NSF_PACE frames: a tick's rest, now and again. */
static void pace(void *ctx)
{
    (void)ctx;
    int64_t now = esp_timer_get_time();
    if (now - rested_at >= REST_EVERY_US) {
        vTaskDelay(1);
        rested_at = esp_timer_get_time();
    }
}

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
        rested_at = esp_timer_get_time();   /* it has rested: waiting */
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
         * own, where there is room for it and INTERNAL_SPARE besides, which
         * a TLS connection and Bluetooth want (on a StickS3 with a keyboard
         * paired there is not); otherwise PSRAM. Zeroed, as begin wants it
         * first. It is given back when the making stops. */
        nesp_nsf_maker_t *made = NULL;
        if (heap_caps_get_free_size(MALLOC_CAP_INTERNAL) >= sizeof(*made) + INTERNAL_SPARE) {
            made = heap_caps_calloc(1, sizeof(*made), MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
        }
        if (made == NULL) {
            made = heap_caps_calloc(1, sizeof(*made), MALLOC_CAP_SPIRAM);
        }
        if (made == NULL) {
            return false;
        }
        made->stop = &stopping;
        made->pace = pace;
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
     * it up again: every frame it makes, it looks at the serial first. The
     * maker goes back too: 21 KB, which nothing else then has the use of
     * until the next track of a game (another program, or the files). */
    xSemaphoreTake(mutex, portMAX_DELAY);
    nesp_nsf_maker_t *gone = maker;
    maker = NULL;
    xSemaphoreGive(mutex);
    heap_caps_free(gone);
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
