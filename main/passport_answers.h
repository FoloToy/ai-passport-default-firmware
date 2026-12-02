#pragma once
#include "passport_motion.h"
#define P_FORTUNE_TARGET_MS 2000u
#define P_FORTUNE_POSITIVE_COUNT 115u
#define P_FORTUNE_RECENT 6u
typedef struct {
    uint16_t count, index, progress_ms, recent[P_FORTUNE_RECENT];
    uint8_t history_size, history_next;
    bool revealed, tutorial;
} p_fortune_t;
void p_fortune_reset(p_fortune_t *f,bool tutorial);
bool p_fortune_advance(p_fortune_t *f,unsigned active_ms,uint32_t random);
