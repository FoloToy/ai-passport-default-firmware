#include "passport_duel.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static const uint8_t mac[2][6]={{1,1,2,3,4,1},{1,1,2,3,4,2}};
typedef struct { bool used;unsigned from,at;uint8_t data[P_DUEL_WIRE_BYTES]; } message_t;
static void simulate(unsigned a_ms,unsigned b_ms,bool loss,bool crossed,uint32_t base,unsigned late) {
    p_duel_t s[2];uint32_t boot[2]={33,44},offset[2]={base,base+712345};
    for(unsigned i=0;i<2;i++)p_duel_init(&s[i],mac[i],boot[i],999+i,offset[i]);
    assert(p_duel_invite(&s[0],mac[1],boot[1],P_GAME_DRAW,offset[0]));
    if(crossed)assert(p_duel_invite(&s[1],mac[0],boot[0],P_GAME_DRAW,offset[1]));
    message_t queue[32]={0};unsigned seq=0;uint32_t first[2]={0},show[2]={0};
    for(unsigned t=0;t<18000;t+=5) {
        for(unsigned j=0;j<32;j++)if(queue[j].used && queue[j].at<=t){
            unsigned src=queue[j].from,dst=1-src;
            p_duel_receive(&s[dst],mac[src],boot[src],queue[j].data,P_DUEL_WIRE_BYTES,t+offset[dst]);
            queue[j].used=false;
        }
        for(unsigned i=0;i<2;i++){
            unsigned other=1-i;uint32_t now=t+offset[i];
            if(t>=(i?1500:240) && s[i].phase==DUEL_RULES && !s[i].ready)assert(p_duel_ready(&s[i],now));
            p_duel_tick(&s[i],now,true,boot[other]);
            if(t<1500)assert(s[i].phase!=DUEL_COUNTDOWN);
            if(s[i].phase==DUEL_COUNTDOWN){
                if(!first[i])first[i]=s[i].go-offset[i];
                assert(first[i]>4400);
                assert(!p_duel_lift(&s[i],s[i].go-1));
                unsigned lag=i?late:0;
                if((int32_t)(now-s[i].go)>=(int32_t)lag)p_duel_cue(&s[i],s[i].go+lag);
                unsigned react=i?b_ms:a_ms;
                if(s[i].cued && react<=P_DUEL_LIMIT && now-s[i].observed_go>=react && s[i].local_ms==P_DUEL_PENDING)
                    assert(p_duel_lift(&s[i],s[i].observed_go+react));
            }
            if(s[i].phase==DUEL_RESULT&&!show[i])show[i]=t;
            uint8_t wire[P_DUEL_WIRE_BYTES];
            if(!p_duel_emit(&s[i],now,wire,sizeof wire))continue;
            assert(!p_duel_receive(&s[other],mac[i],boot[i]+1,wire,sizeof wire,t+offset[other]));
            if(loss&&++seq%5==0)continue;
            unsigned j=0;while(j<32&&queue[j].used)j++;assert(j<32);
            queue[j]=(message_t){.used=true,.from=i,.at=t+5+(loss?seq%4*4:0)};
            memcpy(queue[j].data,wire,sizeof wire);
        }
    }
    assert(s[0].phase==DUEL_RESULT&&s[1].phase==DUEL_RESULT);
    int clock_error=(int)first[0]-(int)first[1],visual_error=(int)show[0]-(int)show[1];
    assert(clock_error>=-25&&clock_error<=25&&visual_error>=-30&&visual_error<=30);
    assert(s[0].local_ms==a_ms&&s[1].peer_ms==a_ms&&s[1].local_ms==b_ms&&s[0].peer_ms==b_ms);
    unsigned diff=a_ms>b_ms?a_ms-b_ms:b_ms-a_ms;
    p_duel_result_t want=(!diff||(diff<=P_DUEL_TIE_MS&&a_ms!=P_DUEL_MISSED&&b_ms!=P_DUEL_MISSED))?DUEL_TIE:a_ms<b_ms?DUEL_WIN:DUEL_LOSE;
    assert(s[0].result==want&&s[1].result==(want==DUEL_TIE?DUEL_TIE:want==DUEL_WIN?DUEL_LOSE:DUEL_WIN));
}
/* Shake PK on two clocks: jolts count only inside the window after each
 * device's own whistle; a crossed quick-draw invite adopts the PK. */
static void simulate_shake(unsigned a_jolts,unsigned b_jolts,bool loss,bool crossed,uint32_t base) {
    p_duel_t s[2];uint32_t boot[2]={33,44},offset[2]={base,base+712345};
    for(unsigned i=0;i<2;i++)p_duel_init(&s[i],mac[i],boot[i],999+i,offset[i]);
    assert(p_duel_invite(&s[0],mac[1],boot[1],P_GAME_SHAKE,offset[0]));
    if(crossed)assert(p_duel_invite(&s[1],mac[0],boot[0],P_GAME_DRAW,offset[1]));
    message_t queue[32]={0};unsigned seq=0,given[2]={0},step[2]={0},want_jolts[2]={a_jolts,b_jolts};
    uint32_t show[2]={0};
    for(unsigned t=0;t<22000;t+=5) {
        for(unsigned j=0;j<32;j++)if(queue[j].used && queue[j].at<=t){
            unsigned src=queue[j].from,dst=1-src;
            p_duel_receive(&s[dst],mac[src],boot[src],queue[j].data,P_DUEL_WIRE_BYTES,t+offset[dst]);
            queue[j].used=false;
        }
        for(unsigned i=0;i<2;i++){
            unsigned other=1-i;uint32_t now=t+offset[i];
            if(t>=(i?900:240) && s[i].phase==DUEL_RULES && !s[i].ready)assert(p_duel_ready(&s[i],now));
            p_duel_tick(&s[i],now,true,boot[other]);
            if(s[i].phase==DUEL_COUNTDOWN){
                assert(s[i].game==P_GAME_SHAKE&&!p_duel_lift(&s[i],now));
                if(!s[i].cued)assert(!p_duel_shake(&s[i],3,now));
                if((int32_t)(now-s[i].go)>=0)p_duel_cue(&s[i],s[i].go+(i?30:0));
                if(s[i].cued && (int32_t)(now-s[i].observed_go)>=0){
                    uint32_t in=now-s[i].observed_go;
                    if(in>=P_DUEL_SHAKE_MS)assert(!p_duel_shake(&s[i],1,now));
                    else if(given[i]<want_jolts[i] && step[i]++%4==0){assert(p_duel_shake(&s[i],1,now));given[i]++;}
                    if(in<P_DUEL_SHAKE_MS)assert(s[i].local_ms==P_DUEL_PENDING&&s[i].tally==given[i]);
                }
            }
            if(s[i].phase==DUEL_RESULT&&!show[i])show[i]=t;
            uint8_t wire[P_DUEL_WIRE_BYTES];
            if(!p_duel_emit(&s[i],now,wire,sizeof wire))continue;
            assert(!memcmp(wire,"APS2",4)||s[i].phase==DUEL_RULES);
            if(loss&&++seq%5==0)continue;
            unsigned j=0;while(j<32&&queue[j].used)j++;assert(j<32);
            queue[j]=(message_t){.used=true,.from=i,.at=t+5+(loss?seq%4*4:0)};
            memcpy(queue[j].data,wire,sizeof wire);
        }
    }
    assert(s[0].phase==DUEL_RESULT&&s[1].phase==DUEL_RESULT&&s[1].game==P_GAME_SHAKE);
    assert(show[0]-show[1]+30u<=60u);
    assert(s[0].local_ms==a_jolts&&s[1].peer_ms==a_jolts&&s[1].local_ms==b_jolts&&s[0].peer_ms==b_jolts);
    p_duel_result_t want=a_jolts==b_jolts?DUEL_TIE:a_jolts>b_jolts?DUEL_WIN:DUEL_LOSE;
    assert(s[0].result==want&&s[1].result==(want==DUEL_TIE?DUEL_TIE:want==DUEL_WIN?DUEL_LOSE:DUEL_WIN));
}
int main(void){
    simulate(175,410,false,false,1000,0);simulate(300,165,true,true,UINT32_MAX-1900,60);
    simulate(220,243,true,false,3500,25);simulate(P_DUEL_MISSED,4990,true,false,100,0);
    simulate(P_DUEL_MISSED,P_DUEL_MISSED,true,false,100,0);
    simulate_shake(37,52,false,false,1000);simulate_shake(61,18,true,true,UINT32_MAX-1900);
    simulate_shake(20,20,true,false,3500);simulate_shake(0,5,true,false,100);
    p_duel_t a,b;p_duel_init(&a,mac[0],1,24,1);p_duel_init(&b,mac[1],2,34,1);
    assert(p_duel_invite(&a,mac[1],2,P_GAME_DRAW,10));uint8_t wire[P_DUEL_WIRE_BYTES],old[P_DUEL_WIRE_BYTES];
    assert(p_duel_emit(&a,10,wire,sizeof wire));memcpy(old,wire,sizeof old);
    memcpy(old,"APR1",4);assert(!p_duel_receive(&b,mac[0],1,old,sizeof old,12));
    assert(p_duel_receive(&b,mac[0],1,wire,sizeof wire,13));p_duel_cancel(&b,14);
    assert(!p_duel_receive(&b,mac[0],1,wire,sizeof wire,20));p_duel_tick(&a,50,false,2);
    assert(a.phase==DUEL_EXPIRED&&!p_duel_lift(&a,100));
    /* A PK joins as a PK; an invalid game is refused; the tally saturates. */
    p_duel_init(&a,mac[0],1,24,1);p_duel_init(&b,mac[1],2,34,1);
    assert(!p_duel_invite(&a,mac[1],2,(p_duel_game_t)7,10));
    assert(p_duel_invite(&a,mac[1],2,P_GAME_SHAKE,10)&&p_duel_emit(&a,10,wire,sizeof wire));
    assert(!memcmp(wire,"APS2",4)&&p_duel_receive(&b,mac[0],1,wire,sizeof wire,13)&&b.game==P_GAME_SHAKE);
    b.phase=DUEL_COUNTDOWN;b.cued=true;b.observed_go=100;b.local_ms=P_DUEL_PENDING;
    assert(!p_duel_shake(&b,1,99)&&!p_duel_shake(&b,0,200)&&p_duel_shake(&b,2000,200)&&b.tally==P_DUEL_SHAKE_CAP);
    assert(!p_duel_shake(&b,1,100+P_DUEL_SHAKE_MS));
    puts("two-clock motion duel and shake PK passed");
}
