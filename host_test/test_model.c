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
 choose(&m,5); assert(m.page==P_MORE && p_menu_count(&m)==7);
 choose(&m,1); assert(m.page==P_GUIDE && p_menu_count(&m)==1);
 p_input(&m,P_OK,P_PRESS,now,0); p_input(&m,P_OK,P_LONG,now+900,0);
 assert(m.page==P_GUIDE); p_input(&m,P_OK,P_RELEASE,now+950,0);
 assert(m.page==P_GUIDE); now+=1000;choose(&m,0);assert(m.page==P_MORE);
 choose(&m,2); assert(m.page==P_SETTINGS && p_menu_count(&m)==4);
 choose(&m,0); assert(m.volume_index==4 && m.dirty);
 choose(&m,0); assert(m.volume_index==0);
 choose(&m,1); assert(m.brightness_index==2);
 choose(&m,2); assert(m.test_chime_pending);
 choose(&m,3); assert(m.page==P_MORE);
 choose(&m,3); assert(m.page==P_THEMES && p_menu_count(&m)==4);
 choose(&m,1); assert(m.page==P_THEMES && m.theme==P_THEME_GREEN);
 choose(&m,2); assert(m.page==P_THEMES && m.theme==P_THEME_PINK);
 choose(&m,3); choose(&m,0); assert(m.page==P_VIDEO && p_menu_count(&m)==1);
 choose(&m,0); choose(&m,4); assert(m.page==P_INSTALLER);
 m.installer_failed=true;choose(&m,0);assert(!m.installer_failed);p_back(&m,now);assert(m.page==P_MORE&&m.focus==4);
 choose(&m,5);assert(m.page==P_UPDATE);p_back(&m,now);assert(m.page==P_MORE&&m.focus==5);
 choose(&m,6); assert(m.page==P_HOME && m.focus==5);
 choose(&m,4); assert(m.page==P_CONTROLLER && p_menu_count(&m)==3);
 choose(&m,1);assert(m.page==P_PAD_PLAY && m.pad_profile==1);p_back(&m,now);
 choose(&m,2); assert(m.page==P_HOME);
}

/* Catches immediate results, answer repetition, and stale pending results after exit. */
static void fortune_onboarding(void) {
 p_model_t m;now=100;p_init(&m,0,0,384,now);p_boot_begin(&m);p_boot_visible(&m,now);now+=3300;p_tick(&m,now);
 assert(m.page==P_FORTUNE&&m.fortune.tutorial);p_model_shake(&m,2000,0,now);assert(!m.fortune.revealed);
 assert(p_menu_count(&m)==0);tap(&m,P_BOTTOM);assert(m.page==P_FORTUNE);
 m.sensor=P_SENSOR_READY;p_model_shake(&m,800,0,now);now+=10000;p_tick(&m,now);assert(m.fortune.progress_ms==800);
 p_model_shake(&m,1200,UINT32_MAX,now);assert(m.fortune.revealed&&m.fortune.index==114&&m.tutorial_seen&&m.dirty);
 choose(&m,0);assert(m.fortune.tutorial&&!m.fortune.revealed);p_model_shake(&m,2000,UINT32_MAX,now);assert(m.fortune.index<114);
 choose(&m,1);choose(&m,0);assert(m.page==P_FORTUNE&&!m.fortune.tutorial);
 m.sensor=P_SENSOR_READY;p_model_shake(&m,2000,UINT32_MAX,now);assert(m.fortune.index==383);
 uint8_t buf[P_SAVE_CAP];size_t len=p_save_encode(&m,7,now,buf,sizeof buf);p_model_t next; p_init(&next,0,0,384,0);
 assert(p_save_decode(&next,buf,len,0,NULL)&&next.tutorial_seen);p_boot_begin(&next);p_boot_visible(&next,100);p_tick(&next,3400);assert(next.page==P_HOME);
}

static void standard_onboarding_home(void) {
 p_model_t m;p_init(&m,0,0,384,0);p_boot_begin(&m);p_boot_visible(&m,0);p_tick(&m,3400);
 assert(m.page==P_FORTUNE && m.fortune.tutorial);
 m.sensor=P_SENSOR_MISSING;assert(p_menu_count(&m)==0);now=3410;p_tick(&m,now);tap(&m,P_BOTTOM);
 p_tick(&m,6409);assert(m.page==P_FORTUNE);p_tick(&m,6410);now=6411;
 assert(m.page==P_HOME && m.tutorial_seen);
 choose(&m,0);assert(!m.fortune.tutorial);choose(&m,0);assert(m.page==P_HOME);
 choose(&m,4);m.sensor=P_SENSOR_MISSING;assert(p_menu_count(&m)==1);choose(&m,0);assert(m.page==P_HOME);
 m.page=P_DUEL;m.room.phase=DUEL_RULES;m.sensor=P_SENSOR_MISSING;assert(p_menu_count(&m)==1);choose(&m,0);
 assert(m.page==P_ROOM && m.room_action==P_ROOM_CANCEL);
}

/* First boot finishes its logo even when a wake key is held. */
/* Catches background freezing, running reboot assumptions, unwanted reset and phase auto-start. */
static void timer_background_pause_alarm(void) {
 p_model_t m;init(&m,3);choose(&m,2);assert(p_menu_count(&m)==4);
 choose(&m,0);assert(m.timer_state==P_TIMER_RUNNING);uint64_t original=m.deadline_ms;
 m.dirty=false;p_tick(&m,now+60000);assert(m.dirty);now+=60001;
 choose(&m,0);assert(m.timer_state==P_TIMER_PAUSED);uint32_t paused=m.remaining_ms;
 p_tick(&m,now+5000);assert(p_remaining(&m,now+5000)==paused);now+=5001;
 choose(&m,1);assert(m.page==P_TIMER_RESET&&m.focus==0);choose(&m,0);assert(m.timer_state==P_TIMER_PAUSED);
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
 choose(&m,1);choose(&m,1);assert(m.remaining_ms==300000&&m.deadline_ms==now-1+300000);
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
 p_tick(&m,103300);assert(m.page==P_FORTUNE);
 for(unsigned key=0;key<3;key++) {
  init(&m,3);m.tutorial_seen=true;p_boot_begin(&m);p_boot_visible(&m,100);
  p_input(&m,(p_key_t)key,P_PRESS,120,4);
  assert(m.page==P_HOME && !m.boot_sound_pending);
  p_input(&m,(p_key_t)key,P_LONG,1020,4);
  p_input(&m,(p_key_t)key,P_RELEASE,1100,4);
  assert(m.page==P_HOME && m.focus==0);
 }
}

static void controller_navigation_and_keys(void){
 p_model_t m;init(&m,0);choose(&m,4);assert(m.page==P_CONTROLLER);
 choose(&m,0);assert(m.page==P_PAD_PLAY);tap(&m,P_BOTTOM);assert(m.page==P_CONTROLLER);
 m.sensor=P_SENSOR_MISSING;assert(p_menu_count(&m)==1);choose(&m,0);assert(m.page==P_HOME&&m.focus==4);
 choose(&m,4);m.sensor=P_SENSOR_READY;choose(&m,0);assert(m.page==P_PAD_PLAY);
 tap(&m,P_BOTTOM);assert(m.page==P_CONTROLLER);
 m.sensor=P_SENSOR_READY;choose(&m,0);m.sensor=P_SENSOR_READY;
 p_pad_view_t v={.slot=1,.advertising=true};p_model_pad_view(&m,&v);
 tap(&m,P_TOP);assert(m.pad_key_plus_one==1);tap(&m,P_MIDDLE);assert(m.pad_key_plus_one==2);
 m.pad_key_plus_one=0;tap(&m,P_BOTTOM);assert(!m.pad_key_plus_one&&m.pad_center_at);
 p_tick(&m,m.pad_center_at);assert(m.pad_center_due);now+=500;m.pad_center_due=false;
 tap(&m,P_BOTTOM);tap(&m,P_BOTTOM);assert(m.page==P_CONTROLLER&&!m.pad_key_plus_one&&!m.pad_center_at);
 m.sensor=P_SENSOR_READY;choose(&m,0);p_model_pad_view(&m,&v);
 tap(&m,P_BOTTOM);v.slot=0;p_model_pad_view(&m,&v);assert(!m.pad_center_at);
 m.timer_state=P_TIMER_RUNNING;m.deadline_ms=now+10;p_tick(&m,now+11);
 assert(m.page==P_ALARM&&!m.pad.slot&&!m.pad_key_plus_one);
}
static void physical_mapping_and_editable_timer(void) {
 p_key_t key=P_OK;assert(p_key_from_bsp_index(0,&key)&&key==P_TOP);
 assert(p_key_from_bsp_index(1,&key)&&key==P_MIDDLE);assert(p_key_from_bsp_index(2,&key)&&key==P_BOTTOM);
 assert(!p_key_from_bsp_index(3,&key));assert(p_key_from_adc_mv(149,&key)&&key==P_TOP);
 assert(p_key_from_adc_mv(150,&key)&&key==P_MIDDLE);assert(p_key_from_adc_mv(447,&key)&&key==P_BOTTOM);
 assert(!p_key_from_adc_mv(1900,&key)&&!p_key_from_adc_mv(-1,&key));
 p_model_t m;init(&m,3);assert(m.focus_minutes==25&&m.break_minutes==5);choose(&m,2);choose(&m,2);
 assert(m.page==P_TIMER_SETTINGS&&p_menu_count(&m)==4);choose(&m,0);assert(m.page==P_TIMER_FOCUS);
 choose(&m,3);choose(&m,2);assert(m.timer_draft_focus_minutes==31);choose(&m,4);
 choose(&m,1);choose(&m,0);assert(m.timer_draft_break_minutes==1);choose(&m,4);choose(&m,2);
 assert(m.page==P_TIMER&&m.focus_minutes==31&&m.break_minutes==1&&m.remaining_ms==1860000&&m.dirty);
 choose(&m,0);uint64_t deadline=m.deadline_ms;choose(&m,2);choose(&m,0);choose(&m,0);choose(&m,4);choose(&m,2);
 assert(m.focus_minutes==26&&m.deadline_ms==deadline&&m.timer_cycle_ms==1860000&&m.timer_state==P_TIMER_RUNNING);
 choose(&m,2);choose(&m,1);choose(&m,3);choose(&m,5);assert(m.timer_draft_break_minutes==1);
 choose(&m,3);assert(m.break_minutes==1&&m.deadline_ms==deadline);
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
 for(unsigned i=0;i<30;i++)choose(&m,3);assert(m.timer_draft_focus_minutes==120);
 for(unsigned i=0;i<30;i++)choose(&m,0);assert(m.timer_draft_focus_minutes==1);
 choose(&m,5);assert(m.timer_draft_focus_minutes==25);choose(&m,1);
 for(unsigned i=0;i<20;i++)choose(&m,3);assert(m.timer_draft_break_minutes==60);
 choose(&m,4);choose(&m,3);assert(m.focus_minutes==25&&m.break_minutes==5);
}

int main(void) {
 complete_answer_catalog_and_timer_bounds();physical_mapping_and_editable_timer();card_album_navigation();navigation_and_long_release(); fortune_onboarding();standard_onboarding_home();
 timer_background_pause_alarm(); sleep_wake_and_large_time(); alarm_during_held_press();
 boot_first_frame_and_skip();controller_navigation_and_keys();
 puts("model: 13 behavioral groups passed"); return 0;
}
