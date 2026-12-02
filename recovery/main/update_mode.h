#pragma once
#include "update_screen.h"
#include "esp_err.h"
#include "update_contract.h"
esp_err_t update_check(update_release_t *release);
esp_err_t update_mode_start(const char *device,const char *installed,unsigned theme);
void update_select(update_stage_t stage,update_action_t action);
