#pragma once
#include <stdint.h>
#include "esp_err.h"
typedef struct {
    const char *url;
    const uint8_t *sha256;
    uint32_t total_size,app_offset;
    const char *expected_version; /* default firmware only, preserves every data partition */
} install_source_t;
typedef void (*install_progress_t)(unsigned value);
esp_err_t installer_apply(const install_source_t *source,install_progress_t progress);
esp_err_t wifi_install_repair_table(void);
