#include "passport_duel.h"
#include <string.h>

enum { HOST=1, READY=2, PLAN=4, ACK=8, COMMIT=16, CANCEL=32, SHOW=64, ECHO=128 };
static bool reached(uint32_t now,uint32_t at) {return (int32_t)(now-at)>=0;}
static uint32_t read32(const uint8_t *p) {
    return p[0]|((uint32_t)p[1]<<8)|((uint32_t)p[2]<<16)|((uint32_t)p[3]<<24);
}
static void put(uint8_t *p,uint32_t v) {
    for(unsigned i=0;i<4;i++) p[i]=(uint8_t)(v>>(8*i));
}
static bool live(const p_duel_t *s) {return s->phase==DUEL_RULES || s->phase==DUEL_COUNTDOWN;}
/* Distinct magics: firmware that only knows APD2 ignores a PK invite instead
 * of joining it as a quick-draw duel. */
static const char *magic(uint8_t game) {return game==P_GAME_SHAKE?"APS2":"APD2";}
void p_duel_init(p_duel_t *s,const uint8_t mac[6],uint32_t boot,uint32_t seed,uint32_t now) {
    memset(s,0,sizeof *s);memcpy(s->own_mac,mac,6);s->own_boot=boot;s->sequence=seed;s->next_send=now;
}
static void begin(p_duel_t *s,const uint8_t mac[6],uint32_t boot,uint32_t round,bool host,uint8_t game,uint32_t now) {
    s->phase=DUEL_RULES;s->result=DUEL_NONE;s->game=game;s->tally=0;
    memcpy(s->peer_mac,mac,6);s->peer_boot=boot;s->round=round;s->host=host;
    s->ready=s->peer_ready=s->heard_peer=s->synced=s->planned=s->acked=s->committed=false;
    s->cued=s->show_set=s->cancelled=false;
    s->local_ms=s->peer_ms=P_DUEL_PENDING;s->best_trip=UINT32_MAX;
    s->go=s->other_go=s->show_at=s->last_peer_tx=s->received_at=0;
    s->deadline=now+45000;s->next_send=now;
}
bool p_duel_invite(p_duel_t *s,const uint8_t mac[6],uint32_t boot,p_duel_game_t game,uint32_t now) {
    if(live(s)||!boot||!memcmp(mac,s->own_mac,6)||(unsigned)game>P_GAME_SHAKE)return false;
    if(!++s->sequence)++s->sequence;
    begin(s,mac,boot,s->sequence,true,(uint8_t)game,now);return true;
}
bool p_duel_ready(p_duel_t *s,uint32_t now) {
    if(s->phase!=DUEL_RULES||s->ready)return false;
    s->ready=true;s->next_send=now;return true;
}
void p_duel_cancel(p_duel_t *s,uint32_t now) {
    if(!live(s))return;
    s->phase=DUEL_EXPIRED;s->cancelled=true;s->next_send=now;s->terminal_until=now+1500;
}
static bool remember(p_duel_t *s,const uint8_t mac[6],uint32_t boot,uint32_t round) {
    unsigned slot=s->seen_next;
    for(unsigned i=0;i<6;i++)if(!memcmp(mac,s->seen[i].mac,6)){
        if(boot==s->seen[i].boot && !((int32_t)(round-s->seen[i].round)>0))return false;
        slot=i;break;
    }
    memcpy(s->seen[slot].mac,mac,6);s->seen[slot].boot=boot;s->seen[slot].round=round;
    if(slot==s->seen_next)s->seen_next=(slot+1)%6;
    return true;
}
bool p_duel_receive(p_duel_t *s,const uint8_t mac[6],uint32_t boot,const uint8_t *w,size_t n,uint32_t rx) {
    if(!w||n!=P_DUEL_WIRE_BYTES||!boot||read32(w+4)!=boot||
       read32(w+8)!=s->own_boot||!memcmp(mac,s->own_mac,6))return false;
    uint8_t game=!memcmp(w,"APD2",4)?P_GAME_DRAW:!memcmp(w,"APS2",4)?P_GAME_SHAKE:0xff;
    if(game==0xff)return false;
    unsigned flags=w[40];bool remote_host=(flags&HOST)!=0;
    uint32_t round=read32(w+12),tx=read32(w+16),score=read32(w+36);
    if(!round||(score!=P_DUEL_PENDING&&score>P_DUEL_MISSED))return false;
    bool same=s->phase!=DUEL_IDLE && round==s->round && boot==s->peer_boot && game==s->game &&
              remote_host!=s->host && !memcmp(mac,s->peer_mac,6);
    if(!same) {
        bool crossed=s->phase==DUEL_RULES && s->host && !s->planned &&
                     boot==s->peer_boot&&!memcmp(mac,s->peer_mac,6)&&memcmp(mac,s->own_mac,6)<0;
        if(!remote_host||(flags&(CANCEL|PLAN|COMMIT|SHOW))||(live(s)&&!crossed)||!remember(s,mac,boot,round))return false;
        bool preserve=crossed&&s->ready;
        begin(s,mac,boot,round,false,game,rx);s->ready=preserve;
    }
    if(!live(s))return false;
    if(flags&CANCEL){p_duel_cancel(s,rx);return true;}
    if(s->heard_peer && (int32_t)(tx-s->last_peer_tx)<0)return false;
    s->last_peer_tx=tx;s->received_at=rx;s->heard_peer=true;
    if(flags&READY)s->peer_ready=true;
    if(s->host && (flags&ECHO) && !s->planned) {
        uint32_t sent=read32(w+20),arrived=read32(w+24);
        uint32_t roundtrip=rx-sent,held=tx-arrived;
        if(roundtrip>=held && roundtrip<2000) {
            uint32_t transit=roundtrip-held;
            if(transit<=120 && transit<s->best_trip) {
                s->best_trip=transit;s->peer_offset=arrived-sent-transit/2;s->synced=true;
            }
        }
    }
    if(!s->host && (flags&PLAN) && s->ready && s->peer_ready) {
        uint32_t proposed=read32(w+32);
        if(!s->planned && (int32_t)(proposed-rx)>3150 && (int32_t)(proposed-rx)<6000) {
            s->go=proposed;s->other_go=read32(w+28);s->planned=true;s->acked=true;s->next_send=rx;
        }
        if(s->planned && proposed==s->go && (flags&COMMIT))s->committed=true;
    }
    if(s->host && s->planned && (flags&ACK) && read32(w+32)==s->go && read32(w+28)==s->other_go) {
        if(!s->acked)s->next_send=rx;
        s->acked=s->committed=true;
    }
    if(s->committed && (flags&COMMIT) && score!=P_DUEL_PENDING && s->peer_ms==P_DUEL_PENDING)s->peer_ms=score;
    if(!s->host && (flags&SHOW) && s->committed && s->local_ms!=P_DUEL_PENDING && s->peer_ms!=P_DUEL_PENDING && !s->show_set) {
        s->show_at=read32(w+44);s->show_set=true;
    }
    return true;
}
void p_duel_tick(p_duel_t *s,uint32_t now,bool online,uint32_t boot) {
    if(!live(s))return;
    if(!online||boot!=s->peer_boot||reached(now,s->deadline)){p_duel_cancel(s,now);return;}
    if(s->host && s->ready && s->peer_ready && s->synced && !s->planned) {
        s->go=now+4300;s->other_go=s->go+s->peer_offset;s->planned=true;s->next_send=now;
    }
    if(s->planned&&!s->committed&&reached(now,s->go-3020)){p_duel_cancel(s,now);return;}
    if(!s->committed)return;
    s->phase=DUEL_COUNTDOWN;
    bool shake=s->game==P_GAME_SHAKE;
    if(s->local_ms==P_DUEL_PENDING && reached(now,(s->cued?s->observed_go:s->go)+(shake?P_DUEL_SHAKE_MS:P_DUEL_LIMIT)+80)) {
        s->local_ms=shake?s->tally:P_DUEL_MISSED;s->next_send=now;
    }
    if(s->local_ms==P_DUEL_PENDING||s->peer_ms==P_DUEL_PENDING)return;
    if(s->host && !s->show_set) {s->show_set=true;s->show_at=now+450;s->next_send=now;}
    if(s->show_set&&reached(now,s->show_at)) {
        if(shake)s->result=s->local_ms==s->peer_ms?DUEL_TIE:s->local_ms>s->peer_ms?DUEL_WIN:DUEL_LOSE;
        else {
            bool missed=s->local_ms==P_DUEL_MISSED || s->peer_ms==P_DUEL_MISSED;
            unsigned diff=s->local_ms>s->peer_ms?s->local_ms-s->peer_ms:s->peer_ms-s->local_ms;
            s->result=diff<=(missed?0u:P_DUEL_TIE_MS)?DUEL_TIE:s->local_ms<s->peer_ms?DUEL_WIN:DUEL_LOSE;
        }
        s->phase=DUEL_RESULT;s->terminal_until=now+5000;
    }
}
void p_duel_cue(p_duel_t *s,uint32_t at) {
    if(s->committed && !s->cued && reached(at,s->go) && at-s->go<500) {s->cued=true;s->observed_go=at;}
}
bool p_duel_lift(p_duel_t *s,uint32_t at) {
    if(s->game!=P_GAME_DRAW||s->phase!=DUEL_COUNTDOWN||!s->cued||s->local_ms!=P_DUEL_PENDING||
       !reached(at,s->observed_go)||at-s->observed_go>P_DUEL_LIMIT)return false;
    s->local_ms=at-s->observed_go;s->next_send=at;return true;
}
bool p_duel_shake(p_duel_t *s,unsigned count,uint32_t at) {
    if(s->game!=P_GAME_SHAKE||s->phase!=DUEL_COUNTDOWN||!s->cued||s->local_ms!=P_DUEL_PENDING||!count||
       !reached(at,s->observed_go)||at-s->observed_go>=P_DUEL_SHAKE_MS)return false;
    s->tally=s->tally+count>P_DUEL_SHAKE_CAP?P_DUEL_SHAKE_CAP:s->tally+count;
    return true;
}
unsigned p_duel_stage(const p_duel_t *s,uint32_t now) {
    if(s->phase!=DUEL_COUNTDOWN)return 0;
    int32_t remaining=(int32_t)(s->go-now);
    return remaining>3000?0:remaining>0?(unsigned)(remaining+999)/1000:4;
}
size_t p_duel_emit(p_duel_t *s,uint32_t now,uint8_t *w,size_t n) {
    if(!w||n<P_DUEL_WIRE_BYTES||s->phase==DUEL_IDLE||!reached(now,s->next_send)||
       (!live(s)&&reached(now,s->terminal_until)))return 0;
    memset(w,0,P_DUEL_WIRE_BYTES);memcpy(w,magic(s->game),4);
    put(w+4,s->own_boot);put(w+8,s->peer_boot);put(w+12,s->round);
    put(w+16,now);put(w+20,s->last_peer_tx);put(w+24,s->received_at);
    put(w+28,s->go);put(w+32,s->other_go);put(w+36,s->local_ms);
    w[40]=(s->host?HOST:0)|(s->ready?READY:0)|(s->planned?PLAN:0)|(s->acked?ACK:0)|
          (s->committed?COMMIT:0)|(s->cancelled?CANCEL:0)|(s->show_set?SHOW:0)|(s->heard_peer?ECHO:0);
    if(s->host&&s->show_set)put(w+44,s->show_at+s->peer_offset);
    s->next_send=now+65;return P_DUEL_WIRE_BYTES;
}
