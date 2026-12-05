#pragma once
#include "tideline/pad_protocol.h"
#include "tideline/stroke.h"
#include "passport_motion.h"

typedef struct { uint8_t bytes[16], length; } p_pad_packet_t;
#include "tideline/drive_pose.h"
#include "tideline/steering.h"
typedef struct { stroke_detector_t badminton; steering_t wheel; drive_pose_t pose; } p_pad_motion_t;
/* One IMU sample for every claim mode: stroke, wheel, pose, and the raw screen-frame axes. */
typedef struct { float wheel, roll, pitch; int16_t accel_mg[3], gyro_dps[3]; uint32_t sampled_at; bool valid, axes_valid, raw_valid; } p_pad_drive_t;
p_pad_packet_t p_pad_drive_packet(const p_pad_drive_t *, uint8_t mode, uint8_t held, uint32_t now);
p_pad_packet_t p_pad_motion_packet(const p_pad_drive_t *, uint8_t held, uint32_t now);
p_pad_drive_t p_pad_motion_sample(p_pad_motion_t *,uint32_t,const float accel[3],const float gyro[3],p_pad_packet_t *stroke);
/* One generic controller: every game finds it as "Passport-XXXX". */
#define P_PAD_RADIO_PREFIX "Passport"

/* The wire session belongs to one encrypted, subscribed connection. */
typedef struct {
    uint8_t slot, mode, last_flags;
    bool ack, has_screen;
    uint32_t claimed_at, renewed_at, last_status;
    pad_screen_writer_t writer;
    pad_screen_t screen;
    pad_layout_writer_t layout_writer;
    pad_layout_t layout;
    int16_t values[PAD_VALUE_SLOTS];
} p_pad_session_t;
bool p_pad_lease_expired(const p_pad_session_t *, uint32_t now);
bool p_pad_write(p_pad_session_t *, const uint8_t *, size_t, uint32_t now);
p_pad_packet_t p_pad_status(p_pad_session_t *, uint32_t now, bool sensor, bool calibrated);
typedef struct {
    uint32_t generation, claimed_at;
    char name[24];
    uint8_t slot, mode;
    /* linked: an encrypted page is subscribed. It may hold the pad without a claim
     * (a zone page choosing a game); keys then go to it as PAD_BUTTON. */
    bool advertising, failed, has_screen, linked;
    pad_screen_t screen;
    pad_layout_t layout; /* count 0: no widget screen */
    int16_t values[PAD_VALUE_SLOTS]; /* live; never a model revision by itself */
} p_pad_view_t;
