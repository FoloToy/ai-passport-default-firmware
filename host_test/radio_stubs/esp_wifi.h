#pragma once
#include "esp_err.h"
#include <stdint.h>
typedef struct {int nvs_enable;} wifi_init_config_t;
#define WIFI_INIT_CONFIG_DEFAULT() ((wifi_init_config_t){.nvs_enable=1})
#define WIFI_STORAGE_RAM 1
#define WIFI_MODE_STA 1
#define WIFI_IF_STA 1
#define WIFI_SECOND_CHAN_NONE 0
#define WIFI_PS_NONE 0
esp_err_t esp_wifi_init(const wifi_init_config_t *config);
esp_err_t esp_wifi_set_storage(int storage);
esp_err_t esp_wifi_set_mode(int mode);
esp_err_t esp_wifi_start(void);
esp_err_t esp_wifi_set_channel(uint8_t channel,int secondary);
esp_err_t esp_wifi_set_ps(int mode);
esp_err_t esp_wifi_get_mac(int interface,uint8_t out[6]);
esp_err_t esp_wifi_stop(void);
esp_err_t esp_wifi_deinit(void);
