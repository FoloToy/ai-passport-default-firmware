/* Transparent host transport/flash/display boundary around production C.
 * No protocol, image decoding or bank commit algorithm is reimplemented here. */
#define _POSIX_C_SOURCE 200809L
#include "passport_card_receiver.h"
#include "passport_card_images.h"
#include "cJSON.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <setjmp.h>

static uint8_t flash_bytes[P_CARD_STORE_BYTES];
static card_store_t store;static card_rx_t receiver;static card_profile_t saved;
static p_card_image_t pinned;static unsigned png_decodes,jpeg_decodes;
static uint8_t notices[1024][2];static unsigned notice_count;
static bool fail_restore,crash_restore,power_cut,defer_decode,have_deferred,deferred_avatar;
static uint32_t deferred_session;static jmp_buf power_jump;
static bool erase_flash(void*user,uint32_t offset,size_t n){(void)user;assert(offset+n<=sizeof flash_bytes);memset(flash_bytes+offset,255,n);return true;}
static bool write_flash(void*user,uint32_t offset,const void*data,size_t n){
 (void)user;assert(offset+n<=sizeof flash_bytes);const uint8_t*input=data;
 bool restoring=store.avatar&&store.frame_written==CARD_AVATAR_BYTES&&
   offset%P_CARD_BANK_BYTES>=CARD_JPEG_OFFSET&&offset%P_CARD_BANK_BYTES<CARD_FRAME_OFFSET;
 if(restoring&&fail_restore){fail_restore=false;return false;}
 if(restoring&&crash_restore){
  crash_restore=false;for(size_t i=0;i<n/2;i++){assert((flash_bytes[offset+i]&input[i])==input[i]);flash_bytes[offset+i]&=input[i];}
  longjmp(power_jump,1); /* Abrupt loss after partial NOR write, no receiver cleanup. */
 }
 for(size_t i=0;i<n;i++){assert((flash_bytes[offset+i]&input[i])==input[i]);flash_bytes[offset+i]&=input[i];}return true;
}
static bool save_profile(void*user,const card_profile_t*p){(void)user;saved=*p;return true;}
static bool save_score(void*user,const char*s,size_t n){(void)user;(void)s;(void)n;return true;}
static void notify(void*user,uint8_t type,uint8_t status){(void)user;assert(notice_count<1024);notices[notice_count][0]=type;notices[notice_count++][1]=status;}
static void changed(void*user){(void)user;}
static void perform_decode(bool avatar,uint32_t session){
 assert(session==receiver.job_session);
 const uint8_t *input=card_store_input(&store);if(input&&input[0]==137)png_decodes++;else jpeg_decodes++;
 uint16_t width=0,height=0;int status=card_decode_image(&store,avatar,&width,&height);
 card_rx_image_done(&receiver,status,width,height);
}
static void decode(void*user,bool avatar,uint32_t session){
 (void)user;if(defer_decode){have_deferred=true;deferred_avatar=avatar;deferred_session=session;return;}
 perform_decode(avatar,session);
}
static void init_state(void){
 card_flash_t flash={erase_flash,write_flash,NULL,flash_bytes,sizeof flash_bytes};
 assert(card_store_init(&store,flash));
 card_rx_ops_t ops={save_profile,notify,decode,changed,NULL,NULL,save_score};card_rx_init(&receiver,&store,&saved,ops);
}
static void number(cJSON*object,const char*key,double value){assert(cJSON_AddNumberToObject(object,key,value));}
static cJSON *image_state(bool avatar){
 cJSON *value=cJSON_CreateObject();p_card_image_t image;
 bool present=card_store_acquire(&store,avatar,&image);cJSON_AddBoolToObject(value,"present",present);
 if(present){
  number(value,"width",image.width);number(value,"height",image.height);number(value,"generation",image.generation);
  number(value,"crc32",card_crc32(image.pixels,image.bytes));
  uint16_t pixel=(uint16_t)(image.pixels[0]|(uint16_t)image.pixels[1]<<8);
  number(value,"pixel0_red",(pixel>>11)&31);number(value,"pixel0_blue",pixel&31);
  card_store_release(&store,image.generation);
 }return value;
}
static void respond(const char*hex){
 cJSON *out=cJSON_CreateObject(),*list=cJSON_CreateArray();
 for(unsigned i=0;i<notice_count;i++){cJSON *item=cJSON_CreateArray();cJSON_AddItemToArray(item,cJSON_CreateNumber(notices[i][0]));cJSON_AddItemToArray(item,cJSON_CreateNumber(notices[i][1]));cJSON_AddItemToArray(list,item);}
 cJSON_AddItemToObject(out,"notifications",list);
 cJSON_AddStringToObject(out,"name",receiver.profile.name);cJSON_AddStringToObject(out,"title",receiver.profile.title);
 cJSON_AddStringToObject(out,"intro",receiver.profile.intro);cJSON_AddStringToObject(out,"avatar_name",receiver.profile.avatar);
 p_card_image_t builtin;cJSON *resource=cJSON_CreateObject();
 bool found=p_card_builtin_avatar(receiver.profile.avatar,&builtin);cJSON_AddBoolToObject(resource,"present",found);
 if(found){number(resource,"width",builtin.width);number(resource,"height",builtin.height);number(resource,"crc32",card_crc32(builtin.pixels,builtin.bytes));}
 cJSON_AddItemToObject(out,"builtin_avatar",resource);
 cJSON_AddBoolToObject(out,"power_cut",power_cut);
 number(out,"image_mode",receiver.profile.img_mode);number(out,"pending_generation",receiver.pending_photo);
 cJSON_AddBoolToObject(out,"deferred_decode",have_deferred);
 cJSON_AddBoolToObject(out,"decoding",receiver.decoding);
 number(out,"png_decodes",png_decodes);number(out,"jpeg_decodes",jpeg_decodes);
 cJSON_AddItemToObject(out,"photo",image_state(false));cJSON_AddItemToObject(out,"avatar",image_state(true));
 number(out,"pinned_generation",pinned.generation);
 if(pinned.generation)number(out,"pinned_crc32",card_crc32(pinned.pixels,pinned.bytes));
 if(hex)cJSON_AddStringToObject(out,"hex",hex);
 char *json=cJSON_PrintUnformatted(out);assert(json);puts(json);fflush(stdout);free(json);cJSON_Delete(out);notice_count=0;power_cut=false;
}
static int digit(char c){if(c>='0'&&c<='9')return c-'0';if(c>='a'&&c<='f')return c-'a'+10;return -1;}
static uint32_t now_ms(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (uint32_t)((uint64_t)t.tv_sec*1000+(unsigned)t.tv_nsec/1000000);}
int main(void){
 memset(flash_bytes,255,sizeof flash_bytes);strcpy(saved.avatar,"avatar-01");init_state();
 char *line=NULL;size_t capacity=0;
 while(getline(&line,&capacity,stdin)>0){
  line[strcspn(line,"\r\n")]=0;
  if(!strncmp(line,"W ",2)){
   size_t n=strlen(line+2);assert(!(n&1)&&n<=520);uint8_t data[260];
   for(size_t i=0;i<n/2;i++){int hi=digit(line[2+i*2]),lo=digit(line[3+i*2]);assert(hi>=0&&lo>=0);data[i]=(uint8_t)(hi*16+lo);}
   power_cut=false;
   if(!setjmp(power_jump))card_rx_feed(&receiver,data,n/2,now_ms());
   else {notice_count=0;power_cut=true;init_state();}
  }else if(!strcmp(line,"CONNECT"))card_rx_connect(&receiver);
  else if(!strcmp(line,"DISCONNECT"))card_rx_disconnect(&receiver);
  else if(!strncmp(line,"PRESENT ",8))card_rx_presented(&receiver,(uint32_t)strtoul(line+8,NULL,10));
  else if(!strcmp(line,"PIN")){assert(!pinned.generation);assert(card_store_acquire(&store,false,&pinned));}
  else if(!strncmp(line,"RELEASE ",8)){uint32_t gen=(uint32_t)strtoul(line+8,NULL,10);assert(gen==pinned.generation);card_store_release(&store,gen);memset(&pinned,0,sizeof pinned);}
  else if(!strcmp(line,"DEFER_DECODE"))defer_decode=true;
  else if(!strcmp(line,"RUN_DECODE")){assert(have_deferred);have_deferred=false;defer_decode=false;perform_decode(deferred_avatar,deferred_session);}
  else if(!strcmp(line,"STORE_OFFLINE")){memset(&store,0,sizeof store);store.active=store.staging=-1;card_rx_ops_t ops={save_profile,notify,decode,changed,NULL,NULL,save_score};card_rx_init(&receiver,&store,&saved,ops);card_rx_connect(&receiver);}
  else if(!strcmp(line,"STORE_ONLINE")){init_state();card_rx_connect(&receiver);}
  else if(!strcmp(line,"FAIL_RESTORE"))fail_restore=true;
  else if(!strcmp(line,"CRASH_RESTORE"))crash_restore=true;
  else if(!strcmp(line,"REBOOT")){assert(!pinned.generation);card_rx_disconnect(&receiver);init_state();}
  else if(!strcmp(line,"AVATAR_HEX")){
   p_card_image_t avatar;assert(card_store_acquire(&store,true,&avatar));char *hex=malloc(avatar.bytes*2+1);assert(hex);
   for(size_t i=0;i<avatar.bytes;i++)sprintf(hex+i*2,"%02x",avatar.pixels[i]);
   card_store_release(&store,avatar.generation);respond(hex);free(hex);continue;
  }else if(!strcmp(line,"EXIT")){respond(NULL);free(line);return 0;}
  else assert(!strcmp(line,"STATE")||!strcmp(line,"PIN_STATE"));
  card_rx_tick(&receiver,now_ms());respond(NULL);
 }
 free(line);return 0;
}
