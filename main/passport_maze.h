#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define P_MAZE_COLS 18u
#define P_MAZE_ROWS 20u
#define P_MAZE_CELL 12
#define P_MAZE_W (P_MAZE_COLS * P_MAZE_CELL)
#define P_MAZE_H (P_MAZE_ROWS * P_MAZE_CELL)
#define P_MAZE_ORIGIN_X 12
#define P_MAZE_ORIGIN_Y 48
#define P_MAZE_BALL_R 4.5f
#define P_MAZE_LEVEL_COUNT 6u
#define P_MAZE_MAX_WALLS 64u
#define P_MAZE_MAX_TRAPS 12u
#define P_MAZE_MAX_BUMPERS 8u
#define P_MAZE_TRAIL_CAP 16u
#define P_MAZE_SAVE_BYTES 44u

typedef struct {
    int16_t x, y, w, h;
} p_maze_rect_t;

typedef struct {
    float x, y;
} p_maze_point_t;

typedef struct {
    uint8_t wall_count, trap_count, bumper_count;
    p_maze_rect_t walls[P_MAZE_MAX_WALLS];
    p_maze_point_t traps[P_MAZE_MAX_TRAPS];
    p_maze_point_t bumpers[P_MAZE_MAX_BUMPERS];
    p_maze_point_t start;
    p_maze_point_t goal;
} p_maze_layout_t;

typedef struct {
    bool running, paused, cleared, trap_flash;
    bool zero_valid, rezero_pending, tilt_valid;
    bool calibrating, cal_from_start, cal_just_finished;
    uint8_t cal_progress_pct;
    bool new_best;
    bool onboarding;
    uint8_t level, unlocked_level, focus;
    uint16_t attempts;
    float ball_x, ball_y, vx, vy;
    float zero_roll, zero_pitch;
    float roll, pitch;
    float tilt_x, tilt_y;
    uint32_t level_ms;
    uint32_t best_ms[P_MAZE_LEVEL_COUNT];
    uint32_t total_clears;
    uint32_t trap_falls;
    bool save_dirty;
    p_maze_point_t trail[P_MAZE_TRAIL_CAP];
    uint8_t trail_len;
    float respawn_x, respawn_y;
    uint64_t last_tick_ms, trap_until_ms, zero_toast_until_ms, last_bump_cue_ms;
    uint64_t cal_start_ms, cal_settle_until_ms, cal_window_start_ms;
    uint16_t cal_samples;
    float cal_sum_roll, cal_sum_pitch;
    float cal_min_roll, cal_max_roll, cal_min_pitch, cal_max_pitch;
} p_maze_t;

const char *p_maze_row(uint8_t level, uint8_t row);
const char *p_maze_title(uint8_t level, bool english);
void p_maze_extract_layout(uint8_t level, p_maze_layout_t *out);
void p_maze_reset_all(p_maze_t *z);
void p_maze_start_level(p_maze_t *z, uint8_t level, uint64_t now);
void p_maze_request_rezero(p_maze_t *z, uint64_t now);
void p_maze_set_pose(p_maze_t *z, float roll, float pitch, bool valid, uint64_t now);

typedef enum {
    P_MAZE_EV_NONE = 0,
    P_MAZE_EV_BUMP,
    P_MAZE_EV_TRAP,
    P_MAZE_EV_CLEAR,
    P_MAZE_EV_READY
} p_maze_event_t;

/* Steps physics once for `now`. Returns whether state/UI changed meaningfully. */
bool p_maze_step(p_maze_t *z, uint64_t now, p_maze_event_t *ev);

size_t p_maze_save_encode(const p_maze_t *z, uint8_t *out, size_t cap);
bool p_maze_save_decode(p_maze_t *z, const uint8_t *in, size_t len);
