#pragma once
#include "FreeRTOS.h"
#include <stddef.h>
typedef struct fake_queue *QueueHandle_t;
QueueHandle_t xQueueCreate(unsigned capacity,size_t item_size);
int xQueueSend(QueueHandle_t queue,const void *item,TickType_t wait);
int xQueueReceive(QueueHandle_t queue,void *item,TickType_t wait);
void vQueueDelete(QueueHandle_t queue);
