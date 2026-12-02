/* UI-only input fixture: the device transport/persistence has separate real protocol tests. */
#include "ui_card_fixture.h"
#include "passport_play_art.h"
#include <assert.h>
#include <string.h>
static p_card_info_t state;
static uint32_t counter;
static unsigned leases;
static bool demo_binding;
static uint16_t full_photo[240*320];
void fixture_has_binding(bool available){demo_binding=available;}
bool p_card_binding_url(char *out,size_t cap){
 const char demo[]="https://ai-passport.folotoy.cn/ai-passport/?s=001122aabbcc&k=DEMO%26only%2Ffixture";
 if(!cap)return false;
 out[0]=0;
 if(!demo_binding||cap<sizeof demo)return false;
 memcpy(out,demo,sizeof demo);return true;
}
void fixture_card(p_card_info_t s){state=s;state.revision=++counter;}
unsigned fixture_leases(void){return leases;}
void p_card_snapshot(p_card_info_t *out){*out=state;}
bool p_card_avatar(const char *name,p_card_image_t *out){
 return p_card_builtin_avatar(name,out);
}
bool p_card_photo_acquire(p_card_image_t *out){
 if(!state.has_photo)return false;
 /* Full-canvas synthetic photograph fixture with a distinct pixel everywhere.
    Any overlaid return label or residual frame becomes an exact mismatch. */
 for(unsigned y=0;y<320;y++)for(unsigned x=0;x<240;x++)full_photo[y*240+x]=(uint16_t)(((x/8)<<11)|((y/6)<<5)|((x+y)/20%32));
 *out=(p_card_image_t){(const uint8_t*)full_photo,sizeof full_photo,240,320,480,P_CARD_RGB565,state.photo_generation};
 ++leases;return true;
}
void p_card_photo_release(uint32_t gen){assert(gen&&leases);--leases;}
