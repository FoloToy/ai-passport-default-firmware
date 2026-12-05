#pragma once
#include "passport_motion.h"
/* About 3.5 s of real shaking, then the drawn stick rises for 1.3 s before the slip opens. */
#define P_FORTUNE_TARGET_MS 3500u
#define P_FORTUNE_DRAW_MS 1700u
#define P_FORTUNE_POSITIVE_COUNT 115u
#define P_FORTUNE_RECENT 6u
typedef struct {
    uint16_t count, index, progress_ms, recent[P_FORTUNE_RECENT];
    uint8_t history_size, history_next;
    bool revealed, tutorial, drawn;
} p_fortune_t;
void p_fortune_reset(p_fortune_t *f,bool tutorial);
/* Returns true once, when shaking completes and a slip is drawn (not yet revealed). */
bool p_fortune_advance(p_fortune_t *f,unsigned active_ms,uint32_t random);
void p_fortune_reveal(p_fortune_t *f);
