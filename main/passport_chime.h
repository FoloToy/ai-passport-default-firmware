#pragma once
#include <stddef.h>
#include <stdint.h>
#define P_CHIME_HZ 16000u
#define P_CHIME_SAMPLES 22400u
/* Original bell-like four-note chime. Random access makes chunked playback deterministic. */
void p_chime_samples(uint32_t offset,int16_t *pcm,size_t count);
