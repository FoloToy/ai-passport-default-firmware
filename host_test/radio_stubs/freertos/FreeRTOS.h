#pragma once
#include <stdint.h>
typedef unsigned TickType_t;
#define pdTRUE 1
#define pdFALSE 0
#define pdMS_TO_TICKS(n) ((TickType_t)(n))
