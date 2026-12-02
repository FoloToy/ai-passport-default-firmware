#pragma once
#include <stdbool.h>
#include <stdint.h>
#include <math.h>

typedef struct { float angle; uint32_t time; bool initialized; } steering_t;

/* Screen facing upwards. Native Y is screen X, native X gyro measures pitch.
 * Gravity anchors a held turn, gyro responds through short linear accelerations. */
static inline void steering_sample(steering_t *s, uint32_t now, const float a[3], float rate) {
    const float norm=a[0]*a[0]+a[1]*a[1]+a[2]*a[2];
    const float gravity=57.29578f*atan2f(-a[1],hypotf(a[0],a[2]));
    const uint32_t elapsed=now-s->time;
    if (!s->initialized || elapsed>120) {
        s->angle=gravity;
        s->initialized=true;
    } else {
        float dt=0.001f*elapsed;
        s->angle+=dt*rate;
        if (norm>0.65f && norm<1.45f)
            s->angle+=(gravity-s->angle)*(1.0f-expf(-dt*6.0f));
        s->angle=fmaxf(-90.0f,fminf(90.0f,s->angle));
    }
    s->time=now;
}
