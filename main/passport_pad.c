#include "passport_pad.h"
#include <math.h>
#include <string.h>

static bool badminton_sample(p_pad_motion_t *state, uint32_t ms,
                             const float a[3], const float g[3], p_pad_packet_t *packet) {
    stroke_detector_t *d=&state->badminton;
    stroke_t shot;
    int load = lroundf(1000.f * sqrtf(a[0]*a[0] + a[1]*a[1] + a[2]*a[2]));
    if (!stroke_sample(d, ms, (int)g[1], (int)g[0], -(int)g[2], load,
                       lroundf(1000.f*a[2]), &shot)) return false;
    unsigned speed = (unsigned)lroundf(fminf(2000.f, fmaxf(0.f, d->speed)));
    *packet = (p_pad_packet_t){{PAD_SWING, (uint8_t)speed, (uint8_t)(speed >> 8),
                                (uint8_t)(127 + lroundf(127.f * shot.aim))}, 4};
    return true;
}

p_pad_drive_t p_pad_motion_sample(p_pad_motion_t *d,uint32_t ms,const float a[3],const float g[3],p_pad_packet_t *stroke){
    badminton_sample(d,ms,a,g,stroke);
    steering_sample(&d->wheel,ms,a,g[0]);
    bool axes_valid=drive_pose_sample(&d->pose,ms,a,g);
    p_pad_drive_t out={.sampled_at=ms,.valid=isfinite(d->wheel.angle),.wheel=d->wheel.angle,
                       .axes_valid=axes_valid,.roll=d->pose.roll,.pitch=d->pose.pitch,.raw_valid=true};
    /* Screen frame, the same mapping the stroke detector uses above. */
    const float screen_a[3]={a[1],a[0],-a[2]},screen_g[3]={g[1],g[0],-g[2]};
    for(unsigned i=0;i<3;i++){
        float mg=fmaxf(-32767.f,fminf(32767.f,1000.f*screen_a[i])),dps=fmaxf(-32767.f,fminf(32767.f,screen_g[i]));
        if(!isfinite(mg)||!isfinite(dps)){out.raw_valid=false;mg=dps=0;}
        out.accel_mg[i]=(int16_t)lroundf(mg);out.gyro_dps[i]=(int16_t)lroundf(dps);
    }
    return out;
}

p_pad_packet_t p_pad_drive_packet(const p_pad_drive_t *d,uint8_t mode,uint8_t held,uint32_t now) {
    p_pad_packet_t packet={0};
    bool dual=mode==PAD_RACE_AXES;
    bool valid=(dual?d->axes_valid:d->valid) && now-d->sampled_at<=120;
    float roll=valid?(dual?d->roll:d->wheel):0, pitch=valid&&dual?d->pitch:0;
    packet.length=pad_drive_encode(packet.bytes,mode,lroundf(roll*100.f),lroundf(pitch*100.f),held,valid);
    return packet;
}
p_pad_packet_t p_pad_motion_packet(const p_pad_drive_t *d,uint8_t held,uint32_t now) {
    p_pad_packet_t packet={0};
    packet.length=(uint8_t)pad_motion_encode(packet.bytes,d->accel_mg,d->gyro_dps,held,d->raw_valid && now-d->sampled_at<=120);
    return packet;
}

bool p_pad_lease_expired(const p_pad_session_t *s, uint32_t now) {
    /* A BLE write can land just after the app task sampled its clock. */
    return s->slot && (int32_t)(now - s->renewed_at) > 15000;
}
static void expire(p_pad_session_t *s, uint32_t now) {
    if (p_pad_lease_expired(s,now)) *s = (p_pad_session_t){0};
}
bool p_pad_write(p_pad_session_t *s, const uint8_t *data, size_t length, uint32_t now) {
    expire(s, now);
    if (pad_release(data,length)) {
        bool had=s->slot!=0;
        *s = (p_pad_session_t){0};
        return had;
    }
    int mode=pad_claim_mode(data,length);
    if (mode>=0) {
        if (s->slot != data[2] || s->mode!=mode) *s = (p_pad_session_t){.claimed_at=now};
        s->mode=mode;
        s->slot = data[2];
        s->ack = true;
        s->renewed_at = now;
        return true;
    }
    if (!s->slot) return false;
    int layout=pad_layout_write(&s->layout_writer,data,length,&s->layout);
    if (layout) return layout==2;
    if (pad_values_write(data,length,s->values)) return true;
    if (!pad_screen_write(&s->writer, data, length, &s->screen)) return false;
    s->has_screen = true;
    return true;
}
p_pad_packet_t p_pad_status(p_pad_session_t *s, uint32_t now, bool sensor, bool calibrated) {
    expire(s, now);
    uint8_t flags = pad_status_flags(sensor,sensor && calibrated,false,s->mode);
    if (!s->slot || (!s->ack && flags == s->last_flags && (int32_t)(now - s->last_status) < 1000))
        return (p_pad_packet_t){0};
    s->ack = false;
    s->last_flags = flags;
    s->last_status = now;
    return (p_pad_packet_t){{PAD_CLAIM, PAD_VERSION, s->slot, flags}, 4};
}
