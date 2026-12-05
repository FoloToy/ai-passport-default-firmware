#include "passport_runtime.h"
#include "passport_audio.h"
#include "passport_radio.h"
#include "passport_pad_ble.h"
#include "passport_room_app.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static p_card_info_t info;
static bool card_on,radio_on,fail_init,fail_start,fail_stop,fail_radio,fail_audio_pause,activity;
static bool pad_on,fail_pad_stop;
static p_pad_view_t pad_view;
static unsigned pad_keys;
static unsigned card_inits,card_starts,card_stops,room_updates,acks;
static uint32_t acknowledged;
static p_model_t m;static p_runtime_t r;
bool p_card_init(void){card_inits++;info.ready=!fail_init;return !fail_init;}
bool p_card_start(void){card_starts++;assert(!radio_on&&!pad_on);if(fail_start)return false;card_on=true;info.ble_ready=true;info.ble_error=false;return true;}
bool p_card_stop(void){card_stops++;if(fail_stop)return false;card_on=false;info.ble_ready=false;info.receiving=info.decoding=false;info.pending_photo_generation=0;return true;}
void p_card_snapshot(p_card_info_t*out){*out=info;}
bool p_card_busy(void){return info.receiving||info.decoding;}
bool p_card_take_activity(void){bool yes=activity;activity=false;return yes;}
void p_card_photo_presented(uint32_t gen){assert(card_on&&gen==info.pending_photo_generation);acks++;acknowledged=gen;info.pending_photo_generation=0;}
bool p_radio_stop(void){if(fail_radio)return false;radio_on=false;return true;}
void p_room_update(p_model_t *model,uint64_t now){(void)now;room_updates++;if(model->page==P_ROOM){assert(!card_on&&!pad_on);radio_on=true;}else if(!fail_radio)radio_on=false;}
void p_room_action(p_model_t *model,uint64_t now){(void)model;(void)now;}
void p_room_halt_talk(uint64_t now){(void)now;}
bool p_room_stop(void *p){(void)p;bool closed=p_radio_stop();return p_audio_pause()&&closed;}
void p_room_resume(void *p){(void)p;p_audio_resume();}
bool p_audio_pause(void){return !fail_audio_pause;}
void p_audio_resume(void){}
void p_audio_set_room(bool enabled,uint8_t volume){(void)enabled;(void)volume;}
void p_audio_set_gates(uint32_t tx,uint32_t rx){(void)tx;(void)rx;}
bool p_pad_ble_start(void){assert(!radio_on&&!card_on);return pad_on=true;}
bool p_pad_ble_stop(void){if(fail_pad_stop)return false;pad_on=false;return true;}
void p_pad_ble_poll(uint32_t now,bool sensor,bool calibrated,p_pad_view_t *view){
 (void)now;(void)calibrated;(void)sensor;assert(pad_on);*view=pad_view;
}
static p_pad_packet_t last_drive;static unsigned drive_count;
void p_pad_ble_input(const p_pad_packet_t *packet,uint32_t gen){
 assert(pad_view.generation==gen && pad_on);
 if(packet->bytes[0]==PAD_BUTTON)pad_keys++;
 else{assert(packet->bytes[0]==PAD_DRIVE_AXES || packet->bytes[0]==PAD_DRIVE || packet->bytes[0]==PAD_MOTION_FRAME);last_drive=*packet;drive_count++;}
}
static void reset(void){pad_on=fail_pad_stop=false;pad_keys=0;pad_view=(p_pad_view_t){.advertising=true};memset(&info,0,sizeof info);card_on=radio_on=fail_init=fail_start=fail_stop=fail_radio=fail_audio_pause=activity=false;card_inits=card_starts=card_stops=room_updates=acks=0;acknowledged=0;p_init(&m,0,0,384,100);p_runtime_init(&r,&m,100);}
static void input(p_key_t k,p_event_t e,uint64_t now){p_runtime_input(&r,k,e,now,0);}
static void shake_page_never_captures_voice(void){
 reset();m.page=P_FORTUNE;input(P_BOTTOM,P_PRESS,100);input(P_BOTTOM,P_LONG,1300);input(P_BOTTOM,P_RELEASE,2400);
 assert(m.page==P_FORTUNE&&!m.fortune.revealed);
 p_runtime_overflow(&r,2500);assert(!m.fortune.progress_ms);
}
static void controller_radio_ownership(void){
 reset();m.page=P_CARD;p_runtime_update(&r,100);assert(card_on);
 m.page=P_PAD_PLAY;m.sensor=P_SENSOR_MISSING;p_runtime_update(&r,101);assert(!card_on&&!pad_on);
 m.sensor=P_SENSOR_READY;p_runtime_update(&r,102);assert(pad_on&&!p_runtime_busy(&r));
 pad_view.slot=2;assert(p_runtime_update(&r,103)&&p_runtime_busy(&r)&&m.pad.slot==2);
 input(P_TOP,P_PRESS,104);input(P_TOP,P_RELEASE,105);assert(pad_keys==1);
 m.page=P_ROOM;fail_pad_stop=true;p_runtime_update(&r,110);assert(pad_on&&!radio_on);
 fail_pad_stop=false;p_runtime_update(&r,1200);assert(!pad_on&&radio_on);
 m.page=P_PAD_PLAY;p_runtime_update(&r,1300);assert(pad_on&&!radio_on);
 m.page=P_CARD;p_runtime_update(&r,1400);assert(card_on&&!pad_on);
 m.page=P_PAD_PLAY;m.sensor=P_SENSOR_READY;p_runtime_update(&r,1500);assert(pad_on);
 assert(p_runtime_stop(&r)&&!pad_on&&!m.pad.slot);
 p_runtime_resume(&r);p_runtime_update(&r,1600);assert(pad_on);
}
/* A linked zone page without a claim gets every key as a button for choosing a game. */
static void linked_zone_gets_keys(void){
 reset();m.page=P_PAD_PLAY;m.sensor=P_SENSOR_READY;p_runtime_update(&r,100);assert(pad_on);
 pad_view.linked=true;pad_view.generation=1;p_runtime_update(&r,101);assert(m.pad.linked&&!p_runtime_busy(&r));
 input(P_MIDDLE,P_PRESS,102);input(P_MIDDLE,P_RELEASE,103);assert(pad_keys==1);
 input(P_BOTTOM,P_PRESS,104);input(P_BOTTOM,P_RELEASE,105);assert(pad_keys==2&&m.page==P_PAD_PLAY&&pad_on);
}
static void old_photo_never_ack_new_photo_real_ticket(void){
 reset();info.has_photo=true;info.photo_generation=7;m.page=P_CARD;p_runtime_update(&r,100);assert(card_on&&m.page==P_CARD&&card_inits==1);
 p_runtime_rendered(&r,7,0);assert(!p_runtime_needs_frame(&r,7)&&!acks);
 info.photo_generation=8;info.pending_photo_generation=8;activity=true;
 assert(p_runtime_update(&r,110)&&m.page==P_ALBUM&&!m.display_off);
 assert(!p_runtime_needs_frame(&r,7)&&p_runtime_needs_frame(&r,8));
 p_runtime_rendered(&r,8,50);p_runtime_presented(&r,49,111);assert(!acks);
 p_runtime_presented(&r,50,112);assert(acks==1&&acknowledged==8);
 p_runtime_presented(&r,50,113);assert(acks==1);
}
static void leave_and_supersede_cannot_false_done(void){
 reset();m.page=P_CARD;p_runtime_update(&r,100);info.has_photo=true;info.photo_generation=3;info.pending_photo_generation=3;p_runtime_update(&r,101);p_runtime_rendered(&r,3,60);
 m.page=P_HOME;p_runtime_update(&r,102);p_runtime_presented(&r,60,103);assert(!acks&&!card_on);
 m.page=P_CARD;p_runtime_update(&r,104);assert(m.page==P_CARD);info.photo_generation=4;info.pending_photo_generation=4;p_runtime_update(&r,105);p_runtime_rendered(&r,4,61);
 info.photo_generation=5;info.pending_photo_generation=5;p_runtime_update(&r,106);p_runtime_presented(&r,61,107);assert(!acks);
 p_runtime_rendered(&r,5,62);p_runtime_presented(&r,62,108);assert(acks==1&&acknowledged==5);
}
static void failures_mutual_exclusion_and_sleep_recovery(void){
 reset();m.page=P_CARD;radio_on=fail_radio=true;p_runtime_update(&r,100);assert(!card_on&&!card_starts);
 fail_radio=false;fail_init=true;p_runtime_update(&r,2200);assert(!card_on&&card_inits==1);
 fail_init=false;p_runtime_update(&r,2300);assert(card_inits==1);p_runtime_update(&r,4300);assert(card_on);
 fail_stop=true;m.page=P_ROOM;p_runtime_update(&r,4400);assert(card_on&&!radio_on&&p_runtime_busy(&r));
 fail_stop=false;p_runtime_update(&r,6500);assert(!card_on&&radio_on);
 m.page=P_CARD;p_runtime_update(&r,6600);assert(card_on&&!radio_on&&card_inits==2);
 fail_stop=true;assert(!p_runtime_stop(&r));p_runtime_resume(&r);fail_stop=false;p_runtime_update(&r,9000);assert(card_on);
 assert(p_runtime_stop(&r));assert(!card_on&&!radio_on);p_runtime_resume(&r);p_runtime_update(&r,9100);assert(card_on);
}
static void binding_loss_and_new_session_retry(void){
 reset();m.page=P_CARD;fail_start=true;p_runtime_update(&r,100);assert(!card_on&&r.card_stop_pending);
 m.page=P_HOME;p_runtime_update(&r,101);fail_start=false;m.page=P_CARD;p_runtime_update(&r,102);assert(card_on);
 unsigned opens=card_starts;m.page=P_CARD_CONNECT;p_runtime_update(&r,102);assert(card_on&&card_starts==opens);
 m.pressed[P_BOTTOM]=true;info.has_photo=true;info.photo_generation=9;info.pending_photo_generation=9;p_runtime_update(&r,103);
 assert(m.page==P_ALBUM&&m.suppress_release[P_BOTTOM]&&p_runtime_busy(&r));
 p_runtime_rendered(&r,9,90);p_runtime_rendered(&r,0,0);p_runtime_presented(&r,90,104);assert(!acks&&p_runtime_needs_frame(&r,9));
 p_runtime_rendered(&r,9,91);p_runtime_presented(&r,91,105);assert(acks==1);
 info.ble_error=true;info.ble_ready=false;p_runtime_update(&r,106);assert(r.card_failed&&r.card_stop_pending);
 unsigned starts=card_starts;p_runtime_update(&r,500);assert(card_starts==starts);p_runtime_update(&r,1200);assert(card_on&&!r.card_failed&&card_starts==starts+1);
}
static void transfer_wake_and_audio_stop_failure(void){
 reset();m.page=P_CARD;p_runtime_update(&r,100);m.display_off=m.display_dim=true;info.receiving=true;p_runtime_update(&r,110);
 assert(p_runtime_busy(&r)&&!m.display_off&&!m.display_dim&&m.last_input_ms==110);
 fail_audio_pause=true;assert(!p_runtime_stop(&r)&&!card_on&&!radio_on);
 p_runtime_resume(&r);fail_audio_pause=false;p_runtime_update(&r,120);assert(card_on&&card_inits==1);
 assert(p_runtime_stop(&r)&&!p_runtime_busy(&r));
}
static void asynchronous_sync_and_generic_error_are_distinct(void){
 reset();m.page=P_CARD;p_runtime_update(&r,100);info.ble_ready=false;info.error=true;
 p_runtime_update(&r,101);assert(r.card_active&&!r.card_failed&&card_starts==1);
 p_runtime_update(&r,5099);assert(r.card_active&&!r.card_failed);p_runtime_update(&r,5100);assert(r.card_failed&&r.card_stop_pending);
 p_runtime_update(&r,6200);assert(r.card_active&&!r.card_failed&&card_starts==2);
}
static void final_sleep_guard_consumes_real_activity(void){
 reset();assert(p_runtime_idle(&r));activity=true;assert(!p_runtime_idle(&r));assert(p_runtime_idle(&r));
 info.receiving=true;assert(!p_runtime_idle(&r));info.receiving=false;r.card_stop_pending=true;
 assert(!p_runtime_idle(&r));r.card_stop_pending=false;assert(p_runtime_idle(&r));
}
static void connected_dialog_is_once_per_visit_and_consumes_held_keys(void){
 reset();m.page=P_CARD_CONNECT;p_runtime_update(&r,100);assert(!m.card_connection_dialog);
 input(P_BOTTOM,P_PRESS,101);info.connected=true;activity=true;p_runtime_update(&r,102);
 assert(m.page==P_CARD_CONNECT&&m.card_connection_dialog&&m.focus==0&&m.suppress_release[P_BOTTOM]);
 input(P_BOTTOM,P_RELEASE,103);assert(m.card_connection_dialog&&m.page==P_CARD_CONNECT);
 input(P_MIDDLE,P_PRESS,104);input(P_MIDDLE,P_RELEASE,105);assert(m.focus==1);
 input(P_BOTTOM,P_PRESS,106);input(P_BOTTOM,P_RELEASE,107);assert(!m.card_connection_dialog&&m.page==P_CARD_CONNECT);
 for(unsigned i=108;i<130;i++)p_runtime_update(&r,i);assert(!m.card_connection_dialog);
 info.connected=false;p_runtime_update(&r,130);info.connected=true;p_runtime_update(&r,131);assert(m.card_connection_dialog);
 input(P_BOTTOM,P_PRESS,131);info.connected=false;p_runtime_update(&r,131);input(P_BOTTOM,P_RELEASE,131);
 assert(m.page==P_CARD_CONNECT&&!m.card_connection_dialog);
 info.connected=true;p_runtime_update(&r,132);assert(m.card_connection_dialog);
 input(P_BOTTOM,P_PRESS,132);input(P_BOTTOM,P_RELEASE,133);assert(m.page==P_CARD&&!m.card_connection_dialog&&card_on);
 input(P_BOTTOM,P_PRESS,134);input(P_BOTTOM,P_RELEASE,135);assert(m.page==P_CARD_CONNECT&&m.card_connection_dialog);
 /* A completed new photo supersedes the dialog and clears all controls. */
 m.album_controls_visible=true;info.has_photo=true;info.photo_generation=42;info.pending_photo_generation=42;p_runtime_update(&r,136);
 assert(m.page==P_ALBUM&&!m.card_connection_dialog&&m.album_has_photo&&!m.album_controls_visible);
 p_runtime_rendered(&r,42,501);p_runtime_presented(&r,501,137);assert(acks==1);
}
static void race_inputs(void){
 reset();m.page=P_PAD_PLAY;m.sensor=P_SENSOR_READY;
 pad_view.slot=1;pad_view.mode=PAD_RACE_AXES;pad_view.generation=4;
 r.drive=(p_pad_drive_t){.valid=true,.axes_valid=true,.roll=-10,.pitch=25,.sampled_at=100};
 p_runtime_update(&r,100);assert(last_drive.length==7 && last_drive.bytes[6] && !last_drive.bytes[5]);
 unsigned count=drive_count;p_runtime_update(&r,139);assert(drive_count==count);
 p_runtime_update(&r,140);assert(drive_count==count+1);
 for(unsigned key=0;key<3;key++){
  input(key,P_PRESS,150+4*key);assert(last_drive.bytes[5]==(1u<<key));
  input(key,P_LONG,151+4*key);assert(last_drive.bytes[5]==(1u<<key));
  input(key,P_RELEASE,152+4*key);assert(!last_drive.bytes[5]);
 }
 input(P_BOTTOM,P_PRESS,170);input(P_BOTTOM,P_RELEASE,171);assert(m.page==P_PAD_PLAY && !pad_keys);
 m.sensor=P_SENSOR_MISSING;p_runtime_update(&r,400);assert(pad_on && last_drive.bytes[6]==0);
 pad_view.slot=0;p_runtime_update(&r,421);input(P_BOTTOM,P_PRESS,450);input(P_BOTTOM,P_RELEASE,451);
 assert(m.page==P_HOME && !pad_on);
}
/* Raw motion games get the six-axis sample plus held keys at 25 Hz, an immediate
 * frame on any key edge, and an explicit invalid flag once the sample goes stale. */
static int16_t le16(const uint8_t *p){return (int16_t)(p[0]|p[1]<<8);}
static void motion_inputs(void){
 reset();m.page=P_PAD_PLAY;m.sensor=P_SENSOR_READY;
 pad_view.slot=1;pad_view.mode=PAD_MOTION;pad_view.generation=9;
 r.drive=(p_pad_drive_t){.raw_valid=true,.accel_mg={0,0,1000},.gyro_dps={-300,5,0},.sampled_at=100};
 p_runtime_update(&r,100);
 assert(last_drive.length==15&&last_drive.bytes[0]==PAD_MOTION_FRAME&&last_drive.bytes[14]==1);
 assert(le16(last_drive.bytes+5)==1000&&le16(last_drive.bytes+7)==-300&&le16(last_drive.bytes+9)==5&&!last_drive.bytes[13]);
 unsigned count=drive_count;p_runtime_update(&r,139);assert(drive_count==count);
 input(P_MIDDLE,P_PRESS,141);assert(drive_count==count+1&&last_drive.bytes[13]==(1u<<P_MIDDLE));
 input(P_MIDDLE,P_RELEASE,150);assert(!last_drive.bytes[13]&&!pad_keys);
 p_runtime_update(&r,221);assert(!last_drive.bytes[14]&&!le16(last_drive.bytes+5));
}
int main(void){race_inputs();motion_inputs();connected_dialog_is_once_per_visit_and_consumes_held_keys();shake_page_never_captures_voice();controller_radio_ownership();linked_zone_gets_keys();old_photo_never_ack_new_photo_real_ticket();leave_and_supersede_cannot_false_done();failures_mutual_exclusion_and_sleep_recovery();binding_loss_and_new_session_retry();transfer_wake_and_audio_stop_failure();asynchronous_sync_and_generic_error_are_distinct();final_sleep_guard_consumes_real_activity();puts("runtime: radio ownership, photo presentation and sleep passed");return 0;}
