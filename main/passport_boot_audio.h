#pragma once
#include <stddef.h>
#include <stdint.h>
#define P_BOOT_AUDIO_HZ 16000u
#define P_BOOT_AUDIO_SAMPLES 50502u
#define P_BOOT_AUDIO_BYTES 25251u
#define P_BOOT_AUDIO_CHUNK 320u
/* Pinned FoloToy MagicBox startup: 3.156375 seconds, including its 100 ms tail.
 * Continuous IMA ADPCM, initial predictor/index zero, low nibble first.
 * This state is per playback; it never touches the independent radio blocks. */
typedef struct { uint32_t sample; int predictor, index; } p_boot_audio_t;
/* Zero-initialize state to restart. Returns <=320 mono int16 samples, zero at EOF.
 * No allocation; compressed data is immutable Flash storage. */
size_t p_boot_audio_next(p_boot_audio_t *state,int16_t *pcm,size_t capacity);
