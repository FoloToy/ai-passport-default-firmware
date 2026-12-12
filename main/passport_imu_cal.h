#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define P_IMU_CAL_SAVE_BYTES 36u
#define P_IMU_CAL_MAX_GYRO_BIAS_DPS 80.0f
#define P_IMU_CAL_MAX_ACCEL_BIAS_G 0.25f

typedef struct {
    bool valid;
    bool has_accel;
    bool save_dirty;
    float accel_bias[3]; /* g, subtracted from raw sensor accel_g */
    float gyro_bias[3];  /* deg/s, subtracted from raw sensor gyro_dps */
} p_imu_cal_t;

/* Runtime calibration + automatic stationary gyro zero-rate tracking (ZUPT). */
typedef struct {
    bool persisted_valid;
    bool has_accel;
    bool gyro_auto_locked;
    float accel_bias[3];
    float gyro_bias[3];

    bool window_active;
    uint32_t window_start_ms;
    uint32_t last_ms;
    uint16_t samples;
    float sum_g[3];
    float min_g[3], max_g[3];
    float min_a[3], max_a[3];
} p_imu_runtime_cal_t;

typedef enum {
    P_CAL_IDLE = 0,
    P_CAL_SETTLING,
    P_CAL_SAMPLING,
    P_CAL_DONE
} p_cal_phase_t;

/* Explicit-start screen-up flat-table 6-axis calibration state machine.
 * Never auto-triggers while held in hand: user lays device flat and presses Start,
 * then gets an 800 ms hands-off settle delay followed by 2000 ms steady sampling. */
typedef struct {
    p_cal_phase_t phase;
    uint8_t progress_pct;
    bool moved_warning;
    bool not_flat_warning;
    bool error_warning;
    bool pose_valid;
    float bubble_x, bubble_y; /* -1..+1 for live spirit-level display */
    float tilt_deg;

    uint64_t phase_start_ms;
    uint64_t last_sample_ms;
    uint16_t samples;
    float sum_a[3], sum_g[3];
    float min_a[3], max_a[3];
    float min_g[3], max_g[3];
} p_imu_flat_cal_t;

bool p_imu_cal_values_valid(const float accel_bias[3], const float gyro_bias[3]);
void p_imu_cal_clear(p_imu_cal_t *cal);
size_t p_imu_cal_encode(const p_imu_cal_t *cal, uint8_t *out, size_t cap);
bool p_imu_cal_decode(p_imu_cal_t *cal, const uint8_t *in, size_t len);

void p_imu_runtime_cal_init(p_imu_runtime_cal_t *rt, const p_imu_cal_t *persisted);
void p_imu_runtime_cal_apply(p_imu_runtime_cal_t *rt, uint32_t now_ms,
                             const float raw_a[3], const float raw_g[3],
                             float out_a[3], float out_g[3]);

void p_imu_flat_cal_reset(p_imu_flat_cal_t *fc, bool start_done);
void p_imu_flat_cal_begin(p_imu_flat_cal_t *fc, uint64_t now_ms);
/* Returns true on the transition into P_CAL_DONE with a validated calibration in *out_cal. */
bool p_imu_flat_cal_sample(p_imu_flat_cal_t *fc, uint64_t now_ms,
                           const float raw_a[3], const float raw_g[3],
                           float cal_roll, float cal_pitch, bool cal_valid,
                           p_imu_cal_t *out_cal);
