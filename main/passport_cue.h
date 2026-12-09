#pragma once
#include <stdint.h>
/* Short synthesized sounds for moments the screen cannot be watched: a shaking
 * hand, a face-down timer, a duel whistle. 16 kHz mono, rendered at output level. */
typedef enum {
    P_CUE_NONE,
    P_CUE_DRAWN,
    P_CUE_START,
    P_CUE_WHISTLE,
    P_CUE_FINAL,
    P_CUE_MAZE_BUMP,
    P_CUE_MAZE_TRAP,
    P_CUE_MAZE_CLEAR,
    P_CUE_COUNT
} p_cue_t;
#define P_CUE_HZ 16000u
unsigned p_cue_samples(p_cue_t cue);
/* Random access: rendering in chunks equals rendering at once. Returns samples written. */
unsigned p_cue_render(p_cue_t cue,unsigned offset,int16_t *out,unsigned count);
