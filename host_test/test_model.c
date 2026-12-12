#include "passport_model.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint64_t now;
static void tap(p_model_t *m, p_key_t key) {
 p_input(m,key,P_PRESS,now,0); p_input(m,key,P_RELEASE,now+1,0); now+=2;
}
static void choose(p_model_t *m, unsigned focus) { m->focus=(uint8_t)focus; tap(m,P_OK); }
static void init(p_model_t *m, unsigned count) { now=100; p_init(m,(uint16_t)count,0x12345678u,4,now); }

/* Catches broken wrapping, return-parent dispatch, and accidental release activation. */
static void navigation_and_long_release(void) {
 p_model_t m; init(&m,3);
 assert(m.page==P_HOME && m.focus==0 && m.duration_index==1);
 assert(m.volume_index==5 && m.brightness_index==1 && p_menu_count(&m)==6);
 tap(&m,P_UP); assert(m.focus==5); tap(&m,P_DOWN); assert(m.focus==0);
 p_input(&m,P_OK,P_RELEASE,now,0); assert(m.page==P_HOME);
 /* Tile 3 is now Tilt Maze (P_MAZE); Quickstart moved under More (row 2). */
 choose(&m,3); assert(m.page==P_MAZE && !m.maze.running && p_menu_count(&m)==3);
 choose(&m,1); assert(m.page==P_MAZE && m.maze.level==1);
 choose(&m,0); assert(m.page==P_MAZE && m.maze.running && !m.maze.calibrating && m.cue_pending==P_CUE_START);
 m.cue_pending=P_CUE_NONE;
 tap(&m,P_TOP); assert(m.maze.rezero_pending && m.maze.calibrating);
 m.cue_pending=P_CUE_NONE;
 tap(&m,P_BOTTOM); assert(m.maze.paused && p_menu_count(&m)==4);
 choose(&m,3); assert(m.page==P_HOME && m.focus==3);
 choose(&m,5); assert(m.page==P_MORE && p_menu_count(&m)==7);
 choose(&m,2); assert(m.page==P_IMU_CAL && m.sensor==P_SENSOR_STARTING && p_menu_count(&m)==1);
 m.sensor=P_SENSOR_READY;
 assert(p_menu_count(&m)==2 && m.imu_flat_cal.phase==P_CAL_IDLE);
 choose(&m,0);
 assert(m.imu_flat_cal.phase==P_CAL_SETTLING && p_menu_count(&m)==0);
 const float flat_a[3]={0.02f,-0.01f,-1.0f}, flat_g[3]={8.0f,-5.0f,2.0f};
 for(int i=0;i<180 && m.imu_flat_cal.phase!=P_CAL_DONE;i++){
  p_model_imu_cal_sample(&m,flat_a,flat_g,0,0,true,now);
  now+=20;
 }
 assert(m.imu_flat_cal.phase==P_CAL_DONE && m.imu_cal.valid && m.imu_cal_changed && p_menu_count(&m)==3);
 choose(&m,0); assert(m.page==P_MORE && m.focus==2);
 choose(&m,3); assert(m.page==P_TUTORIAL && p_menu_count(&m)==1);
 p_input(&m,P_OK,P_PRESS,now,0); p_input(&m,P_OK,P_LONG,now+900,0);
 assert(m.page==P_TUTORIAL); p_input(&m,P_OK,P_RELEASE,now+950,0);
 assert(m.page==P_TUTORIAL); now+=1000; choose(&m,0); assert(m.page==P_MORE && m.focus==3);
 choose(&m,0); assert(m.page==P_SETTINGS && p_menu_count(&m)==5);
 choose(&m,0); assert(m.volume_index==4 && m.dirty);
 choose(&m,0); assert(m.volume_index==0);
 choose(&m,1); assert(m.brightness_index==2);
 choose(&m,2); assert(m.test_chime_pending);
 p_lang_t orig_lang=m.lang;
 choose(&m,3); assert(m.page==P_SETTINGS && m.lang!=orig_lang);
 choose(&m,3); assert(m.page==P_SETTINGS && m.lang==orig_lang);
 choose(&m,4); assert(m.page==P_MORE&&m.focus==0);
 choose(&m,1); assert(m.page==P_THEMES && p_menu_count(&m)==4);
 choose(&m,1); assert(m.page==P_THEMES && m.theme==P_THEME_GREEN);
 choose(&m,2); assert(m.page==P_THEMES && m.theme==P_THEME_PINK);
 choose(&m,3); assert(m.page==P_MORE&&m.focus==1);
 /* Changing firmware asks once: confirm or go back, then only the way back. */
 choose(&m,4); assert(m.page==P_INSTALLER && !m.installer_confirmed && m.focus==0 && p_menu_count(&m)==2);
 choose(&m,1); assert(m.page==P_MORE && m.focus==4 && !m.installer_confirmed);
 choose(&m,4); choose(&m,0); assert(m.page==P_INSTALLER && m.installer_confirmed && p_menu_count(&m)==1);
 m.installer_failed=true;assert(p_menu_count(&m)==2);choose(&m,0);assert(!m.installer_failed && m.installer_confirmed);
 p_back(&m,now);assert(m.page==P_MORE&&m.focus==4);
 choose(&m,4);assert(m.page==P_INSTALLER && !m.installer_confirmed);p_back(&m,now);
 choose(&m,5);assert(m.page==P_UPDATE && p_menu_count(&m)==1);p_back(&m,now);assert(m.page==P_MORE&&m.focus==5);
 choose(&m,6); assert(m.page==P_HOME && m.focus==5);
 choose(&m,4); assert(m.page==P_PAD_PLAY && p_menu_count(&m)==1);
 choose(&m,0); assert(m.page==P_HOME && m.focus==4);
}

/* Catches immediate results, answer repetition, and stale pending results after exit. */
/* Shaking draws a slip with a cue; keys are inert until the stick has risen and the slip opens. */
static void draw_slip(p_model_t *m,unsigned active_ms,uint32_t random) {
 uint64_t at=now;p_model_shake(m,active_ms,random,at);
 assert(m->fortune.drawn&&!m->fortune.revealed&&m->cue_pending==P_CUE_DRAWN&&p_menu_count(m)==0);
 m->cue_pending=P_CUE_NONE;uint16_t index=m->fortune.index;
 p_model_shake(m,P_FORTUNE_TARGET_MS,random+1,at);assert(m->fortune.index==index&&!m->cue_pending);
 tap(m,P_BOTTOM);tap(m,P_UP);assert(m->page==P_FORTUNE&&!m->fortune.revealed);
 p_tick(m,at+P_FORTUNE_DRAW_MS-1);assert(!m->fortune.revealed);
 now=at+P_FORTUNE_DRAW_MS;p_tick(m,now);assert(m->fortune.revealed&&m->focus==0&&p_menu_count(m)>=1);
}
static void maze_onboarding_and_fortune(void) {
 p_model_t m;now=100;p_init(&m,0,0,384,now);p_boot_begin(&m);p_boot_visible(&m,now);now+=3300;p_tick(&m,now);
 assert(m.page==P_WELCOME&&p_menu_count(&m)==1&&!m.tutorial_seen);
 p_model_shake(&m,P_FORTUNE_TARGET_MS,0,now);assert(m.page==P_WELCOME&&!m.fortune.drawn);
 tap(&m,P_TOP);tap(&m,P_MIDDLE);assert(m.page==P_WELCOME);
 tap(&m,P_BOTTOM);
 assert(m.page==P_IMU_CAL&&m.imu_cal_onboarding&&m.tutorial_seen&&m.dirty);
 m.sensor=P_SENSOR_READY;
 choose(&m,1);
 assert(m.page==P_MAZE&&m.maze.running&&m.maze.level==0&&m.maze.onboarding);
 m.cue_pending=P_CUE_NONE;
 tap(&m,P_BOTTOM);assert(m.maze.paused);choose(&m,3);assert(m.page==P_HOME&&m.focus==3);
 /* Fortune works directly from Home without tutorial mode. */
 choose(&m,0);assert(m.page==P_FORTUNE&&!m.fortune.tutorial);
 m.sensor=P_SENSOR_READY;draw_slip(&m,P_FORTUNE_TARGET_MS,UINT32_MAX);assert(m.fortune.index==383);
 uint8_t buf[P_SAVE_CAP];size_t len=p_save_encode(&m,7,now,buf,sizeof buf);p_model_t next; p_init(&next,0,0,384,0);
 assert(p_save_decode(&next,buf,len,0,NULL)&&next.tutorial_seen);p_boot_begin(&next);p_boot_visible(&next,100);p_tick(&next,3400);assert(next.page==P_HOME);
}

/* A Motion board whose sensor is missing still reaches home cleanly from Maze. */
static void silent_sensor_onboarding_home(void) {
 p_model_t m;p_init(&m,0,0,384,0);p_boot_begin(&m);p_boot_visible(&m,0);p_tick(&m,3400);
 assert(m.page==P_WELCOME);now=3405;tap(&m,P_BOTTOM);
 assert(m.page==P_IMU_CAL && m.imu_cal_onboarding && m.tutorial_seen);
 m.sensor=P_SENSOR_MISSING;assert(p_menu_count(&m)==1);now=3410;tap(&m,P_BOTTOM);
 assert(m.page==P_HOME && m.focus==3);
 choose(&m,0);assert(!m.fortune.tutorial);choose(&m,0);assert(m.page==P_HOME);
 choose(&m,4);m.sensor=P_SENSOR_MISSING;assert(p_menu_count(&m)==1);choose(&m,0);assert(m.page==P_HOME);
}

/* A standard Passport (no QMI8658A) running this firmware: no shake/maze onboarding,
 * a skippable logo, and Motion-only pages that never wait for a sensor. */
static void standard_board(void) {
 p_model_t m;p_init(&m,0,0,384,0);p_model_hardware(&m,false);assert(m.standard_hw&&m.sensor==P_SENSOR_MISSING);
 p_boot_begin(&m);p_boot_visible(&m,0);p_tick(&m,3400);now=3410;
 assert(m.page==P_HOME&&p_menu_count(&m)==6);
 choose(&m,3);assert(m.page==P_MAZE&&m.sensor==P_SENSOR_MISSING&&p_menu_count(&m)==1);
 tap(&m,P_BOTTOM);assert(m.page==P_HOME&&m.focus==3);
 choose(&m,0);assert(m.page==P_FORTUNE&&!m.fortune.tutorial&&m.sensor==P_SENSOR_MISSING&&m.ab.state==P_AB_IDLE);
 p_model_shake(&m,P_FORTUNE_TARGET_MS,0,now);assert(!m.fortune.drawn&&!m.fortune.progress_ms&&m.ab.state==P_AB_IDLE);
 /* Holding Top < 2000ms -> P_AB_TOO_SHORT */
 p_input(&m,P_TOP,P_PRESS,now+10,0);assert(m.ab.state==P_AB_LISTENING&&!m.ab.pending_release);
 p_input(&m,P_TOP,P_RELEASE,now+600,0);assert(m.ab.state==P_AB_LISTENING&&m.ab.pending_release);
 p_model_ab_complete(&m,500,-2500,false,7,now+600);assert(m.ab.state==P_AB_TOO_SHORT);
 p_tick(&m,now+2300);now+=2300;assert(m.ab.state==P_AB_IDLE);
 /* Holding Top >= 2000ms with silent mic -> P_AB_NO_VOICE */
 p_input(&m,P_TOP,P_PRESS,now+10,0);assert(m.ab.state==P_AB_LISTENING);
 p_input(&m,P_TOP,P_RELEASE,now+2400,0);assert(m.ab.pending_release);
 p_model_ab_complete(&m,100,-5000,false,7,now+2400);assert(m.ab.state==P_AB_NO_VOICE);
 p_tick(&m,now+4100);now+=4100;assert(m.ab.state==P_AB_IDLE);
 /* Holding Top >= 2000ms with voice -> P_AB_PAGE_TURN -> P_AB_ANSWER */
 p_input(&m,P_TOP,P_PRESS,now+10,0);assert(m.ab.state==P_AB_LISTENING);
 p_input(&m,P_TOP,P_RELEASE,now+2500,0);assert(m.ab.pending_release);
 p_model_ab_complete(&m,600,-2400,false,7,now+2500);assert(m.ab.state==P_AB_PAGE_TURN&&m.ab.answer_index==7);
 p_tick(&m,now+3500);now+=3500;assert(m.page==P_FORTUNE&&m.ab.state==P_AB_ANSWER);
 tap(&m,P_BOTTOM);assert(m.page==P_HOME&&m.focus==0&&m.ab.state==P_AB_IDLE);
 choose(&m,4);assert(m.page==P_PAD_PLAY&&m.sensor==P_SENSOR_MISSING&&!m.game.running);
 choose(&m,0);assert(m.page==P_PAD_PLAY&&m.game.running&&m.game.lane==1);
 p_input(&m,P_TOP,P_PRESS,now+50,0);assert(m.game.lane==0);
 p_input(&m,P_TOP,P_RELEASE,now+80,0);
 p_input(&m,P_BOTTOM,P_PRESS,now+100,0);p_input(&m,P_BOTTOM,P_RELEASE,now+120,0);
 assert(m.game.paused);
 tap(&m,P_DOWN);tap(&m,P_DOWN);tap(&m,P_BOTTOM);
 assert(m.page==P_HOME&&m.focus==4);
 choose(&m,2);assert(m.page==P_TIMER&&m.sensor==P_SENSOR_MISSING);
 p_model_t s;p_init(&s,0,0,384,0);p_model_hardware(&s,false);p_boot_begin(&s);p_boot_visible(&s,0);
 now=500;tap(&s,P_BOTTOM);
 assert(s.page==P_HOME);
 p_model_t mo;p_init(&mo,0,0,384,0);p_model_hardware(&mo,true);assert(!mo.standard_hw);
 p_boot_begin(&mo);p_boot_visible(&mo,0);now=500;tap(&mo,P_BOTTOM);assert(mo.page==P_BOOT);
 p_tick(&mo,3400);assert(mo.page==P_WELCOME);
 now=3410;tap(&mo,P_BOTTOM);
 assert(mo.page==P_IMU_CAL&&mo.imu_cal_onboarding&&mo.sensor==P_SENSOR_STARTING);
}

/* First boot finishes its logo even when a wake key is held. */
/* Catches background freezing, running reboot assumptions, unwanted reset and phase auto-start. */
static void timer_background_pause_alarm(void) {
 p_model_t m;init(&m,3);choose(&m,2);assert(p_menu_count(&m)==4);
 choose(&m,0);assert(m.timer_state==P_TIMER_RUNNING);uint64_t original=m.deadline_ms;
 m.dirty=false;p_tick(&m,now+60000);assert(m.dirty);now+=60001;
 choose(&m,0);assert(m.timer_state==P_TIMER_PAUSED);uint32_t paused=m.remaining_ms;
 p_tick(&m,now+5000);assert(p_remaining(&m,now+5000)==paused);now+=5001;
 choose(&m,1);assert(m.page==P_TIMER_RESET&&m.focus==0);choose(&m,0);
 assert(m.timer_state==P_TIMER_PAUSED&&m.page==P_TIMER&&m.focus==1);
 choose(&m,0);assert(m.timer_state==P_TIMER_RUNNING&&m.deadline_ms>original);
 choose(&m,3);assert(m.page==P_HOME);p_tick(&m,m.deadline_ms);
 assert(m.page==P_ALARM&&m.completed==1&&m.ring_pending);now=m.deadline_ms+1;
 tap(&m,P_BOTTOM);assert(!m.alarm_active&&m.page==P_ALARM);choose(&m,0);
 assert(m.phase==P_REST&&m.timer_state==P_TIMER_RUNNING&&m.timer_cycle_ms==300000);
 now=m.deadline_ms;p_tick(&m,now);assert(m.page==P_ALARM&&m.completed==1);
 m.ring_pending=false;p_tick(&m,now+4999);assert(!m.ring_pending);
 p_tick(&m,now+5000);assert(m.ring_pending);m.ring_pending=false;
 p_tick(&m,now+60000);assert(!m.alarm_active&&!m.ring_pending);now+=60001;
 choose(&m,1);assert(m.phase==P_REST&&m.timer_state==P_TIMER_RUNNING);
 /* Reset rewinds to a full idle round and waits; it does not start counting. */
 choose(&m,1);choose(&m,1);
 assert(m.page==P_TIMER&&m.focus==0&&m.timer_state==P_TIMER_IDLE&&m.remaining_ms==300000&&m.timer_cycle_ms==300000);
 p_tick(&m,now+10000);assert(m.remaining_ms==300000);
 choose(&m,0);assert(m.timer_state==P_TIMER_RUNNING&&m.deadline_ms==now-1+300000);
}

/* Catches uint32 truncation and wake press/long/release leaking into navigation. */
static void sleep_wake_and_large_time(void) {
 p_model_t m; init(&m,3); uint64_t start=UINT64_C(1)<<40;
 p_init(&m,3,7,4,start);
 p_tick(&m,start+119999); assert(!m.display_dim);
 p_tick(&m,start+120000); assert(m.display_dim && !m.display_off);
 p_input(&m,P_OK,P_PRESS,start+120001,0);
 assert(!m.display_dim && m.page==P_HOME);
 p_input(&m,P_OK,P_LONG,start+121000,0); p_input(&m,P_OK,P_RELEASE,start+121100,0);
 assert(m.page==P_HOME);
 p_tick(&m,start+421001); assert(m.display_off);
 p_input(&m,P_DOWN,P_PRESS,start+421002,0); p_input(&m,P_DOWN,P_RELEASE,start+421003,0);
 assert(!m.display_off && m.focus==0);
 now=start+421004; choose(&m,2); choose(&m,0);
 p_tick(&m,m.deadline_ms-1); assert(m.timer_state==P_TIMER_RUNNING && p_remaining(&m,m.deadline_ms-1)==1);
 p_tick(&m,m.deadline_ms); assert(m.timer_state==P_TIMER_DONE && m.page==P_ALARM);
}

/* Catches a held confirm release silently selecting the next phase at alarm expiry. */
static void alarm_during_held_press(void) {
 p_model_t m; init(&m,3); choose(&m,2); choose(&m,0);
 uint64_t deadline=m.deadline_ms;
 p_input(&m,P_UP,P_PRESS,deadline-20,0);
 p_input(&m,P_UP,P_RELEASE,deadline-19,0);
 p_input(&m,P_OK,P_PRESS,deadline-10,0);
 p_input(&m,P_OK,P_RELEASE,deadline,0);
 assert(m.page==P_ALARM && m.timer_state==P_TIMER_DONE && m.alarm_active);
}

static void boot_first_frame_and_skip(void) {
 p_model_t m;init(&m,3);p_boot_begin(&m);
 p_tick(&m,100000);assert(m.page==P_BOOT && !m.boot_sound_pending);
 p_boot_visible(&m,100000);assert(m.boot_sound_pending);
 m.boot_sound_pending=false;p_boot_visible(&m,100050);assert(!m.boot_sound_pending);
 p_tick(&m,103299);assert(m.page==P_BOOT);
 p_tick(&m,103300);assert(m.page==P_WELCOME);
 for(unsigned key=0;key<3;key++) {
  init(&m,3);m.tutorial_seen=true;p_boot_begin(&m);p_boot_visible(&m,100);
  p_input(&m,(p_key_t)key,P_PRESS,120,4);
  assert(m.page==P_HOME && !m.boot_sound_pending);
  p_input(&m,(p_key_t)key,P_LONG,1020,4);
  p_input(&m,(p_key_t)key,P_RELEASE,1100,4);
  assert(m.page==P_HOME && m.focus==0);
 }
}

/* Home opens the one generic pad. Paired, every key belongs to the game except a
 * held bottom key: a hint at 0.6 s, exit at 3 s, and letting go in between is not a key. */
static void controller_navigation_and_keys(void){
 p_model_t m;init(&m,0);choose(&m,4);assert(m.page==P_PAD_PLAY&&m.sensor==P_SENSOR_STARTING);
 tap(&m,P_BOTTOM);assert(m.page==P_HOME&&m.focus==4);
 choose(&m,4);m.sensor=P_SENSOR_MISSING;tap(&m,P_TOP);tap(&m,P_MIDDLE);assert(m.page==P_PAD_PLAY);
 tap(&m,P_BOTTOM);assert(m.page==P_HOME&&m.focus==4);
 choose(&m,4);m.sensor=P_SENSOR_READY;
 p_pad_view_t v={.slot=1,.advertising=true,.mode=PAD_COURT,.generation=1};p_model_pad_view(&m,&v);
 tap(&m,P_TOP);assert(m.pad_key_plus_one==1);tap(&m,P_MIDDLE);assert(m.pad_key_plus_one==2);
 tap(&m,P_BOTTOM);assert(m.pad_key_plus_one==3&&m.page==P_PAD_PLAY&&!m.pad_hold_since);
 m.pad_key_plus_one=0;p_input(&m,P_BOTTOM,P_PRESS,now,0);uint64_t at=now;assert(m.pad_hold_since==at);
 p_tick(&m,at+P_PAD_EXIT_HINT_MS-1);assert(!m.pad_exit_hint);
 p_tick(&m,at+P_PAD_EXIT_HINT_MS);assert(m.pad_exit_hint&&m.page==P_PAD_PLAY);
 p_input(&m,P_BOTTOM,P_LONG,at+1000,0);p_input(&m,P_BOTTOM,P_RELEASE,at+2900,0);
 assert(m.page==P_PAD_PLAY&&!m.pad_exit_hint&&!m.pad_hold_since&&!m.pad_key_plus_one);
 now=at+3000;p_input(&m,P_BOTTOM,P_PRESS,now,0);at=now;
 p_tick(&m,at+P_PAD_EXIT_MS-1);assert(m.page==P_PAD_PLAY&&m.pad_exit_hint);
 p_tick(&m,at+P_PAD_EXIT_MS);assert(m.page==P_HOME&&m.focus==4&&!m.pad.slot&&!m.pad_exit_hint);
 p_input(&m,P_BOTTOM,P_RELEASE,at+P_PAD_EXIT_MS+100,0);assert(m.page==P_HOME&&m.focus==4);
 now=at+P_PAD_EXIT_MS+200;
 choose(&m,4);m.sensor=P_SENSOR_READY;v=(p_pad_view_t){.slot=1,.advertising=true,.mode=PAD_RACE_AXES,.generation=2};
 p_model_pad_view(&m,&v);tap(&m,P_TOP);tap(&m,P_BOTTOM);assert(m.page==P_PAD_PLAY&&!m.pad_key_plus_one);
 p_input(&m,P_BOTTOM,P_PRESS,now,0);at=now;p_input(&m,P_BOTTOM,P_LONG,at+500,0);
 assert(m.pressed[P_BOTTOM]&&!m.suppress_release[P_BOTTOM]);
 p_tick(&m,at+P_PAD_EXIT_MS);assert(m.page==P_HOME);p_input(&m,P_BOTTOM,P_RELEASE,at+P_PAD_EXIT_MS+1,0);
 now=at+P_PAD_EXIT_MS+2;
 choose(&m,4);m.sensor=P_SENSOR_READY;v.mode=PAD_MOTION;v.generation=3;p_model_pad_view(&m,&v);
 p_input(&m,P_MIDDLE,P_PRESS,now,0);p_input(&m,P_BOTTOM,P_PRESS,now,0);
 v.slot=0;p_model_pad_view(&m,&v);
 assert(m.suppress_release[P_MIDDLE]&&m.suppress_release[P_BOTTOM]&&!m.pad_hold_since);
 p_input(&m,P_MIDDLE,P_RELEASE,now+1,0);p_input(&m,P_BOTTOM,P_RELEASE,now+2,0);
 assert(m.page==P_PAD_PLAY&&m.focus==0);now+=3;
 v.slot=1;v.generation=4;p_model_pad_view(&m,&v);uint32_t revision=m.revision;
 v.values[0]=42;p_model_pad_view(&m,&v);assert(m.pad.values[0]==42&&m.revision==revision);
 v.layout.count=1;p_model_pad_view(&m,&v);assert(m.revision!=revision&&m.pad.layout.count==1);
 m.timer_state=P_TIMER_RUNNING;m.deadline_ms=now+10;p_tick(&m,now+11);
 assert(m.page==P_ALARM&&!m.pad.slot&&!m.pad_key_plus_one);
}
/* A linked zone page holds the pad before any game: every key is a button for it,
 * a short bottom press does not leave, the long press does, and a disconnect returns
 * to the pairing instructions where the bottom key goes home again. */
static void controller_linked_zone(void){
 p_model_t m;init(&m,0);choose(&m,4);m.sensor=P_SENSOR_READY;
 p_pad_view_t v={.advertising=true,.linked=true,.generation=1};p_model_pad_view(&m,&v);
 tap(&m,P_TOP);assert(m.pad_key_plus_one==1);
 tap(&m,P_BOTTOM);assert(m.pad_key_plus_one==3&&m.page==P_PAD_PLAY);m.pad_key_plus_one=0;
 v.slot=1;v.mode=PAD_RACE_AXES;v.generation=2;p_model_pad_view(&m,&v);
 tap(&m,P_TOP);assert(!m.pad_key_plus_one&&m.page==P_PAD_PLAY);
 v.slot=0;v.mode=0;v.generation=3;p_model_pad_view(&m,&v);
 tap(&m,P_MIDDLE);assert(m.pad_key_plus_one==2);m.pad_key_plus_one=0;
 p_input(&m,P_BOTTOM,P_PRESS,now,0);uint64_t at=now;
 p_tick(&m,at+P_PAD_EXIT_HINT_MS);assert(m.pad_exit_hint&&m.page==P_PAD_PLAY);
 p_tick(&m,at+P_PAD_EXIT_MS);assert(m.page==P_HOME&&m.focus==4&&!m.pad.linked);
 p_input(&m,P_BOTTOM,P_RELEASE,at+P_PAD_EXIT_MS+1,0);assert(m.page==P_HOME&&!m.pad_key_plus_one);
 now=at+P_PAD_EXIT_MS+2;
 choose(&m,4);m.sensor=P_SENSOR_READY;v=(p_pad_view_t){.advertising=true,.linked=true,.generation=4};
 p_model_pad_view(&m,&v);p_input(&m,P_BOTTOM,P_PRESS,now,0);
 v.linked=false;v.generation=5;p_model_pad_view(&m,&v);
 assert(m.page==P_PAD_PLAY&&m.suppress_release[P_BOTTOM]&&!m.pad_hold_since);
 p_input(&m,P_BOTTOM,P_RELEASE,now+1,0);now+=2;assert(m.page==P_PAD_PLAY&&!m.pad_key_plus_one);
 tap(&m,P_BOTTOM);assert(m.page==P_HOME&&m.focus==4);
}
static void physical_mapping_and_editable_timer(void) {
 p_key_t key=P_OK;assert(p_key_from_bsp_index(0,&key)&&key==P_TOP);
 assert(p_key_from_bsp_index(1,&key)&&key==P_MIDDLE);assert(p_key_from_bsp_index(2,&key)&&key==P_BOTTOM);
 assert(!p_key_from_bsp_index(3,&key));assert(p_key_from_adc_mv(149,&key)&&key==P_TOP);
 assert(p_key_from_adc_mv(150,&key)&&key==P_MIDDLE);assert(p_key_from_adc_mv(447,&key)&&key==P_BOTTOM);
 assert(!p_key_from_adc_mv(1900,&key)&&!p_key_from_adc_mv(-1,&key));
 p_model_t m;init(&m,3);assert(m.focus_minutes==25&&m.break_minutes==5);choose(&m,2);choose(&m,2);
 assert(m.page==P_TIMER_SETTINGS&&p_menu_count(&m)==3);choose(&m,0);assert(m.page==P_TIMER_FOCUS&&p_menu_count(&m)==1);
 /* Middle raises and top lowers one minute per press, never moving a focus. */
 tap(&m,P_MIDDLE);assert(m.timer_draft_focus_minutes==26&&m.page==P_TIMER_FOCUS);
 tap(&m,P_MIDDLE);tap(&m,P_TOP);tap(&m,P_TOP);tap(&m,P_TOP);assert(m.timer_draft_focus_minutes==24);
 /* One bottom press saves: the idle timer shows the new length at once. */
 for(unsigned i=0;i<6;i++)tap(&m,P_MIDDLE);
 tap(&m,P_BOTTOM);
 assert(m.page==P_TIMER_SETTINGS&&m.focus==0&&m.focus_minutes==30&&m.remaining_ms==1800000&&m.dirty);
 choose(&m,1);assert(m.page==P_TIMER_BREAK);
 for(unsigned i=0;i<6;i++)tap(&m,P_TOP);assert(m.timer_draft_break_minutes==1);
 tap(&m,P_MIDDLE);assert(m.timer_draft_break_minutes==2);tap(&m,P_BOTTOM);
 assert(m.page==P_TIMER_SETTINGS&&m.focus==1&&m.break_minutes==2);
 choose(&m,2);assert(m.page==P_TIMER&&m.focus==2);
 /* A started round keeps its length; the change applies next round. */
 choose(&m,0);uint64_t deadline=m.deadline_ms;choose(&m,2);choose(&m,0);tap(&m,P_TOP);tap(&m,P_BOTTOM);
 assert(m.focus_minutes==29&&m.deadline_ms==deadline&&m.timer_cycle_ms==1800000&&m.timer_state==P_TIMER_RUNNING);
 /* A held key repeats after a short delay: one minute at a time first, then
  * snapping by five, so a long hold is quick and a short press stays exact. */
 choose(&m,0);m.timer_draft_focus_minutes=7;
 p_input(&m,P_MIDDLE,P_PRESS,now,0);assert(m.timer_draft_focus_minutes==8);
 uint64_t at=now+P_TIMER_REPEAT_DELAY_MS;
 p_tick(&m,at-1);assert(m.timer_draft_focus_minutes==8);
 for(unsigned i=0;i<P_TIMER_FINE_REPEATS;i++){p_tick(&m,at);at+=P_TIMER_REPEAT_MS;}
 assert(m.timer_draft_focus_minutes==8+P_TIMER_FINE_REPEATS);
 p_tick(&m,at);assert(m.timer_draft_focus_minutes==15);at+=P_TIMER_REPEAT_MS;
 p_tick(&m,at);assert(m.timer_draft_focus_minutes==20);
 p_input(&m,P_MIDDLE,P_RELEASE,at+1,0);
 assert(m.page==P_TIMER_FOCUS&&!m.timer_repeat_key);now=at+2000;
 p_tick(&m,now);assert(m.timer_draft_focus_minutes==20);
 /* The reported case: nine minutes is two presses down from eleven. */
 m.timer_draft_focus_minutes=11;tap(&m,P_TOP);tap(&m,P_TOP);assert(m.timer_draft_focus_minutes==9);
 /* Every hold starts at one minute again. */
 p_input(&m,P_TOP,P_PRESS,now,0);p_tick(&m,now+P_TIMER_REPEAT_DELAY_MS);assert(m.timer_draft_focus_minutes==7);
 p_input(&m,P_TOP,P_RELEASE,now+P_TIMER_REPEAT_DELAY_MS+1,0);now+=1000;
 /* Generic back abandons the draft. */
 p_back(&m,now);assert(m.page==P_TIMER_SETTINGS&&m.focus==0&&m.focus_minutes==29&&m.timer_draft_focus_minutes==29);
 choose(&m,1);p_back(&m,now);assert(m.page==P_TIMER_SETTINGS&&m.focus==1&&m.break_minutes==2);
 assert(m.deadline_ms==deadline);
}
static void card_album_navigation(void) {
 p_model_t m;init(&m,0);choose(&m,1);assert(m.page==P_CARD&&m.focus==0&&p_menu_count(&m)==3);
 tap(&m,P_BOTTOM);assert(m.page==P_CARD_CONNECT&&p_menu_count(&m)==1);
 tap(&m,P_BOTTOM);assert(m.page==P_CARD&&m.focus==0);
 tap(&m,P_MIDDLE);assert(m.focus==1);tap(&m,P_BOTTOM);
 assert(m.page==P_ALBUM&&p_menu_count(&m)==1);tap(&m,P_BOTTOM);assert(m.page==P_CARD&&m.focus==1);
 tap(&m,P_MIDDLE);assert(m.focus==2);tap(&m,P_BOTTOM);assert(m.page==P_HOME&&m.home_focus==1);
}
static void complete_answer_catalog_and_timer_bounds(void) {
 p_model_t m;now=100;p_init(&m,0,0,384,now);assert(m.fortune.count==384);
 choose(&m,2);choose(&m,2);choose(&m,0);
 for(unsigned i=0;i<100;i++)tap(&m,P_MIDDLE);assert(m.timer_draft_focus_minutes==120);
 for(unsigned i=0;i<130;i++)tap(&m,P_TOP);assert(m.timer_draft_focus_minutes==1);
 p_back(&m,now);assert(m.timer_draft_focus_minutes==25&&m.focus_minutes==25);choose(&m,1);
 for(unsigned i=0;i<70;i++)tap(&m,P_MIDDLE);assert(m.timer_draft_break_minutes==60);
 p_back(&m,now);choose(&m,2);assert(m.page==P_TIMER&&m.focus_minutes==25&&m.break_minutes==5);
}
/* Screen-down Pomodoro: deliberate hold, bump tolerance, and no auto-restart
 * after a key pause or an alarm that rang while the screen was down. */
static void timer_face_down(void) {
 p_model_t m;init(&m,3);m.sensor=P_SENSOR_READY;
 p_model_face(&m,true,now);assert(!m.face_seen&&!m.face_down);
 choose(&m,2);assert(m.page==P_TIMER&&!m.face_armed);
 uint64_t t=now;
 p_model_face(&m,false,t);p_model_face(&m,false,t+249);assert(!m.face_armed);
 p_model_face(&m,false,t+250);assert(m.face_armed&&!m.face_down);
 t+=300;p_model_face(&m,true,t);p_model_face(&m,true,t+499);assert(!m.face_down);
 p_model_face(&m,true,t+500);assert(m.face_down&&m.timer_state==P_TIMER_IDLE);
 p_model_face(&m,true,t+1499);assert(m.timer_state==P_TIMER_IDLE&&!m.cue_pending);
 p_model_face(&m,true,t+1500);
 assert(m.timer_state==P_TIMER_RUNNING&&m.phase==P_FOCUS&&m.cue_pending==P_CUE_START&&!m.face_armed);
 m.cue_pending=P_CUE_NONE;
 p_model_face(&m,true,t+5000);assert(m.timer_state==P_TIMER_RUNNING&&!m.cue_pending&&m.face_down);
 /* A single edge-on reading from a table bump neither wakes nor re-arms. */
 p_model_face(&m,false,t+5100);p_model_face(&m,true,t+5200);assert(m.face_down&&!m.face_armed);
 t+=6000;m.display_dim=true;p_model_face(&m,false,t);assert(m.face_down);
 p_model_face(&m,false,t+250);
 assert(!m.face_down&&!m.display_dim&&m.face_armed&&m.last_input_ms==t+250&&m.timer_state==P_TIMER_RUNNING);
 /* Pausing by key while face down must not resume on its own. */
 now=t+300;p_model_face(&m,true,now);p_model_face(&m,true,now+600);assert(m.face_down&&m.face_armed);
 now+=700;choose(&m,0);assert(m.timer_state==P_TIMER_PAUSED&&!m.face_armed);
 uint32_t paused=m.remaining_ms;
 p_model_face(&m,true,now+3000);assert(m.timer_state==P_TIMER_PAUSED);
 uint64_t f=now+3100;
 p_model_face(&m,false,f);p_model_face(&m,false,f+250);assert(m.face_armed&&!m.face_down);
 p_model_face(&m,true,f+300);p_model_face(&m,true,f+1800);
 assert(m.timer_state==P_TIMER_RUNNING&&m.remaining_ms==paused&&m.cue_pending==P_CUE_START);
 m.cue_pending=P_CUE_NONE;
 /* The alarm rings while face down: no auto-start; turning over silences it. */
 uint64_t a=m.deadline_ms;now=a;p_tick(&m,a);
 assert(m.page==P_ALARM&&m.alarm_active&&m.face_down&&!m.face_armed);
 p_model_face(&m,true,a+2000);assert(m.page==P_ALARM&&m.alarm_active&&m.phase==P_FOCUS);
 p_model_face(&m,false,a+2100);p_model_face(&m,false,a+2349);assert(m.alarm_active);
 p_model_face(&m,false,a+2350);
 assert(!m.alarm_active&&!m.ring_pending&&!m.face_down&&m.face_armed&&m.page==P_ALARM);
 p_model_face(&m,true,a+2400);p_model_face(&m,true,a+3900);
 assert(m.page==P_TIMER&&m.phase==P_REST&&m.timer_state==P_TIMER_RUNNING&&m.cue_pending==P_CUE_START);
 assert(m.face_down&&!m.face_armed);m.cue_pending=P_CUE_NONE;
 /* Face up on the desk when it rings: a key, not gravity, stops the bell. */
 p_model_face(&m,false,a+4000);p_model_face(&m,false,a+4250);assert(!m.face_down);
 uint64_t b=m.deadline_ms;now=b;p_tick(&m,b);assert(m.page==P_ALARM&&m.alarm_active);
 p_model_face(&m,false,b+100);assert(m.alarm_active&&m.face_armed);
 now=b+200;tap(&m,P_TOP);assert(!m.alarm_active&&m.page==P_ALARM);
 choose(&m,2);assert(m.page==P_HOME&&!m.face_seen&&!m.face_down);
}

static void maze_onboarding_clear_to_tutorial(void) {
 p_model_t m;now=100;p_init(&m,0,0,384,now);p_boot_begin(&m);p_boot_visible(&m,now);now+=3300;p_tick(&m,now);
 assert(m.page==P_WELCOME);
 tap(&m,P_BOTTOM);
 assert(m.page==P_IMU_CAL&&m.imu_cal_onboarding);
 m.sensor=P_SENSOR_READY;
 choose(&m,0);
 const float cal_a[3]={0.0f,0.0f,-1.0f}, cal_g[3]={0.0f,0.0f,0.0f};
 for(int i=0;i<180 && m.imu_flat_cal.phase!=P_CAL_DONE;i++){
  p_model_imu_cal_sample(&m,cal_a,cal_g,0,0,true,now);
  now+=20;
 }
 assert(m.imu_flat_cal.phase==P_CAL_DONE && m.imu_cal.valid && p_menu_count(&m)==2);
 choose(&m,0);
 assert(m.page==P_MAZE&&m.maze.running&&m.maze.onboarding&&m.maze.level==0);
 m.sensor=P_SENSOR_READY;
 /* Clear level 1 during onboarding: button 0 advances while keeping onboarding active. */
 m.maze.cleared=true;m.focus=0;assert(p_menu_count(&m)==2);
 choose(&m,0);
 assert(m.page==P_MAZE&&m.maze.running&&!m.maze.cleared&&m.maze.level==1&&m.maze.onboarding);
 /* Clear level 2 during onboarding: button 1 opens tutorial QR, exiting tutorial goes Home. */
 m.maze.cleared=true;m.focus=0;assert(p_menu_count(&m)==2);
 choose(&m,1);
 assert(m.page==P_TUTORIAL&&!m.maze.onboarding&&m.tutorial_return_home&&p_menu_count(&m)==1);
 choose(&m,0);
 assert(m.page==P_HOME&&m.focus==0&&!m.tutorial_return_home);
 /* Entering Gravity Maze from Home: onboarding is false; button 1 after clear goes back to Home. */
 choose(&m,3);assert(m.page==P_MAZE&&!m.maze.running&&!m.maze.onboarding);
 choose(&m,0);assert(m.page==P_MAZE&&m.maze.running&&!m.maze.onboarding);
 m.maze.cleared=true;m.focus=0;assert(p_menu_count(&m)==2);
 choose(&m,1);assert(m.page==P_HOME&&m.focus==3&&!m.tutorial_return_home);
 /* Entering Tutorial from More still returns to More. */
 choose(&m,5);assert(m.page==P_MORE);
 choose(&m,3);assert(m.page==P_TUTORIAL&&!m.tutorial_return_home);
 choose(&m,0);assert(m.page==P_MORE&&m.focus==3);
}

int main(void) {
 complete_answer_catalog_and_timer_bounds();physical_mapping_and_editable_timer();card_album_navigation();navigation_and_long_release(); maze_onboarding_and_fortune();maze_onboarding_clear_to_tutorial();silent_sensor_onboarding_home();standard_board();
 timer_background_pause_alarm(); sleep_wake_and_large_time(); alarm_during_held_press();
 boot_first_frame_and_skip();controller_navigation_and_keys();controller_linked_zone();timer_face_down();
 puts("model: 15 behavioral groups passed"); return 0;
}
