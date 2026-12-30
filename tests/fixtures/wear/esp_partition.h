#pragma once
#include "esp_err.h"
typedef struct { uint32_t size, erase_size; bool readonly; } esp_partition_t;
