#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define P_RTTTL_MAX 1024u
#define P_RTTTL_HZ 16000u

typedef struct {
  const char *p, *end;
  int def_dur, def_oct, bpm, whole_ms;
} p_rtttl_t;

typedef struct {
  p_rtttl_t parser;
  uint32_t note_total, note_pos, sound_samples, rendered;
  uint32_t phase, step;
  int freq_hz;
  bool finished;
} p_rtttl_player_t;

int p_rtttl_init(p_rtttl_t *r, const char *s, size_t len);
int p_rtttl_next(p_rtttl_t *r, int *freq_hz, int *ms);
/* Returns true if syntactically valid RTTTL (including clear marker "a:").
 * *has_notes is true when at least one note/rest is present, false for clear. */
bool p_rtttl_valid(const char *s, size_t len, bool *has_notes);

void p_rtttl_player_init(p_rtttl_player_t *player, const char *s, size_t len);
size_t p_rtttl_player_next(p_rtttl_player_t *player, int16_t *pcm,
                           size_t capacity);
