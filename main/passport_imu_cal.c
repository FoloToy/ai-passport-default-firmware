#include "passport_imu_cal.h"
#include <math.h>
#include <string.h>

#define CAL_SETTLE_MS   800u
#define CAL_SAMPLE_MS   2000u
#define CAL_MIN_SAMPLES 50u

static uint32_t cal_crc32(const uint8_t *data, size_t len) {
    uint32_t crc = 0xffffffffu;
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++) crc = (crc & 1u) ? (crc >> 1) ^ 0xedb88320u : (crc >> 1);
    }
    return ~crc;
}

static void put32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static uint32_t get32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void put_f32(uint8_t *p, float f) {
    uint32_t u = 0;
    memcpy(&u, &f, sizeof u);
    put32(p, u);
}

static float get_f32(const uint8_t *p) {
    uint32_t u = get32(p);
    float f = 0.0f;
    memcpy(&f, &u, sizeof f);
    return f;
}

static float clampf_cal(float v, float lo, float hi) {
    return v < lo ? lo : v > hi ? hi : v;
}

bool p_imu_cal_values_valid(const float accel_bias[3], const float gyro_bias[3]) {
    if (!accel_bias || !gyro_bias) return false;
    for (unsigned i = 0; i < 3; i++) {
        if (!isfinite(accel_bias[i]) || !isfinite(gyro_bias[i])) return false;
        if (fabsf(accel_bias[i]) > P_IMU_CAL_MAX_ACCEL_BIAS_G) return false;
        if (fabsf(gyro_bias[i]) > P_IMU_CAL_MAX_GYRO_BIAS_DPS) return false;
    }
    return true;
}

void p_imu_cal_clear(p_imu_cal_t *cal) {
    if (!cal) return;
    memset(cal, 0, sizeof *cal);
}

size_t p_imu_cal_encode(const p_imu_cal_t *cal, uint8_t *out, size_t cap) {
    if (!cal || !out || cap < P_IMU_CAL_SAVE_BYTES) return 0;
    if (cal->valid && !p_imu_cal_values_valid(cal->accel_bias, cal->gyro_bias)) return 0;
    memset(out, 0, P_IMU_CAL_SAVE_BYTES);
    memcpy(out, "IC01", 4);
    out[4] = 1u;
    out[5] = (uint8_t)((cal->valid ? 1u : 0u) | (cal->has_accel ? 2u : 0u));
    for (unsigned i = 0; i < 3; i++) {
        put_f32(out + 8u + i * 4u, cal->valid ? cal->accel_bias[i] : 0.0f);
        put_f32(out + 20u + i * 4u, cal->valid ? cal->gyro_bias[i] : 0.0f);
    }
    put32(out + 32u, cal_crc32(out, 32u));
    return P_IMU_CAL_SAVE_BYTES;
}

bool p_imu_cal_decode(p_imu_cal_t *cal, const uint8_t *in, size_t len) {
    if (!cal || !in || len != P_IMU_CAL_SAVE_BYTES) return false;
    if (memcmp(in, "IC01", 4) != 0 || in[4] != 1u) return false;
    if (get32(in + 32u) != cal_crc32(in, 32u)) return false;
    uint8_t flags = in[5];
    if ((flags & ~3u) != 0u) return false;
    bool valid = (flags & 1u) != 0u;
    bool has_accel = (flags & 2u) != 0u;
    float ab[3], gb[3];
    for (unsigned i = 0; i < 3; i++) {
        ab[i] = get_f32(in + 8u + i * 4u);
        gb[i] = get_f32(in + 20u + i * 4u);
    }
    if (valid && !p_imu_cal_values_valid(ab, gb)) return false;
    memset(cal, 0, sizeof *cal);
    cal->valid = valid;
    cal->has_accel = valid && has_accel;
    if (valid) {
        memcpy(cal->accel_bias, ab, sizeof ab);
        memcpy(cal->gyro_bias, gb, sizeof gb);
    }
    cal->save_dirty = false;
    return true;
}

void p_imu_runtime_cal_init(p_imu_runtime_cal_t *rt, const p_imu_cal_t *persisted) {
    if (!rt) return;
    memset(rt, 0, sizeof *rt);
    if (persisted && persisted->valid &&
        p_imu_cal_values_valid(persisted->accel_bias, persisted->gyro_bias)) {
        rt->persisted_valid = true;
        rt->has_accel = persisted->has_accel;
        memcpy(rt->accel_bias, persisted->accel_bias, sizeof rt->accel_bias);
        memcpy(rt->gyro_bias, persisted->gyro_bias, sizeof rt->gyro_bias);
    }
}

static void zupt_seed(p_imu_runtime_cal_t *rt, uint32_t now_ms,
                      const float raw_a[3], const float raw_g[3]) {
    rt->window_active = true;
    rt->window_start_ms = now_ms;
    rt->last_ms = now_ms;
    rt->samples = 1u;
    for (unsigned i = 0; i < 3; i++) {
        rt->sum_g[i] = raw_g[i];
        rt->min_g[i] = rt->max_g[i] = raw_g[i];
        rt->min_a[i] = rt->max_a[i] = raw_a[i];
    }
}

void p_imu_runtime_cal_apply(p_imu_runtime_cal_t *rt, uint32_t now_ms,
                             const float raw_a[3], const float raw_g[3],
                             float out_a[3], float out_g[3]) {
    if (!rt || !raw_a || !raw_g || !out_a || !out_g) return;
    bool finite_ok = true;
    for (unsigned i = 0; i < 3; i++) {
        if (!isfinite(raw_a[i]) || !isfinite(raw_g[i])) finite_ok = false;
    }
    if (!finite_ok) {
        rt->window_active = false;
        for (unsigned i = 0; i < 3; i++) { out_a[i] = raw_a[i]; out_g[i] = raw_g[i]; }
        return;
    }

    float g_norm = sqrtf(raw_a[0] * raw_a[0] + raw_a[1] * raw_a[1] + raw_a[2] * raw_a[2]);
    bool grav_ok = g_norm >= 0.80f && g_norm <= 1.22f;
    uint32_t dt = rt->window_active ? (now_ms - rt->last_ms) : 0u;
    if (!grav_ok) {
        rt->window_active = false;
    } else if (!rt->window_active || dt > 120u) {
        zupt_seed(rt, now_ms, raw_a, raw_g);
    } else {
        rt->last_ms = now_ms;
        bool still = true;
        for (unsigned i = 0; i < 3; i++) {
            if (raw_g[i] < rt->min_g[i]) rt->min_g[i] = raw_g[i];
            if (raw_g[i] > rt->max_g[i]) rt->max_g[i] = raw_g[i];
            if (raw_a[i] < rt->min_a[i]) rt->min_a[i] = raw_a[i];
            if (raw_a[i] > rt->max_a[i]) rt->max_a[i] = raw_a[i];
            if (rt->max_g[i] - rt->min_g[i] > 3.5f) still = false;
            if (rt->max_a[i] - rt->min_a[i] > 0.055f) still = false;
        }
        if (!still) {
            zupt_seed(rt, now_ms, raw_a, raw_g);
        } else {
            for (unsigned i = 0; i < 3; i++) rt->sum_g[i] += raw_g[i];
            if (rt->samples < UINT16_MAX) rt->samples++;
            uint32_t elapsed = now_ms - rt->window_start_ms;
            if (rt->samples >= 20u && elapsed >= 450u) {
                float mean_g[3];
                bool sane = true;
                for (unsigned i = 0; i < 3; i++) {
                    mean_g[i] = rt->sum_g[i] / (float)rt->samples;
                    if (!isfinite(mean_g[i]) || fabsf(mean_g[i]) > P_IMU_CAL_MAX_GYRO_BIAS_DPS) sane = false;
                }
                if (sane) {
                    float alpha = (!rt->persisted_valid && !rt->gyro_auto_locked) ? 1.0f : 0.35f;
                    for (unsigned i = 0; i < 3; i++) {
                        rt->gyro_bias[i] += alpha * (mean_g[i] - rt->gyro_bias[i]);
                    }
                    rt->gyro_auto_locked = true;
                }
                zupt_seed(rt, now_ms, raw_a, raw_g);
            }
        }
    }

    for (unsigned i = 0; i < 3; i++) {
        out_a[i] = rt->has_accel ? (raw_a[i] - rt->accel_bias[i]) : raw_a[i];
        out_g[i] = raw_g[i] - rt->gyro_bias[i];
    }
}

void p_imu_flat_cal_reset(p_imu_flat_cal_t *fc, bool start_done) {
    if (!fc) return;
    memset(fc, 0, sizeof *fc);
    fc->phase = start_done ? P_CAL_DONE : P_CAL_IDLE;
    fc->progress_pct = start_done ? 100u : 0u;
}

void p_imu_flat_cal_begin(p_imu_flat_cal_t *fc, uint64_t now_ms) {
    if (!fc) return;
    fc->phase = P_CAL_SETTLING;
    fc->progress_pct = 0u;
    fc->moved_warning = false;
    fc->not_flat_warning = false;
    fc->error_warning = false;
    fc->phase_start_ms = now_ms;
    fc->last_sample_ms = now_ms;
    fc->samples = 0u;
}

static void flat_seed_window(p_imu_flat_cal_t *fc, uint64_t now_ms,
                             const float raw_a[3], const float raw_g[3]) {
    fc->phase_start_ms = now_ms;
    fc->last_sample_ms = now_ms;
    fc->samples = 1u;
    for (unsigned i = 0; i < 3; i++) {
        fc->sum_a[i] = raw_a[i];
        fc->sum_g[i] = raw_g[i];
        fc->min_a[i] = fc->max_a[i] = raw_a[i];
        fc->min_g[i] = fc->max_g[i] = raw_g[i];
    }
}

bool p_imu_flat_cal_sample(p_imu_flat_cal_t *fc, uint64_t now_ms,
                           const float raw_a[3], const float raw_g[3],
                           float cal_roll, float cal_pitch, bool cal_valid,
                           p_imu_cal_t *out_cal) {
    if (!fc || !raw_a || !raw_g) return false;
    for (unsigned i = 0; i < 3; i++) {
        if (!isfinite(raw_a[i]) || !isfinite(raw_g[i])) return false;
    }

    /* Update live spirit-level bubble (screen frame: +x right, +y down). */
    const float rad = 0.017453292519943295f;
    float norm = sqrtf(raw_a[0] * raw_a[0] + raw_a[1] * raw_a[1] + raw_a[2] * raw_a[2]);
    if (cal_valid && isfinite(cal_roll) && isfinite(cal_pitch) &&
        (fc->phase == P_CAL_DONE || fc->phase == P_CAL_IDLE)) {
        fc->pose_valid = true;
        fc->bubble_x = clampf_cal(cal_roll / 25.0f, -1.0f, 1.0f);
        fc->bubble_y = clampf_cal(-cal_pitch / 25.0f, -1.0f, 1.0f);
        fc->tilt_deg = hypotf(cal_roll, cal_pitch);
    } else if (norm > 0.2f) {
        /* Raw screen-frame vector: a_scr = {raw_a[1], raw_a[0], -raw_a[2]}. */
        float sx = raw_a[1] / norm;
        float sy = raw_a[0] / norm;
        float sz = -raw_a[2] / norm;
        float yz = hypotf(sy, sz);
        float raw_roll = atan2f(-sx, yz) / rad;
        float raw_pitch = (yz > 0.045f) ? (atan2f(-sy, sz) / rad) : 0.0f;
        fc->pose_valid = true;
        fc->bubble_x = clampf_cal(raw_roll / 25.0f, -1.0f, 1.0f);
        fc->bubble_y = clampf_cal(-raw_pitch / 25.0f, -1.0f, 1.0f);
        fc->tilt_deg = acosf(clampf_cal(sz, -1.0f, 1.0f)) / rad;
    }
    /* Never auto-start: stay in IDLE or DONE until user explicitly presses Start. */
    if (fc->phase == P_CAL_IDLE || fc->phase == P_CAL_DONE) return false;

    /* Screen-up flat table check: within ~12 deg of horizontal, gravity ~1g. */
    float xy = hypotf(raw_a[0], raw_a[1]);
    bool is_flat = (norm >= 0.82f && norm <= 1.20f && raw_a[2] < -0.78f && xy <= 0.21f * norm);

    uint64_t elapsed = now_ms >= fc->phase_start_ms ? (now_ms - fc->phase_start_ms) : 0u;
    if (fc->phase == P_CAL_SETTLING) {
        /* 800 ms hands-off grace period after pressing Start so button release settles. */
        fc->progress_pct = 0u;
        fc->last_sample_ms = now_ms;
        if (elapsed >= CAL_SETTLE_MS) {
            if (!is_flat) {
                fc->phase = P_CAL_IDLE;
                fc->not_flat_warning = true;
                fc->samples = 0u;
                return false;
            }
            fc->phase = P_CAL_SAMPLING;
            flat_seed_window(fc, now_ms, raw_a, raw_g);
        }
        return false;
    }

    /* P_CAL_SAMPLING: strict flatness + stillness over 2000 ms (>= 50 samples). */
    uint64_t dt = now_ms >= fc->last_sample_ms ? (now_ms - fc->last_sample_ms) : 0u;
    if (!is_flat) {
        fc->phase = P_CAL_IDLE;
        fc->progress_pct = 0u;
        fc->not_flat_warning = true;
        fc->samples = 0u;
        return false;
    }
    bool still = dt <= 150u;
    if (still) {
        for (unsigned i = 0; i < 3; i++) {
            if (raw_a[i] < fc->min_a[i]) fc->min_a[i] = raw_a[i];
            if (raw_a[i] > fc->max_a[i]) fc->max_a[i] = raw_a[i];
            if (raw_g[i] < fc->min_g[i]) fc->min_g[i] = raw_g[i];
            if (raw_g[i] > fc->max_g[i]) fc->max_g[i] = raw_g[i];
            if (fc->max_a[i] - fc->min_a[i] > 0.045f) still = false;
            if (fc->max_g[i] - fc->min_g[i] > 3.2f) still = false;
        }
    }
    if (!still) {
        fc->phase = P_CAL_IDLE;
        fc->progress_pct = 0u;
        fc->moved_warning = true;
        fc->samples = 0u;
        return false;
    }

    fc->last_sample_ms = now_ms;
    for (unsigned i = 0; i < 3; i++) {
        fc->sum_a[i] += raw_a[i];
        fc->sum_g[i] += raw_g[i];
    }
    if (fc->samples < UINT16_MAX) fc->samples++;

    elapsed = now_ms >= fc->phase_start_ms ? (now_ms - fc->phase_start_ms) : 0u;
    unsigned pct = (unsigned)((elapsed * 100u) / CAL_SAMPLE_MS);
    if (pct > 99u) pct = 99u;
    fc->progress_pct = (uint8_t)pct;

    if (elapsed >= CAL_SAMPLE_MS && fc->samples >= CAL_MIN_SAMPLES) {
        float ab[3], gb[3];
        float inv = 1.0f / (float)fc->samples;
        ab[0] = fc->sum_a[0] * inv;
        ab[1] = fc->sum_a[1] * inv;
        ab[2] = fc->sum_a[2] * inv + 1.0f; /* Screen-up flat table expects sensor Z = -1.0g */
        gb[0] = fc->sum_g[0] * inv;
        gb[1] = fc->sum_g[1] * inv;
        gb[2] = fc->sum_g[2] * inv;
        if (!p_imu_cal_values_valid(ab, gb)) {
            fc->phase = P_CAL_IDLE;
            fc->progress_pct = 0u;
            fc->error_warning = true;
            fc->samples = 0u;
            return false;
        }
        if (out_cal) {
            out_cal->valid = true;
            out_cal->has_accel = true;
            out_cal->save_dirty = true;
            memcpy(out_cal->accel_bias, ab, sizeof ab);
            memcpy(out_cal->gyro_bias, gb, sizeof gb);
        }
        fc->phase = P_CAL_DONE;
        fc->progress_pct = 100u;
        fc->moved_warning = false;
        fc->not_flat_warning = false;
        fc->error_warning = false;
        fc->bubble_x = 0.0f;
        fc->bubble_y = 0.0f;
        fc->tilt_deg = 0.0f;
        return true;
    }
    return false;
}
