#include "passport_model.h"
#include <string.h>

#define SAVE_HEADER 52u
#define SAVE_LENGTH (SAVE_HEADER + 2u * P_WORD_BYTES + 4u)
#define SAVE_VERSION 6u

static uint64_t after(uint64_t now, uint32_t delay) {
 return UINT64_MAX-now<delay ? UINT64_MAX : now+delay;
}
static bool elapsed(uint64_t now,uint64_t start,uint64_t interval) {
 return now>=start && now-start>=interval;
}
static void changed(p_model_t *m,bool persistent) {
 m->revision++;
 if(persistent) m->dirty=true;
}
static p_sensor_status_t sensor_on_entry(const p_model_t *m){return m->standard_hw?P_SENSOR_MISSING:P_SENSOR_STARTING;}
/* A standard device never sees the Motion game onboarding, so its logo is skippable too. */
static bool onboarded(const p_model_t *m){return m->tutorial_seen||m->standard_hw;}
static void game_reset(p_model_t *m) {
 uint16_t best=m->game.best;
 memset(&m->game,0,sizeof m->game);
 m->game.best=best;
 m->game.lane=1;
}
static void game_start(p_model_t *m,uint32_t seed,uint64_t now) {
 game_reset(m);
 m->game.running=true;
 m->game.started_ms=now;
 m->game.last_tick_ms=now;
 m->game.rng=seed?seed:(uint32_t)(now^0x9e3779b9u);
 for(unsigned i=0;i<3;i++){
  m->game.rng=m->game.rng*1664525u+1013904223u;
  m->game.obs_active[i]=true;
  m->game.obs_x[i]=(int16_t)(240+i*128);
  m->game.obs_lane[i]=(uint8_t)((m->game.rng>>16)%3u);
  m->game.obs_art[i]=(uint8_t)((m->game.rng>>20)%4u);
 }
 changed(m,false);
}
static void page(p_model_t *m,p_page_t target) {
 if(m->page==P_HOME) m->home_focus=m->focus;
 if(target==P_INSTALLER || target==P_UPDATE)m->installer_failed=m->installer_confirmed=false;
 m->unsupported_home_at=0;
 if(!((m->page==P_TIMER||m->page==P_ALARM)&&(target==P_TIMER||target==P_ALARM))){
  m->face_seen=m->face_is_down=m->face_down=false;m->face_since=0;
 }
 m->face_armed=false;
 if(target==P_FORTUNE) {
  p_fortune_reset(&m->fortune,false);
  m->ab=(p_ab_t){0};
  m->sensor=sensor_on_entry(m);
 } else if(m->page==P_FORTUNE) {
  m->ab=(p_ab_t){0};
 }
 if(target==P_CONTROLLER || target==P_PAD_PLAY || target==P_MAZE || target==P_IMU_CAL)m->sensor=sensor_on_entry(m);
 if(target==P_MAZE)p_maze_reset_all(&m->maze);
 else if(m->page==P_MAZE)m->maze.onboarding=false;
 if(target==P_IMU_CAL)p_imu_flat_cal_reset(&m->imu_flat_cal,false);
 else if(m->page==P_IMU_CAL)m->imu_cal_onboarding=false;
 m->tutorial_return_home=false;
 if(target==P_PAD_PLAY || m->page==P_PAD_PLAY){
  m->pad=(p_pad_view_t){0};m->pad_calibrated=false;m->pad_exit_hint=false;m->pad_hold_since=0;m->pad_key_plus_one=0;m->pad_axes_valid=false;
  if(target==P_PAD_PLAY && m->standard_hw)game_reset(m);
 }
 m->page=target;
 m->focus=target==P_HOME ? m->home_focus : 0;
 if(target==P_THEMES)m->focus=(uint8_t)m->theme;
 m->album_controls_visible=false;
 m->card_connection_dialog=m->card_connection_notified=false;
 changed(m,false);
}
static bool bit(const uint8_t *map,unsigned i) { return (map[i/8]&(1u<<(i%8)))!=0; }
bool p_is_known(const p_model_t *m,unsigned i) { return i<m->word_count && bit(m->known,i); }
bool p_is_saved(const p_model_t *m,unsigned i) { return i<m->word_count && bit(m->saved,i); }
unsigned p_known_count(const p_model_t *m) {
 unsigned count=0; for(unsigned i=0;i<m->word_count;i++) count+=p_is_known(m,i); return count;
}
unsigned p_saved_count(const p_model_t *m) {
 unsigned count=0; for(unsigned i=0;i<m->word_count;i++) count+=p_is_saved(m,i); return count;
}
uint32_t p_phase_duration(const p_model_t *m) {
 return (uint32_t)(m->phase==P_REST?m->break_minutes:m->focus_minutes)*60000u;
}
uint32_t p_remaining(const p_model_t *m,uint64_t now) {
 if(m->timer_state!=P_TIMER_RUNNING) return m->remaining_ms;
 if(now>=m->deadline_ms) return 0;
 uint64_t remaining=m->deadline_ms-now;
 return remaining>UINT32_MAX?UINT32_MAX:(uint32_t)remaining;
}
uint8_t p_volume_percent(const p_model_t *m) {
 static const uint8_t percent[]={0,25,50,75,100,95};
 return m && m->volume_index<sizeof percent ? percent[m->volume_index] : 0;
}

void p_init(p_model_t *m,uint16_t count,uint32_t id,uint16_t answers,uint64_t now) {
 memset(m,0,sizeof(*m));
 m->page=P_HOME; m->word_count=count>P_WORD_CAP?P_WORD_CAP:count;
 m->catalog_id=id; m->answer_count=answers>P_ANSWER_CAP?P_ANSWER_CAP:answers;
#ifdef PASSPORT_INTL
 m->lang=P_LANG_EN;
#else
 m->lang=P_LANG_ZH;
#endif
 m->timer_state=P_TIMER_IDLE; m->phase=P_FOCUS; m->duration_index=1;
 m->focus_minutes=25;m->break_minutes=5;m->timer_cycle_ms=1500000;
 m->remaining_ms=1500000; m->volume_index=5; m->brightness_index=1;
 m->last_input_ms=now; m->last_checkpoint_ms=now;
 m->fortune.count=m->answer_count;
}
void p_boot_begin(p_model_t *m) {
 m->boot_visible=false;m->boot_sound_pending=false;page(m,P_BOOT);
}
void p_model_hardware(p_model_t *m,bool motion) {
#ifdef PASSPORT_INTL_STANDARD
 motion=false;
#endif
 m->standard_hw=!motion;
 if(!motion)m->sensor=P_SENSOR_MISSING;
 changed(m,false);
}
void p_boot_visible(p_model_t *m,uint64_t now) {
 if(m->page!=P_BOOT || m->boot_visible)return;
 m->boot_visible=true;m->boot_started_ms=now;m->boot_sound_pending=true;
 m->last_input_ms=now;changed(m,false);
}
static void boot_finish(p_model_t *m,uint64_t now) {
 m->boot_sound_pending=false;m->last_input_ms=now;
 for(unsigned i=0;i<3;i++)if(m->pressed[i])m->suppress_release[i]=true;
 /* A Motion board explains the shake first; the draw opens on the bottom key. */
 page(m,onboarded(m)?P_HOME:P_WELCOME);
}
unsigned p_menu_count(const p_model_t *m) {
 switch(m->page) {
 case P_HOME:return 6;
 case P_CONTROLLER:case P_PAD_PLAY:return 1;
 case P_WELCOME:return 1;
 case P_MORE:return 7;
 case P_IMU_CAL:
  if(m->standard_hw || m->sensor==P_SENSOR_MISSING || m->sensor==P_SENSOR_STARTING)return 1;
  if(m->imu_flat_cal.phase==P_CAL_SETTLING || m->imu_flat_cal.phase==P_CAL_SAMPLING)return 0;
  if(m->imu_flat_cal.phase==P_CAL_DONE)return m->imu_cal_onboarding?2:3;
  if(m->imu_cal_onboarding)return 2;
  return m->imu_cal.valid?3:2;
 case P_MAZE:
  if(m->standard_hw || m->sensor==P_SENSOR_MISSING)return 1;
  if(!m->maze.running)return 3;
  if(m->maze.cleared)return 2;
  if(m->maze.paused)return 4;
  return 0;
 case P_UPDATE:return m->installer_failed?2:1;
 case P_INSTALLER:return m->installer_failed||!m->installer_confirmed?2:1;
 case P_CARD:return 3;
 case P_ALBUM:return 1;
 case P_CARD_CONNECT:return m->card_connection_dialog?2:1;
 case P_SETTINGS:return 5;
 case P_THEMES:return 4;
 case P_TIMER:return 4;
 case P_TIMER_SETTINGS:return 3;
 case P_TIMER_FOCUS:case P_TIMER_BREAK:return 1;
 case P_ALARM:return 3;
 case P_FORTUNE:return m->fortune.revealed?2u:(m->fortune.drawn)?0u:m->standard_hw?2u:m->fortune.tutorial?0u:1u;
 case P_TIMER_RESET:return 2;

 default:return 1;
 }
}
static const p_page_t more_pages[]={P_SETTINGS,P_THEMES,P_IMU_CAL,P_TUTORIAL,P_INSTALLER,P_UPDATE,P_HOME};
/* Leaving a "More" child lands on the row that opened it. */
static void back_to_more(p_model_t *m) {
 p_page_t from=m->page;unsigned row=0;
 for(unsigned i=0;i<sizeof more_pages/sizeof *more_pages;i++)if(more_pages[i]==from)row=i;
 page(m,P_MORE);m->focus=(uint8_t)row;
}
void p_back(p_model_t *m,uint64_t now) {
 m->last_input_ms=now;
 switch(m->page) {
 case P_PAD_PLAY:case P_CONTROLLER:page(m,P_HOME);m->focus=4;break;
 case P_MAZE:page(m,P_HOME);m->focus=3;break;
 case P_TUTORIAL:if(m->tutorial_return_home)page(m,P_HOME);else back_to_more(m);break;
 case P_ALBUM:page(m,P_CARD);m->focus=1;break;
 case P_CARD_CONNECT:page(m,P_CARD);break;
 case P_IMU_CAL:
  if(m->imu_cal_onboarding){
   if(m->standard_hw || m->sensor==P_SENSOR_MISSING){page(m,P_HOME);m->focus=3;}
   else {
    page(m,P_MAZE);
    m->maze.onboarding=true;
    p_maze_start_level(&m->maze,0,now);
    m->cue_pending=P_CUE_START;
    changed(m,false);
   }
  }else back_to_more(m);
  break;
 case P_SETTINGS:case P_THEMES:case P_INSTALLER:case P_UPDATE:back_to_more(m);break;
 case P_CARD:case P_WORDS:case P_WORD_CARD:case P_WORD_STATS:page(m,P_HOME);break;
 case P_TIMER_FOCUS:m->timer_draft_focus_minutes=m->timer_edit_original;page(m,P_TIMER_SETTINGS);break;
 case P_TIMER_BREAK:m->timer_draft_break_minutes=m->timer_edit_original;page(m,P_TIMER_SETTINGS);m->focus=1;break;
 case P_TIMER_SETTINGS:page(m,P_TIMER);m->focus=2;break;
 case P_TIMER_RESET:page(m,P_TIMER);m->focus=1;break;
 case P_ABOUT:case P_NOTICES:page(m,P_MORE);break;
 default:page(m,P_HOME);break;
 }
}
static void start_timer(p_model_t *m,uint64_t now) {
 if(m->timer_state!=P_TIMER_PAUSED || m->remaining_ms==0){m->timer_cycle_ms=p_phase_duration(m);m->remaining_ms=m->timer_cycle_ms;}
 m->timer_state=P_TIMER_RUNNING; m->deadline_ms=after(now,m->remaining_ms);
 m->last_checkpoint_ms=now; m->alarm_active=false; m->ring_pending=false;
 m->face_armed=false;
 changed(m,true);
}
/* Duration pages: top lowers, middle raises. A press is always one minute, so
 * any length can be set; a long hold speeds up by snapping to multiples of five. */
static void timer_step(p_model_t *m,bool up,bool coarse) {
 uint16_t *value=m->page==P_TIMER_FOCUS?&m->timer_draft_focus_minutes:&m->timer_draft_break_minutes;
 unsigned maximum=m->page==P_TIMER_FOCUS?120u:60u,v=*value;
 if(!coarse)v=up?v+1u:v-1u;
 else if(up)v=v<5u?v+1u:(v/5u+1u)*5u;
 else v=v<=5u?v-1u:(v-1u)/5u*5u;
 if(v<1u)v=1u;
 if(v>maximum)v=maximum;
 if(v!=*value){*value=(uint16_t)v;changed(m,false);}
}
static bool timer_value_page(const p_model_t *m){return m->page==P_TIMER_FOCUS||m->page==P_TIMER_BREAK;}
/* A linked page owns the keys even before a game claims the pad, so the zone page can
 * switch games; only a long bottom press or a disconnect leaves controller mode. */
static bool pad_owned(const p_model_t *m){return m->page==P_PAD_PLAY && (m->pad.slot || m->pad.linked);}
static void select_item(p_model_t *m,uint64_t now) {
 unsigned focus=m->focus;
 switch(m->page) {
 case P_HOME: {
  static const p_page_t destinations[]={P_FORTUNE,P_CARD,P_TIMER,P_MAZE,P_PAD_PLAY,P_MORE};
  page(m,destinations[focus]); break;
 }
 case P_CONTROLLER:p_back(m,now);break;
 case P_PAD_PLAY:p_back(m,now);break;
 case P_WELCOME:
  m->tutorial_seen=true;changed(m,true);
  if(m->standard_hw){page(m,P_HOME);}
  else if(!m->imu_cal.valid){
   page(m,P_IMU_CAL);
   m->imu_cal_onboarding=true;
   changed(m,false);
  }else {
   page(m,P_MAZE);
   m->maze.onboarding=true;
   p_maze_start_level(&m->maze,0,now);
   m->cue_pending=P_CUE_START;
   changed(m,false);
  }
  break;
 case P_MAZE:
  if(m->standard_hw || m->sensor==P_SENSOR_MISSING){p_back(m,now);}
  else if(!m->maze.running){
   if(focus==0){p_maze_start_level(&m->maze,m->maze.level,now);m->cue_pending=P_CUE_START;changed(m,false);}
   else if(focus==1){m->maze.level=(uint8_t)((m->maze.level+1u)%P_MAZE_LEVEL_COUNT);changed(m,false);}
   else p_back(m,now);
  }else if(m->maze.cleared){
   if(focus==0){
    uint8_t next=(uint8_t)((m->maze.level+1u)%P_MAZE_LEVEL_COUNT);
    p_maze_start_level(&m->maze,next,now);m->cue_pending=P_CUE_START;changed(m,false);
   }else if(m->maze.onboarding){
    page(m,P_TUTORIAL);
    m->tutorial_return_home=true;
   }else p_back(m,now);
  }else if(m->maze.paused){
   if(focus==0){
    m->maze.paused=false;m->maze.last_tick_ms=now;
    if(m->maze.calibrating)p_maze_request_rezero(&m->maze,now);
    changed(m,false);
   }
   else if(focus==1){p_maze_start_level(&m->maze,m->maze.level,now);m->cue_pending=P_CUE_START;changed(m,false);}
   else if(focus==2){p_maze_request_rezero(&m->maze,now);m->maze.paused=false;m->maze.last_tick_ms=now;changed(m,false);}
   else p_back(m,now);
  }
  break;
 case P_IMU_CAL:
  if(m->standard_hw || m->sensor==P_SENSOR_MISSING || m->sensor==P_SENSOR_STARTING){p_back(m,now);}
  else if(m->imu_flat_cal.phase==P_CAL_IDLE){
   if(focus==0){
    p_imu_flat_cal_begin(&m->imu_flat_cal,now);
    m->cue_pending=P_CUE_START;
    changed(m,false);
   }else if(!m->imu_cal_onboarding && m->imu_cal.valid && focus==1){
    p_imu_cal_clear(&m->imu_cal);
    m->imu_cal.save_dirty=true;
    m->imu_cal_changed=true;
    p_imu_flat_cal_reset(&m->imu_flat_cal,false);
    m->focus=0;
    m->cue_pending=P_CUE_START;
    changed(m,false);
   }else p_back(m,now);
  }else if(m->imu_flat_cal.phase==P_CAL_DONE){
   if(focus==1){p_imu_flat_cal_reset(&m->imu_flat_cal,false);m->focus=0;changed(m,false);}
   else p_back(m,now);
  }
  break;
 case P_FORTUNE:
  if(m->fortune.revealed && focus==0){p_fortune_reset(&m->fortune,m->fortune.tutorial);changed(m,false);}
  else if(m->standard_hw && !m->fortune.revealed && !m->fortune.drawn && focus==0){
   if(p_fortune_advance(&m->fortune,P_FORTUNE_TARGET_MS,(uint32_t)(now^m->revision^m->completed^0x5a5a1234u))){
    m->fortune_drawn_at=now;m->cue_pending=P_CUE_DRAWN;m->focus=0;
   }
   changed(m,false);
  }
  else p_back(m,now);
  break;
 case P_CARD:if(focus==0)page(m,P_CARD_CONNECT);else if(focus==1)page(m,P_ALBUM);else p_back(m,now);break;
 case P_ALBUM:p_back(m,now);break;
 case P_CARD_CONNECT:
  if(m->card_connection_dialog&&focus==1){m->card_connection_dialog=false;m->focus=0;changed(m,false);}
  else p_back(m,now);
  break;
 case P_WORDS:case P_WORD_CARD:case P_WORD_STATS:page(m,P_HOME);break;
 case P_TIMER:
  if(focus==3)p_back(m,now);
  else if(focus==2){
   m->timer_draft_focus_minutes=m->focus_minutes;m->timer_draft_break_minutes=m->break_minutes;
   page(m,P_TIMER_SETTINGS);
  }else if(focus==1)page(m,P_TIMER_RESET);
  else if(m->timer_state==P_TIMER_RUNNING){m->remaining_ms=p_remaining(m,now);m->timer_state=P_TIMER_PAUSED;m->face_armed=false;changed(m,true);}
  else start_timer(m,now);
  break;
 case P_TIMER_SETTINGS:
  if(focus<2){
   m->timer_edit_original=focus==0?m->timer_draft_focus_minutes:m->timer_draft_break_minutes;
   page(m,focus==0?P_TIMER_FOCUS:P_TIMER_BREAK);
  }else p_back(m,now);
  break;
 case P_TIMER_FOCUS:case P_TIMER_BREAK: {
  /* One save: the value is in effect when the list reappears. An idle timer
   * shows the new length at once; a started round keeps its own length. */
  bool focus_page=m->page==P_TIMER_FOCUS;
  if(focus_page)m->focus_minutes=m->timer_draft_focus_minutes;else m->break_minutes=m->timer_draft_break_minutes;
  if(m->timer_state==P_TIMER_IDLE){m->timer_cycle_ms=p_phase_duration(m);m->remaining_ms=m->timer_cycle_ms;}
  changed(m,true);
  page(m,P_TIMER_SETTINGS);m->focus=focus_page?0:1;
  break;
 }
 case P_TIMER_RESET:
  /* Reset rewinds to a full, idle round; a key or a face-down start runs it. */
  if(focus==1) {
  #ifdef PASSPORT_INTL
 m->lang=P_LANG_EN;
#else
 m->lang=P_LANG_ZH;
#endif
 m->timer_state=P_TIMER_IDLE;m->timer_cycle_ms=p_phase_duration(m);m->remaining_ms=m->timer_cycle_ms;
   m->alarm_active=m->ring_pending=false;changed(m,true);
   page(m,P_TIMER);
  } else p_back(m,now);
  break;
 case P_ALARM:
  if(focus==2) p_back(m,now);
  else {
   if(focus==0) m->phase=m->phase==P_FOCUS?P_REST:P_FOCUS;
  #ifdef PASSPORT_INTL
 m->lang=P_LANG_EN;
#else
 m->lang=P_LANG_ZH;
#endif
 m->timer_state=P_TIMER_IDLE; start_timer(m,now); page(m,P_TIMER);
  }
  break;
 case P_MORE: {
  page(m,more_pages[focus]); break;
 }
 case P_UPDATE:case P_INSTALLER:
  if(focus==0 && m->installer_failed){m->installer_failed=false;changed(m,false);}
  else if(focus==0 && m->page==P_INSTALLER && !m->installer_confirmed){m->installer_confirmed=true;changed(m,false);}
  else p_back(m,now);
  break;
 case P_SETTINGS:
  if(focus==0) { static const uint8_t next[]={1,2,3,5,0,4}; m->volume_index=next[m->volume_index<6?m->volume_index:5]; m->volume_user_set=true; changed(m,true); }
  else if(focus==1) { m->brightness_index=(m->brightness_index+1)%3; changed(m,true); }
  else if(focus==2) { m->test_chime_pending=true; changed(m,false); }
  else if(focus==3) { m->lang=(m->lang==P_LANG_EN)?P_LANG_ZH:P_LANG_EN; changed(m,true); }
  else p_back(m,now);
  break;
 case P_THEMES:
  if(focus<P_THEME_COUNT){m->theme=(p_theme_t)focus;changed(m,true);}
  else p_back(m,now);
  break;
 default:p_back(m,now);break;
 }
}
void p_tick(p_model_t *m,uint64_t now) {
 if(m->timer_repeat_key){
  unsigned key=m->timer_repeat_key-1u;
  if(!timer_value_page(m)||!m->pressed[key])m->timer_repeat_key=0;
  else if(now>=m->timer_repeat_at){
   timer_step(m,key==P_DOWN,m->timer_repeat_steps>=P_TIMER_FINE_REPEATS);
   if(m->timer_repeat_steps<UINT8_MAX)m->timer_repeat_steps++;
   m->timer_repeat_at=after(now,P_TIMER_REPEAT_MS);m->last_input_ms=now;
  }
 }
 if(m->standard_hw && m->page==P_FORTUNE){
  if(m->ab.state==P_AB_LISTENING && !m->ab.pending_release && elapsed(now,m->ab.started_ms,15000u)){
   m->ab.held_ms=15000u;m->ab.pending_release=true;changed(m,false);
  }
  if((m->ab.state==P_AB_TOO_SHORT||m->ab.state==P_AB_NO_VOICE)&&m->ab.deadline_ms&&now>=m->ab.deadline_ms){
   m->ab.state=P_AB_IDLE;m->ab.deadline_ms=0;changed(m,false);
  }
  if(m->ab.state==P_AB_PAGE_TURN&&m->ab.deadline_ms&&now>=m->ab.deadline_ms){
   m->ab.state=P_AB_ANSWER;m->ab.deadline_ms=0;changed(m,false);
  }
 }
 if(m->page==P_FORTUNE && m->fortune.drawn && !m->fortune.revealed && elapsed(now,m->fortune_drawn_at,P_FORTUNE_DRAW_MS)) {
  p_fortune_reveal(&m->fortune);m->focus=0;
  if(m->fortune.tutorial && !m->tutorial_seen){m->tutorial_seen=true;m->dirty=true;}
  for(unsigned i=0;i<3;i++)if(m->pressed[i])m->suppress_release[i]=true;
  m->last_input_ms=now;m->display_dim=m->display_off=false;changed(m,false);
 }
 if(!m->standard_hw && m->page==P_FORTUNE && m->fortune.tutorial && !m->fortune.revealed && m->sensor==P_SENSOR_MISSING) {
  if(!m->unsupported_home_at)m->unsupported_home_at=after(now,3000);
  else if(now>=m->unsupported_home_at)page(m,P_HOME);
 }else m->unsupported_home_at=0;
 if(m->page==P_ALBUM&&m->album_controls_visible&&elapsed(now,m->last_input_ms,5000)){
  m->album_controls_visible=false;
  for(unsigned i=0;i<3;i++)if(m->pressed[i])m->suppress_release[i]=true;
  changed(m,false);
 }
 if(m->page==P_BOOT && m->boot_visible &&
    (now<m->boot_started_ms || elapsed(now,m->boot_started_ms,3300)))boot_finish(m,now);
 if(m->timer_state==P_TIMER_RUNNING) {
  uint32_t remaining=p_remaining(m,now);
  if((remaining+999u)/1000u!=(m->remaining_ms+999u)/1000u) changed(m,false);
  m->remaining_ms=remaining;
  if(remaining==0) {
   m->timer_state=P_TIMER_DONE;
   if(m->phase==P_FOCUS && m->completed<UINT32_MAX) m->completed++;
   m->alarm_started_ms=now; m->next_ring_ms=after(now,5000);
   m->alarm_active=true; m->ring_pending=true;
   /* A key held before completion cannot confirm the newly opened alarm. */
   for(unsigned i=0;i<3;i++) if(m->pressed[i]) m->suppress_release[i]=true;
   m->display_off=false; m->display_dim=false; m->last_input_ms=now;
   page(m,P_ALARM); changed(m,true);
  } else if(elapsed(now,m->last_checkpoint_ms,60000)) {
   m->last_checkpoint_ms=now; m->dirty=true;
  }
 }
 if(m->alarm_active) {
  if(elapsed(now,m->alarm_started_ms,60000)) {
   m->alarm_active=false; m->ring_pending=false; changed(m,false);
  } else if(now>=m->next_ring_ms) {
   m->ring_pending=true; m->next_ring_ms=after(now,5000); changed(m,false);
  }
 }
 if(pad_owned(m)){
  if(m->pad.slot)m->last_input_ms=now;
  if(m->pad_hold_since && m->pressed[P_BOTTOM] && !m->suppress_release[P_BOTTOM]){
   if(!m->pad_exit_hint && elapsed(now,m->pad_hold_since,P_PAD_EXIT_HINT_MS)){m->pad_exit_hint=true;changed(m,false);}
   if(elapsed(now,m->pad_hold_since,P_PAD_EXIT_MS)){m->suppress_release[P_BOTTOM]=true;p_back(m,now);}
  }
 }
 bool off=elapsed(now,m->last_input_ms,300000);
 bool dim=elapsed(now,m->last_input_ms,120000);
 if(off!=m->display_off || dim!=m->display_dim) {
  m->display_off=off; m->display_dim=dim; changed(m,false);
 }
}
void p_input(p_model_t *m,p_key_t key,p_event_t event,uint64_t now,uint32_t random) {
 (void)random;
 if((unsigned)key>2 || (unsigned)event>2) return;
 bool was_boot=m->page==P_BOOT;
 bool was_first_prompt=m->page==P_FORTUNE && m->fortune.tutorial && !m->fortune.revealed;
 p_tick(m,now);
 if(was_boot) {
  if(event==P_PRESS) {m->pressed[key]=true;m->suppress_release[key]=true;if(onboarded(m) && m->page==P_BOOT)boot_finish(m,now);}
  else if(event==P_RELEASE) {m->pressed[key]=false;m->suppress_release[key]=false;}
  return;
 }
 if(event==P_PRESS) {
  if(m->pressed[key]) return;
  m->pressed[key]=true;
  bool consume=was_first_prompt || m->display_off || m->display_dim || m->alarm_active;
  m->last_input_ms=now;
  if(m->display_off || m->display_dim) { m->display_off=false; m->display_dim=false; changed(m,false); }
  if(m->alarm_active) { m->alarm_active=false; m->ring_pending=false; changed(m,false); }
  if(m->page==P_ALBUM&&m->album_has_photo&&!m->album_controls_visible){
   m->album_controls_visible=true;consume=true;changed(m,false);
  }
  m->suppress_release[key]=consume;
  if(!consume && key==P_BOTTOM && pad_owned(m))m->pad_hold_since=now;
  if(!consume && m->standard_hw && m->page==P_FORTUNE){
   if(key==P_TOP && (m->ab.state==P_AB_IDLE||m->ab.state==P_AB_TOO_SHORT||m->ab.state==P_AB_NO_VOICE||m->ab.state==P_AB_ANSWER)){
    m->ab.state=P_AB_LISTENING;m->ab.started_ms=now;m->ab.deadline_ms=0;m->ab.level=0;
    m->ab.pending_release=false;m->ab.held_ms=0;m->suppress_release[key]=false;
    changed(m,false);
   }else{
    m->suppress_release[key]=(m->ab.state==P_AB_LISTENING||m->ab.state==P_AB_PAGE_TURN);
   }
   return;
  }
  if(!consume && m->standard_hw && m->page==P_PAD_PLAY && m->game.running && !m->game.paused && !m->game.over){
   if(key==P_UP && m->game.lane>0){m->game.lane--;m->suppress_release[key]=true;changed(m,false);}
   else if(key==P_DOWN && m->game.lane<2){m->game.lane++;m->suppress_release[key]=true;changed(m,false);}
  }
  if(!consume && key!=P_OK && timer_value_page(m)){
   /* Adjust on press; holding repeats. The release is not a menu step. */
   timer_step(m,key==P_DOWN,false);m->suppress_release[key]=true;
   m->timer_repeat_key=(uint8_t)(key+1);m->timer_repeat_steps=0;m->timer_repeat_at=after(now,P_TIMER_REPEAT_DELAY_MS);
  }
 } else if(event==P_LONG) {
  if(m->pressed[key] && !m->suppress_release[key] && key==P_OK && !pad_owned(m)) {
   /* Navigation always has an explicit return row; no hidden long-press exit. */
   m->suppress_release[key]=true;
  }
 } else {
  if(m->timer_repeat_key==key+1)m->timer_repeat_key=0;
  bool act=m->pressed[key] && !m->suppress_release[key];
  m->pressed[key]=false; m->suppress_release[key]=false;
  if(!act) return;
  m->last_input_ms=now;
  if(m->standard_hw && m->page==P_FORTUNE){
   if(m->ab.state==P_AB_LISTENING){
    if(key==P_TOP && !m->ab.pending_release){
     m->ab.held_ms=now>=m->ab.started_ms?(uint32_t)(now-m->ab.started_ms):0;
     m->ab.pending_release=true;
     changed(m,false);
    }
   }else if(m->ab.state!=P_AB_PAGE_TURN && key==P_BOTTOM){
    p_back(m,now);
   }
   return;
  }
  if(m->standard_hw && m->page==P_PAD_PLAY){
   if(!m->game.running || m->game.over){
    if(key==P_UP || key==P_DOWN){m->focus=(uint8_t)(m->focus^1u);changed(m,false);}
    else if(m->focus==0){game_start(m,random,now);}
    else p_back(m,now);
   }else if(m->game.paused){
    if(key==P_UP){m->game.pause_focus=(uint8_t)((m->game.pause_focus+2u)%3u);changed(m,false);}
    else if(key==P_DOWN){m->game.pause_focus=(uint8_t)((m->game.pause_focus+1u)%3u);changed(m,false);}
    else if(m->game.pause_focus==0){m->game.paused=false;m->game.last_tick_ms=now;changed(m,false);}
    else if(m->game.pause_focus==1){game_start(m,random,now);}
    else p_back(m,now);
   }else if(key==P_OK){
    m->game.paused=true;m->game.pause_focus=0;changed(m,false);
   }
   return;
  }
  if(pad_owned(m)){
   /* A press abandoned after the exit hint is not a game key. Racing and raw
    * motion pages read held keys from the stream instead of key events; an
    * unclaimed link gets every key as a button for choosing a game. */
   bool abandoned=key==P_BOTTOM && m->pad_exit_hint;
   if(key==P_BOTTOM)m->pad_hold_since=0;
   if(m->pad_exit_hint){m->pad_exit_hint=false;changed(m,false);}
   if((!m->pad.slot || m->pad.mode==PAD_COURT) && !abandoned)m->pad_key_plus_one=(uint8_t)key+1;
   return;
  }
  if(m->page==P_MAZE && !m->standard_hw && m->sensor!=P_SENSOR_MISSING &&
     m->maze.running && !m->maze.paused && !m->maze.cleared){
   if(key==P_TOP){
    p_maze_request_rezero(&m->maze,now);changed(m,false);
   }else{
    m->maze.paused=true;m->focus=0;changed(m,false);
   }
   return;
  }
  unsigned count=p_menu_count(m);
  if(!count)return;
  if(key==P_UP) { m->focus=(uint8_t)((m->focus+count-1)%count); changed(m,false); }
  else if(key==P_DOWN) { m->focus=(uint8_t)((m->focus+1)%count); changed(m,false); }
  else if(m->focus<count) select_item(m,now);
 }
}
uint32_t p_crc32(const void *data,size_t length) {
 const uint8_t *bytes=data; uint32_t crc=UINT32_MAX;
 for(size_t i=0;i<length;i++) {
  crc^=bytes[i];
  for(unsigned j=0;j<8;j++) crc=(crc>>1)^(0xedb88320u & (0u-(crc&1u)));
 }
 return ~crc;
}
static void put16(uint8_t *p,uint16_t x) { p[0]=(uint8_t)x;p[1]=(uint8_t)(x>>8); }
static void put32(uint8_t *p,uint32_t x) { for(unsigned i=0;i<4;i++) p[i]=(uint8_t)(x>>(8*i)); }
static uint16_t get16(const uint8_t *p) { return (uint16_t)((uint16_t)p[0]|((uint16_t)p[1]<<8)); }
static uint32_t get32(const uint8_t *p) {
 uint32_t x=0;for(unsigned i=0;i<4;i++) x|=(uint32_t)p[i]<<(8*i);return x;
}
static bool valid_maps(const uint8_t *known,const uint8_t *saved,unsigned count) {
 for(unsigned i=count;i<P_WORD_CAP;i++) if(bit(known,i)||bit(saved,i)) return false;
 return true;
}
static bool valid_state(unsigned count,unsigned cursor,unsigned volume,unsigned brightness,
 unsigned duration,unsigned state,unsigned phase,uint32_t remaining,
 unsigned focus_minutes,unsigned break_minutes,uint32_t cycle,
 const uint8_t *known,const uint8_t *saved) {
 if(count>P_WORD_CAP || (count?cursor>=count:cursor!=0) || volume>5 || brightness>2 ||
    duration>2 || state>P_TIMER_DONE || phase>P_REST) return false;
 if(focus_minutes<1||focus_minutes>120||break_minutes<1||break_minutes>60)return false;
 uint32_t limit=cycle,maximum=phase==P_REST?3600000u:7200000u;
 if(cycle<60000||cycle>maximum||cycle%60000)return false;
 if(state==P_TIMER_IDLE&&cycle!=(phase==P_REST?break_minutes:focus_minutes)*60000u)return false;
 if(remaining>limit || (state==P_TIMER_DONE && remaining!=0) ||
    (state==P_TIMER_IDLE && remaining!=limit) ||
    ((state==P_TIMER_PAUSED || state==P_TIMER_RUNNING) && remaining==0)) return false;
 return valid_maps(known,saved,count);
}
size_t p_save_encode(const p_model_t *m,uint32_t sequence,uint64_t now,uint8_t *out,size_t cap) {
 if(!out || cap<SAVE_LENGTH || (unsigned)m->theme>=P_THEME_COUNT) return 0;
 uint32_t remaining=p_remaining(m,now);
 unsigned state=m->timer_state;
 if(state==P_TIMER_RUNNING && remaining==0) state=P_TIMER_DONE;
 if(!valid_state(m->word_count,m->learn_cursor,m->volume_index,m->brightness_index,
   m->duration_index,state,m->phase,remaining,m->focus_minutes,m->break_minutes,m->timer_cycle_ms,m->known,m->saved)) return 0;
 memset(out,0,SAVE_LENGTH);
 memcpy(out,"PFO1",4); put16(out+4,SAVE_VERSION); put16(out+6,SAVE_HEADER);
 put32(out+8,SAVE_LENGTH); put32(out+12,sequence); put16(out+16,m->word_count);
 out[18]=(uint8_t)m->theme;out[19]=m->tutorial_seen;
 out[23]=(m->volume_user_set||m->volume_index!=5)?1:0;
 out[20]=m->volume_index;out[21]=m->brightness_index;out[22]=m->duration_index;
 put16(out+24,m->learn_cursor);out[26]=(uint8_t)state;out[27]=(uint8_t)m->phase;
 put32(out+28,remaining);put32(out+32,m->completed);put32(out+36,m->catalog_id);
 put32(out+40,m->legacy_best);put16(out+44,m->focus_minutes);put16(out+46,m->break_minutes);put32(out+48,m->timer_cycle_ms);
 memcpy(out+SAVE_HEADER,m->known,P_WORD_BYTES);
 memcpy(out+SAVE_HEADER+P_WORD_BYTES,m->saved,P_WORD_BYTES);
 put32(out+SAVE_LENGTH-4,p_crc32(out,SAVE_LENGTH-4)); return SAVE_LENGTH;
}
bool p_save_decode(p_model_t *m,const uint8_t *data,size_t length,uint64_t now,uint32_t *sequence) {
 if(!data || length<44 || memcmp(data,"PFO1",4)!=0)return false;
 const unsigned version=get16(data+4),header=version==1?40u:version==2?44u:SAVE_HEADER;
 if((version<1 || version>SAVE_VERSION) || length!=header+2u*P_WORD_BYTES+4u ||
  get16(data+6)!=header || get32(data+8)!=length ||
  (version<5?get16(data+18)!=0:(data[18]>=P_THEME_COUNT||data[19]>(version>=6?1:0))) ||
  (version<4?data[23]!=0:(data[23]&~1u)!=0) || (version<4&&data[20]>4) || get32(data+length-4)!=p_crc32(data,length-4)) return false;
 unsigned count=get16(data+16),cursor=get16(data+24),state=data[26];
 uint32_t remaining=get32(data+28);
 static const uint16_t old_minutes[]={15,25,45};
 if(data[22]>2)return false;
 unsigned focus_minutes=version<3?old_minutes[data[22]]:get16(data+44);
 unsigned break_minutes=version<3?5:get16(data+46);
 uint32_t cycle=version<3?(data[27]==P_REST?300000u:(uint32_t)focus_minutes*60000u):get32(data+48);
 if(!valid_state(count,cursor,data[20],data[21],data[22],state,data[27],remaining,focus_minutes,break_minutes,cycle,
   data+header,data+header+P_WORD_BYTES)) return false;
 /* Validation is complete before any live state or sequence output changes. */
 p_init(m,(uint16_t)count,get32(data+36),m->answer_count,now);
 m->learn_cursor=(uint16_t)cursor;m->word_index=(uint16_t)cursor;
 /* v1-v3 have no user-choice bit. Preserve every distinguishable option,
  * including mute; index2 is indistinguishable from the old50% default. */
 m->volume_index=version<4&&data[20]==2?5:data[20];
 m->volume_user_set=version<4?data[20]!=2:(data[23]&1u)!=0;
 m->dirty=version<SAVE_VERSION;m->theme=version<5?P_THEME_CYBER:(p_theme_t)data[18];
 m->tutorial_seen=version>=6 && data[19];
 m->brightness_index=data[21];m->duration_index=data[22];
 m->timer_state=state==P_TIMER_RUNNING?P_TIMER_PAUSED:(p_timer_state_t)state;
 m->phase=(p_phase_t)data[27];m->remaining_ms=remaining;m->completed=get32(data+32);
 m->legacy_best=version==1?0:get32(data+40);m->focus_minutes=(uint16_t)focus_minutes;m->break_minutes=(uint16_t)break_minutes;m->timer_cycle_ms=cycle;
 memcpy(m->known,data+header,P_WORD_BYTES);memcpy(m->saved,data+header+P_WORD_BYTES,P_WORD_BYTES);
 if(sequence) *sequence=get32(data+12);
 return true;
}
int p_save_restore(p_model_t *m,const uint8_t *a,size_t a_len,const uint8_t *b,size_t b_len,
 uint64_t now,uint32_t *sequence) {
 p_model_t candidate=*m;uint32_t sa=0,sb=0;
 bool a_ok=p_save_decode(&candidate,a,a_len,now,&sa);
 candidate=*m;bool b_ok=p_save_decode(&candidate,b,b_len,now,&sb);
 if(!a_ok&&!b_ok) return -1;
 /* RFC-1982 style comparison, using unsigned arithmetic across wrap. Exact half-range ties choose A. */
 bool use_b=b_ok && (!a_ok || (sb!=sa && (uint32_t)(sb-sa)<UINT32_C(0x80000000)));
 (void)p_save_decode(m,use_b?b:a,use_b?b_len:a_len,now,sequence);
 return use_b?1:0;
}

void p_model_ab_complete(p_model_t *m,uint32_t voiced_ms,int32_t peak_cdbfs,bool mic_error,uint32_t random_value,uint64_t now) {
 if(!m->standard_hw || m->page!=P_FORTUNE || m->ab.state!=P_AB_LISTENING)return;
 m->ab.pending_release=false;
 m->ab.level=0;
 if(mic_error || m->ab.held_ms<2000u){
  m->ab.state=P_AB_TOO_SHORT;
  m->ab.deadline_ms=after(now,1600u);
  changed(m,false);
  return;
 }
 if(voiced_ms<300u || peak_cdbfs<-3200){
  m->ab.state=P_AB_NO_VOICE;
  m->ab.deadline_ms=after(now,1600u);
  changed(m,false);
  return;
 }
 uint16_t count=m->answer_count?m->answer_count:1u;
 uint16_t idx=(uint16_t)(random_value%count);
 if(count>1u && idx==m->ab.answer_index)idx=(uint16_t)((idx+1u)%count);
 m->ab.answer_index=idx;
 m->ab.state=P_AB_PAGE_TURN;
 m->ab.started_ms=now;
 m->ab.deadline_ms=after(now,900u);
 m->cue_pending=P_CUE_DRAWN;
 changed(m,false);
}
void p_game_tick(p_model_t *m,uint32_t random_value,uint64_t now) {
 if(!m->standard_hw || m->page!=P_PAD_PLAY || !m->game.running || m->game.paused || m->game.over)return;
 if(now<=m->game.last_tick_ms || now-m->game.last_tick_ms<25u)return;
 uint32_t dt=(uint32_t)(now-m->game.last_tick_ms);
 if(dt>100u)dt=100u;
 m->game.last_tick_ms=now;
 m->game.steps++;
 uint32_t elapsed_s=(uint32_t)((now>=m->game.started_ms?now-m->game.started_ms:0)/2000u);
 if(elapsed_s>6u)elapsed_s=6u;
 int16_t dx=(int16_t)((4u+elapsed_s)*dt/35u);
 if(dx<2)dx=2;
 int16_t max_x=-1000;
 for(unsigned i=0;i<3;i++)if(m->game.obs_active[i] && m->game.obs_x[i]>max_x)max_x=m->game.obs_x[i];
 for(unsigned i=0;i<3;i++){
  if(!m->game.obs_active[i])continue;
  m->game.obs_x[i]=(int16_t)(m->game.obs_x[i]-dx);
  /* Match dodge.c interior hitbox for 40x40 Bobo at x=24 and 48x64 obstacles. */
  if(m->game.obs_lane[i]==m->game.lane && m->game.obs_x[i]+8<24+34 && m->game.obs_x[i]+40>24+6){
   m->game.over=true;
   if(m->game.score>m->game.best)m->game.best=m->game.score;
   m->focus=0;
   changed(m,false);
   return;
  }
  if(!m->game.obs_scored[i] && m->game.obs_x[i]+48<24){
   m->game.obs_scored[i]=true;
   if(m->game.score<UINT16_MAX)m->game.score++;
  }
  if(m->game.obs_x[i]<-48){
   m->game.rng=(m->game.rng*1664525u+1013904223u)^random_value;
   int16_t next_x=(int16_t)((max_x>240?max_x:240)+124+(int16_t)(m->game.rng%28u));
   m->game.obs_x[i]=next_x;max_x=next_x;
   m->game.obs_lane[i]=(uint8_t)((m->game.rng>>8)%3u);
   m->game.obs_art[i]=(uint8_t)((m->game.rng>>12)%4u);
   m->game.obs_scored[i]=false;
  }
 }
}
void p_model_maze_pose(p_model_t *m,float roll,float pitch,bool valid,uint64_t now) {
 if(m->page!=P_MAZE)return;
 p_maze_set_pose(&m->maze,roll,pitch,valid,now);
}
void p_maze_tick(p_model_t *m,uint64_t now) {
 if(m->page!=P_MAZE || m->standard_hw || m->sensor==P_SENSOR_MISSING)return;
 p_maze_event_t ev=P_MAZE_EV_NONE;
 bool was_trap=m->maze.trap_flash;
 bool had_toast=m->maze.zero_toast_until_ms!=0 && now<m->maze.zero_toast_until_ms;
 if(!p_maze_step(&m->maze,now,&ev))return;
 if(ev==P_MAZE_EV_BUMP && !m->cue_pending)m->cue_pending=P_CUE_MAZE_BUMP;
 else if(ev==P_MAZE_EV_READY){m->cue_pending=P_CUE_START;changed(m,false);}
 else if(ev==P_MAZE_EV_TRAP){m->cue_pending=P_CUE_MAZE_TRAP;changed(m,false);}
 else if(ev==P_MAZE_EV_CLEAR){m->cue_pending=P_CUE_MAZE_CLEAR;changed(m,false);}
 else if(was_trap && !m->maze.trap_flash)changed(m,false);
 else if(had_toast && now>=m->maze.zero_toast_until_ms){m->maze.zero_toast_until_ms=0;changed(m,false);}
}
void p_model_imu_cal_sample(p_model_t *m,const float raw_a[3],const float raw_g[3],
                            float cal_roll,float cal_pitch,bool cal_valid,uint64_t now) {
 if(!m || m->page!=P_IMU_CAL || m->standard_hw || m->sensor!=P_SENSOR_READY)return;
 p_cal_phase_t prev_phase=m->imu_flat_cal.phase;
 bool prev_moved=m->imu_flat_cal.moved_warning;
 bool prev_flat=m->imu_flat_cal.not_flat_warning;
 bool prev_err=m->imu_flat_cal.error_warning;
 bool done=p_imu_flat_cal_sample(&m->imu_flat_cal,now,raw_a,raw_g,cal_roll,cal_pitch,cal_valid,&m->imu_cal);
 if(done){
  m->imu_cal_changed=true;
  m->cue_pending=P_CUE_MAZE_CLEAR;
  m->focus=0;
  m->last_input_ms=now;
  changed(m,false);
 }else if(m->imu_flat_cal.phase!=prev_phase || m->imu_flat_cal.moved_warning!=prev_moved ||
          m->imu_flat_cal.not_flat_warning!=prev_flat || m->imu_flat_cal.error_warning!=prev_err){
  if(m->imu_flat_cal.phase==P_CAL_IDLE)m->focus=0;
  if(m->imu_flat_cal.phase==P_CAL_SETTLING || m->imu_flat_cal.phase==P_CAL_SAMPLING)m->last_input_ms=now;
  changed(m,false);
 }
}
bool p_key_from_bsp_index(unsigned index,p_key_t *out){if(index>2||!out)return false;*out=(p_key_t)index;return true;}
bool p_key_from_adc_mv(int millivolts,p_key_t *out){if(millivolts<0||millivolts>=1900||!out)return false;*out=millivolts<150?P_TOP:millivolts<447?P_MIDDLE:P_BOTTOM;return true;}
void p_model_shake(p_model_t *m,unsigned active_ms,uint32_t random,uint64_t now) {
 if(m->page!=P_FORTUNE||m->fortune.revealed||m->fortune.drawn||m->sensor!=P_SENSOR_READY||!active_ms)return;
 if(p_fortune_advance(&m->fortune,active_ms,random)) {
  /* The sound tells a shaking hand, which cannot see the screen, to stop. */
  m->fortune_drawn_at=now;m->cue_pending=P_CUE_DRAWN;m->focus=0;
 }
 m->last_input_ms=now;m->display_dim=m->display_off=false;changed(m,false);
}

void p_model_face(p_model_t *m,bool down,uint64_t now) {
 if(m->page!=P_TIMER&&m->page!=P_ALARM)return;
 if(!m->face_seen||down!=m->face_is_down){m->face_seen=true;m->face_is_down=down;m->face_since=now;}
 uint64_t held=now>=m->face_since?now-m->face_since:0;
 if(!down){
  /* Edge-on and hand-held readings are not "down"; any of them re-arms. */
  if(held<P_FACE_ARM_MS)return;
  m->face_armed=true;
  if(m->face_down){
   m->face_down=false;m->alarm_active=m->ring_pending=false;
   for(unsigned i=0;i<3;i++)if(m->pressed[i])m->suppress_release[i]=true;
   m->last_input_ms=now;m->display_dim=m->display_off=false;changed(m,false);
  }
  return;
 }
 if(held>=P_FACE_BLANK_MS&&!m->face_down){m->face_down=true;changed(m,false);}
 if(!m->face_armed||held<P_FACE_START_MS)return;
 if(m->page==P_ALARM){
  m->phase=m->phase==P_FOCUS?P_REST:P_FOCUS;m->timer_state=P_TIMER_IDLE;
  start_timer(m,now);page(m,P_TIMER);
 }else if(m->timer_state!=P_TIMER_RUNNING)start_timer(m,now);
 else {m->face_armed=false;return;}
 m->cue_pending=P_CUE_START;m->last_input_ms=now;
}

void p_model_pad_view(p_model_t *m,const p_pad_view_t *view) {
 if(m->page!=P_PAD_PLAY)return;
 const p_pad_view_t *old=&m->pad;
 /* Widget values stream at up to ~11 Hz; the UI applies them without a rebuild. */
 memcpy(m->pad.values,view->values,sizeof m->pad.values);
 if(old->generation==view->generation && old->slot==view->slot && old->mode==view->mode &&
    old->claimed_at==view->claimed_at && old->advertising==view->advertising &&
    old->failed==view->failed && old->has_screen==view->has_screen && old->linked==view->linked &&
    !strcmp(old->name,view->name) && !memcmp(&old->screen,&view->screen,sizeof old->screen) &&
    !memcmp(&old->layout,&view->layout,sizeof old->layout))return;
 if(m->pad.slot!=view->slot || m->pad.linked!=view->linked || (view->slot && m->pad.generation!=view->generation)){
  m->pad_key_plus_one=0;m->pad_hold_since=0;m->pad_exit_hint=false;
  for(unsigned i=0;i<3;i++)if(m->pressed[i])m->suppress_release[i]=true;
 }
 m->pad=*view;
 changed(m,false);
}

void p_card_connection_state(p_model_t *m,bool connected){
 if(!connected||m->page!=P_CARD_CONNECT){
  if(m->card_connection_dialog){
   m->card_connection_dialog=false;m->focus=0;
   for(unsigned i=0;i<3;i++)if(m->pressed[i])m->suppress_release[i]=true;
   changed(m,false);
  }
  m->card_connection_notified=false;return;
 }
 if(m->card_connection_notified)return;
 m->card_connection_notified=m->card_connection_dialog=true;m->focus=0;
 for(unsigned i=0;i<3;i++)if(m->pressed[i])m->suppress_release[i]=true;
 changed(m,false);
}
