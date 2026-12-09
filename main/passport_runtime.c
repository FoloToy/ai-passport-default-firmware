/* Main-task orchestration: the card BLE service and the motion pad BLE service
 * share the radio, so one is fully stopped before the other starts. */
#include "passport_runtime.h"
#include "passport_audio.h"
#include "passport_pad_ble.h"
#include <string.h>

static bool card_page(p_page_t page){return page==P_CARD||page==P_CARD_CONNECT||page==P_ALBUM;}
static uint64_t later(uint64_t now,unsigned delay){return UINT64_MAX-now<delay?UINT64_MAX:now+delay;}
static void wake(p_model_t*m,uint64_t now){if(m->display_off||m->display_dim)m->revision++;m->display_off=m->display_dim=false;m->last_input_ms=now;}
void p_runtime_init(p_runtime_t*r,p_model_t*m,uint64_t now){memset(r,0,sizeof(*r));r->model=m;r->now=now;}
static bool close_card(p_runtime_t*r,uint64_t now,bool force){
 if(!r->card_active&&!r->card_attempted&&!r->card_stop_pending)return true;
 if(!force&&now<r->retry_at)return false;
 if(!p_card_stop()){r->card_stop_pending=true;r->card_failed=true;r->retry_at=later(now,1000);return false;}
 r->card_active=r->card_attempted=r->card_stop_pending=false;return true;
}
static void clear_frames(p_runtime_t*r){r->photo_ticket=0;r->photo_ticket_generation=0;r->bound_photo_generation=0;}
/* Runtime transitions complete the previous radio teardown before starting a
 * new service. A partial shutdown remains owned and is retried with backoff. */
static bool close_pad(p_runtime_t *r,uint64_t now,bool force){
 if(!r->pad_attempted)return true;
 if(!force && r->pad_stop_retry && now<r->pad_stop_retry)return false;
 if(!p_pad_ble_stop()){r->pad_stop_retry=later(now,1000);return false;}
 r->pad_active=false;r->pad_attempted=false;r->pad_stop_retry=0;
 return true;
}
static bool update_pad(p_runtime_t *r,uint64_t now){
 p_model_t *m=r->model;
 if(!r->pad_active){
  if(now<r->pad_retry || !close_pad(r,now,false))return false;
  r->pad_attempted=true;
  r->pad_active=p_pad_ble_start();
  r->pad_started_at=now;
  if(!r->pad_active){
   p_model_pad_view(m,&(p_pad_view_t){.failed=true});
   r->pad_retry=later(now,1500);
   return false;
  }
 }
 p_pad_view_t view={0};
 p_pad_ble_poll((uint32_t)now,m->sensor==P_SENSOR_READY,m->pad_calibrated,&view);
 if(view.failed || (!view.advertising && now-r->pad_started_at>=5000)){
  view=(p_pad_view_t){.failed=true};r->pad_active=false;r->pad_retry=later(now,1000);
 }
 p_model_pad_view(m,&view);
 if(view.slot && view.mode!=PAD_COURT){
  uint8_t held=0;
  for(unsigned i=0;i<3;i++)if(m->pressed[i]&&!m->suppress_release[i])held|=1u<<i;
  if(now>=r->next_drive || r->drive_generation!=view.generation || held!=r->pad_held){
   p_pad_packet_t drive=view.mode==PAD_MOTION?p_pad_motion_packet(&r->drive,held,(uint32_t)now):
                        p_pad_drive_packet(&r->drive,view.mode,held,(uint32_t)now);
   p_pad_ble_input(&drive,view.generation);
   r->next_drive=now+40;r->pad_held=held;r->drive_generation=view.generation;
  }
 }
 if(m->pad_key_plus_one && (view.slot ? view.mode==PAD_COURT : view.linked)){
  const p_pad_packet_t key={{PAD_BUTTON,(uint8_t)(m->pad_key_plus_one-1)},2};
  p_pad_ble_input(&key,view.generation);
 }
 m->pad_key_plus_one=0;
 if(view.slot)wake(m,now);
 return view.slot!=0;
}
bool p_runtime_update(p_runtime_t*r,uint64_t now){
 r->now=now;p_model_t*m=r->model;
 bool want_pad=m->page==P_PAD_PLAY && (m->sensor==P_SENSOR_READY || (r->pad_active && m->pad.slot && m->pad.mode!=PAD_COURT)) && !r->sleeping;
 if(!want_pad && r->pad_attempted){
  if(!close_pad(r,now,false))return false;
  r->pad_retry=0;
  if(m->page==P_PAD_PLAY)p_model_pad_view(m,&(p_pad_view_t){0});
 }
 bool wanted=card_page(m->page);
 if(wanted&&!r->wanted_card){r->retry_at=0;r->card_failed=false;r->auto_photo_generation=0;}
 r->wanted_card=wanted;
 if(!wanted){
  p_card_connection_state(m,false);
  clear_frames(r);r->auto_photo_generation=0;r->installer_request_pending=false;
  /* A partial card teardown must never race the pad service for the radio. */
  if(!close_card(r,now,false))return false;
  if(!want_pad){r->pad_retry=0;return false;}
  return update_pad(r,now);
 }
 if(r->sleeping)return false;
 if(r->card_stop_pending&&!close_card(r,now,false))return false;
 if(!r->card_active&&now>=r->retry_at){
  r->card_attempted=true;
  if(!r->card_initialized){
   if(!p_card_init()){r->card_failed=true;r->retry_at=later(now,2000);return false;}
   r->card_initialized=true;
  }
  if(!p_card_start()){r->card_failed=true;r->card_stop_pending=true;r->retry_at=later(now,1000);return false;}
  r->card_active=true;r->card_failed=false;r->card_start_at=now;
 }
 if(!r->card_active)return false;
 uint32_t old_revision=r->card.revision;bool old_connected=r->card.connected,old_ble=r->card.ble_ready;
 p_card_snapshot(&r->card);bool activity=p_card_take_activity();
 if(m->album_has_photo!=r->card.has_photo){m->album_has_photo=r->card.has_photo;m->revision++;}
 p_card_connection_state(m,r->card.connected&&r->card.ble_ready&&!r->card.ble_error);
 if(m->card_connection_dialog&&(!old_connected||activity))wake(m,now);
 if(old_revision!=r->card.revision||old_connected!=r->card.connected||old_ble!=r->card.ble_ready)m->revision++;
 if(activity||r->card.receiving||r->card.decoding||r->card.pending_photo_generation)wake(m,now);
 /* ble_ready is asynchronous. Generic photo/storage errors do not mean the
    transport failed; give a fresh host sync5s, then close/retry if it stalls. */
 bool sync_timeout=!r->card.ble_ready&&now>=r->card_start_at&&now-r->card_start_at>=5000;
 if(r->card.ble_error||sync_timeout){r->card_active=false;r->card_stop_pending=true;r->card_failed=true;r->retry_at=later(now,1000);r->installer_request_pending=false;clear_frames(r);return activity;}
 if(p_card_take_installer_request()){r->installer_request_pending=true;r->installer_request_at=now;wake(m,now);activity=true;}
 if(r->installer_request_pending && now-r->installer_request_at>=150){
  r->installer_request_pending=false;
  for(unsigned i=0;i<3;i++)if(m->pressed[i])m->suppress_release[i]=true;
  m->page=P_INSTALLER;m->focus=0;m->installer_failed=false;m->installer_confirmed=true;m->revision++;wake(m,now);
  p_card_connection_state(m,false);
  return true;
 }
 uint32_t pending=r->card.pending_photo_generation;
 if(!pending||pending!=r->photo_ticket_generation)r->photo_ticket=0;
 if(pending&&r->card.has_photo&&!r->card.receiving&&!r->card.decoding&&pending!=r->auto_photo_generation){
  for(unsigned i=0;i<3;i++)if(m->pressed[i])m->suppress_release[i]=true;
  r->auto_photo_generation=pending;m->page=P_ALBUM;m->focus=0;m->revision++;wake(m,now);
  m->album_controls_visible=false;p_card_connection_state(m,false);
 }
 return activity;
}
void p_runtime_input(p_runtime_t*r,p_key_t key,p_event_t event,uint64_t now,uint32_t random){
 r->now=now;
 p_input(r->model,key,event,now,random);
 (void)p_runtime_update(r,now);
}
void p_runtime_overflow(p_runtime_t*r,uint64_t now){
 r->now=now;
 p_model_t*m=r->model;
 memset(m->pressed,0,sizeof m->pressed);memset(m->suppress_release,0,sizeof m->suppress_release);
 m->pad_key_plus_one=0;m->pad_hold_since=0;m->pad_exit_hint=false;
}
bool p_runtime_busy(const p_runtime_t*r){return r->pad_stop_retry || (r->pad_active&&r->model->pad.slot)||r->card_stop_pending||r->installer_request_pending||(r->card_active&&(p_card_busy()||r->card.pending_photo_generation));}
bool p_runtime_needs_frame(const p_runtime_t*r,uint32_t ui_gen){
 const p_model_t*m=r->model;
 uint32_t pending=r->card.pending_photo_generation;
 return m->page==P_ALBUM&&r->card_active&&pending&&ui_gen==pending&&pending!=r->acked_photo_generation&&
        (!r->photo_ticket||r->photo_ticket_generation!=pending);
}
void p_runtime_rendered(p_runtime_t*r,uint32_t ui_gen,uint32_t ticket){
 p_model_t*m=r->model;r->bound_photo_generation=ui_gen;
 if(m->page!=P_ALBUM)clear_frames(r);
 if(!ticket)return;
 uint32_t pending=r->card.pending_photo_generation;
 if(m->page==P_ALBUM&&r->card_active&&pending&&ui_gen==pending&&pending!=r->acked_photo_generation){r->photo_ticket=ticket;r->photo_ticket_generation=pending;}
}
void p_runtime_presented(p_runtime_t*r,uint32_t ticket,uint64_t now){
 (void)now;
 if(!ticket)return;
 p_model_t*m=r->model;
 if(ticket==r->photo_ticket){
  uint32_t gen=r->photo_ticket_generation;
  if(m->page==P_ALBUM&&r->card_active&&gen&&gen==r->bound_photo_generation&&gen==r->card.pending_photo_generation&&gen!=r->acked_photo_generation){p_card_photo_presented(gen);r->acked_photo_generation=gen;}
  r->photo_ticket=0;
 }
}
bool p_runtime_stop(void*context){
 p_runtime_t*r=context;r->sleeping=true;p_runtime_overflow(r,r->now);clear_frames(r);
 bool pad=close_pad(r,r->now,true);
 if(pad)p_model_pad_view(r->model,&(p_pad_view_t){0});
 bool card=close_card(r,r->now,true);bool audio=p_audio_pause();return card&&audio&&pad;
}
void p_runtime_resume(void*context){
 p_runtime_t*r=context;p_audio_resume();r->sleeping=false;r->card_active=false;r->card_failed=false;
 r->retry_at=r->pad_retry=0;clear_frames(r);r->wanted_card=false;r->installer_request_pending=false;
}
bool p_runtime_idle(void*context){
 p_runtime_t*r=context;
 return !r->card_stop_pending&&!p_card_take_activity()&&!p_card_busy();
}
