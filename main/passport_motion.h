#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef enum { P_SENSOR_STARTING, P_SENSOR_READY, P_SENSOR_MISSING } p_sensor_status_t;
typedef struct {
    bool seeded, previous_shake, armed;
    uint8_t impulse_samples;
    uint32_t last_ms, quiet_ms, onset_ms;
    float last_accel[3];
} p_motion_filter_t;
typedef struct {
    unsigned shake_ms;
    bool moving, lifted;
    uint32_t onset_ms;
} p_motion_event_t;
/* Device coordinates are arbitrary. Never bridge missing samples or feed a
 * pickup carried through the cue twice. The timestamp belongs to the gesture. */
p_motion_event_t p_motion_sample(p_motion_filter_t *filter,uint32_t now,
                                 const float accel_g[3],const float gyro_dps[3]);

/* One count per vigorous jolt: |a| leaves 1 g by 0.8 g, then must settle within
 * 0.35 g (and 70 ms pass) before the next. Fits the +/-4 g accelerometer range. */
typedef struct { bool armed; uint32_t last_ms; } p_shake_counter_t;
bool p_shake_count(p_shake_counter_t *counter,uint32_t now,const float accel_g[3]);

/* Which way the screen faces, from gravity alone; 0 while moving or on edge. */
typedef enum { P_FACE_UNKNOWN=0, P_FACE_UP=1, P_FACE_DOWN=2 } p_face_t;
p_face_t p_face_from_accel(const float accel_g[3]);
