#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>

enum { PAD_VERSION=1, PAD_CLAIM=1, PAD_SWING=2, PAD_BUTTON=3, PAD_DRIVE=4, PAD_DRIVE_AXES=5, PAD_MOTION_FRAME=6, PAD_TITLE=16, PAD_VALUE, PAD_HINT };
/* PAD_MOTION streams the calibrated six-axis sample itself, so a new game can do
 * its own gesture recognition without a firmware update (capability PAD_CAP_MOTION). */
enum { PAD_COURT = 0, PAD_RACE = 1, PAD_RACE_AXES = 2, PAD_MOTION = 3, PAD_CAP_RACE = 8, PAD_IN_RACE = 16, PAD_CAP_AXES = 32,
       PAD_CAP_WIDGETS = 64, PAD_CAP_MOTION = 128 };
/* Legacy claims always select the court, including after another client used race mode. */
static inline int pad_claim_mode(const uint8_t *data, size_t size) {
    if ((size != 3 && size != 4) || data[0] != PAD_CLAIM || data[1] != PAD_VERSION ||
        data[2] < 1 || data[2] > 2) return -1;
    if (size == 3) return PAD_COURT;
    if (data[3] == PAD_RACE || data[3] == PAD_RACE_AXES || data[3] == PAD_MOTION) return data[3];
    return -1;
}
/* [1, 1, 0] hands the pad back without dropping the link: a zone page that holds the
 * connection releases a game's claim and keeps navigating with PAD_BUTTON. */
static inline bool pad_release(const uint8_t *data, size_t size) {
    return size == 3 && data[0] == PAD_CLAIM && data[1] == PAD_VERSION && data[2] == 0;
}

static inline uint8_t pad_status_flags(bool imu, bool calibrated, bool capturing, int mode) {
    const bool race = mode == PAD_RACE || mode == PAD_RACE_AXES;
    return imu | (calibrated << 1) | (capturing << 2) | PAD_CAP_RACE | PAD_CAP_AXES | PAD_CAP_WIDGETS | PAD_CAP_MOTION |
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

/* [6, ax, ay, az (int16 LE, mg), gx, gy, gz (int16 LE, deg/s), held keys, valid] in the
 * screen frame: +x toward the right edge, +y toward the top edge, +z out of the screen. */
#define PAD_MOTION_BYTES 15
static inline size_t pad_motion_encode(uint8_t out[PAD_MOTION_BYTES], const int16_t accel_mg[3],
                                       const int16_t gyro_dps[3], uint8_t held, bool valid) {
    size_t n = 0;
    out[n++] = PAD_MOTION_FRAME;
    for (int i = 0; i < 6; i++) {
        const int16_t v = valid ? (i < 3 ? accel_mg[i] : gyro_dps[i - 3]) : 0;
        out[n++] = (uint8_t)v;
        out[n++] = (uint8_t)((uint16_t)v >> 8);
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

/* Widget screen (capability PAD_CAP_WIDGETS). The page describes what to show; the
 * device decides geometry and draws it, so a new game needs no firmware update.
 *   0x20 rev idx type src range label[<=14]   define widget idx of layout rev
 *   0x21 rev count rotation                   publish widgets 0..count-1; count 0 leaves widget mode
 *   0x22 v0 v1 ... (int16 LE, up to 8)        page-supplied values, read by src 0..7
 * src 0..7 reads a page value; PAD_SRC_* read the device's own sensors locally.
 * rotation 0..3 = 0/90/180/270 degrees, so the page picks the grip the game uses.
 * Wire-compatible with Tideline's shared firmware. */
enum { PAD_WIDGET = 0x20, PAD_LAYOUT = 0x21, PAD_VALUES = 0x22 };
enum { PAD_W_NONE, PAD_W_TEXT, PAD_W_NUMBER, PAD_W_BAR, PAD_W_METER, PAD_W_KEYS, PAD_W_GUARD, PAD_W_TYPES };
enum { PAD_SRC_ROLL = 0x10, PAD_SRC_PITCH = 0x11 };
#define PAD_WIDGET_MAX 6
#define PAD_VALUE_SLOTS 8
#define PAD_LABEL_MAX 14
typedef struct { uint8_t type, src, range; char label[PAD_LABEL_MAX + 1]; } pad_widget_t;
typedef struct { pad_widget_t widget[PAD_WIDGET_MAX]; uint8_t count, rotation, revision; } pad_layout_t;
typedef struct { pad_layout_t draft; uint8_t revision, defined; bool started; } pad_layout_writer_t;

static inline bool pad_source_valid(uint8_t src) {
    return src < PAD_VALUE_SLOTS || src == PAD_SRC_ROLL || src == PAD_SRC_PITCH;
}

/* Returns 1 for a stored widget, 2 when a complete layout is published, 0 if ignored.
 * A new revision discards any half-sent layout, as with the text fields above. */
static inline int pad_layout_write(pad_layout_writer_t *w, const uint8_t *p, size_t n, pad_layout_t *out) {
    if (n >= 6 && n <= 6 + PAD_LABEL_MAX && p[0] == PAD_WIDGET) {
        const uint8_t idx = p[2], type = p[3], src = p[4];
        if (idx >= PAD_WIDGET_MAX || type == PAD_W_NONE || type >= PAD_W_TYPES || !pad_source_valid(src)) return 0;
        if (!w->started || w->revision != p[1]) {
            memset(&w->draft, 0, sizeof(w->draft));
            w->revision = p[1]; w->defined = 0; w->started = true;
        }
        pad_widget_t *d = &w->draft.widget[idx];
        d->type = type; d->src = src; d->range = p[5];
        memcpy(d->label, p + 6, n - 6); d->label[n - 6] = '\0';
        w->defined |= (uint8_t)(1u << idx);
        return 1;
    }
    if (n == 4 && p[0] == PAD_LAYOUT) {
        const uint8_t count = p[2], rotation = p[3];
        if (count > PAD_WIDGET_MAX || rotation > 3) return 0;
        if (count) {
            const uint8_t need = (uint8_t)((1u << count) - 1u);
            if (!w->started || w->revision != p[1] || (w->defined & need) != need) return 0;
            *out = w->draft;
        } else {
            memset(out, 0, sizeof(*out));
        }
        out->count = count; out->rotation = rotation; out->revision = p[1];
        w->started = false; w->defined = 0;
        return 2;
    }
    return 0;
}

static inline bool pad_values_write(const uint8_t *p, size_t n, int16_t values[PAD_VALUE_SLOTS]) {
    if (n < 3 || n > 1 + 2 * PAD_VALUE_SLOTS || p[0] != PAD_VALUES || (n - 1) % 2) return false;
    for (size_t i = 0; i < (n - 1) / 2; i++)
        values[i] = (int16_t)(uint16_t)(p[1 + 2 * i] | (p[2 + 2 * i] << 8));
    return true;
}
