/* AI PASSPORT original pure-C RPS protocol, 2026-11-06.
 * Test-first evidence: the compiled empty protocol failed at invite; the final
 * host suite exercises real two-party loss/retry, replay and commitment checks.
 * Commit/reveal protects choice locking; transport remains unauthenticated and
 * unencrypted. It must first enforce current room MAC/boot/session membership.
 */
#include "passport_rps.h"
#include <string.h>

enum { INVITE=1, ACCEPT, COMMIT, REVEAL, CANCEL };
static bool due(uint32_t now,uint32_t at) { return (int32_t)(now-at)>=0; }
static bool zeros(const uint8_t *p,size_t n);
static bool active(const p_rps_t *s) {
 return s->phase==P_RPS_INVITED || s->phase==P_RPS_SELECT || s->phase==P_RPS_WAIT;
}
static bool mac_valid(const uint8_t m[6]) {
 static const uint8_t zero[6];return m && !(m[0]&1) && memcmp(m,zero,6)!=0;
}
static void put32(uint8_t *p,uint32_t n) { for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(n>>(i*8)); }
static uint32_t get32(const uint8_t *p) { return (uint32_t)p[0]|(uint32_t)p[1]<<8|(uint32_t)p[2]<<16|(uint32_t)p[3]<<24; }
static uint32_t crc32(const uint8_t *p,size_t n) {
 uint32_t c=~0u;for(size_t i=0;i<n;i++){c^=p[i];for(unsigned j=0;j<8;j++)c=(c>>1)^(0xedb88320u&(0u-(c&1)));}return ~c;
}
static uint32_t rotr(uint32_t x,unsigned n) {return x>>n|x<<(32-n);}
/* SHA-256 for the fixed 63-byte commitment material. Two bounded stack blocks;
   constants and arithmetic follow FIPS 180-4, with no platform dependencies. */
static void sha256(const uint8_t material[63],uint8_t out[32]) {
 static const uint32_t k[64]={
  0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,
  0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
  0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,
  0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
  0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,
  0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
  0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,
  0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
 uint32_t h[8]={0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
 uint8_t blocks[128]={0};memcpy(blocks,material,63);blocks[63]=0x80;blocks[126]=1;blocks[127]=0xf8;
 for(unsigned block=0;block<2;block++) {
  uint32_t w[64];const uint8_t *p=blocks+block*64;
  for(unsigned i=0;i<16;i++)w[i]=(uint32_t)p[i*4]<<24|(uint32_t)p[i*4+1]<<16|(uint32_t)p[i*4+2]<<8|p[i*4+3];
  for(unsigned i=16;i<64;i++) {
   uint32_t a=w[i-15],b=w[i-2];
   w[i]=w[i-16]+(rotr(a,7)^rotr(a,18)^(a>>3))+w[i-7]+(rotr(b,17)^rotr(b,19)^(b>>10));
  }
  uint32_t a=h[0],b=h[1],c=h[2],d=h[3],e=h[4],f=h[5],g=h[6],hh=h[7];
  for(unsigned i=0;i<64;i++) {
   uint32_t t1=hh+(rotr(e,6)^rotr(e,11)^rotr(e,25))+((e&f)^(~e&g))+k[i]+w[i];
   uint32_t t2=(rotr(a,2)^rotr(a,13)^rotr(a,22))+((a&b)^(a&c)^(b&c));
   hh=g;g=f;f=e;e=d+t1;d=c;c=b;b=a;a=t1+t2;
  }
  h[0]+=a;h[1]+=b;h[2]+=c;h[3]+=d;h[4]+=e;h[5]+=f;h[6]+=g;h[7]+=hh;
 }
 for(unsigned i=0;i<8;i++)for(unsigned j=0;j<4;j++)out[i*4+j]=(uint8_t)(h[i]>>(24-j*8));
}
static void commitment(const p_rps_t *s,bool local,p_rps_move_t move,const uint8_t nonce[16],uint8_t hash[32]) {
 uint8_t material[63];memcpy(material,"AI-PASSPORT-RPS1",16);
 memcpy(material+16,s->initiator?s->own_mac:s->peer_mac,6);
 memcpy(material+22,s->initiator?s->peer_mac:s->own_mac,6);
 put32(material+28,s->initiator?s->own_boot:s->peer_boot);
 put32(material+32,s->initiator?s->peer_boot:s->own_boot);put32(material+36,s->round_id);
 memcpy(material+40,local?s->own_mac:s->peer_mac,6);material[46]=(uint8_t)move;memcpy(material+47,nonce,16);
 sha256(material,hash);
}
static bool same(const uint8_t *a,const uint8_t *b,size_t n) {
 unsigned diff=0;for(size_t i=0;i<n;i++)diff|=a[i]^b[i];return diff==0;
}
static void clear_round(p_rps_t *s,uint32_t now) {
 s->phase=P_RPS_IDLE;s->local_move=P_RPS_NONE;s->peer_move=P_RPS_NONE;s->result=P_RPS_UNDECIDED;
 memset(s->peer_mac,0,6);s->peer_boot=0;s->round_id=0;s->initiator=false;s->accepted=false;
 s->local_locked=false;s->peer_committed=false;s->peer_revealed=false;s->cancel_pending=false;
 memset(s->local_commit,0,32);memset(s->peer_commit,0,32);memset(s->local_nonce,0,16);
 s->deadline_ms=now+P_RPS_TIMEOUT_MS;s->next_emit_ms=now;s->terminal_ms=now;s->revision++;
}
void p_rps_init(p_rps_t *s,const uint8_t own_mac[6],uint32_t own_boot,uint32_t round_seed,uint32_t now) {
 memset(s,0,sizeof(*s));if(own_mac)memcpy(s->own_mac,own_mac,6);
 s->own_boot=own_boot;s->next_round=round_seed;clear_round(s,now);
}
static bool replay_seen(const p_rps_t *s,const uint8_t mac[6],uint32_t boot,uint32_t round) {
 for(unsigned i=0;i<6;i++)if(s->replay[i].valid && same(s->replay[i].mac,mac,6)) {
  if(s->replay[i].retired_boot==boot)return true;
  if(s->replay[i].boot==boot)return (int32_t)(round-s->replay[i].round)<=0;
 }
 return false;
}
static bool remember(p_rps_t *s,const uint8_t mac[6],uint32_t boot,uint32_t round) {
 unsigned target=6;
 for(unsigned i=0;i<6;i++) {
  if(s->replay[i].valid && same(s->replay[i].mac,mac,6)){target=i;break;}
  if(!s->replay[i].valid && target==6)target=i;
 }
 /* The room has at most five peers; refusing a seventh unknown identity is
    safer than evicting a replay tombstone within this boot. */
 if(target==6)return false;
 uint32_t retired=s->replay[target].retired_boot;
 if(s->replay[target].valid && s->replay[target].boot!=boot)retired=s->replay[target].boot;
 s->replay[target]=(p_rps_replay_t){.valid=true,.boot=boot,.retired_boot=retired,.round=round};memcpy(s->replay[target].mac,mac,6);
 return true;
}
bool p_rps_invite(p_rps_t *s,const uint8_t peer_mac[6],uint32_t peer_boot,uint32_t now) {
 if(active(s) || !mac_valid(s->own_mac) || !s->own_boot || !mac_valid(peer_mac) || !peer_boot || same(s->own_mac,peer_mac,6))return false;
 clear_round(s,now);memcpy(s->peer_mac,peer_mac,6);s->peer_boot=peer_boot;
 if(!++s->next_round)++s->next_round;
 s->round_id=s->next_round;s->initiator=true;s->phase=P_RPS_WAIT;return true;
}
bool p_rps_accept(p_rps_t *s,uint32_t now) {
 if(s->phase!=P_RPS_INVITED || due(now,s->deadline_ms))return false;
 s->accepted=true;s->phase=P_RPS_SELECT;s->deadline_ms=now+P_RPS_TIMEOUT_MS;s->next_emit_ms=now;s->revision++;return true;
}
bool p_rps_lock(p_rps_t *s,p_rps_move_t move,const uint8_t nonce[16],uint32_t now) {
 if(!s->accepted || s->phase!=P_RPS_SELECT || due(now,s->deadline_ms) || s->local_locked || !nonce || zeros(nonce,16) || move<P_RPS_ROCK || move>P_RPS_SCISSORS)return false;
 s->local_move=move;memcpy(s->local_nonce,nonce,16);commitment(s,true,move,nonce,s->local_commit);
 s->local_locked=true;s->phase=P_RPS_WAIT;s->deadline_ms=now+P_RPS_TIMEOUT_MS;s->next_emit_ms=now;s->revision++;return true;
}
void p_rps_cancel(p_rps_t *s,uint32_t now) {
 if(s->phase==P_RPS_IDLE || s->phase==P_RPS_EXPIRED)return;
 s->phase=P_RPS_EXPIRED;s->result=P_RPS_UNDECIDED;s->local_move=P_RPS_NONE;s->peer_move=P_RPS_NONE;
 s->local_locked=false;s->peer_committed=false;s->peer_revealed=false;
 memset(s->local_nonce,0,16);memset(s->local_commit,0,32);memset(s->peer_commit,0,32);
 s->terminal_ms=now;s->next_emit_ms=now;s->cancel_pending=true;s->revision++;
}
void p_rps_tick(p_rps_t *s,uint32_t now,bool peer_online,uint32_t current_peer_boot) {
 if(active(s) && (!peer_online || current_peer_boot!=s->peer_boot || due(now,s->deadline_ms)))p_rps_cancel(s,now);
 if(s->cancel_pending && (uint32_t)(now-s->terminal_ms)>=1000)s->cancel_pending=false;
}
static bool zeros(const uint8_t *p,size_t n) {unsigned x=0;for(size_t i=0;i<n;i++)x|=p[i];return x==0;}
static bool decode(const p_rps_t *s,const uint8_t source[6],uint32_t boot,const uint8_t *w,size_t length) {
 if(!w || length!=P_RPS_WIRE_BYTES || memcmp(w,"APR1",4) || w[4]<INVITE || w[4]>CANCEL || w[6]>1 || w[7] ||
  get32(w+80)!=crc32(w,80) || !mac_valid(source) || !same(w+20,source,6) || !same(w+26,s->own_mac,6) ||
  !get32(w+8) || !get32(w+12) || !get32(w+16) || get32(w+(w[6]?8:12))!=boot ||
  get32(w+(w[6]?12:8))!=s->own_boot)return false;
 if(w[4]==INVITE && !w[6])return false;
 if(w[4]==REVEAL) {if(w[5]<P_RPS_ROCK || w[5]>P_RPS_SCISSORS)return false;}
 else if(w[5] || !zeros(w+64,16))return false;
 if(w[4]!=COMMIT && w[4]!=REVEAL && !zeros(w+32,32))return false;
 return true;
}
static bool new_invite(p_rps_t *s,const uint8_t source[6],uint32_t boot,uint32_t round,uint32_t now) {
 if(replay_seen(s,source,boot,round))return false;
 bool simultaneous=active(s) && s->initiator && !s->accepted && same(source,s->peer_mac,6) && boot==s->peer_boot;
 if(active(s) && !simultaneous)return false;
 if(s->phase==P_RPS_RESULT)return false;
 if(simultaneous && memcmp(s->own_mac,source,6)<0) {
  /* The losing invitation must not become a "new" match after this one ends. */
  (void)remember(s,source,boot,round);return false;
 }
 if(!remember(s,source,boot,round))return false;
 clear_round(s,now);memcpy(s->peer_mac,source,6);s->peer_boot=boot;s->round_id=round;
 s->phase=simultaneous?P_RPS_SELECT:P_RPS_INVITED;s->accepted=simultaneous;
 return true;
}
bool p_rps_receive(p_rps_t *s,const uint8_t source[6],uint32_t source_boot,const uint8_t *wire,size_t length,uint32_t now) {
 if(!decode(s,source,source_boot,wire,length))return false;
 if(active(s) && due(now,s->deadline_ms))return false;
 uint8_t kind=wire[4];uint32_t round=get32(wire+16);
 bool bound=same(source,s->peer_mac,6) && source_boot==s->peer_boot && round==s->round_id && wire[6]!=(uint8_t)s->initiator;
 if(kind==INVITE) {
  if(bound && !s->initiator && active(s))return true; /* Retry never refreshes timeout. */
  return new_invite(s,source,source_boot,round,now);
 }
 if(!bound || (!active(s) && s->phase!=P_RPS_RESULT))return false;
 if(kind==CANCEL) {p_rps_cancel(s,now);s->cancel_pending=false;return true;}
 if(kind==ACCEPT) {
  if(!s->initiator || s->phase==P_RPS_RESULT)return false;
  if(!s->accepted) {s->accepted=true;s->phase=P_RPS_SELECT;s->deadline_ms=now+P_RPS_TIMEOUT_MS;s->next_emit_ms=now;s->revision++;}
  return true;
 }
 if(kind!=COMMIT && kind!=REVEAL)return false;
 /* A responder must explicitly accept before receiving a locked choice. */
 if(!s->accepted && !s->initiator)return false;
 if(s->peer_committed && !same(s->peer_commit,wire+32,32))return false;
 if(kind==REVEAL) {
  if(!s->local_locked)return false;
  uint8_t expected[32];commitment(s,false,(p_rps_move_t)wire[5],wire+64,expected);
  if(!same(expected,wire+32,32))return false;
 }
 bool changed=false;
 if(!s->accepted) {s->accepted=true;s->phase=P_RPS_SELECT;s->deadline_ms=now+P_RPS_TIMEOUT_MS;changed=true;}
 if(!s->peer_committed) {memcpy(s->peer_commit,wire+32,32);s->peer_committed=true;changed=true;}
 if(kind==REVEAL && !s->peer_revealed) {
  s->peer_move=(p_rps_move_t)wire[5];s->peer_revealed=true;
  s->result=s->local_move==s->peer_move?P_RPS_TIE:
   ((s->local_move==P_RPS_ROCK&&s->peer_move==P_RPS_SCISSORS)||
    (s->local_move==P_RPS_PAPER&&s->peer_move==P_RPS_ROCK)||
    (s->local_move==P_RPS_SCISSORS&&s->peer_move==P_RPS_PAPER))?P_RPS_WIN:P_RPS_LOSE;
  s->phase=P_RPS_RESULT;s->terminal_ms=now;changed=true;
 }
 if(changed){s->next_emit_ms=now;s->revision++;}
 return true;
}
size_t p_rps_emit(p_rps_t *s,uint32_t now,uint8_t *out,size_t cap) {
 if(!out || cap<P_RPS_WIRE_BYTES || !due(now,s->next_emit_ms))return 0;
 if(active(s) && due(now,s->deadline_ms))p_rps_cancel(s,now);
 unsigned kind;
 if(s->phase==P_RPS_EXPIRED) {
  if(!s->cancel_pending || (uint32_t)(now-s->terminal_ms)>=1000)return 0;
  kind=CANCEL;
 } else if(s->phase==P_RPS_RESULT) {
  if((uint32_t)(now-s->terminal_ms)>=5000)return 0;
  kind=REVEAL;
 } else if(!active(s) || s->phase==P_RPS_INVITED)return 0;
 else if(!s->accepted)kind=INVITE;
 else if(!s->local_locked)kind=ACCEPT;
 else kind=s->peer_committed?REVEAL:COMMIT;
 memset(out,0,P_RPS_WIRE_BYTES);memcpy(out,"APR1",4);out[4]=(uint8_t)kind;out[6]=s->initiator?1:0;
 put32(out+8,s->initiator?s->own_boot:s->peer_boot);put32(out+12,s->initiator?s->peer_boot:s->own_boot);put32(out+16,s->round_id);
 memcpy(out+20,s->own_mac,6);memcpy(out+26,s->peer_mac,6);
 if(kind==COMMIT || kind==REVEAL)memcpy(out+32,s->local_commit,32);
 if(kind==REVEAL){out[5]=(uint8_t)s->local_move;memcpy(out+64,s->local_nonce,16);}
 put32(out+80,crc32(out,80));s->next_emit_ms=now+P_RPS_RETRY_MS;return P_RPS_WIRE_BYTES;
}
