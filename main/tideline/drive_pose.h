#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <math.h>

/* QMI8658A board mounting: screen X = sensor Y, Y = sensor X,
 * Z out of the display = -sensor Z. The same right-handed transform applies
 * to angular velocity. The state is the earth-up unit vector in screen axes.
 * A turn of the wrist changes its coordinates by -omega x up, even when
 * the user's neutral grip is inclined and the screen-normal gyro matters. */
typedef struct {
    float up[3];
    float roll, pitch;
    uint32_t ms;
    bool initialized;
} drive_pose_t;

static inline bool drive_pose_sample(drive_pose_t *s, uint32_t ms,
                                     const float accel_g[3], const float gyro_dps[3]) {
    const float rad = 0.017453292519943295f;
    const float a[] = {accel_g[1], accel_g[0], -accel_g[2]};
    const float w[] = {gyro_dps[1]*rad, gyro_dps[0]*rad, -gyro_dps[2]*rad};
    float g = sqrtf(a[0]*a[0] + a[1]*a[1] + a[2]*a[2]);
    float omega = sqrtf(w[0]*w[0] + w[1]*w[1] + w[2]*w[2]);
    if (!isfinite(g) || !isfinite(omega)) return false;
    const bool gravity_ok = g >= 0.81f && g <= 1.20f;
    uint32_t elapsed = ms - s->ms;
    if (!s->initialized || elapsed > 120) {
        /* An impact or free fall cannot supply a neutral pose after reconnect. */
        s->initialized = false;
        if (!gravity_ok) return false;
        for (unsigned i = 0; i < 3; i++) s->up[i] = a[i] / g;
        s->pitch = 0;
        s->initialized = true;
    } else {
        float dt = elapsed * 0.001f;
        if (omega > 0.00001f) {
            float x = s->up[0], y = s->up[1], z = s->up[2];
            float u = w[0]/omega, v = w[1]/omega, k = w[2]/omega;
            float co = cosf(omega*dt), si = sinf(omega*dt);
            float parallel = (x*u + y*v + z*k) * (1.0f-co);
            s->up[0] = co*x + si*(y*k-z*v) + u*parallel;
            s->up[1] = co*y + si*(z*u-x*k) + v*parallel;
            s->up[2] = co*z + si*(x*v-y*u) + k*parallel;
        }
        if (gravity_ok) {
            float correction = 1.0f - expf(-4.0f*dt);
            for (unsigned i = 0; i < 3; i++)
                s->up[i] += correction * (a[i]/g - s->up[i]);
        }
        float norm = sqrtf(s->up[0]*s->up[0] + s->up[1]*s->up[1] + s->up[2]*s->up[2]);
        for (unsigned i = 0; i < 3; i++) s->up[i] /= norm;
    }
    s->ms = ms;
    float yz = hypotf(s->up[1], s->up[2]);
    /* Right edge lowered -> positive roll; top edge lowered -> positive pitch.
     * At exactly +/-90 degrees of bank, gravity cannot resolve pitch.
     * Hold the last pitch during that physical singularity. */
    s->roll = atan2f(-s->up[0], yz) / rad;
    if (yz > 0.045f) s->pitch = atan2f(-s->up[1], s->up[2]) / rad;
    return true;
}
