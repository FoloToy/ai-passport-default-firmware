#include "passport_rps.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static const uint8_t ma[6]={2,0,0,0,0,1},mb[6]={2,0,0,0,0,2},mc[6]={2,0,0,0,0,3};
static const uint8_t na[16]={1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16};
static const uint8_t nb[16]={17,18,19,20,21,22,23,24,25,26,27,28,29,30,31,32};
static p_rps_t a,b;
static uint32_t noise;
static void reset(uint32_t now) { noise=777;p_rps_init(&a,ma,101,1000,now);p_rps_init(&b,mb,202,2000,now); }
static bool one(p_rps_t *from,p_rps_t *to,uint32_t now,unsigned drop) {
 uint8_t wire[P_RPS_WIRE_BYTES];size_t n=p_rps_emit(from,now,wire,sizeof(wire));
 if(!n)return false;
 assert(n==84);
 noise^=noise<<13;noise^=noise>>17;noise^=noise<<5;
 if(drop && noise%drop==0)return false;
 return p_rps_receive(to,from->own_mac,from->own_boot,wire,n,now);
}
static void run(uint32_t start,uint32_t duration,unsigned drop) {
 for(uint32_t dt=0;dt<duration;dt+=10) {
  uint32_t now=start+dt;
  p_rps_tick(&a,now,true,b.own_boot);p_rps_tick(&b,now,true,a.own_boot);
  (void)one(&a,&b,now,drop);(void)one(&b,&a,now,drop);
 }
}
static void setup(uint32_t now) {
 reset(now);assert(p_rps_invite(&a,mb,202,now));run(now,300,0);
 assert(b.phase==P_RPS_INVITED && !b.accepted && a.phase==P_RPS_WAIT);
 assert(p_rps_accept(&b,now+300));run(now+300,400,0);
 assert(a.phase==P_RPS_SELECT && b.phase==P_RPS_SELECT);
}
/* Missing invite/accept gating or leakage of a choice before both commit fails. */
static void commit_reveal_and_results(void) {
 static const struct {p_rps_move_t x,y;p_rps_result_t ax,by;} cases[]={
  {P_RPS_ROCK,P_RPS_SCISSORS,P_RPS_WIN,P_RPS_LOSE},
  {P_RPS_SCISSORS,P_RPS_PAPER,P_RPS_WIN,P_RPS_LOSE},
  {P_RPS_PAPER,P_RPS_ROCK,P_RPS_WIN,P_RPS_LOSE},
  {P_RPS_ROCK,P_RPS_PAPER,P_RPS_LOSE,P_RPS_WIN},
  {P_RPS_PAPER,P_RPS_PAPER,P_RPS_TIE,P_RPS_TIE}
 };
 for(unsigned i=0;i<sizeof(cases)/sizeof(cases[0]);i++) {
  setup(0);assert(p_rps_lock(&a,cases[i].x,na,700));run(700,500,0);
  assert(a.phase==P_RPS_WAIT && b.peer_move==P_RPS_NONE && !b.peer_revealed);
  uint8_t wire[84];a.next_emit_ms=1200;assert(p_rps_emit(&a,1200,wire,sizeof(wire))==84);
  assert(wire[4]==3 && wire[5]==0);for(unsigned n=64;n<80;n++)assert(wire[n]==0);
  assert(!p_rps_lock(&a,P_RPS_ROCK,nb,1201));
  assert(p_rps_lock(&b,cases[i].y,nb,1200));run(1210,2000,3);
  assert(a.phase==P_RPS_RESULT && b.phase==P_RPS_RESULT);
  assert(a.result==cases[i].ax && b.result==cases[i].by);
  assert(a.peer_move==cases[i].y && b.peer_move==cases[i].x);
 }
}

/* Fixed independently computed SHA-256 fixture catches wrong commit binding. */
static void commitment_fixture(void) {
 setup(0);assert(p_rps_lock(&a,P_RPS_ROCK,na,700));
 static const uint8_t expected[32]={
  0x66,0x61,0xe4,0x43,0x2c,0xc4,0xf0,0x2e,0x75,0x94,0x05,0x37,0x27,0x4a,0xd3,0x88,
  0xc9,0x31,0xe9,0xda,0x59,0x46,0x42,0xa8,0xd8,0x36,0xa4,0x4d,0xaf,0x32,0x44,0xec
 };
 assert(memcmp(a.local_commit,expected,32)==0);
}
/* Loss of initial INVITE/ACCEPT/COMMIT/REVEAL must recover with snapshots. */
static void loss_and_simultaneous_invites(void) {
 reset(0);assert(p_rps_invite(&a,mb,202,0));assert(p_rps_invite(&b,ma,101,0));
 run(0,1600,3);assert(a.initiator && !b.initiator && a.accepted && b.accepted);
 assert(a.round_id==b.round_id && a.phase==P_RPS_SELECT && b.phase==P_RPS_SELECT);
 assert(p_rps_lock(&a,P_RPS_SCISSORS,na,1600));assert(p_rps_lock(&b,P_RPS_ROCK,nb,1600));
 run(1600,3000,2);assert(a.phase==P_RPS_RESULT && b.phase==P_RPS_RESULT);
 assert(a.result==P_RPS_LOSE && b.result==P_RPS_WIN);
}
/* Replayed rounds and unrelated invitations cannot overwrite an active match. */
static void stale_round_and_third_peer(void) {
 setup(0);uint8_t old[84],other[84];p_rps_t c;
 p_rps_init(&c,mc,303,3000,0);assert(p_rps_invite(&c,mb,202,0));assert(p_rps_emit(&c,0,other,84)==84);
 p_rps_t before=b;assert(!p_rps_receive(&b,mc,303,other,84,800));assert(memcmp(&before,&b,sizeof(b))==0);
 a.next_emit_ms=800;assert(p_rps_emit(&a,800,old,84)==84);
 p_rps_cancel(&a,810);run(810,400,0);assert(b.phase==P_RPS_EXPIRED);
 before=b;assert(!p_rps_receive(&b,ma,101,old,84,1300));assert(memcmp(&before,&b,sizeof(b))==0);
 /* Replaying the original invitation after cancel is also refused. */
 p_rps_t replay_a; p_rps_init(&replay_a,ma,101,1000,0);assert(p_rps_invite(&replay_a,mb,202,0));
 assert(p_rps_emit(&replay_a,0,old,84)==84);before=b;
 assert(!p_rps_receive(&b,ma,101,old,84,1400));assert(memcmp(&before,&b,sizeof(b))==0);
 assert(p_rps_invite(&a,mb,202,1500));run(1500,300,0);assert(b.phase==P_RPS_INVITED && b.round_id==1002);
}
/* A tampered reveal cannot escape its committed choice even with valid transport CRC. */
static uint32_t crc(const uint8_t *p,size_t n) {
 uint32_t x=~0u;for(size_t i=0;i<n;i++){x^=p[i];for(unsigned j=0;j<8;j++)x=(x>>1)^(0xedb88320u&(0u-(x&1)));}return ~x;
}
static void seal(uint8_t *p) {uint32_t n=crc(p,80);for(unsigned i=0;i<4;i++)p[80+i]=(uint8_t)(n>>(i*8));}
static void malformed_and_commitment_tamper(void) {
 setup(0);assert(p_rps_lock(&a,P_RPS_ROCK,na,700));assert(p_rps_lock(&b,P_RPS_PAPER,nb,700));
 uint8_t wire[84];assert(p_rps_emit(&a,700,wire,84)==84);assert(p_rps_receive(&b,ma,101,wire,84,700));
 b.next_emit_ms=710;assert(p_rps_emit(&b,710,wire,84)==84 && wire[4]==4);
 p_rps_t before=a;wire[5]=P_RPS_SCISSORS;seal(wire);
 assert(!p_rps_receive(&a,mb,202,wire,84,710));assert(memcmp(&before,&a,sizeof(a))==0);
 for(unsigned i=0;i<84;i++) {
  uint8_t corrupt[84];memcpy(corrupt,wire,84);corrupt[i]^=1;before=a;
  assert(!p_rps_receive(&a,mb,202,corrupt,84,710));assert(memcmp(&before,&a,sizeof(a))==0);
 }
 assert(!p_rps_receive(&a,mb,202,wire,83,710));assert(!p_rps_receive(&a,mc,202,wire,84,710));
 assert(!p_rps_receive(&a,mb,203,wire,84,710));
}
/* Timeouts cannot be renewed forever by duplicate traffic; boot changes invalidate rounds. */
static void timeout_cancel_boot_and_wrap(void) {
 setup(UINT32_MAX-10000u);uint32_t now=UINT32_MAX-9300u;
 p_rps_tick(&a,now+30000u,true,202);assert(a.phase==P_RPS_EXPIRED);
 setup(0);p_rps_tick(&a,701,false,202);assert(a.phase==P_RPS_EXPIRED);
 setup(0);p_rps_tick(&b,701,true,102);assert(b.phase==P_RPS_EXPIRED);
 setup(0);uint8_t old[84];a.next_emit_ms=701;assert(p_rps_emit(&a,701,old,84)==84);
 p_rps_init(&b,mb,203,8000,702);assert(!p_rps_receive(&b,ma,101,old,84,703));assert(b.phase==P_RPS_IDLE);
 setup(0);p_rps_cancel(&b,701);run(701,400,0);assert(a.phase==P_RPS_EXPIRED && b.phase==P_RPS_EXPIRED);
}
/* Losing simultaneous rounds and exhausted replay storage must stay rejected. */
static void replay_tombstones(void) {
 reset(0);assert(p_rps_invite(&a,mb,202,0));assert(p_rps_invite(&b,ma,101,0));
 uint8_t losing[84];assert(p_rps_emit(&b,0,losing,84)==84);
 assert(!p_rps_receive(&a,mb,202,losing,84,0));run(0,1000,0);
 p_rps_cancel(&a,1001);p_rps_cancel(&b,1001);
 assert(!p_rps_receive(&a,mb,202,losing,84,1100) && a.phase==P_RPS_EXPIRED);
 p_rps_t receiver,sender;p_rps_init(&receiver,mb,202,2000,0);
 for(unsigned i=0;i<7;i++) {
  uint8_t source[6]={2,0,0,0,1,(uint8_t)(i+1)},wire[84];
  p_rps_init(&sender,source,300+i,4000,0);assert(p_rps_invite(&sender,mb,202,0));
  assert(p_rps_emit(&sender,0,wire,84)==84);
  bool accepted=p_rps_receive(&receiver,source,300+i,wire,84,1000+i);
  assert(accepted==(i<6));p_rps_cancel(&receiver,1000+i);
 }
}
/* A peer's accepted new boot retires its old invitation; user actions cannot
   revive an expired deadline or use missing entropy as a hidden commitment. */
static void retired_boot_and_late_actions(void) {
 reset(0);p_rps_t sender;uint8_t old[84],fresh[84];
 p_rps_init(&sender,ma,101,1000,0);assert(p_rps_invite(&sender,mb,202,0));assert(p_rps_emit(&sender,0,old,84)==84);
 assert(p_rps_receive(&b,ma,101,old,84,0));p_rps_cancel(&b,1);
 p_rps_init(&sender,ma,102,1000,2);assert(p_rps_invite(&sender,mb,202,2));assert(p_rps_emit(&sender,2,fresh,84)==84);
 assert(p_rps_receive(&b,ma,102,fresh,84,2));p_rps_cancel(&b,3);
 assert(!p_rps_receive(&b,ma,101,old,84,4));
 setup(0);uint8_t zero[16]={0};assert(!p_rps_lock(&a,P_RPS_ROCK,zero,700));
 assert(!p_rps_lock(&a,P_RPS_ROCK,na,40000));
 setup(0);assert(p_rps_lock(&b,P_RPS_PAPER,nb,700));
 assert(p_rps_emit(&b,700,fresh,84)==84);p_rps_t before=a;
 assert(!p_rps_receive(&a,mb,202,fresh,84,40000));assert(memcmp(&before,&a,sizeof(a))==0);
 reset(0);assert(p_rps_invite(&a,mb,202,0));run(0,300,0);
 assert(!p_rps_accept(&b,40000));
}
/* Leaving a completed round must clear both visible reports and reveal secrets. */
static void cancellation_clears_report(void) {
 setup(0);assert(p_rps_lock(&a,P_RPS_ROCK,na,700));assert(p_rps_lock(&b,P_RPS_PAPER,nb,700));
 run(700,1000,0);assert(a.phase==P_RPS_RESULT);
 p_rps_cancel(&a,1700);
 assert(a.phase==P_RPS_EXPIRED && a.local_move==P_RPS_NONE && a.peer_move==P_RPS_NONE && a.result==P_RPS_UNDECIDED);
 assert(!a.local_locked && !a.peer_committed && !a.peer_revealed);
 for(unsigned i=0;i<16;i++)assert(a.local_nonce[i]==0);
}
int main(void) {
 commitment_fixture();commit_reveal_and_results();loss_and_simultaneous_invites();stale_round_and_third_peer();
 malformed_and_commitment_tamper();timeout_cancel_boot_and_wrap();replay_tombstones();retired_boot_and_late_actions();cancellation_clears_report();
 puts("rps: 9 behavioral groups passed");return 0;
}
