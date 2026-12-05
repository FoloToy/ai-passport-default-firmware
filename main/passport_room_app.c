#include "passport_room_app.h"
#include "passport_radio.h"
#include "passport_audio.h"
#include "hr_identity.h"
#include "esp_random.h"
#include "esp_log.h"
#include <string.h>

static hr_core_t room;
static p_duel_t game;
static bool active,failed;
static uint8_t selected_mac[6];
static uint32_t selected_boot;
static p_page_t previous_page=P_HOME;
static uint64_t retry_stop_at;
static uint32_t lift_round,lift_when;
static bool deferred_lift;
static uint16_t suffix(const uint8_t mac[6]) {return (uint16_t)((uint16_t)mac[4]<<8|mac[5]);}
static bool room_live(uint8_t id,uint32_t now) {return id!=room.id&&hr_room_member(&room,id,now);}
static uint8_t find(const uint8_t mac[6],uint32_t now) {
    for(uint8_t i=1;i<=HR_PLAYERS;i++)if(room_live(i,now)&&!memcmp(room.peers[i].mac,mac,6))return i;
    return 0;
}
bool p_room_page(p_page_t page) {return page==P_ROOM||page==P_PEER||page==P_DUEL;}
static void begin(uint32_t now) {
    uint8_t mac[6];
    if(!p_radio_start(mac)){failed=true;return;}
    uint32_t boot;do {boot=esp_random();}while(!boot);
    hr_init(&room,1,mac,boot,now);hr_identity_enable(&room);
    hr_room_enable(&room,now);hr_room_join(&room,true,now);
    p_duel_init(&game,mac,boot,esp_random(),now);
    memset(selected_mac,0,sizeof selected_mac);selected_boot=0;active=true;
}
void p_room_halt_talk(uint64_t now) {
    if(active)hr_release(&room,(uint32_t)now);
    p_audio_set_gates(0,0);
}
bool p_room_stop(void *unused) {
    (void)unused;
    p_audio_duel_plan(false,0,false);
    bool closed=p_radio_stop();
    p_audio_set_room(false,0);
    return p_audio_pause()&&closed;
}
void p_room_resume(void *unused) {
    (void)unused;active=false;failed=false;
    p_audio_resume();previous_page=P_HOME;
}
void p_room_action(p_model_t *m,uint64_t now64) {
    uint32_t now=(uint32_t)now64;p_room_action_t action=m->room_action;m->room_action=P_ROOM_NONE;
    if(!active)return;
    if(action==P_ROOM_TALK_STOP){hr_release(&room,now);return;}
    if(action==P_ROOM_TALK_START) {
        uint8_t target=0;
        if(m->page==P_PEER){
            target=find(selected_mac,now);
            if(!target||room.peers[target].boot!=selected_boot)return;
        }
        else if(m->page==P_ROOM&&m->focus>0&&m->focus<=m->room.count){
            const p_peer_view_t *v=&m->room.peers[m->focus-1];
            target=find(v->mac,now);
            if(!target||room.peers[target].boot!=v->boot)return;
        }else if(m->page!=P_ROOM||m->focus!=0)return;
        if(!m->audio_error&&((m->page==P_ROOM&&m->focus==0)||target))hr_press(&room,target,now);
    }else if(action==P_ROOM_CHALLENGE) {
        uint8_t peer=find(selected_mac,now);
        hr_release(&room,now);
        if(!peer||room.peers[peer].boot!=selected_boot||
           !p_duel_invite(&game,selected_mac,selected_boot,(p_duel_game_t)m->duel_game,now)){
            game.phase=DUEL_EXPIRED;game.game=m->duel_game;
        }
    }else if(action==P_ROOM_READY){(void)p_duel_ready(&game,now);m->focus=0;}
    else if(action==P_ROOM_CANCEL)p_duel_cancel(&game,now);
}
bool p_room_busy(void) {
    return active&&(room.held||p_radio_busy()||
        game.phase==DUEL_RULES||game.phase==DUEL_COUNTDOWN);
}
void p_room_update(p_model_t *m,uint64_t now64) {
    uint32_t now=(uint32_t)now64;
    if(!p_room_page(m->page)) {
        p_audio_duel_plan(false,0,false);
        if(active||failed){
            hr_release(&room,now);hr_room_join(&room,false,now);
            p_duel_cancel(&game,now);p_audio_set_room(false,0);p_audio_set_gates(0,0);
            (void)p_radio_stop();active=false;failed=false;retry_stop_at=now64+1000;
            memset(&m->room,0,sizeof m->room);m->revision++;
        }else if(now64>=retry_stop_at) {
            (void)p_radio_stop();retry_stop_at=now64+1000;
        }
        previous_page=m->page;return;
    }
    if(!active&&!failed)begin(now);
    if(active){
        p_audio_set_room(true,p_volume_percent(m));
        if(m->page==P_PEER&&previous_page!=P_PEER){
            uint8_t id=m->room.game_peer_id;
            if(room_live(id,now)&&room.peers[id].boot==m->room.game_peer_boot&&
               !memcmp(room.peers[id].mac,m->room.game_peer_mac,6)){
                memcpy(selected_mac,m->room.game_peer_mac,6);selected_boot=m->room.game_peer_boot;
            }else {m->page=P_ROOM;m->focus=0;m->revision++;}
        }
        room.game_busy=m->page==P_DUEL;
        if(room.game_busy)hr_release(&room,now);
        uint32_t polled=p_radio_poll(&room,&game,now);
        if((int32_t)(polled-now)>0)now=polled;
        bool shake=game.game==P_GAME_SHAKE;
        bool planned=m->page==P_DUEL && game.phase==DUEL_COUNTDOWN && game.committed;
        /* The PK's closing whistle may still be sounding when the result lands. */
        bool whistling=m->page==P_DUEL && shake && game.phase==DUEL_RESULT && game.committed &&
                       (int32_t)(now-game.go)<(int32_t)(P_DUEL_SHAKE_MS+1000);
        p_audio_duel_plan(planned||whistling,game.go,shake);
        if(!planned || lift_round!=game.round)deferred_lift=false;
        if(planned) {
            uint32_t at;
            if(!p_volume_percent(m))p_duel_cue(&game,now);
            else if(p_audio_duel_onset(game.go,&at))p_duel_cue(&game,at);
            else if((int32_t)(now-game.go)>450 || m->audio_error)p_duel_cancel(&game,now);
            if(deferred_lift && game.cued){(void)p_duel_lift(&game,lift_when);deferred_lift=false;}
        }
        if(game.phase==DUEL_RULES&&m->page!=P_DUEL&& !game.host){
            hr_release(&room,now);m->sensor=P_SENSOR_STARTING;m->page=P_DUEL;m->focus=0;m->revision++;
            for(unsigned i=0;i<3;i++)if(m->pressed[i])m->suppress_release[i]=true;
            m->display_off=false;m->display_dim=false;m->last_input_ms=now64;
        }
        uint8_t peer=find(selected_mac,now);
        if(m->page==P_PEER&&(!peer||room.peers[peer].boot!=selected_boot)){
            hr_release(&room,now);p_audio_set_gates(0,0);
            m->page=P_ROOM;m->focus=0;m->revision++;
        }
    }
    p_room_view_t view={0};
    view.ready=active&&p_radio_ready()&&room.hardware_ok;
    view.failed=failed||(active&&!room.hardware_ok);
    view.audio_failed=m->audio_error;view.own_suffix=suffix(room.mac);
    if(active){
        view.talking=hr_can_talk(&room,now);view.requesting=room.held&&!view.talking;
        view.receiving=room.speaker&&room.speaker!=room.id&&!room.game_busy;
        for(uint8_t i=1;i<=HR_PLAYERS;i++)if(room_live(i,now)&&view.count<P_ROOM_PEERS){
            p_peer_view_t *v=&view.peers[view.count++];
            v->id=i;memcpy(v->mac,room.peers[i].mac,6);v->suffix=suffix(v->mac);
            v->boot=room.peers[i].boot;
            /* Only what the room page shows: a per-HELLO RSSI trend would rebuild
             * and repaint the whole page twice a second on the single-core C3. */
            v->zone=(int8_t)room.peers[i].zone;
            v->playing=hr_game_peer_busy(&room,i);
        }
        view.game_peer_id=find(selected_mac,now);view.game_peer_suffix=suffix(selected_mac);
        memcpy(view.game_peer_mac,selected_mac,6);view.game_peer_boot=selected_boot;
        if(m->page==P_DUEL){
            view.game_peer_id=find(game.peer_mac,now);view.game_peer_suffix=suffix(game.peer_mac);
        }
        view.target_id=m->room.target_id;
        view.phase=game.phase;view.result=game.result;
        view.player_ready=game.ready;view.peer_ready=game.peer_ready;
        view.player_ms=game.local_ms;view.peer_ms=game.peer_ms;
        view.stage=(uint8_t)p_duel_stage(&game,now);
        view.game=game.game;view.tally=game.tally;
        view.shake_from=game.phase==DUEL_COUNTDOWN?(game.cued?game.observed_go:game.go):0;
    }
    if(m->page==P_ROOM&&m->focus>0){
        if(m->focus<=m->room.count){
            const p_peer_view_t *old=&m->room.peers[m->focus-1];
            uint8_t next=0;
            for(uint8_t i=0;i<view.count;i++)
                if(view.peers[i].boot==old->boot&&!memcmp(view.peers[i].mac,old->mac,6))next=i+1;
            if(!next){
                hr_release(&room,now);p_audio_set_gates(0,0);
                for(unsigned i=0;i<3;i++)if(m->pressed[i])m->suppress_release[i]=true;
            }
            if(m->focus!=next){m->focus=next;m->revision++;}
        }else if(m->focus==m->room.count+1&&m->focus!=view.count+1){
            m->focus=view.count+1;m->revision++;
        }
    }
    if(view.count!=m->room.count||view.ready!=m->room.ready||view.failed!=m->room.failed)
        ESP_LOGI("room","peers %u->%u ready=%d failed=%d page=%u drops=%u",(unsigned)m->room.count,(unsigned)view.count,
                 view.ready,view.failed,(unsigned)m->page,p_radio_drops());
    if(memcmp(&view,&m->room,sizeof view)){m->room=view;m->revision++;}
    if(m->focus>=p_menu_count(m)){m->focus=0;m->revision++;}
    previous_page=m->page;
}

void p_room_lift(bool detected,uint32_t onset,uint32_t now,p_sensor_status_t sensor) {
    if(!active)return;
    if(sensor==P_SENSOR_MISSING && game.ready)p_duel_cancel(&game,now);
    if(detected && game.phase==DUEL_COUNTDOWN) {
        if(game.cued)(void)p_duel_lift(&game,onset);
        else if(!deferred_lift && (int32_t)(onset-game.go)>=0){lift_round=game.round;lift_when=onset;deferred_lift=true;}
    }
}
void p_room_shake(unsigned count,uint32_t now) {
    if(active&&count)(void)p_duel_shake(&game,count,now);
}
