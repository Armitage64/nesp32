/* What firmware/main/wear.c asks the wear levelling for: "at size" a line,
 * for one read and one write, and then a write that fails at its second. */
#include <stdio.h>
#include <string.h>

#include "wear_levelling.h"

static uint8_t store[32768];
static int fail_at;

esp_err_t __wrap_wl_read(wl_handle_t handle, size_t from, void *to, size_t size);
esp_err_t __wrap_wl_write(wl_handle_t handle, size_t to, const void *from, size_t size);

esp_err_t __real_wl_read(wl_handle_t handle, size_t from, void *to, size_t size)
{
    printf("%d %zu %zu\n", (int)handle, from, size);
    memcpy(to, store + from, size);
    return ESP_OK;
}

esp_err_t __real_wl_write(wl_handle_t handle, size_t to, const void *from, size_t size)
{
    printf("%d %zu %zu\n", (int)handle, to, size);
    memcpy(store + to, from, size);
    return --fail_at == 0 ? ESP_FAIL : ESP_OK;
}

int main(void)
{
    static uint8_t out[10000], back[10000];
    for (size_t i = 0; i < sizeof(out); i++) {
        out[i] = (uint8_t)(i * 7 + i / 256);
    }
    int ok = __wrap_wl_write(3, 2560, out, sizeof(out)) == ESP_OK;
    ok = ok && __wrap_wl_read(3, 2560, back, sizeof(back)) == ESP_OK;
    printf("%s\n", ok && memcmp(out, back, sizeof(out)) == 0 ? "same" : "different");
    fail_at = 2;
    printf("%d\n", __wrap_wl_write(3, 0, out, sizeof(out)));
    return 0;
}
