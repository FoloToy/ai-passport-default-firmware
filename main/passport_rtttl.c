#include "passport_rtttl.h"
#include <string.h>

static const int oct4_hz[12] = {262, 277, 294, 311, 330, 349,
                                370, 392, 415, 440, 466, 494};

static bool is_digit(char c) { return c >= '0' && c <= '9'; }

static int rd_int(const char **pp, const char *end) {
  int v = 0;
  bool any = false;
  const char *p = *pp;
  while (p < end && is_digit(*p)) {
    if (v < 100000)
      v = v * 10 + (*p - '0');
    p++;
    any = true;
  }
  *pp = p;
  return any ? v : -1;
}

static int note_semi(char c) {
  switch (c) {
  case 'c':
    return 0;
  case 'd':
    return 2;
  case 'e':
    return 4;
  case 'f':
    return 5;
  case 'g':
    return 7;
  case 'a':
    return 9;
  case 'b':
    return 11;
  default:
    return -1;
  }
}

int p_rtttl_init(p_rtttl_t *r, const char *s, size_t len) {
  if (!r || !s || !len || len > P_RTTTL_MAX)
    return -1;
  const char *end = s + len, *p = s;
  while (p < end && *p != ':')
    p++;
  if (p >= end)
    return -1;
  p++;
  r->def_dur = 4;
  r->def_oct = 6;
  r->bpm = 63;
  while (p < end && *p != ':') {
    while (p < end && (*p == ',' || *p == ' ' || *p == '\t' || *p == '\r' ||
                       *p == '\n'))
      p++;
    if (p >= end || *p == ':')
      break;
    char key = *p++;
    if (key >= 'A' && key <= 'Z')
      key = (char)(key + 32);
    if (p < end && *p == '=')
      p++;
    int v = rd_int(&p, end);
    if (key == 'd' && v >= 1 && v <= 64)
      r->def_dur = v;
    else if (key == 'o' && v >= 3 && v <= 8)
      r->def_oct = v;
    else if (key == 'b' && v >= 20 && v <= 900)
      r->bpm = v;
    else
      return -1;
  }
  if (p < end && *p == ':')
    p++;
  r->p = p;
  r->end = end;
  if (r->bpm <= 0)
    r->bpm = 63;
  r->whole_ms = 240000 / r->bpm;
  return 0;
}

int p_rtttl_next(p_rtttl_t *r, int *freq_hz, int *ms) {
  if (!r || !freq_hz || !ms)
    return -1;
  const char *p = r->p, *end = r->end;
  while (p < end && (*p == ',' || *p == ' ' || *p == '\t' || *p == '\r' ||
                     *p == '\n'))
    p++;
  if (p >= end) {
    r->p = p;
    return 0;
  }
  int dur = rd_int(&p, end);
  if (dur <= 0)
    dur = r->def_dur;
  if (dur > 64 || p >= end) {
    r->p = p;
    return -1;
  }
  char nc = *p++;
  if (nc >= 'A' && nc <= 'Z')
    nc = (char)(nc + 32);
  bool dot = false;
  int freq = 0;
  if (nc == 'p') {
    for (int k = 0; k < 2; k++) {
      if (p < end && *p == '.') {
        dot = true;
        p++;
      } else if (p < end && is_digit(*p)) {
        (void)rd_int(&p, end);
      } else
        break;
    }
  } else {
    int semi = note_semi(nc);
    if (semi < 0) {
      r->p = p;
      return -1;
    }
    if (p < end && *p == '#') {
      semi++;
      p++;
    }
    int oct = r->def_oct;
    for (int k = 0; k < 2; k++) {
      if (p < end && *p == '.') {
        dot = true;
        p++;
      } else if (p < end && is_digit(*p)) {
        oct = rd_int(&p, end);
      } else
        break;
    }
    if (oct < 3)
      oct = 3;
    if (oct > 8)
      oct = 8;
    int base = oct4_hz[semi % 12];
    int oo = oct + semi / 12;
    if (oo > 4)
      base <<= (oo - 4);
    else if (oo < 4)
      base >>= (4 - oo);
    freq = base;
  }
  if (p < end && *p == '.') {
    dot = true;
    p++;
  }
  if (p < end && *p != ',' && *p != ' ' && *p != '\t' && *p != '\r' &&
      *p != '\n') {
    r->p = p;
    return -1;
  }
  int m = r->whole_ms / dur;
  if (dot)
    m = m * 3 / 2;
  if (m < 10)
    m = 10;
  if (m > 4000)
    m = 4000;
  *freq_hz = freq;
  *ms = m;
  r->p = p;
  return 1;
}

bool p_rtttl_valid(const char *s, size_t len, bool *has_notes) {
  if (has_notes)
    *has_notes = false;
  if (!s || !len || len > P_RTTTL_MAX || memchr(s, 0, len))
    return false;
  p_rtttl_t r;
  if (p_rtttl_init(&r, s, len) != 0)
    return false;
  unsigned count = 0;
  int freq = 0, ms = 0;
  for (;;) {
    int st = p_rtttl_next(&r, &freq, &ms);
    if (st < 0)
      return false;
    if (st == 0)
      break;
    if (++count > 512u)
      return false;
  }
  if (has_notes)
    *has_notes = count > 0;
  return true;
}

/* Soft chime-like tone: blended triangle + subtle square harmonic with 3 ms
 * ramp and 10% articulation gap, strictly integer math. */
enum { P_RTTTL_MAX_SAMPLES = P_RTTTL_HZ * 15u, P_RTTTL_PEAK = 6800 };

void p_rtttl_player_init(p_rtttl_player_t *player, const char *s, size_t len) {
  if (!player)
    return;
  memset(player, 0, sizeof *player);
  if (p_rtttl_init(&player->parser, s, len) != 0)
    player->finished = true;
}

static bool advance_note(p_rtttl_player_t *player) {
  int freq = 0, ms = 0;
  int st = p_rtttl_next(&player->parser, &freq, &ms);
  if (st != 1) {
    player->finished = true;
    return false;
  }
  uint32_t total = (uint32_t)ms * (P_RTTTL_HZ / 1000u);
  if (!total)
    total = 1;
  uint32_t gap = total / 10u;
  if (gap > 480u)
    gap = 480u;
  player->note_total = total;
  player->note_pos = 0;
  player->sound_samples = freq > 0 && total > gap ? total - gap : 0;
  player->freq_hz = freq;
  player->phase = 0;
  player->step =
      freq > 0 ? (uint32_t)(((uint64_t)(uint32_t)freq << 32) / P_RTTTL_HZ) : 0;
  return true;
}

size_t p_rtttl_player_next(p_rtttl_player_t *player, int16_t *pcm,
                           size_t capacity) {
  if (!player || !pcm || !capacity || player->finished)
    return 0;
  size_t out = 0;
  while (out < capacity && !player->finished) {
    if (player->rendered >= P_RTTTL_MAX_SAMPLES) {
      player->finished = true;
      break;
    }
    if (player->note_pos >= player->note_total) {
      if (!advance_note(player))
        break;
    }
    int32_t sample = 0;
    if (player->freq_hz > 0 && player->note_pos < player->sound_samples) {
      /* Triangle in [-1024..1024] + 25% square for warm retro ringtone timbre. */
      uint32_t q = player->phase >> 21; /* 0..2047 */
      int32_t tri = q < 1024u ? (int32_t)q * 2 - 1024
                              : 1024 - (int32_t)(q - 1024u) * 2;
      int32_t sq = (player->phase & 0x80000000u) ? -1024 : 1024;
      int32_t wave = (tri * 3 + sq) / 4;
      /* 3 ms (48 sample) attack & release prevents clicks. */
      uint32_t env = 48u;
      if (player->note_pos < 48u)
        env = player->note_pos;
      uint32_t tail = player->sound_samples - player->note_pos;
      if (tail < env)
        env = tail;
      sample = (wave * P_RTTTL_PEAK / 1024) * (int32_t)env / 48;
      player->phase += player->step;
    }
    pcm[out++] = (int16_t)sample;
    player->note_pos++;
    player->rendered++;
  }
  return out;
}
