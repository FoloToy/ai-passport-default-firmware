#pragma once
#include "passport_pad.h"
#include "passport_imu_cal.h"
typedef enum { IMU_OFF, IMU_FORTUNE, IMU_DUEL, IMU_PROBE, IMU_PAD, IMU_TIMER, IMU_MAZE, IMU_CAL } p_imu_mode_t;
typedef struct {
    p_sensor_status_t status;
    unsigned shake_ms;
    uint32_t lift_ms,stroke_ms;
    bool lifted, moving;
    bool calibrated;
    bool raw_sample_valid;
    uint16_t shakes;   /* IMU_DUEL: jolts since the previous poll */
    uint8_t face;      /* IMU_TIMER: p_face_t */
    float raw_accel_g[3];
    float raw_gyro_dps[3];
    p_pad_packet_t stroke;
    p_pad_drive_t drive;
} p_imu_report_t;
void p_imu_set_calibration(const p_imu_cal_t *cal);
p_imu_report_t p_imu_poll(p_imu_mode_t mode);
bool p_imu_stop(void);
