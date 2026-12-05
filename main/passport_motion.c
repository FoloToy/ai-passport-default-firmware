#include "passport_motion.h"
#include <string.h>
#include <math.h>

bool p_shake_count(p_shake_counter_t *c,uint32_t now,const float a[3]) {
    float deviation=fabsf(sqrtf(a[0]*a[0]+a[1]*a[1]+a[2]*a[2])-1.0f);
    if(!c->armed) {
        if(deviation<0.35f && now-c->last_ms>=70)c->armed=true;
        return false;
    }
    if(deviation<0.8f)return false;
    c->armed=false;c->last_ms=now;
    return true;
}
/* The sensor's z axis points into the panel: screen up reads about -1 g. */
p_face_t p_face_from_accel(const float a[3]) {
    float magnitude=sqrtf(a[0]*a[0]+a[1]*a[1]+a[2]*a[2]);
    if(magnitude<0.85f || magnitude>1.15f)return P_FACE_UNKNOWN;
    return a[2]< -0.8f ? P_FACE_UP : a[2]>0.8f ? P_FACE_DOWN : P_FACE_UNKNOWN;
}

p_motion_event_t p_motion_sample(p_motion_filter_t *f,uint32_t now,const float a[3],const float g[3]) {
    p_motion_event_t e={0};
    uint32_t dt=now-f->last_ms;
    if (!f->seeded || dt>65) {
        memset(f,0,sizeof *f);
        f->seeded=true;
        memcpy(f->last_accel,a,sizeof f->last_accel);
        f->last_ms=now;
        return e;
    }
    if (!dt) return e;
    float gravity=0, spin=0, change=0;
    for (int i=0;i<3;i++) {
        float delta=a[i]-f->last_accel[i];
        gravity+=a[i]*a[i]; spin+=g[i]*g[i]; change+=delta*delta;
    }
    memcpy(f->last_accel,a,sizeof f->last_accel);
    f->last_ms=now;
    bool moving=spin>55.f*55.f || gravity>1.29f || gravity<.74f || (change>.032f && (gravity<.95f || gravity>1.05f));
    e.moving=moving;
    if (moving && f->previous_shake) e.shake_ms=dt;
    f->previous_shake=moving;
    bool quiet=spin<32.f*32.f && gravity>.82f && gravity<1.21f && change<.022f;
    if (quiet) {
        if (f->quiet_ms<120) f->quiet_ms+=dt;
        if (f->quiet_ms>=100) f->armed=true;
        f->impulse_samples=0;
    } else {
        f->quiet_ms=0;
        bool impulse=gravity>1.75f || gravity<.53f || spin>130.f*130.f;
        if (f->armed && impulse) {
            if (f->impulse_samples++==0) f->onset_ms=now;
            if (f->impulse_samples>=2) {
                e.lifted=true; e.onset_ms=f->onset_ms;
                f->armed=false; f->impulse_samples=0;
            }
        } else f->impulse_samples=0;
    }
    return e;
}
