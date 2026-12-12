#include "passport_maze.h"
#include <math.h>
#include <string.h>

static const char *const level_names_zh[P_MAZE_LEVEL_COUNT] = {
    "初试身手", "小心陷阱", "曲折迷宫", "双桥试炼", "弹力走廊", "终极迷阵"
};
static const char *const level_names_en[P_MAZE_LEVEL_COUNT] = {
    "First Roll", "Watch Traps", "Winding Path", "Twin Bridges", "Pinball Run", "Grand Maze"
};

static const char level_maps[P_MAZE_LEVEL_COUNT][P_MAZE_ROWS][P_MAZE_COLS + 1] = {
    {
        "##################",
        "#S...............#",
        "#................#",
        "#................#",
        "#................#",
        "#############....#",
        "#############....#",
        "#................#",
        "#................#",
        "#................#",
        "#....#############",
        "#....#############",
        "#................#",
        "#................#",
        "#############....#",
        "#############....#",
        "#................#",
        "#...............G#",
        "#................#",
        "##################"
    },
    {
        "##################",
        "#S...............#",
        "#.......O........#",
        "#................#",
        "#############....#",
        "#############....#",
        "#................#",
        "#.....O..........#",
        "#....#############",
        "#....#############",
        "#................#",
        "#..........O.....#",
        "#############....#",
        "#############....#",
        "#................#",
        "#.......O........#",
        "#....#############",
        "#...............G#",
        "#................#",
        "##################"
    },
    {
        "##################",
        "#S...............#",
        "#......O....#....#",
        "#...........#....#",
        "#############....#",
        "#................#",
        "#.....#..O.......#",
        "#..####......#####",
        "#....#############",
        "#................#",
        "#........O.......#",
        "#############....#",
        "#................#",
        "#....O.....#.....#",
        "#....#############",
        "#................#",
        "#.......O........#",
        "#############....#",
        "#G...............#",
        "##################"
    },
    {
        "##################",
        "#S......#........#",
        "#.......#...O....#",
        "#####...#..####..#",
        "#.......#.....#..#",
        "#..O....#..O..#..#",
        "#.......#.....#..#",
        "#...#########.#..#",
        "#.......#.....#..#",
        "#####...#..O..#..#",
        "#.......#.....#..#",
        "#..O....#..####..#",
        "#.......#.....#..#",
        "#...#########.#..#",
        "#.......#..O..#..#",
        "#####...#G....#..#",
        "#..O....#######..#",
        "#.......#######..#",
        "#................#",
        "##################"
    },
    {
        "##################",
        "#S.#.....#.......#",
        "#..#..B..#..B..O.#",
        "#..#..#..#..####.#",
        "#..#..#..#..#....#",
        "#..#..#..#..#..B.#",
        "#.##..#..#..#.####",
        "#..#..#..#..#....#",
        "#..#..#..#..#..O.#",
        "#..#..#..#..####.#",
        "#..#..#..#..#....#",
        "#..#..#..#..#..B.#",
        "#.##..#..#..#.####",
        "#..#..#..#..#....#",
        "#..#..#..#..#..O.#",
        "#..#..#..#..####.#",
        "#..#..#..#..#....#",
        "#.....#.....#....#",
        "#..B..#..O..#...G#",
        "##################"
    },
    {
        "##################",
        "#S..O.....#.B....#",
        "#......#......O..#",
        "###############..#",
        "#...#.........#..#",
        "#.....O..#.B..#..#",
        "#..##########.#..#",
        "#.#.........#.#..#",
        "#.#...B..O..#.#..#",
        "#.#.#######.#.#..#",
        "#.#.#...G.#.#.#..#",
        "#.#.#.#####.#.#..#",
        "#.#.#.......#.#..#",
        "#.#..########.#..#",
        "#.#..B..O.....#..#",
        "#.#...........#..#",
        "#.#############..#",
        "#..........#B....#",
        "#....O..#......O.#",
        "##################"
    }
};

const char *p_maze_row(uint8_t level, uint8_t row) {
    if (level >= P_MAZE_LEVEL_COUNT || row >= P_MAZE_ROWS) return "";
    return level_maps[level][row];
}

const char *p_maze_title(uint8_t level, bool english) {
    if (level >= P_MAZE_LEVEL_COUNT) level = 0;
    return english ? level_names_en[level] : level_names_zh[level];
}

void p_maze_extract_layout(uint8_t level, p_maze_layout_t *out) {
    memset(out, 0, sizeof *out);
    if (level >= P_MAZE_LEVEL_COUNT) level = 0;
    bool used[P_MAZE_ROWS][P_MAZE_COLS] = {{0}};
    for (uint8_t r = 0; r < P_MAZE_ROWS; r++) {
        for (uint8_t c = 0; c < P_MAZE_COLS; c++) {
            char ch = level_maps[level][r][c];
            if (ch == '#' && !used[r][c]) {
                uint8_t w = 1;
                while (c + w < P_MAZE_COLS && level_maps[level][r][c + w] == '#' && !used[r][c + w]) w++;
                uint8_t h = 1;
                while (r + h < P_MAZE_ROWS) {
                    bool row_ok = true;
                    for (uint8_t k = 0; k < w; k++) {
                        if (level_maps[level][r + h][c + k] != '#' || used[r + h][c + k]) {
                            row_ok = false;
                            break;
                        }
                    }
                    if (!row_ok) break;
                    h++;
                }
                for (uint8_t rr = r; rr < r + h; rr++) {
                    for (uint8_t cc = c; cc < c + w; cc++) used[rr][cc] = true;
                }
                if (out->wall_count < P_MAZE_MAX_WALLS) {
                    out->walls[out->wall_count++] = (p_maze_rect_t){
                        .x = (int16_t)(c * P_MAZE_CELL),
                        .y = (int16_t)(r * P_MAZE_CELL),
                        .w = (int16_t)(w * P_MAZE_CELL),
                        .h = (int16_t)(h * P_MAZE_CELL)
                    };
                }
                continue;
            }
            if (ch != '#') {
                float cx = (float)c * P_MAZE_CELL + P_MAZE_CELL * 0.5f;
                float cy = (float)r * P_MAZE_CELL + P_MAZE_CELL * 0.5f;
                if (ch == 'S') out->start = (p_maze_point_t){cx, cy};
                else if (ch == 'G') out->goal = (p_maze_point_t){cx, cy};
                else if (ch == 'O' && out->trap_count < P_MAZE_MAX_TRAPS) out->traps[out->trap_count++] = (p_maze_point_t){cx, cy};
                else if (ch == 'B' && out->bumper_count < P_MAZE_MAX_BUMPERS) out->bumpers[out->bumper_count++] = (p_maze_point_t){cx, cy};
            }
        }
    }
}

static float clampf_val(float v, float lo, float hi) {
    return v < lo ? lo : v > hi ? hi : v;
}

void p_maze_reset_all(p_maze_t *z) {
    uint32_t saved_best[P_MAZE_LEVEL_COUNT];
    uint8_t unlocked = z->unlocked_level;
    uint32_t clears = z->total_clears;
    uint32_t falls = z->trap_falls;
    bool dirty = z->save_dirty;
    memcpy(saved_best, z->best_ms, sizeof saved_best);
    memset(z, 0, sizeof *z);
    memcpy(z->best_ms, saved_best, sizeof saved_best);
    z->unlocked_level = unlocked < P_MAZE_LEVEL_COUNT ? unlocked : (P_MAZE_LEVEL_COUNT - 1u);
    z->total_clears = clears;
    z->trap_falls = falls;
    z->save_dirty = dirty;
    z->zero_roll = 0.0f;
    z->zero_pitch = 0.0f;
    z->zero_valid = true;
}

static void maze_begin_cal(p_maze_t *z, uint64_t now, bool from_start) {
    z->calibrating = true;
    z->cal_from_start = from_start;
    z->cal_just_finished = false;
    z->cal_progress_pct = 0u;
    z->rezero_pending = true;
    z->cal_start_ms = now;
    z->cal_settle_until_ms = now + 250u;
    z->cal_window_start_ms = z->cal_settle_until_ms;
    z->cal_samples = 0u;
    z->cal_sum_roll = 0.0f;
    z->cal_sum_pitch = 0.0f;
    z->cal_min_roll = z->cal_max_roll = 0.0f;
    z->cal_min_pitch = z->cal_max_pitch = 0.0f;
    z->vx = 0.0f;
    z->vy = 0.0f;
    z->tilt_x = 0.0f;
    z->tilt_y = 0.0f;
    z->zero_toast_until_ms = 0u;
}

void p_maze_start_level(p_maze_t *z, uint8_t level, uint64_t now) {
    if (level >= P_MAZE_LEVEL_COUNT) level = 0;
    p_maze_layout_t lay;
    p_maze_extract_layout(level, &lay);
    z->level = level;
    z->running = true;
    z->paused = false;
    z->cleared = false;
    z->trap_flash = false;
    z->new_best = false;
    z->focus = 0;
    z->attempts = 1;
    z->ball_x = lay.start.x;
    z->ball_y = lay.start.y;
    z->respawn_x = lay.start.x;
    z->respawn_y = lay.start.y;
    z->trail[0] = lay.start;
    z->trail_len = 1u;
    z->vx = 0.0f;
    z->vy = 0.0f;
    z->level_ms = 0;
    z->last_tick_ms = now;
    z->trap_until_ms = 0;
    z->last_bump_cue_ms = 0;
    z->calibrating = false;
    z->cal_just_finished = false;
    z->rezero_pending = false;
    if (!z->zero_valid) {
        z->zero_roll = 0.0f;
        z->zero_pitch = 0.0f;
        z->zero_valid = true;
    }
}

void p_maze_request_rezero(p_maze_t *z, uint64_t now) {
    maze_begin_cal(z, now, false);
}

void p_maze_set_pose(p_maze_t *z, float roll, float pitch, bool valid, uint64_t now) {
    z->tilt_valid = valid && isfinite(roll) && isfinite(pitch);
    if (!z->tilt_valid) return;
    z->roll = roll;
    z->pitch = pitch;
    if (z->calibrating) {
        if (z->paused || z->cleared) return;
        const uint32_t hold_ms = 450u;
        const uint16_t min_samples = 14u;
        const uint32_t timeout_ms = 1600u;
        if (now < z->cal_settle_until_ms) {
            z->cal_progress_pct = 0u;
            z->tilt_x = 0.0f;
            z->tilt_y = 0.0f;
            return;
        }
        if (z->cal_samples == 0u) {
            z->cal_window_start_ms = now;
            z->cal_sum_roll = roll;
            z->cal_sum_pitch = pitch;
            z->cal_min_roll = z->cal_max_roll = roll;
            z->cal_min_pitch = z->cal_max_pitch = pitch;
            z->cal_samples = 1u;
        } else {
            if (roll < z->cal_min_roll) z->cal_min_roll = roll;
            if (roll > z->cal_max_roll) z->cal_max_roll = roll;
            if (pitch < z->cal_min_pitch) z->cal_min_pitch = pitch;
            if (pitch > z->cal_max_pitch) z->cal_max_pitch = pitch;
            if ((z->cal_max_roll - z->cal_min_roll) > 4.5f ||
                (z->cal_max_pitch - z->cal_min_pitch) > 4.5f) {
                z->cal_window_start_ms = now;
                z->cal_sum_roll = roll;
                z->cal_sum_pitch = pitch;
                z->cal_min_roll = z->cal_max_roll = roll;
                z->cal_min_pitch = z->cal_max_pitch = pitch;
                z->cal_samples = 1u;
            } else {
                z->cal_sum_roll += roll;
                z->cal_sum_pitch += pitch;
                if (z->cal_samples < UINT16_MAX) z->cal_samples++;
            }
        }
        uint64_t win_elapsed = now >= z->cal_window_start_ms ? (now - z->cal_window_start_ms) : 0u;
        uint64_t total_elapsed = now >= z->cal_start_ms ? (now - z->cal_start_ms) : 0u;
        unsigned pct = (unsigned)((win_elapsed * 100u) / hold_ms);
        if (pct > 99u) pct = 99u;
        z->cal_progress_pct = (uint8_t)pct;
        bool steady_done = z->cal_samples >= min_samples && win_elapsed >= hold_ms;
        bool timed_out = total_elapsed >= timeout_ms;
        if (steady_done || timed_out) {
            float mean_r = z->cal_samples ? (z->cal_sum_roll / (float)z->cal_samples) : roll;
            float mean_p = z->cal_samples ? (z->cal_sum_pitch / (float)z->cal_samples) : pitch;
            z->zero_roll = clampf_val(mean_r, -40.0f, 40.0f);
            z->zero_pitch = clampf_val(mean_p, -70.0f, 45.0f);
            z->zero_valid = true;
            z->rezero_pending = false;
            z->calibrating = false;
            z->cal_progress_pct = 100u;
            z->cal_just_finished = true;
            z->zero_toast_until_ms = now + 1000u;
            z->last_tick_ms = now;
        }
        z->tilt_x = 0.0f;
        z->tilt_y = 0.0f;
        return;
    }
    if (!z->zero_valid || z->rezero_pending) {
        z->zero_roll = clampf_val(roll, -40.0f, 40.0f);
        z->zero_pitch = clampf_val(pitch, -70.0f, 45.0f);
        z->zero_valid = true;
        z->rezero_pending = false;
        if (!z->zero_toast_until_ms) z->zero_toast_until_ms = now + 1000u;
    }
    float tx = clampf_val((roll - z->zero_roll) / 30.0f, -1.0f, 1.0f);
    float ty = clampf_val(-(pitch - z->zero_pitch) / 30.0f, -1.0f, 1.0f);
    z->tilt_x = tx;
    z->tilt_y = ty;
}

static bool collide_circle_rect(float *bx, float *by, float *vx, float *vy, float r,
                                const p_maze_rect_t *rect, float restitution) {
    float cx = clampf_val(*bx, (float)rect->x, (float)(rect->x + rect->w));
    float cy = clampf_val(*by, (float)rect->y, (float)(rect->y + rect->h));
    float dx = *bx - cx;
    float dy = *by - cy;
    float dist2 = dx * dx + dy * dy;
    if (dist2 >= r * r) return false;

    float nx = 0.0f, ny = 0.0f, pen = 0.0f;
    if (dist2 > 1e-5f) {
        float dist = sqrtf(dist2);
        nx = dx / dist;
        ny = dy / dist;
        pen = r - dist;
    } else {
        float left = *bx - (float)rect->x;
        float right = (float)(rect->x + rect->w) - *bx;
        float top = *by - (float)rect->y;
        float bottom = (float)(rect->y + rect->h) - *by;
        float m = left;
        nx = -1.0f; ny = 0.0f;
        if (right < m) { m = right; nx = 1.0f; ny = 0.0f; }
        if (top < m) { m = top; nx = 0.0f; ny = -1.0f; }
        if (bottom < m) { m = bottom; nx = 0.0f; ny = 1.0f; }
        pen = r + m;
    }

    *bx += nx * pen;
    *by += ny * pen;
    float vn = (*vx) * nx + (*vy) * ny;
    if (vn < 0.0f) {
        *vx -= (1.0f + restitution) * vn * nx;
        *vy -= (1.0f + restitution) * vn * ny;
        return vn < -55.0f;
    }
    return false;
}

static bool maze_point_safe(float x, float y, const p_maze_layout_t *lay) {
    for (uint8_t i = 0; i < lay->trap_count; i++) {
        float dx = x - lay->traps[i].x;
        float dy = y - lay->traps[i].y;
        if (dx * dx + dy * dy < 24.0f * 24.0f) return false;
    }
    for (uint8_t i = 0; i < lay->bumper_count; i++) {
        float dx = x - lay->bumpers[i].x;
        float dy = y - lay->bumpers[i].y;
        if (dx * dx + dy * dy < 14.0f * 14.0f) return false;
    }
    return true;
}

bool p_maze_step(p_maze_t *z, uint64_t now, p_maze_event_t *ev) {
    if (ev) *ev = P_MAZE_EV_NONE;
    if (!z->running || z->paused || z->cleared) return false;
    if (z->cal_just_finished) {
        z->cal_just_finished = false;
        z->last_tick_ms = now;
        if (ev) *ev = P_MAZE_EV_READY;
        return true;
    }
    if (z->calibrating) {
        z->last_tick_ms = now;
        return true;
    }
    if (now <= z->last_tick_ms) return false;
    uint32_t dt_ms = (uint32_t)(now - z->last_tick_ms);
    if (dt_ms < 16u) return false;
    if (dt_ms > 50u) dt_ms = 50u;
    z->last_tick_ms = now;

    if (z->trap_flash) {
        if (now < z->trap_until_ms) return true;
        p_maze_layout_t lay;
        p_maze_extract_layout(z->level, &lay);
        z->trap_flash = false;
        z->ball_x = z->trail_len > 0 ? z->respawn_x : lay.start.x;
        z->ball_y = z->trail_len > 0 ? z->respawn_y : lay.start.y;
        z->vx = 0.0f;
        z->vy = 0.0f;
        if (z->attempts < UINT16_MAX) z->attempts++;
        return true;
    }

    if (z->level_ms <= UINT32_MAX - dt_ms) z->level_ms += dt_ms;

    p_maze_layout_t lay;
    p_maze_extract_layout(z->level, &lay);

    float ax = 0.0f, ay = 0.0f;
    if (z->tilt_valid && z->zero_valid) {
        float dr = z->roll - z->zero_roll;
        float dp = -(z->pitch - z->zero_pitch);
        const float dead = 2.2f;
        if (fabsf(dr) > dead) {
            float s = (dr > 0.0f ? dr - dead : dr + dead) / 28.0f;
            ax = clampf_val(s, -1.0f, 1.0f) * 560.0f;
        }
        if (fabsf(dp) > dead) {
            float s = (dp > 0.0f ? dp - dead : dp + dead) / 28.0f;
            ay = clampf_val(s, -1.0f, 1.0f) * 560.0f;
        }
    }

    const float dt = (float)dt_ms * 0.001f;
    const unsigned sub = 2u;
    const float sub_dt = dt / (float)sub;
    const float damp = expf(-2.7f * sub_dt);
    bool bumped = false;

    for (unsigned s = 0; s < sub; s++) {
        z->vx = (z->vx + ax * sub_dt) * damp;
        z->vy = (z->vy + ay * sub_dt) * damp;
        float speed = hypotf(z->vx, z->vy);
        if (speed > 210.0f) {
            float k = 210.0f / speed;
            z->vx *= k;
            z->vy *= k;
        }
        z->ball_x += z->vx * sub_dt;
        z->ball_y += z->vy * sub_dt;

        for (uint8_t i = 0; i < lay.wall_count; i++) {
            if (collide_circle_rect(&z->ball_x, &z->ball_y, &z->vx, &z->vy,
                                    P_MAZE_BALL_R, &lay.walls[i], 0.35f)) {
                bumped = true;
            }
        }
        z->ball_x = clampf_val(z->ball_x, P_MAZE_BALL_R, (float)P_MAZE_W - P_MAZE_BALL_R);
        z->ball_y = clampf_val(z->ball_y, P_MAZE_BALL_R, (float)P_MAZE_H - P_MAZE_BALL_R);

        for (uint8_t i = 0; i < lay.bumper_count; i++) {
            float dx = z->ball_x - lay.bumpers[i].x;
            float dy = z->ball_y - lay.bumpers[i].y;
            float d2 = dx * dx + dy * dy;
            const float min_d = P_MAZE_BALL_R + 5.2f;
            if (d2 < min_d * min_d && d2 > 1e-4f) {
                float d = sqrtf(d2);
                float nx = dx / d, ny = dy / d;
                z->ball_x = lay.bumpers[i].x + nx * min_d;
                z->ball_y = lay.bumpers[i].y + ny * min_d;
                float vn = z->vx * nx + z->vy * ny;
                if (vn < 0.0f) {
                    z->vx -= 2.0f * vn * nx;
                    z->vy -= 2.0f * vn * ny;
                }
                float boost = fmaxf(145.0f, hypotf(z->vx, z->vy) * 1.15f);
                z->vx = nx * boost;
                z->vy = ny * boost;
                bumped = true;
            }
        }
    }

    for (uint8_t i = 0; i < lay.trap_count; i++) {
        float dx = z->ball_x - lay.traps[i].x;
        float dy = z->ball_y - lay.traps[i].y;
        if (dx * dx + dy * dy < 6.0f * 6.0f) {
            if (z->trail_len == 0) {
                z->trail[0] = lay.start;
                z->trail_len = 1u;
            }
            uint8_t keep_idx = 0u;
            for (int k = (int)z->trail_len - 1; k >= 0; k--) {
                float tx = z->trail[k].x, ty = z->trail[k].y;
                float tdx = tx - lay.traps[i].x, tdy = ty - lay.traps[i].y;
                if (tdx * tdx + tdy * tdy >= 28.0f * 28.0f && maze_point_safe(tx, ty, &lay)) {
                    keep_idx = (uint8_t)k;
                    break;
                }
            }
            z->respawn_x = z->trail[keep_idx].x;
            z->respawn_y = z->trail[keep_idx].y;
            z->trail_len = (uint8_t)(keep_idx + 1u);
            z->trap_flash = true;
            z->trap_until_ms = now + 450u;
            z->vx = 0.0f;
            z->vy = 0.0f;
            z->ball_x = lay.traps[i].x;
            z->ball_y = lay.traps[i].y;
            if (z->trap_falls < UINT32_MAX) z->trap_falls++;
            z->save_dirty = true;
            if (ev) *ev = P_MAZE_EV_TRAP;
            return true;
        }
    }

    if (maze_point_safe(z->ball_x, z->ball_y, &lay)) {
        if (z->trail_len == 0) {
            z->trail[0] = lay.start;
            z->trail_len = 1u;
        }
        p_maze_point_t prev = z->trail[z->trail_len - 1u];
        float dx = z->ball_x - prev.x, dy = z->ball_y - prev.y;
        if (dx * dx + dy * dy >= 24.0f * 24.0f) {
            if (z->trail_len >= P_MAZE_TRAIL_CAP) {
                memmove(&z->trail[0], &z->trail[1], (P_MAZE_TRAIL_CAP - 1u) * sizeof z->trail[0]);
                z->trail_len = P_MAZE_TRAIL_CAP - 1u;
            }
            z->trail[z->trail_len++] = (p_maze_point_t){z->ball_x, z->ball_y};
        }
    }

    {
        float dx = z->ball_x - lay.goal.x;
        float dy = z->ball_y - lay.goal.y;
        if (dx * dx + dy * dy < 8.5f * 8.5f) {
            z->cleared = true;
            z->focus = 0;
            uint32_t prev = z->best_ms[z->level];
            if (prev == 0 || z->level_ms < prev) {
                z->best_ms[z->level] = z->level_ms;
                z->new_best = true;
            }
            if (z->level + 1u < P_MAZE_LEVEL_COUNT && z->unlocked_level < z->level + 1u) {
                z->unlocked_level = (uint8_t)(z->level + 1u);
            }
            if (z->total_clears < UINT32_MAX) z->total_clears++;
            z->save_dirty = true;
            if (ev) *ev = P_MAZE_EV_CLEAR;
            return true;
        }
    }

    if (bumped && now - z->last_bump_cue_ms >= 140u) {
        z->last_bump_cue_ms = now;
        if (ev) *ev = P_MAZE_EV_BUMP;
    }
    return true;
}

static uint32_t maze_crc32(const uint8_t *data, size_t len) {
    uint32_t crc = 0xffffffffu;
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (int b = 0; b < 8; b++) crc = (crc & 1u) ? (crc >> 1) ^ 0xedb88320u : (crc >> 1);
    }
    return ~crc;
}

static void maze_w32(uint8_t *p, uint32_t v) {
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
    p[2] = (uint8_t)(v >> 16);
    p[3] = (uint8_t)(v >> 24);
}

static uint32_t maze_r32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

size_t p_maze_save_encode(const p_maze_t *z, uint8_t *out, size_t cap) {
    if (!z || !out || cap < P_MAZE_SAVE_BYTES) return 0;
    memcpy(out, "MZ01", 4);
    out[4] = 1u;
    out[5] = z->unlocked_level < P_MAZE_LEVEL_COUNT ? z->unlocked_level : (P_MAZE_LEVEL_COUNT - 1u);
    out[6] = 0u;
    out[7] = 0u;
    for (unsigned i = 0; i < P_MAZE_LEVEL_COUNT; i++) maze_w32(out + 8 + i * 4, z->best_ms[i]);
    maze_w32(out + 32, z->total_clears);
    maze_w32(out + 36, z->trap_falls);
    maze_w32(out + 40, maze_crc32(out, 40));
    return P_MAZE_SAVE_BYTES;
}

bool p_maze_save_decode(p_maze_t *z, const uint8_t *in, size_t len) {
    if (!z || !in || len != P_MAZE_SAVE_BYTES) return false;
    if (memcmp(in, "MZ01", 4) != 0 || in[4] != 1u) return false;
    if (maze_r32(in + 40) != maze_crc32(in, 40)) return false;
    uint8_t unlocked = in[5];
    if (unlocked >= P_MAZE_LEVEL_COUNT) unlocked = P_MAZE_LEVEL_COUNT - 1u;
    z->unlocked_level = unlocked;
    for (unsigned i = 0; i < P_MAZE_LEVEL_COUNT; i++) z->best_ms[i] = maze_r32(in + 8 + i * 4);
    z->total_clears = maze_r32(in + 32);
    z->trap_falls = maze_r32(in + 36);
    z->save_dirty = false;
    return true;
}
