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
