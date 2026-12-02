#include "passport_model.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static void u32(uint8_t *p,uint32_t v){for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(v>>(8*i));}
static void crc(uint8_t *p,size_t n){u32(p+n-4,p_crc32(p,n-4));}
static size_t old_record(uint8_t *b,unsigned volume,unsigned version){
 unsigned header=version==1?40:version==2?44:52;size_t n=header+2052;
 memset(b,0,P_SAVE_CAP);memcpy(b,"PFO1",4);b[4]=(uint8_t)version;b[6]=(uint8_t)header;u32(b+8,(uint32_t)n);u32(b+12,77);
 b[20]=(uint8_t)volume;b[21]=1;b[22]=1;u32(b+28,1500000);u32(b+32,12);
 if(version>=3){b[44]=25;b[46]=5;u32(b+48,1500000);}crc(b,n);return n;
}
int main(void){
 p_model_t m;uint8_t b[P_SAVE_CAP];uint32_t sequence=0;p_init(&m,0,0,4,0);
 assert(m.volume_index==5); /* catches old quiet50% default before new helper is used */
 assert(p_volume_percent(&m)==95&&!m.volume_user_set);
 const unsigned expected[]={0,25,95,75,100};
 for(unsigned version=1;version<=3;version++)for(unsigned v=0;v<5;v++){
  size_t n=old_record(b,v,version);assert(p_save_decode(&m,b,n,0,&sequence));
  assert(sequence==77&&m.completed==12&&p_volume_percent(&m)==expected[v]);
  assert(m.volume_user_set==(v!=2)&&m.dirty);
  n=p_save_encode(&m,sequence+1,0,b,sizeof b);assert(n==2104&&b[4]==6);
  assert(p_save_decode(&m,b,n,0,NULL));assert(!m.dirty&&p_volume_percent(&m)==expected[v]);
 }
 p_init(&m,0,0,4,0);m.page=P_SETTINGS;m.focus=0;
 const unsigned cycle[]={100,0,25,50,75,95};
 for(unsigned i=0;i<6;i++){
  p_input(&m,P_BOTTOM,P_PRESS,i*2,0);p_input(&m,P_BOTTOM,P_RELEASE,i*2+1,0);
  assert(p_volume_percent(&m)==cycle[i]&&m.volume_user_set);
  size_t n=p_save_encode(&m,1,0,b,sizeof b);assert(n==2104&&b[4]==6&&b[23]==1);
  p_model_t restored;p_init(&restored,0,0,4,0);assert(p_save_decode(&restored,b,n,0,NULL));
  assert(p_volume_percent(&restored)==cycle[i]&&restored.volume_user_set);
 }
 puts("volume:95 default, legacy migration, explicit mute/50/95 persistence, ordered6-step controls passed");
}
