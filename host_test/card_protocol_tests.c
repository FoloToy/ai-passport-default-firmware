#include "passport_card_protocol.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
int main(void) {
 card_frame_t frame={0};uint8_t type=0;const uint8_t *p=NULL;uint16_t n=0;
 const uint8_t bytes[]={1,2,5,0,0,42,0,0,0};
 for(size_t i=0;i<sizeof bytes;i++)assert(card_frame_push(&frame,bytes+i,1,123+(uint32_t)i,&type,&p,&n)==(i==8?1:0));
 assert(type==2&&n==5&&p[1]==42);
 card_profile_t profile={0};const char *json="{\"name\":\"old\",\"nickname\":\"Alice\",\"title\":\"Engineer\",\"intro\":\"Offline\",\"img_mode\":\"avatar\"}";
 assert(card_config(&profile,(const uint8_t*)json,strlen(json))==CARD_DONE);
 assert(!strcmp(profile.name,"Alice")&&!strcmp(profile.title,"Engineer")&&!strcmp(profile.intro,"Offline")&&profile.img_mode==0);
 card_profile_t before=profile;json="{\"name\":\"bad\",\"avatar_name\":\"outside\"}";
 assert(card_config(&profile,(const uint8_t*)json,strlen(json))==CARD_AVATAR&&!memcmp(&profile,&before,sizeof profile));
 assert(card_config(&profile,(const uint8_t*)"{",1)==CARD_PARSE);
 assert(card_config(&profile,(const uint8_t*)"{}",2)==CARD_NO_FIELDS);
 const uint8_t jpeg[]={255,216,255,192,0,11,8,0,16,0,8,1,1,17,0,255,218,0,2,255,217};uint16_t w=0,h=0;
 assert(card_jpeg_probe(jpeg,sizeof jpeg,&w,&h)==CARD_DONE&&w==8&&h==16);
 uint8_t bad[sizeof jpeg];memcpy(bad,jpeg,sizeof bad);bad[3]=194;assert(card_jpeg_probe(bad,sizeof bad,&w,&h)==CARD_FORMAT);
 assert(card_jpeg_probe(jpeg,sizeof jpeg-2,&w,&h)==CARD_INCOMPLETE);
 puts("card wire/config/baseline JPEG PASS");return 0;
}
