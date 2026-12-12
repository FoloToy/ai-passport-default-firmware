#include "passport_maze.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

static void verify_all_levels_solvable(void) {
    unsigned min_steps[P_MAZE_LEVEL_COUNT] = {0};
    for (uint8_t lvl = 0; lvl < P_MAZE_LEVEL_COUNT; lvl++) {
        p_maze_layout_t lay;
        p_maze_extract_layout(lvl, &lay);
        assert(lay.wall_count > 0 && lay.wall_count < P_MAZE_MAX_WALLS);
        assert(lay.trap_count <= P_MAZE_MAX_TRAPS);
        assert(lay.bumper_count <= P_MAZE_MAX_BUMPERS);

        int sx = -1, sy = -1, gx = -1, gy = -1;
        unsigned s_count = 0, g_count = 0;
        for (uint8_t r = 0; r < P_MAZE_ROWS; r++) {
            const char *row = p_maze_row(lvl, r);
            assert(strlen(row) == P_MAZE_COLS);
            for (uint8_t c = 0; c < P_MAZE_COLS; c++) {
                if (r == 0 || r == P_MAZE_ROWS - 1 || c == 0 || c == P_MAZE_COLS - 1) {
                    assert(row[c] == '#');
                }
                if (row[c] == 'S') { sx = c; sy = r; s_count++; }
                if (row[c] == 'G') { gx = c; gy = r; g_count++; }
                if (row[c] == 'O') {
                    bool pinch_v = p_maze_row(lvl, r - 1)[c] == '#' && p_maze_row(lvl, r + 1)[c] == '#';
                    bool pinch_h = row[c - 1] == '#' && row[c + 1] == '#';
                    assert(!pinch_v && !pinch_h && "Trap must have bypass clearance");
                }
            }
        }
        assert(s_count == 1 && g_count == 1);

        unsigned dist[P_MAZE_ROWS][P_MAZE_COLS];
        for (uint8_t r = 0; r < P_MAZE_ROWS; r++) {
            for (uint8_t c = 0; c < P_MAZE_COLS; c++) dist[r][c] = UINT32_MAX;
        }
        uint8_t qx[P_MAZE_ROWS * P_MAZE_COLS], qy[P_MAZE_ROWS * P_MAZE_COLS];
        unsigned head = 0, tail = 0;
        dist[sy][sx] = 0;
        qx[tail] = (uint8_t)sx;
        qy[tail] = (uint8_t)sy;
        tail++;
        static const int dx[4] = {1, -1, 0, 0};
        static const int dy[4] = {0, 0, 1, -1};
        bool reached = false;
        while (head < tail) {
            int cx = qx[head], cy = qy[head];
            head++;
            if (cx == gx && cy == gy) { reached = true; min_steps[lvl] = dist[cy][cx]; break; }
            for (int d = 0; d < 4; d++) {
                int nx = cx + dx[d], ny = cy + dy[d];
                if (nx < 0 || ny < 0 || nx >= (int)P_MAZE_COLS || ny >= (int)P_MAZE_ROWS) continue;
                if (dist[ny][nx] != UINT32_MAX) continue;
                char ch = p_maze_row(lvl, (uint8_t)ny)[nx];
                if (ch == '#' || ch == 'O') continue;
                dist[ny][nx] = dist[cy][cx] + 1u;
                qx[tail] = (uint8_t)nx;
                qy[tail] = (uint8_t)ny;
                tail++;
            }
        }
        assert(reached && "Level must have a trap-free navigable path from S to G");
    }
    for (uint8_t lvl = 1; lvl < P_MAZE_LEVEL_COUNT; lvl++) {
        assert(min_steps[lvl] > min_steps[lvl - 1] && "Maze path length must strictly escalate by level");
    }
}

static void settle_maze_cal(p_maze_t *z, float roll, float pitch, uint64_t *now) {
    bool got_ready = false;
    for (int i = 0; i < 60 && !got_ready; i++) {
        *now += 20;
        p_maze_event_t ev = P_MAZE_EV_NONE;
        p_maze_set_pose(z, roll, pitch, true, *now);
        p_maze_step(z, *now, &ev);
        if (ev == P_MAZE_EV_READY) got_ready = true;
    }
    assert(got_ready && !z->calibrating && z->zero_valid);
}

static void verify_physics_and_axes(void) {
    p_maze_t z = {0};
    uint64_t now = 1000;
    p_maze_reset_all(&z);
    p_maze_start_level(&z, 0, now);
    float start_x = z.ball_x, start_y = z.ball_y;
    /* Starts directly at calibrated physical horizontal level (0, 0) without auto-grabbing a crooked pose. */
    assert(!z.calibrating && z.zero_valid && fabsf(z.zero_roll) < 0.01f && fabsf(z.zero_pitch) < 0.01f);

    /* Flat device stays still at start. */
    for (int i = 0; i < 10; i++) {
        now += 20;
        p_maze_event_t ev = P_MAZE_EV_NONE;
        p_maze_set_pose(&z, 0.0f, 0.0f, true, now);
        assert(p_maze_step(&z, now, &ev));
    }
    assert(fabsf(z.ball_x - start_x) < 0.01f && fabsf(z.ball_y - start_y) < 0.01f);

    /* Right edge lowered (roll > zero_roll) moves ball right (+x). */
    for (int i = 0; i < 20; i++) {
        now += 20;
        p_maze_event_t ev = P_MAZE_EV_NONE;
        p_maze_set_pose(&z, 18.0f, 0.0f, true, now);
        p_maze_step(&z, now, &ev);
    }
    assert(z.ball_x > start_x + 10.0f);

    /* Top edge lowered (pitch > zero_pitch) moves ball up (-y) without tunneling past outer wall. */
    float mid_y = z.ball_y;
    for (int i = 0; i < 40; i++) {
        now += 20;
        p_maze_event_t ev = P_MAZE_EV_NONE;
        p_maze_set_pose(&z, 0.0f, 25.0f, true, now);
        p_maze_step(&z, now, &ev);
    }
    assert(z.ball_y <= mid_y && z.ball_y >= P_MAZE_CELL + P_MAZE_BALL_R - 0.1f);

    /* Manual UP-key re-zero enters smooth hold-still calibration and re-anchors custom tilt. */
    p_maze_request_rezero(&z, now);
    assert(z.calibrating);
    settle_maze_cal(&z, 5.0f, -15.0f, &now);
    assert(fabsf(z.zero_roll - 5.0f) < 0.05f && fabsf(z.zero_pitch + 15.0f) < 0.05f);

    /* Advancing to next level preserves calibrated zero without auto-grabbing button shake. */
    p_maze_start_level(&z, 1, now);
    assert(!z.calibrating && z.zero_valid);
    assert(fabsf(z.zero_roll - 5.0f) < 0.05f && fabsf(z.zero_pitch + 15.0f) < 0.05f);
}

static void verify_trap_and_goal(void) {
    p_maze_t z = {0};
    p_maze_layout_t lay;
    p_maze_extract_layout(1, &lay);
    assert(lay.trap_count > 0);
    uint64_t now = 5000;
    p_maze_reset_all(&z);
    p_maze_start_level(&z, 1, now);
    p_maze_set_pose(&z, 0.0f, 0.0f, true, now);
    assert(z.trail_len == 1);

    /* Walk right across row 1 past checkpoints, then hit trap 0 -> rewinds nearby instead of lay.start. */
    p_maze_event_t ev = P_MAZE_EV_NONE;
    for (int i = 0; i < 45; i++) {
        now += 20;
        p_maze_set_pose(&z, 22.0f, 0.0f, true, now);
        p_maze_step(&z, now, &ev);
    }
    assert(z.trail_len >= 2 && z.ball_x > lay.start.x + 30.0f);

    z.ball_x = lay.traps[0].x;
    z.ball_y = lay.traps[0].y;
    now += 20;
    assert(p_maze_step(&z, now, &ev));
    assert(ev == P_MAZE_EV_TRAP && z.trap_flash);
    now += 460;
    assert(p_maze_step(&z, now, &ev));
    assert(!z.trap_flash && z.attempts == 2);
    assert(z.ball_x > lay.start.x + 15.0f && hypotf(z.ball_x - lay.traps[0].x, z.ball_y - lay.traps[0].y) >= 24.0f);

    /* Goal clear updates best_ms, telemetry, and unlocks next level. */
    z.ball_x = lay.goal.x;
    z.ball_y = lay.goal.y;
    now += 20;
    assert(p_maze_step(&z, now, &ev));
    assert(ev == P_MAZE_EV_CLEAR && z.cleared && z.new_best);
    assert(z.best_ms[1] > 0 && z.unlocked_level >= 2);
    assert(z.trap_falls == 1 && z.total_clears == 1 && z.save_dirty);

    uint8_t blob[P_MAZE_SAVE_BYTES] = {0};
    assert(p_maze_save_encode(&z, blob, sizeof blob) == P_MAZE_SAVE_BYTES);
    p_maze_t loaded = {0};
    assert(p_maze_save_decode(&loaded, blob, sizeof blob));
    assert(loaded.unlocked_level == z.unlocked_level && loaded.best_ms[1] == z.best_ms[1]);
    assert(loaded.total_clears == 1 && loaded.trap_falls == 1 && !loaded.save_dirty);
    blob[12] ^= 1;
    assert(!p_maze_save_decode(&loaded, blob, sizeof blob));
}

int main(void) {
    verify_all_levels_solvable();
    verify_physics_and_axes();
    verify_trap_and_goal();
    puts("maze: all 6 levels BFS-verified, physics/axes/trap/goal passed");
    return 0;
}
