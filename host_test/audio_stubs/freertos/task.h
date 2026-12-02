#pragma once
#include "FreeRTOS.h"
typedef void *TaskHandle_t;
BaseType_t xTaskCreate(void (*)(void *), const char *, unsigned, void *, UBaseType_t, TaskHandle_t *);
void vTaskDelay(TickType_t);
TickType_t xTaskGetTickCount(void);
