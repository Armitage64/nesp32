#pragma once
#include <cstdio>
#define ESP_LOGV(...) do{}while(0)
#define ESP_LOGD(...) do{}while(0)
#define ESP_LOGI(...) do{}while(0)
#define ESP_LOGW(...) do{}while(0)
#define ESP_LOGE(t,f,...) printf("E %s: " f "\n",t,##__VA_ARGS__)
