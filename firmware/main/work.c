/* Work of a service's on a task of its own (work.h).
 *
 * The task is made when a service begins and deleted when it ends: its
 * stack is 24 KB, as the MP3 decoder keeps 16 KB there, and nothing else
 * has the use of it. The stack is the chip's own RAM where there is room
 * for it and INTERNAL_SPARE besides, which a TLS connection and Bluetooth
 * want, and otherwise PSRAM. A task whose stack is in PSRAM may not read
 * the flash's files, which is why a step reads none.
 *
 * As make.c's task it runs on Wi-Fi's core, a priority above the idle task
 * and below every other, and rests a tick now and again for the idle
 * task's watchdog. Every REPORT_US of work under way it logs what share of
 * the core that took.
 */
#include "work.h"

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/idf_additions.h"
#include "freertos/semphr.h"
#include "freertos/task.h"

#define WORK_STACK 24576
#define WORK_PRIORITY (tskIDLE_PRIORITY + 1)
#define WORK_CORE 0                 /* with Wi-Fi; the link has core 1 */
#define INTERNAL_SPARE (32 * 1024)
#define REST_EVERY_US 200000
#define IDLE_WAIT_MS 50             /* asleep with nothing to do, at most */
#define REPORT_US 10000000

static const char *TAG = "work";

static TaskHandle_t task;           /* the link's task's */
static SemaphoreHandle_t ended;
static bool (*work_step)(void *arg);
static void *work_arg;
static volatile bool ending;

static void work_task(void *arg)
{
    (void)arg;
    int64_t since = esp_timer_get_time();
    int64_t busy = 0;
    int64_t slowest = 0;
    while (!ending) {
        ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(IDLE_WAIT_MS));
        int64_t rested = esp_timer_get_time();
        bool more = true;
        while (more && !ending) {
            int64_t began = esp_timer_get_time();
            more = work_step(work_arg);
            int64_t now = esp_timer_get_time();
            busy += now - began;
            if (now - began > slowest) {
                slowest = now - began;
            }
            if (now - rested >= REST_EVERY_US) {
                vTaskDelay(1);
                rested = esp_timer_get_time();
            }
        }
        int64_t now = esp_timer_get_time();
        if (now - since >= REPORT_US) {
            /* An idle look or two is not work to speak of. */
            if (busy > REPORT_US / 1000) {
                ESP_LOGI(TAG, "%lu%% of the core over %lu s, slowest step %lu us, stack left %lu",
                         (unsigned long)(busy * 100 / (now - since)),
                         (unsigned long)((now - since) / 1000000), (unsigned long)slowest,
                         (unsigned long)uxTaskGetStackHighWaterMark(NULL));
            }
            since = now;
            busy = slowest = 0;
        }
    }
    xSemaphoreGive(ended);
    vTaskSuspend(NULL);             /* work_end deletes it */
}

bool work_begin(void *ctx, bool (*step)(void *arg), void *arg)
{
    if (task != NULL) {
        work_end(ctx);
    }
    if (ended == NULL) {
        ended = xSemaphoreCreateBinary();
        if (ended == NULL) {
            return false;
        }
    }
    work_step = step;
    work_arg = arg;
    ending = false;
    bool internal = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT)
                        >= WORK_STACK
                    && heap_caps_get_free_size(MALLOC_CAP_INTERNAL)
                        >= WORK_STACK + INTERNAL_SPARE;
    if (internal
        && xTaskCreatePinnedToCoreWithCaps(work_task, "work", WORK_STACK, NULL, WORK_PRIORITY,
                                           &task, WORK_CORE,
                                           MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT) != pdPASS) {
        task = NULL;
    }
#if CONFIG_FREERTOS_TASK_CREATE_ALLOW_EXT_MEM
    if (task == NULL) {
        internal = false;
        if (xTaskCreatePinnedToCoreWithCaps(work_task, "work", WORK_STACK, NULL, WORK_PRIORITY,
                                            &task, WORK_CORE,
                                            MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT) != pdPASS) {
            task = NULL;
        }
    }
#endif
    if (task == NULL) {
        ESP_LOGW(TAG, "no memory for the task");
        return false;
    }
    ESP_LOGI(TAG, "begun, its stack in %s", internal ? "the chip's RAM" : "PSRAM");
    return true;
}

void work_wake(void *ctx)
{
    (void)ctx;
    if (task != NULL) {
        xTaskNotifyGive(task);
    }
}

void work_end(void *ctx)
{
    (void)ctx;
    if (task == NULL) {
        return;
    }
    ending = true;
    xTaskNotifyGive(task);
    xSemaphoreTake(ended, portMAX_DELAY);
    vTaskDeleteWithCaps(task);
    task = NULL;
}
