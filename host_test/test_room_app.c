/* Actual room-app + model + APW2 core + RPS integration. Only SDK radio/audio
 * boundaries are fake. Every scenario starts in a fresh subprocess so the
 * application's private static state is not accidentally shared between tests. */
#include "passport_room_app.h"
#include "passport_radio.h"
#include "passport_audio.h"
#include "hr_identity.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <sys/wait.h>
#include <unistd.h>

static const uint8_t own_mac[6]={2,0,0,0,0,1};
static const uint8_t macs[2][6]={{2,0,0,0,0,2},{2,0,0,0,0,3}};
static hr_core_t remotes[2],*live;
static p_duel_t peer_game,*local_game;
static p_model_t model;
static uint64_t now;
static unsigned starts,stops,polls,remote_count;
static bool physical_radio,ready,start_failure,stop_failure,pause_failure,audio_room,audio_paused;
static uint32_t entropy=1000;
/* The radio samples its own clock after the main loop's `now`; packets that land
 * in between carry arrival times later than the room update's argument. */
static uint32_t radio_lag;

uint32_t esp_random(void){return ++entropy;}
void esp_fill_random(void *p,size_t n){uint8_t *b=p;for(size_t i=0;i<n;i++)b[i]=(uint8_t)esp_random();}
bool p_radio_start(uint8_t out[6]) {
 starts++;if(start_failure)return false;
 if(physical_radio&&!ready&&stop_failure)return false;
 memcpy(out,own_mac,6);physical_radio=ready=true;return true;
}
bool p_radio_stop(void){stops++;ready=false;if(stop_failure)return false;physical_radio=false;return true;}
bool p_radio_ready(void){return ready;}
bool p_radio_busy(void){return false;}
unsigned p_radio_drops(void){return 0;}
void p_audio_duel_plan(bool enabled,uint32_t go,bool shake){(void)enabled;(void)go;(void)shake;}
bool p_audio_duel_onset(uint32_t go,uint32_t *at){if((int32_t)(now-go)<0)return false;*at=go;return true;}
void p_audio_set_room(bool enabled,uint8_t volume){(void)volume;audio_room=enabled;}
void p_audio_set_gates(uint32_t tx,uint32_t rx){(void)tx;(void)rx;}
bool p_audio_pause(void){audio_paused=true;return !pause_failure;}
void p_audio_resume(void){audio_paused=false;}
static unsigned slot(const hr_core_t*c,const uint8_t mac[6]) {
 for(unsigned i=1;i<=HR_PLAYERS;i++)if(i!=c->id&&!memcmp(c->peers[i].mac,mac,6))return i;return 0;
}
static void deliver(hr_core_t *from,hr_core_t *to,p_duel_t *game,const hr_packet_t *p,uint32_t at) {
 uint8_t bytes[212];size_t n=hr_identity_pack(from,p,bytes);assert(n);
 hr_identity_frame_t f;assert(hr_identity_unpack(&f,bytes,n));
 if(!hr_identity_route(to,&f,from->mac,at))return;
 bool rps=hr_rps_valid(to,&f.p,from->mac,at);
 (void)hr_receive(to,&f.p,from->mac,-55,at);
 if(rps&&game)(void)p_duel_receive(game,from->mac,from->boot,f.p.audio,P_DUEL_WIRE_BYTES,at);
}
static void rps_send(hr_core_t *from,p_duel_t *game,hr_core_t *to,p_duel_t *other,uint32_t at) {
 uint8_t bytes[164]={0};unsigned target=slot(from,to->mac);hr_packet_t p;
 if(target&&p_duel_emit(game,at,bytes,sizeof(bytes))&&hr_rps_packet(from,&p,(uint8_t)target,bytes,at))deliver(from,to,other,&p,at);
}
uint32_t p_radio_poll(hr_core_t *c,p_duel_t *game,uint32_t at) {
 assert(ready&&physical_radio);polls++;live=c;local_game=game;
 at+=radio_lag;
 for(unsigned i=0;i<remote_count;i++) {
  hr_identity_elect(&remotes[i],at);hr_tick(&remotes[i],at);
  hr_packet_t p;if(hr_control(&remotes[i],&p,at))deliver(&remotes[i],c,game,&p,at);
 }
 hr_identity_elect(c,at);hr_tick(c,at);
 hr_packet_t p;if(hr_control(c,&p,at))for(unsigned i=0;i<remote_count;i++)deliver(c,&remotes[i],i==0?&peer_game:NULL,&p,at);
 if(remote_count) {
  unsigned peer=slot(c,peer_game.own_mac);
  p_duel_tick(game,at,peer&&hr_room_member(c,(uint8_t)peer,at),peer?c->peers[peer].boot:0);
  p_duel_tick(&peer_game,at,true,c->boot);
  rps_send(c,game,&remotes[0],&peer_game,at);rps_send(&remotes[0],&peer_game,c,game,at);
 }
 return at;
}
static void update(uint64_t at){now=at;p_tick(&model,now);p_room_update(&model,now);}
static void event(p_key_t key,p_event_t type) {
 p_input(&model,key,type,now,1);p_room_action(&model,now);p_room_update(&model,now);now++;
}
static void tap(p_key_t key){event(key,P_PRESS);event(key,P_RELEASE);}
static void choose(unsigned f){model.focus=(uint8_t)f;tap(P_OK);}
static void init(unsigned peers) {
 now=100;remote_count=peers;p_init(&model,3,7,4,now);
 for(unsigned i=0;i<peers;i++){hr_init(&remotes[i],2,macs[i],200+i,100);hr_identity_enable(&remotes[i]);hr_room_enable(&remotes[i],100);hr_room_join(&remotes[i],true,100);}
 p_duel_init(&peer_game,macs[0],200,3000,100);
}
static void enter(void){choose(3);assert(model.page==P_ROOM&&model.room.ready&&physical_radio&&audio_room);}
static void advance(uint64_t end){while(now<end){update(now);now+=10;}}

/* Catches radio lifetime leaking beyond explicit room pages. */
static void normal_enter_leave_and_alarm(void) {
 init(1);assert(!physical_radio);enter();advance(1200);
 assert(model.room.count==1&&starts==1);
 choose(model.room.count+1);assert(model.page==P_HOME&&!physical_radio&&!audio_room);
 unsigned before=polls;advance(2000);assert(polls==before);
 enter();advance(2500);model.timer_state=P_TIMER_RUNNING;model.deadline_ms=now+1;model.remaining_ms=1;
 update(now+1);assert(model.page==P_ALARM&&!physical_radio&&!audio_room);
 assert(starts==2);
}
/* Catches unintended all-team microphone activation on a navigation action. */
static void no_ptt_on_return_row(void) {
 init(1);enter();advance(1200);model.focus=(uint8_t)(model.room.count+1);
 event(P_UP,P_PRESS);event(P_UP,P_LONG);
 assert(!live->held&&!model.room.requesting&&!p_room_busy());
 event(P_UP,P_RELEASE);
}
/* A selected peer is bound by MAC even when its local slot changes. */
static void selected_mac_survives_slot_reorder(void) {
 init(2);enter();advance(1200);choose(1);assert(model.page==P_PEER&&model.room.game_peer_suffix==2);
 unsigned a=slot(live,macs[0]),b=slot(live,macs[1]);assert(a&&b);
 hr_peer_t swap=live->peers[a];live->peers[a]=live->peers[b];live->peers[b]=swap;
 event(P_UP,P_PRESS);event(P_UP,P_LONG);
 assert(live->held&&live->target==b&&model.room.game_peer_suffix==2);
 event(P_UP,P_RELEASE);assert(!live->held);
}
/* Capturing a stale visible row must not select a replacement occupying its ID. */
static void stale_visible_selection_does_not_target_replacement(void) {
 init(2);enter();advance(1200);
 unsigned a=slot(live,macs[0]),b=slot(live,macs[1]);hr_peer_t swap=live->peers[a];live->peers[a]=live->peers[b];live->peers[b]=swap;
 choose(1);
 assert(model.page==P_ROOM||model.room.game_peer_suffix==2);
}
static void outgoing_challenge_lock_and_cancel(void) {
 init(1);enter();advance(1200);choose(1);assert(model.page==P_PEER);
 choose(0);assert(model.page==P_DUEL&&local_game->host&&local_game->phase==DUEL_RULES);
 advance(now+300);assert(peer_game.phase==DUEL_RULES);
 assert(p_duel_ready(&peer_game,(uint32_t)now));advance(now+400);assert(!local_game->planned);
 model.sensor=P_SENSOR_READY;choose(0);advance(now+500);assert(local_game->committed&&peer_game.committed);
 uint32_t go=local_game->go;advance(go+180);p_room_lift(true,go+180,now,P_SENSOR_READY);
 p_duel_cue(&peer_game,peer_game.go);assert(p_duel_lift(&peer_game,peer_game.go+400));advance(now+1200);
 assert(model.room.phase==DUEL_RESULT&&model.room.result==DUEL_WIN&&peer_game.result==DUEL_LOSE);
 choose(0);assert(model.page==P_ROOM);
}
static void incoming_invite_suppresses_held_key(void) {
 init(1);enter();advance(1200);event(P_OK,P_PRESS);
 assert(p_duel_invite(&peer_game,live->mac,live->boot,P_GAME_DRAW,(uint32_t)now));advance(now+200);
 assert(model.page==P_DUEL&&model.room.phase==DUEL_RULES&&model.suppress_release[P_OK]);
 event(P_OK,P_RELEASE);assert(!local_game->ready);
 model.sensor=P_SENSOR_READY;choose(0);assert(local_game->ready&&!local_game->planned);
 event(P_OK,P_PRESS);event(P_OK,P_LONG);event(P_OK,P_RELEASE);assert(model.page==P_DUEL);
 choose(0);assert(model.page==P_ROOM&&local_game->phase==DUEL_EXPIRED);
}
/* Shake PK through the peer page: jolts before the whistle and lifts never
 * score; the live tally reaches the view; more jolts win on both devices. */
static void shake_pk_challenge(void) {
 init(1);enter();advance(1200);choose(1);assert(model.page==P_PEER&&p_menu_count(&model)==3);
 choose(1);assert(model.page==P_DUEL&&local_game->host&&local_game->game==P_GAME_SHAKE);
 advance(now+300);assert(peer_game.phase==DUEL_RULES&&peer_game.game==P_GAME_SHAKE&&model.room.game==P_GAME_SHAKE);
 assert(p_duel_ready(&peer_game,(uint32_t)now));
 model.sensor=P_SENSOR_READY;choose(0);advance(now+500);assert(local_game->committed&&peer_game.committed);
 uint32_t go=local_game->go;p_room_shake(4,(uint32_t)now);
 advance(go+100);p_room_lift(true,go+100,(uint32_t)now,P_SENSOR_READY);
 for(unsigned i=0;i<9;i++){p_room_shake(2,(uint32_t)now);advance(now+200);}
 assert(model.room.stage==4&&model.room.tally==18&&model.room.player_ms==P_DUEL_PENDING&&model.room.shake_from==go);
 p_duel_cue(&peer_game,peer_game.go);assert(p_duel_shake(&peer_game,11,peer_game.go+300));
 advance(go+P_DUEL_SHAKE_MS+1200);
 assert(model.room.phase==DUEL_RESULT&&model.room.result==DUEL_WIN&&model.room.player_ms==18&&model.room.peer_ms==11);
 assert(peer_game.result==DUEL_LOSE);
 choose(0);assert(model.page==P_ROOM);
}
static void stop_failure_recovery(void) {
 init(1);enter();advance(1200);stop_failure=true;choose(model.room.count+1);
 assert(model.page==P_HOME&&physical_radio&&!audio_room);
 unsigned before=polls;advance(now+1200);assert(polls==before&&physical_radio);
 stop_failure=false;advance(now+1200);assert(!physical_radio);
 enter();assert(starts==2);choose(model.room.count+1);assert(!physical_radio);
}
static void start_failure_has_visible_return(void) {
 init(1);start_failure=true;choose(3);
 assert(model.page==P_ROOM&&model.room.failed&&!model.room.ready&&!physical_radio&&p_menu_count(&model)==1);
 choose(0);assert(model.page==P_HOME&&!physical_radio&&!audio_room);
}
static void stop_callback_false_and_resume(void) {
 init(1);enter();advance(1200);stop_failure=true;
 assert(!p_room_stop(NULL)&&physical_radio&&audio_paused&&!audio_room);
 p_room_resume(NULL);assert(!audio_paused);
 update(now);assert(model.room.failed&&!model.room.ready);
 stop_failure=false;choose(0);assert(model.page==P_HOME&&!physical_radio);
 enter();assert(model.room.ready);
 pause_failure=true;assert(!p_room_stop(NULL)&&!physical_radio&&!audio_room);
 pause_failure=false;p_room_resume(NULL);update(now);assert(model.room.ready&&physical_radio&&!audio_paused);
}
static void audio_error_blocks_ptt_and_overflow_halts(void) {
 init(1);enter();advance(1200);model.audio_error=true;
 event(P_UP,P_PRESS);event(P_UP,P_LONG);assert(!live->held);event(P_UP,P_RELEASE);
 model.audio_error=false;event(P_UP,P_PRESS);event(P_UP,P_LONG);assert(live->held);
 p_room_halt_talk(now);assert(!live->held);event(P_UP,P_RELEASE);
}
static void peer_reboot_closes_detail_and_releases_ptt(void) {
 init(1);enter();advance(1200);choose(1);assert(model.page==P_PEER);
 event(P_UP,P_PRESS);event(P_UP,P_LONG);assert(live->held);
 hr_init(&remotes[0],2,macs[0],999,(uint32_t)now);hr_identity_enable(&remotes[0]);
 hr_room_enable(&remotes[0],(uint32_t)now);hr_room_join(&remotes[0],true,(uint32_t)now);
 update(now);assert(model.page==P_ROOM&&!live->held&&!model.room.requesting);
 event(P_UP,P_RELEASE);
}
/* A HELLO stamped after the main loop's clock sample is not a departure: the
 * peer row, the focus and the opened peer page stay put while both remain. */
static void late_hello_keeps_peer(void) {
 init(1);radio_lag=4;enter();advance(1200);
 assert(model.room.count==1);model.focus=1;
 for(uint64_t end=now+3000;now<end;now+=10){update(now);assert(model.room.count==1&&model.focus==1);}
 choose(1);assert(model.page==P_PEER);
 for(uint64_t end=now+3000;now<end;now+=10){update(now);assert(model.page==P_PEER&&model.room.count==1);}
}
int main(void) {
 const struct{const char*name;void(*run)(void);}cases[]={
 {"normal enter/leave and timer alarm",normal_enter_leave_and_alarm},
 {"return row never starts PTT",no_ptt_on_return_row},
 {"selected MAC survives reorder",selected_mac_survives_slot_reorder},
 {"stale visible row does not target replacement",stale_visible_selection_does_not_target_replacement},
 {"challenge lock result cancel",outgoing_challenge_lock_and_cancel},
 {"incoming invite consumes held release",incoming_invite_suppresses_held_key},
 {"shake PK challenge and score",shake_pk_challenge},
 {"stop failure retries without background polling",stop_failure_recovery},
 {"start failure visible return",start_failure_has_visible_return},
 {"false stop callback and resume",stop_callback_false_and_resume},
 {"audio failure and overflow halt",audio_error_blocks_ptt_and_overflow_halts},
 {"peer reboot exits detail and halts PTT",peer_reboot_closes_detail_and_releases_ptt},
 {"late HELLO keeps peer row and page",late_hello_keeps_peer}
 };
 unsigned failed=0;
 for(unsigned i=0;i<sizeof(cases)/sizeof(cases[0]);i++) {
  fflush(NULL);pid_t child=fork();assert(child>=0);if(!child){cases[i].run();_exit(0);}
  int status;assert(waitpid(child,&status,0)==child);bool ok=WIFEXITED(status)&&WEXITSTATUS(status)==0;
  printf("room_app: %s: %s\n",cases[i].name,ok?"PASS":"FAIL");if(!ok)failed++;
 }
 return failed?EXIT_FAILURE:EXIT_SUCCESS;
}
