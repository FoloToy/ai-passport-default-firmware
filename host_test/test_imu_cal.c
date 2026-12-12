#include "passport_imu_cal.h"
#include "tideline/drive_pose.h"
#include "tideline/stroke.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static void test_zupt_high_bias_auto_lock(void) {
    /* Simulate a QMI8658A board with severe 42 dps gyro bias and 0.04g accel offset. */
    p_imu_runtime_cal_t rt;
    p_imu_runtime_cal_init(&rt, NULL);
    const float raw_a[3] = {0.02f, -0.03f, -1.0f};
    const float raw_g[3] = {42.0f, -18.5f, 11.2f};
    float out_a[3] = {0}, out_g[3] = {0};

    uint32_t ms = 1000;
    for (int i = 0; i < 15; i++) {
        p_imu_runtime_cal_apply(&rt, ms, raw_a, raw_g, out_a, out_g);
        ms += 20;
    }
    assert(!rt.gyro_auto_locked);

    for (int i = 0; i < 15; i++) {
        float noisy_g[3] = {
            raw_g[0] + ((i & 1) ? 0.4f : -0.4f),
            raw_g[1] + ((i & 1) ? -0.3f : 0.3f),
            raw_g[2]
        };
        p_imu_runtime_cal_apply(&rt, ms, raw_a, noisy_g, out_a, out_g);
        ms += 20;
    }
    assert(rt.gyro_auto_locked);
    assert(fabsf(out_g[0]) < 1.0f && fabsf(out_g[1]) < 1.0f && fabsf(out_g[2]) < 1.0f);

    /* Verify stroke detector now calibrates smoothly even though raw_g was 42 dps (> 35 dps limit)! */
    stroke_detector_t sd = {0};
    stroke_t shot = {0};
    for (int i = 0; i < 25; i++) {
        p_imu_runtime_cal_apply(&rt, ms, raw_a, raw_g, out_a, out_g);
        int load = (int)lroundf(1000.f * sqrtf(out_a[0]*out_a[0] + out_a[1]*out_a[1] + out_a[2]*out_a[2]));
        stroke_sample(&sd, ms, (int)out_g[1], (int)out_g[0], -(int)out_g[2], load, (int)lroundf(1000.f * out_a[2]), &shot);
        ms += 20;
    }
    assert(sd.calibrated && "ZUPT-compensated gyro must let stroke detector calibrate on high-bias boards");
}

static void test_flat_table_manual_start_and_rejections(void) {
    p_imu_flat_cal_t fc;
    p_imu_flat_cal_reset(&fc, false);
    assert(fc.phase == P_CAL_IDLE);

    p_imu_cal_t cal = {0};
    uint64_t ms = 5000;

    /* Even when held flat, IDLE must NEVER auto-start calibration! */
    const float flat_a[3] = {0.06f, -0.04f, -1.03f};
    const float flat_g[3] = {15.0f, -9.0f, 4.0f};
    for (int i = 0; i < 60; i++) {
        assert(!p_imu_flat_cal_sample(&fc, ms, flat_a, flat_g, 0, 0, false, &cal));
        ms += 20;
    }
    assert(fc.phase == P_CAL_IDLE && !cal.valid);

    /* Press Start while tilted (~35 deg): after 800ms settle, must abort with not_flat_warning! */
    const float tilted_a[3] = {0.57f, 0.0f, -0.82f};
    p_imu_flat_cal_begin(&fc, ms);
    assert(fc.phase == P_CAL_SETTLING);
    for (int i = 0; i < 50 && fc.phase != P_CAL_IDLE; i++) {
        assert(!p_imu_flat_cal_sample(&fc, ms, tilted_a, flat_g, 0, 0, false, &cal));
        ms += 20;
    }
    assert(fc.phase == P_CAL_IDLE && fc.not_flat_warning && !cal.valid);

    /* Press Start while flat, shake during 800ms settle (ignored!), then bump during sampling -> aborts! */
    p_imu_flat_cal_begin(&fc, ms);
    const float button_shake_g[3] = {60.0f, -40.0f, 30.0f};
    for (int i = 0; i < 20; i++) { /* first 400ms: hand leaving button */
        assert(!p_imu_flat_cal_sample(&fc, ms, flat_a, button_shake_g, 0, 0, false, &cal));
        ms += 20;
    }
    assert(fc.phase == P_CAL_SETTLING);
    for (int i = 0; i < 35; i++) { /* finish settle + enter sampling */
        assert(!p_imu_flat_cal_sample(&fc, ms, flat_a, flat_g, 0, 0, false, &cal));
        ms += 20;
    }
    assert(fc.phase == P_CAL_SAMPLING && fc.progress_pct > 0);
    const float bumped_g[3] = {45.0f, -9.0f, 4.0f};
    assert(!p_imu_flat_cal_sample(&fc, ms, flat_a, bumped_g, 0, 0, false, &cal));
    assert(fc.phase == P_CAL_IDLE && fc.moved_warning && fc.progress_pct == 0);
    ms += 20;

    /* Press Start while flat and leave untouched for 0.8s settle + 2.0s sampling -> succeeds! */
    p_imu_flat_cal_begin(&fc, ms);
    bool done = false;
    for (int i = 0; i < 180 && !done; i++) {
        done = p_imu_flat_cal_sample(&fc, ms, flat_a, flat_g, 0, 0, false, &cal);
        ms += 20;
    }
    assert(done && fc.phase == P_CAL_DONE && fc.progress_pct == 100 && cal.valid && cal.has_accel && cal.save_dirty);
    assert(fabsf(cal.accel_bias[0] - 0.06f) < 0.002f);
    assert(fabsf(cal.accel_bias[1] + 0.04f) < 0.002f);
    assert(fabsf(cal.accel_bias[2] + 0.03f) < 0.002f);
    assert(fabsf(cal.gyro_bias[0] - 15.0f) < 0.05f);
    assert(fabsf(cal.gyro_bias[1] + 9.0f) < 0.05f);
    assert(fabsf(cal.gyro_bias[2] - 4.0f) < 0.05f);

    /* Applying saved calibration makes flat table read ~0 roll / ~0 pitch in drive_pose! */
    p_imu_runtime_cal_t rt;
    p_imu_runtime_cal_init(&rt, &cal);
    drive_pose_t pose = {0};
    for (int i = 0; i < 20; i++) {
        float oa[3], og[3];
        p_imu_runtime_cal_apply(&rt, (uint32_t)ms, flat_a, flat_g, oa, og);
        assert(drive_pose_sample(&pose, (uint32_t)ms, oa, og));
        ms += 20;
    }
    assert(fabsf(pose.roll) < 0.2f && fabsf(pose.pitch) < 0.2f);
}

static void test_encode_decode_and_crc(void) {
    p_imu_cal_t src = {
        .valid = true,
        .has_accel = true,
        .save_dirty = true,
        .accel_bias = {0.05f, -0.03f, 0.02f},
        .gyro_bias = {12.5f, -7.25f, 1.5f}
    };
    uint8_t blob[P_IMU_CAL_SAVE_BYTES] = {0};
    assert(p_imu_cal_encode(&src, blob, sizeof blob) == P_IMU_CAL_SAVE_BYTES);

    p_imu_cal_t dst = {0};
    assert(p_imu_cal_decode(&dst, blob, sizeof blob));
    assert(dst.valid && dst.has_accel && !dst.save_dirty);
    assert(fabsf(dst.accel_bias[0] - 0.05f) < 1e-6f);
    assert(fabsf(dst.gyro_bias[1] + 7.25f) < 1e-6f);

    blob[14] ^= 0x01;
    assert(!p_imu_cal_decode(&dst, blob, sizeof blob));

    p_imu_cal_t bad = src;
    bad.gyro_bias[0] = 150.0f;
    assert(p_imu_cal_encode(&bad, blob, sizeof blob) == 0);
}

int main(void) {
    test_zupt_high_bias_auto_lock();
    test_flat_table_manual_start_and_rejections();
    test_encode_decode_and_crc();
    puts("imu_cal: ZUPT high-bias lock, manual-start flat 6-axis calibration, and NVS codec passed");
    return 0;
}
