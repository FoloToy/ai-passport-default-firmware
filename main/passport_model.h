#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "passport_pad.h"
#include "passport_maze.h"
#include "passport_imu_cal.h"
#include "passport_answers.h"
#include "passport_cue.h"

#define P_WORD_CAP 8192u
#define P_WORD_BYTES (P_WORD_CAP / 8u)
#define P_SAVE_CAP 2304u
#define P_ANSWER_CAP 1024u
/* While a game page owns the pad, holding the bottom key is the one way out. */
#define P_PAD_EXIT_HINT_MS 600u
#define P_PAD_EXIT_MS 3000u

typedef enum { P_HOME, P_FORTUNE, P_WORDS, P_WORD_CARD, P_WORD_STATS,
 P_TIMER, P_TIMER_RESET, P_ALARM, P_CONTROLLER, P_MORE, P_TUTORIAL,
 P_SETTINGS, P_ABOUT, P_NOTICES, P_BOOT,
 P_TIMER_SETTINGS,P_TIMER_FOCUS,P_TIMER_BREAK,P_CARD,P_ALBUM,P_CARD_CONNECT,P_THEMES,P_INSTALLER,P_PAD_PLAY,P_UPDATE,
 /* First Motion boot only: explains the shake before the first draw opens. */
 P_WELCOME,
 P_MAZE,
 P_IMU_CAL } p_page_t;
typedef enum {P_THEME_CYBER,P_THEME_GREEN,P_THEME_PINK,P_THEME_COUNT} p_theme_t;
typedef enum {P_LANG_EN=0,P_LANG_ZH=1,P_LANG_COUNT} p_lang_t;
typedef enum { P_UP, P_DOWN, P_OK } p_key_t;
/* Physical order, NOT old BSP spelling: idx0/low ADC=TOP, idx1=physicalMIDDLE,
 * idx2=physicalBOTTOM. P_UP/P_DOWN/P_OK keep their values for the pad protocol. */
#define P_TOP P_UP
#define P_MIDDLE P_DOWN
#define P_BOTTOM P_OK
typedef enum { P_PRESS, P_RELEASE, P_LONG } p_event_t;
typedef enum { P_TIMER_IDLE, P_TIMER_RUNNING, P_TIMER_PAUSED, P_TIMER_DONE } p_timer_state_t;
typedef enum { P_FOCUS, P_REST } p_phase_t;

typedef enum {
 P_AB_IDLE = 0,
 P_AB_LISTENING,
 P_AB_TOO_SHORT,
 P_AB_NO_VOICE,
 P_AB_PAGE_TURN,
 P_AB_ANSWER
} p_ab_state_t;

typedef struct {
 p_ab_state_t state;
 bool pending_release;
 uint16_t level;
 uint16_t answer_index;
 uint32_t held_ms;
 uint64_t started_ms;
 uint64_t deadline_ms;
} p_ab_t;

typedef struct {
 bool running, paused, over;
 uint8_t lane;
 uint8_t pause_focus;
 uint16_t score, best;
 int16_t obs_x[3];
 uint8_t obs_lane[3], obs_art[3];
 bool obs_active[3], obs_scored[3];
 uint32_t steps;
 uint64_t last_tick_ms, started_ms;
 uint32_t rng;
} p_game_t;

typedef struct {
 p_page_t page;
 uint8_t focus, home_focus;
 p_theme_t theme;
 p_lang_t lang;
 bool album_has_photo,album_controls_visible;
 uint8_t pad_key_plus_one;
 uint64_t pad_hold_since;
 bool pad_calibrated,pad_exit_hint;
 /* Latest local pose for page widgets that read the pad's own sensor; not a revision. */
 float pad_roll,pad_pitch;
 bool pad_axes_valid;
 p_pad_view_t pad;
 /* Changing to another firmware replaces this one, so it asks once first. */
 bool installer_failed,installer_confirmed;
 bool card_connection_dialog,card_connection_notified;
 /* Legacy study metadata is retained only for v1/v2/v3 save migration.
  * No word catalog, pronunciation asset or study page is a v0.4 product route. */
 uint16_t word_count, word_index, learn_cursor;
 uint32_t catalog_id;
 bool saved_only, meaning_visible;
 uint8_t known[P_WORD_BYTES], saved[P_WORD_BYTES];
 p_timer_state_t timer_state;
 p_phase_t phase;
 uint8_t duration_index; /* 0=15, 1=25, 2=45 min */
 uint16_t focus_minutes,break_minutes; /* saved preferences1..120 /1..60 */
 uint16_t timer_draft_focus_minutes,timer_draft_break_minutes,timer_edit_original;
 uint8_t timer_repeat_key; /* key+1 held on a duration page; 0 when none */
 uint8_t timer_repeat_steps; /* one-minute repeats so far; larger steps follow */
 uint64_t timer_repeat_at;
 uint32_t timer_cycle_ms; /* current round snapshot; setting changes apply NEXT round */
 uint32_t remaining_ms, completed;
 uint64_t deadline_ms, last_checkpoint_ms;
 uint16_t answer_count;
 p_fortune_t fortune;
 uint64_t fortune_drawn_at;
 uint8_t cue_pending; /* p_cue_t, played and cleared by the main task */
 bool tutorial_seen, tutorial_return_home;
 uint64_t unsupported_home_at;
 p_sensor_status_t sensor;
 /* No QMI8658A answered at boot: a standard Passport running this firmware.
  * Shake and controller explain they need the Motion edition; nothing polls the IMU. */
 bool standard_hw;
 /* Pomodoro face-down: screen-down starts the next round and blanks the panel,
  * turning it over wakes it. Armed only after the screen has been seen up. */
 bool face_seen,face_is_down,face_down,face_armed;
 uint64_t face_since;
 uint64_t alarm_started_ms, next_ring_ms;
 bool alarm_active, ring_pending, test_chime_pending;
 uint8_t volume_index, brightness_index; /* volume0..4=0/25/50/75/100,5=95; brightness30/60/100 */
 bool volume_user_set; /* v4 distinguishes an intentional50/mute from old defaults */
 uint64_t last_input_ms;
 bool display_off, display_dim, suppress_release[3], pressed[3];
 bool dirty, storage_error, audio_error;
 uint32_t revision;
 uint32_t legacy_best; /* Preserve bytes 40..43 of older saves on upgrade. */
 bool boot_visible, boot_sound_pending;
 uint64_t boot_started_ms;
 p_game_t game;
 p_maze_t maze;
 p_imu_cal_t imu_cal;
 p_imu_flat_cal_t imu_flat_cal;
 bool imu_cal_changed;
 bool imu_cal_onboarding;
 p_ab_t ab;
} p_model_t;

uint8_t p_volume_percent(const p_model_t *m);
void p_init(p_model_t *m, uint16_t word_count, uint32_t catalog_id, uint16_t answer_count, uint64_t now);
/* Cold boot is opt-in after loading settings. Clock/audio begin at first frame. */
void p_boot_begin(p_model_t *m);
void p_boot_visible(p_model_t *m, uint64_t now);
/* Boot-time probe result; false marks a standard (no IMU) device. */
void p_model_hardware(p_model_t *m, bool motion);
bool p_key_from_bsp_index(unsigned index,p_key_t *out);
bool p_key_from_adc_mv(int millivolts,p_key_t *out);
void p_model_pad_view(p_model_t *m, const p_pad_view_t *view);
void p_model_shake(p_model_t *m,unsigned active_ms,uint32_t random,uint64_t now);
#define P_FACE_BLANK_MS 500u
#define P_FACE_START_MS 1500u
#define P_FACE_ARM_MS 250u
#define P_TIMER_REPEAT_DELAY_MS 450u
#define P_TIMER_REPEAT_MS 140u
/* A held key moves one minute at a time for this many repeats, then by five. */
#define P_TIMER_FINE_REPEATS 6u
/* Timer/alarm pages only; `down` is a gravity reading with the screen to the table. */
void p_model_face(p_model_t *m,bool down,uint64_t now);
/* UI-only BLE connection notification; never changes the mini-program protocol. */
void p_card_connection_state(p_model_t *m,bool connected);
void p_input(p_model_t *m, p_key_t key, p_event_t event, uint64_t now, uint32_t random_value);
void p_tick(p_model_t *m, uint64_t now);
void p_game_tick(p_model_t *m, uint32_t random_value, uint64_t now);
void p_model_maze_pose(p_model_t *m, float roll, float pitch, bool valid, uint64_t now);
void p_maze_tick(p_model_t *m, uint64_t now);
void p_model_imu_cal_sample(p_model_t *m, const float raw_a[3], const float raw_g[3],
                            float cal_roll, float cal_pitch, bool cal_valid, uint64_t now);
void p_model_ab_complete(p_model_t *m, uint32_t voiced_ms, int32_t peak_cdbfs, bool mic_error, uint32_t random_value, uint64_t now);
void p_back(p_model_t *m, uint64_t now);
unsigned p_menu_count(const p_model_t *m);
bool p_is_known(const p_model_t *m, unsigned index);
bool p_is_saved(const p_model_t *m, unsigned index);
unsigned p_known_count(const p_model_t *m);
unsigned p_saved_count(const p_model_t *m);
uint32_t p_remaining(const p_model_t *m, uint64_t now);
uint32_t p_phase_duration(const p_model_t *m);
uint32_t p_crc32(const void *data, size_t length);
size_t p_save_encode(const p_model_t *m, uint32_t sequence, uint64_t now, uint8_t *out, size_t cap);
bool p_save_decode(p_model_t *m, const uint8_t *data, size_t length, uint64_t now, uint32_t *sequence);
/* Returns 0/1 for chosen slot, -1 if neither is valid; leaves model defaults on failure. */
int p_save_restore(p_model_t *m, const uint8_t *a, size_t a_len, const uint8_t *b, size_t b_len, uint64_t now, uint32_t *sequence);
