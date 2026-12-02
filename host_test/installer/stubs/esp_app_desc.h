#pragma once
#include <stdint.h>
#define ESP_APP_DESC_MAGIC_WORD 0xabcd5432u
typedef struct {
    uint32_t magic_word;
    uint8_t reserved[12];
    char version[32], project_name[32];
} esp_app_desc_t;
