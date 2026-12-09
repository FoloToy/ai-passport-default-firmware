#include "passport_card_protocol.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static void put_le32(uint8_t *p,uint32_t v){for(unsigned i=0;i<4;i++)p[i]=(uint8_t)(v>>(i*8));}
/* Re-key only the synthetic IDF fixture and recalculate both real NVS CRCs. */
static void update_synthetic_key(uint8_t *page,const char *value){
 for(unsigned off=64;off+96<=4096;off+=32){
  uint8_t *e=page+off;
  if(e[1]!=0x21||e[2]<3||memcmp(e+8,"DeviceSecret",13))continue;
  size_t n=strlen(value)+1;assert(n<=(size_t)(e[2]-1)*32);
  memcpy(e+32,value,n);e[24]=(uint8_t)n;e[25]=(uint8_t)(n>>8);
  put_le32(e+28,card_crc32_seed(UINT32_MAX,e+32,n));
  put_le32(e+4,card_crc32_seed(card_crc32_seed(UINT32_MAX,e,4),e+8,24));return;
 }
 assert(0);
}
int main(int argc,char**argv){assert(argc==2);FILE*f=fopen(argv[1],"rb");assert(f);uint8_t raw[0x4000],before[0x4000],blob[72],mac[]={1,2,3,4,5,6};assert(fread(raw,1,sizeof raw,f)==sizeof raw);fclose(f);memcpy(before,raw,sizeof raw);
 char link[P_CARD_LINK_CAP];
 assert(card_identity_and_link(raw,sizeof raw,mac,blob,link,sizeof link)&&blob[0]==1&&blob[1]==1&&!memcmp(blob+2,"001122aabbcc",12));
 assert(!strcmp(link,"https://ai-passport.folotoy.com/ai-passport/?s=001122aabbcc&k=0123456789abcdefghijklmnopqrstuv"));
 assert(card_identity_and_link(raw,sizeof raw,mac,blob,link,24)&&!link[0]);
 assert(!memcmp(blob+26,"0123456789abcdefghijklmnopqrstuv",32)&&!memcmp(blob+58,"v1.0",4));assert(!memcmp(before,raw,sizeof raw));
 update_synthetic_key(raw,"fixture0123456789abcdefghijklmnopqrstuv&/+中 ?");
 assert(card_identity_and_link(raw,sizeof raw,mac,blob,link,sizeof link));
 assert(!strcmp(link,"https://ai-passport.folotoy.com/ai-passport/?s=001122aabbcc&k=fixture0123456789abcdefghijklmnopqrstuv%26%2F%2B%E4%B8%AD%20%3F"));
 raw[28]^=1;assert(!card_identity_and_link(raw,sizeof raw,mac,blob,link,sizeof link)&&!link[0]&&!memcmp(blob+2,"010203040506",12));for(unsigned i=26;i<58;i++)assert(!blob[i]);
 puts("card identity raw NVS CRC/read-only/fallback/72-byte layout PASS");return 0;}
