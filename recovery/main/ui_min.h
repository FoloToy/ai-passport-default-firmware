#pragma once
#include "esp_err.h"
#include "installer_screen.h"
esp_err_t ui_min_init(unsigned theme,const char *name,bool can_exit);
void ui_min_show(installer_status_t status,unsigned percent,bool can_exit,bool connected);
void ui_min_update(const update_screen_t *update);
bool recovery_request_exit(void);
/* Before esp_restart(): finish the frame being drawn, stop drawing and keep the
 * panel lit across the reset for the game firmware to adopt. */
void ui_min_handoff(void);
