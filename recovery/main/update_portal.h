#pragma once
#include "esp_err.h"
esp_err_t update_portal_open(const char *suffix,char ssid[20],char password[9]);
void update_portal_close(void);
