#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "passport_cue.h"
#define P_AUDIO_BYTES 164u
/* One worker owns every codec operation; APIs below never access hardware. */
bool p_audio_init(void);
void p_audio_play(uint8_t volume);
/* Configures optional custom RTTTL boot music (len=0 restores default boot chime). */
void p_audio_set_boot_score(const char *rtttl, size_t len);
/* Plays an RTTTL score immediately as preview on the chime channel. */
void p_audio_play_score(const char *rtttl, size_t len, uint8_t volume);
/* A short synthesized cue on the chime channel: replaces a chime/startup and
 * is cancelled by p_audio_stop. */
void p_audio_cue(p_cue_t cue, uint8_t volume);
void p_audio_shake(bool moving, uint8_t volume);
/* Referenced FoloToy startup (3.156375 s); zero is silent. Local stop/pause
 * cancels it; alarm/test chimes always preempt it. Expires 3300 ms after the
 * accepted request, including failed initialization/recovery. Reuses the sole worker. */
void p_audio_boot(uint8_t volume);
/* Cancels only a pending/running startup; alarms and room gates survive. */
void p_audio_stop_boot(void);
/* Warm the codec before the countdown. Clock origin is the first accepted
 * non-silent "go" block on this device, or the visual deadline when muted.
 * A shake PK replaces the spoken "go" with a whistle and adds a closing
 * whistle P_DUEL_SHAKE_MS after it. */
void p_audio_duel_plan(bool enabled,uint32_t go,bool shake);
bool p_audio_duel_onset(uint32_t go,uint32_t *at);
/* Stops the local boot/chime; room membership and talk/listen gates survive. */
void p_audio_stop(void);
bool p_audio_take_status(bool *failed);
void p_audio_set_room(bool enabled, uint8_t volume);
/* A nonzero TX generation takes priority over RX (half duplex). */
void p_audio_set_gates(uint32_t tx_generation, uint32_t rx_generation);
bool p_audio_push_rx(const uint8_t data[P_AUDIO_BYTES], uint32_t generation, uint32_t at);
bool p_audio_pop_tx(uint8_t out[P_AUDIO_BYTES], uint32_t *generation, uint32_t *at);
/* Actual chime/PTT/received playback, rather than room discovery/idle warmth. */
bool p_audio_busy(void);
/* Up to 1500 ms for the sole owner to close the codec. False means unacknowledged;
 * no caller may take over the codec. Room/gates are retained; resume re-enables. */
bool p_audio_pause(void);
void p_audio_resume(void);
/* Answer Book microphone metering (reuses the sole codec worker). */
void p_audio_ab_start(void);
void p_audio_ab_stop(uint32_t *voiced_ms, int32_t *peak_cdbfs, bool *mic_error);
uint16_t p_audio_ab_level(void);
