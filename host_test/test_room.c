/* APW2 room protocol tests. Source reference: local Aidol-compatible room
 * firmware work/hideseek-radio-ble v0.7.11, released source archive verified
 * byte-for-byte before adaptation. No device, BLE, storage or welcome assets. */
#include "hr_core.h"
#include "hr_identity.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static hr_core_t nodes[6];
static unsigned count,heard[6];
static bool enabled[6];
static uint32_t random_state=0x12345678u;
static uint32_t random32(void) {random_state=random_state*1664525u+1013904223u;return random_state;}
static unsigned slot(const hr_core_t *c,const uint8_t mac[6]) {
 if(!memcmp(c->mac,mac,6))return c->id;
 for(unsigned i=1;i<=HR_PLAYERS;i++)if(i!=c->id&&!memcmp(c->peers[i].mac,mac,6))return i;
 return 0;
}
static void init_node(unsigned i,uint32_t boot,uint32_t now) {
 uint8_t mac[6]={2,0x91,0x71,0,0,(uint8_t)(i+1)};
 /* Identical profile slots on every node must not collide as identities. */
 hr_init(&nodes[i],2,mac,boot,now);hr_identity_enable(&nodes[i]);
 hr_room_enable(&nodes[i],now);hr_room_join(&nodes[i],true,now);enabled[i]=true;
}
static void initialize(unsigned n,uint32_t now) {
 count=n;memset(nodes,0,sizeof(nodes));memset(heard,0,sizeof(heard));memset(enabled,0,sizeof(enabled));
 for(unsigned i=0;i<n;i++)init_node(i,100+i,now);
}
static void deliver(unsigned from,const hr_packet_t *p,uint32_t now,unsigned loss) {
 uint8_t wire[HR_IDENTITY_WIRE_MAX];size_t n=hr_identity_pack(&nodes[from],p,wire);assert(n>0&&n<=250);
 for(unsigned i=0;i<count;i++)if(i!=from&&enabled[i]&&random32()%100>=loss) {
  hr_identity_frame_t f;assert(hr_identity_unpack(&f,wire,n));
  if(hr_identity_route(&nodes[i],&f,nodes[from].mac,now) && hr_receive(&nodes[i],&f.p,nodes[from].mac,-60,now))heard[i]++;
  hr_identity_elect(&nodes[i],now);
 }
}
static void step(uint32_t now,unsigned loss) {
 for(unsigned i=0;i<count;i++)if(enabled[i]) {hr_identity_elect(&nodes[i],now);hr_tick(&nodes[i],now);}
 for(unsigned i=0;i<count;i++)if(enabled[i]) {hr_packet_t p;if(hr_control(&nodes[i],&p,now))deliver(i,&p,now,loss);}
 unsigned speakers=0;for(unsigned i=0;i<count;i++)if(enabled[i]&&hr_can_talk(&nodes[i],now))speakers++;
 assert(speakers<=1);
}
static void run(uint32_t begin,uint32_t end,unsigned loss) {for(uint32_t t=begin;t<end;t+=10)step(t,loss);}

/* Catches JD wire compatibility leaking into the independent product domain. */
static void independent_wire_and_malformed(void) {
 initialize(2,0);hr_packet_t p;assert(hr_control(&nodes[0],&p,0));
 uint8_t wire[HR_IDENTITY_WIRE_MAX],bad[HR_IDENTITY_WIRE_MAX];
 size_t n=hr_identity_pack(&nodes[0],&p,wire);assert(n==72&&memcmp(wire,"APW2",4)==0);
 for(unsigned i=44;i<68;i++)assert(wire[i]==0); /* no public SN/profile identifier */
 hr_identity_frame_t f;assert(hr_identity_unpack(&f,wire,n));
 for(size_t i=0;i<n;i++){memcpy(bad,wire,n);bad[i]^=1;assert(!hr_identity_unpack(&f,bad,n));}
 assert(!hr_identity_unpack(&f,wire,n-1));
 memcpy(bad,wire,n);memcpy(bad,"HSW2",4);uint32_t crc=hr_crc(bad,n-4);
 for(unsigned i=0;i<4;i++)bad[n-4+i]=(uint8_t)(crc>>(8*i));
 assert(!hr_identity_unpack(&f,bad,n));
}
/* Catches role-slot identity collisions, missing election and non-addressed voice. */
static void two_three_six_node_floors(void) {
 static const unsigned sizes[]={2,3,6};
 for(unsigned k=0;k<3;k++) {
  initialize(sizes[k],0);run(0,2000,0);
  for(unsigned i=0;i<count;i++) {
   unsigned host=slot(&nodes[i],nodes[0].mac);assert(host&&nodes[i].host==host);
   for(unsigned j=0;j<count;j++)assert(hr_room_member(&nodes[i],(uint8_t)slot(&nodes[i],nodes[j].mac),2000));
  }
  unsigned recipient=count-1,target=slot(&nodes[1],nodes[recipient].mac);
  if(recipient==1)target=slot(&nodes[1],nodes[0].mac);
  hr_press(&nodes[1],(uint8_t)target,2000);run(2000,2800,0);assert(hr_can_talk(&nodes[1],2800));
  uint8_t audio[HR_AUDIO]={0};hr_packet_t voice;assert(hr_voice(&nodes[1],&voice,audio,2800));
  deliver(1,&voice,2800,0);
  for(unsigned i=0;i<count;i++)if(i!=1)assert(heard[i]==(memcmp(nodes[i].mac,nodes[1].peers[target].mac,6)==0?1u:0u));
  hr_release(&nodes[1],2801);run(2810,3600,0);
  for(unsigned i=0;i<count;i++)assert(!hr_can_talk(&nodes[i],3600));
 }
}
/* Catches multiple grants under loss, stale coordinator use, and reusing old grants. */
static void contention_loss_and_restart(void) {
 initialize(6,0);run(0,2000,20);unsigned useful=0;
 for(uint32_t t=2000;t<62000;t+=10) {
  for(unsigned i=0;i<count;i++) {
   if(t%1000==0 && random32()%3==0)hr_press(&nodes[i],0,t);
   if(nodes[i].held && t-nodes[i].press_at>500+random32()%800)hr_release(&nodes[i],t);
   if(hr_can_talk(&nodes[i],t))useful++;
  }
  step(t,20);
 }
 assert(useful>1000);
 for(unsigned i=0;i<count;i++)hr_release(&nodes[i],62000);
 run(62000,63000,0);hr_press(&nodes[1],0,63000);run(63000,63800,0);
 assert(hr_can_talk(&nodes[1],63800));
 hr_packet_t old;uint8_t audio[HR_AUDIO]={0};assert(hr_voice(&nodes[1],&old,audio,63800));
 init_node(0,999,63801);run(63810,66000,0);assert(nodes[1].epoch==999);
 unsigned before=heard[2];deliver(1,&old,66001,0);assert(heard[2]==before);
 hr_release(&nodes[1],66002);enabled[0]=false;run(66010,71000,0);
 for(unsigned i=1;i<count;i++)assert(nodes[i].host==slot(&nodes[i],nodes[1].mac));
 hr_press(&nodes[2],0,71000);run(71000,72000,0);assert(hr_can_talk(&nodes[2],72000));
}
/* Catches membership lingering after exit, role replays, and stale RSSI updates. */
static void membership_and_replay(void) {
 initialize(3,0);run(0,2000,0);
 hr_packet_t p;nodes[1].next_hello=2000;assert(hr_control(&nodes[1],&p,2000));
 deliver(1,&p,2000,0);unsigned id=slot(&nodes[0],nodes[1].mac);
 uint32_t samples=nodes[0].peers[id].samples;
 deliver(1,&p,2001,0);assert(nodes[0].peers[id].samples==samples);
 hr_room_join(&nodes[1],false,2002);nodes[1].next_hello=2002;
 assert(hr_control(&nodes[1],&p,2002));deliver(1,&p,2002,0);
 assert(!hr_room_member(&nodes[0],(uint8_t)id,2002));
 enabled[2]=false;run(2010,5500,0);unsigned gone=slot(&nodes[0],nodes[2].mac);
 assert(!hr_room_member(&nodes[0],(uint8_t)gone,5500));
}
/* Catches a broken IMA nibble order or persistent predictor contaminating frames. */
static void codec_roundtrip(void) {
 int16_t pcm[HR_SAMPLES],decoded[HR_SAMPLES];uint8_t compressed[HR_AUDIO];
 for(unsigned i=0;i<HR_SAMPLES;i++)pcm[i]=(int16_t)((int)(i%80)*200-8000);
 hr_adpcm_encode(pcm,compressed);assert(hr_adpcm_decode(compressed,decoded));
 unsigned error=0;for(unsigned i=0;i<HR_SAMPLES;i++){int d=pcm[i]-decoded[i];error+=(unsigned)(d<0?-d:d);}
 assert(error/HR_SAMPLES<700 && decoded[0]==-8000);
 memset(pcm,0,sizeof(pcm));hr_adpcm_encode(pcm,compressed);assert(hr_adpcm_decode(compressed,decoded));
 for(unsigned i=0;i<HR_SAMPLES;i++)assert(decoded[i]>=-32&&decoded[i]<=32);
 compressed[2]=89;assert(!hr_adpcm_decode(compressed,decoded));
}

/* Catches unbound RPS delivery, silent peer freshness mutation by stale data,
 * session replays after rejoin, and kind/length mismatches in the actual wire. */
static void rps_transport_binding(void) {
 initialize(3,0);run(0,2000,0);
 uint8_t payload[HR_AUDIO]={0x41,0x50,0x52,0x31};hr_packet_t p;
 unsigned target=slot(&nodes[1],nodes[0].mac);
 assert(hr_rps_packet(&nodes[1],&p,(uint8_t)target,payload,2000));
 assert(p.kind==HR_RPS&&p.request==nodes[1].room_session&&p.epoch==nodes[0].room_session);
 uint8_t wire[HR_IDENTITY_WIRE_MAX];size_t n=hr_identity_pack(&nodes[1],&p,wire);assert(n==212);
 hr_identity_frame_t f;assert(hr_identity_unpack(&f,wire,n));
 assert(hr_identity_route(&nodes[0],&f,nodes[1].mac,2000));
 assert(hr_rps_valid(&nodes[0],&f.p,nodes[1].mac,2000));
 assert(!hr_receive(&nodes[0],&f.p,nodes[1].mac,-60,2000));
 assert(nodes[0].peers[f.p.id].seq==f.p.seq);
 assert(!hr_rps_valid(&nodes[0],&f.p,nodes[1].mac,2001));
 assert(hr_identity_unpack(&f,wire,n)&&hr_identity_route(&nodes[2],&f,nodes[1].mac,2001));
 assert(!hr_rps_valid(&nodes[2],&f.p,nodes[1].mac,2001));
 assert(hr_identity_unpack(&f,wire,n)&&hr_identity_route(&nodes[0],&f,nodes[1].mac,2002));
 f.p.seq+=10;uint32_t accepted=nodes[0].peers[f.p.id].seq;
 f.p.request++;assert(!hr_rps_valid(&nodes[0],&f.p,nodes[1].mac,2002));
 assert(!hr_receive(&nodes[0],&f.p,nodes[1].mac,-60,2002)&&nodes[0].peers[f.p.id].seq==accepted);
 f.p.request--;f.p.epoch++;assert(!hr_rps_valid(&nodes[0],&f.p,nodes[1].mac,2002));
 f.p.epoch--;f.p.boot++;assert(!hr_rps_valid(&nodes[0],&f.p,nodes[1].mac,2002));
 f.p.boot--;uint8_t alien[6]={2,0,0,0,0,99};assert(!hr_rps_valid(&nodes[0],&f.p,alien,2002));
 assert(!hr_rps_valid(&nodes[0],&f.p,nodes[1].mac,5001));
 hr_room_join(&nodes[0],false,2003);assert(!hr_rps_valid(&nodes[0],&f.p,nodes[1].mac,2003));
 hr_room_join(&nodes[0],true,2004);assert(!hr_rps_valid(&nodes[0],&f.p,nodes[1].mac,2004));
 assert(!hr_rps_packet(&nodes[1],&p,0,payload,2004));
 assert(!hr_rps_packet(&nodes[1],&p,nodes[1].id,payload,2004));
 hr_room_join(&nodes[1],false,2005);assert(!hr_rps_packet(&nodes[1],&p,(uint8_t)target,payload,2005));
}

/* Catches accepting a seventh current peer or routing a claimed own MAC. */
static void roster_capacity_and_mac_collision(void) {
 initialize(6,0);run(0,2000,0);
 hr_packet_t hello={.kind=HR_HELLO,.id=2,.boot=999,.seq=1,.flags=16,.request=1};
 hr_identity_frame_t f={.p=hello};uint8_t seventh[6]={2,0x91,0x71,0,0,99};
 assert(!hr_identity_route(&nodes[0],&f,seventh,2000));
 f.p=hello;assert(!hr_identity_route(&nodes[0],&f,nodes[0].mac,2000));
 for(unsigned i=0;i<count;i++)assert(!hr_conflict(&nodes[0],(uint8_t)slot(&nodes[0],nodes[i].mac),2000));
}
int main(void) {
 independent_wire_and_malformed();two_three_six_node_floors();contention_loss_and_restart();
 membership_and_replay();codec_roundtrip();rps_transport_binding();roster_capacity_and_mac_collision();
 puts("room: independent wire, 2/3/6-node floors, loss/restart, replay, RPS transport and codec passed");return 0;
}
