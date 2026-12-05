#pragma once
#include "passport_model.h"
/* Main-task adapter for the public nearby room. No radio outside room pages. */
bool p_room_page(p_page_t page);
void p_room_update(p_model_t *model,uint64_t now);
void p_room_action(p_model_t *model,uint64_t now);
void p_room_halt_talk(uint64_t now);
bool p_room_busy(void);
bool p_room_stop(void *unused);
void p_room_resume(void *unused);

void p_room_lift(bool detected,uint32_t onset,uint32_t now,p_sensor_status_t sensor);
void p_room_shake(unsigned count,uint32_t now);
