#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>

enum { PAD_VERSION=1, PAD_CLAIM=1, PAD_SWING=2, PAD_BUTTON=3, PAD_DRIVE=4, PAD_DRIVE_AXES=5, PAD_TITLE=16, PAD_VALUE, PAD_HINT };
enum { PAD_COURT = 0, PAD_RACE = 1, PAD_RACE_AXES = 2, PAD_CAP_RACE = 8, PAD_IN_RACE = 16, PAD_CAP_AXES = 32 };
/* Legacy claims always select the court, including after another client used race mode. */
static inline int pad_claim_mode(const uint8_t *data, size_t size) {
    if ((size != 3 && size != 4) || data[0] != PAD_CLAIM || data[1] != PAD_VERSION ||
        data[2] < 1 || data[2] > 2) return -1;
    if (size == 3) return PAD_COURT;
    if (data[3] == PAD_RACE || data[3] == PAD_RACE_AXES) return data[3];
    return -1;
}

static inline uint8_t pad_status_flags(bool imu, bool calibrated, bool capturing, int mode) {
    const bool race = mode == PAD_RACE || mode == PAD_RACE_AXES;
    return imu | (calibrated << 1) | (capturing << 2) | PAD_CAP_RACE | PAD_CAP_AXES |
           (race ? PAD_IN_RACE : 0);
}

/* Both messages fit the notification characteristic's existing eight-byte limit.
 * Store signed two's-complement angles explicitly as little endian. */
static inline size_t pad_drive_encode(uint8_t out[7], int mode, int16_t roll_cd,
                                      int16_t pitch_cd, uint8_t held, bool valid) {
    if (mode != PAD_RACE && mode != PAD_RACE_AXES) return 0;
    size_t n = 0;
    out[n++] = mode == PAD_RACE ? PAD_DRIVE : PAD_DRIVE_AXES;
    out[n++] = (uint8_t)roll_cd;
    out[n++] = (uint8_t)((uint16_t)roll_cd >> 8);
    if (mode == PAD_RACE_AXES) {
        out[n++] = (uint8_t)pitch_cd;
        out[n++] = (uint8_t)((uint16_t)pitch_cd >> 8);
    }
    out[n++] = held;
    out[n++] = valid;
    return n;
}

typedef struct { char line[3][19]; } pad_screen_t;
typedef struct { pad_screen_t draft; uint8_t sequence, next; } pad_screen_writer_t;

/* One ATT value fits the minimum MTU. Only publish three complete, in-order
 * fields from the same revision. A fresh title supersedes a partial update. */
static inline bool pad_screen_write(pad_screen_writer_t *w, const uint8_t *p,
                                    size_t n, pad_screen_t *published) {
    if (n < 2 || n > 20 || p[0]<PAD_TITLE || p[0]>PAD_HINT) return false;
    uint8_t field = p[0] - PAD_TITLE;
    if (field == 0) { w->sequence = p[1]; w->next = 0; }
    if (w->sequence != p[1] || w->next != field) return false;
    memcpy(w->draft.line[field], p+2, n-2);
    w->draft.line[field][n-2]='\0';
    w->next++;
    if (w->next < 3) return false;
    *published=w->draft; return true;
}
