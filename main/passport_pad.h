#pragma once
#include "tideline/pad_protocol.h"
#include "tideline/stroke.h"
#include "passport_motion.h"

typedef struct { uint8_t bytes[7], length; } p_pad_packet_t;
#include "tideline/drive_pose.h"
#include "tideline/steering.h"
typedef struct { stroke_detector_t badminton; steering_t wheel; drive_pose_t pose; } p_pad_motion_t;
typedef struct { float wheel, roll, pitch; uint32_t sampled_at; bool valid, axes_valid; } p_pad_drive_t;
p_pad_packet_t p_pad_drive_packet(const p_pad_drive_t *, uint8_t mode, uint8_t held, uint32_t now);
p_pad_drive_t p_pad_motion_sample(p_pad_motion_t *,uint32_t,const float accel[3],const float gyro[3],p_pad_packet_t *stroke);
typedef struct { const char *title, *radio_prefix; } p_pad_profile_t;
extern const p_pad_profile_t p_pad_profiles[];
extern const unsigned p_pad_profile_count;

/* The wire session belongs to one encrypted, subscribed connection. */
typedef struct {
    uint8_t slot, mode, last_flags;
    bool ack, has_screen;
    uint32_t claimed_at, renewed_at, last_status;
    pad_screen_writer_t writer;
    pad_screen_t screen;
} p_pad_session_t;
bool p_pad_lease_expired(const p_pad_session_t *, uint32_t now);
bool p_pad_write(p_pad_session_t *, const uint8_t *, size_t, uint32_t now);
p_pad_packet_t p_pad_status(p_pad_session_t *, uint32_t now, bool sensor, bool calibrated);
typedef struct {
    uint32_t generation, claimed_at;
    char name[24];
    uint8_t slot, mode;
    bool advertising, failed, has_screen;
    pad_screen_t screen;
} p_pad_view_t;
