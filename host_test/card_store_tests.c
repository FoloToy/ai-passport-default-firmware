#include "passport_card_store.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static uint8_t flash[P_CARD_STORE_BYTES];static int fail_write;static unsigned erases;
static bool erase(void*u,uint32_t off,size_t n){(void)u;assert(off+n<=sizeof flash);memset(flash+off,255,n);erases++;return true;}
static bool write(void*u,uint32_t off,const void*p,size_t n){(void)u;assert(off+n<=sizeof flash);if(fail_write)return false;const uint8_t*d=p;for(size_t i=0;i<n;i++){assert((flash[off+i]&d[i])==d[i]);flash[off+i]=d[i];}return true;}
static void photo(card_store_t*s,uint8_t color){uint8_t jpg[]={255,216,255,217},pixels[128];memset(pixels,color,sizeof pixels);assert(card_store_begin(s,4,false)==CARD_ACK);assert(card_store_append(s,jpg,4)==CARD_ACK);assert(card_store_pixels(s,pixels,128)==CARD_ACK);assert(card_store_commit(s,8,8)==CARD_DONE);}
int main(void){
 memset(flash,255,sizeof flash);card_flash_t f={erase,write,NULL,flash,sizeof flash};card_store_t s,reboot;
 assert(card_store_init(&s,f)&&s.active==-1&&!erases);photo(&s,10);p_card_image_t old;
 assert(card_store_acquire(&s,false,&old)&&old.pixels[0]==10);unsigned first=erases;photo(&s,20);assert(old.pixels[0]==10);
 assert(card_store_begin(&s,4,false)==CARD_BUSY&&erases==first+1);card_store_release(&s,old.generation);
 assert(card_store_begin(&s,4,false)==CARD_ACK);assert(card_store_init(&reboot,f));p_card_image_t current;assert(card_store_acquire(&reboot,false,&current)&&current.pixels[0]==20);
 card_store_abort(&s);photo(&s,30);flash[(size_t)s.active*P_CARD_BANK_BYTES+CARD_FRAME_OFFSET]^=1;
 assert(card_store_init(&reboot,f)&&card_store_acquire(&reboot,false,&current)&&current.pixels[0]==20);
 assert(card_store_init(&s,f));assert(card_store_begin(&s,4,false)==CARD_ACK);uint8_t a[]={255,216,255,217},pixels[128]={0};assert(card_store_append(&s,a,4)==0);assert(card_store_pixels(&s,pixels,128)==0);fail_write=1;assert(card_store_commit(&s,8,8)==CARD_STORAGE);fail_write=0;
 assert(card_store_init(&reboot,f)&&card_store_acquire(&reboot,false,&current)&&current.pixels[0]==20);
 puts("card atomic banks/powercut/CRC/pinned image/commit failure PASS");return 0;
}
