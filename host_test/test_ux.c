#include "passport_model.h"
#include <assert.h>
#include <stdio.h>

static void tap(p_model_t *m,p_key_t key,uint64_t t){p_input(m,key,P_PRESS,t,42);p_input(m,key,P_RELEASE,t+1,42);}
static void photo_first_gesture_only_reveals_return(void){
 for(unsigned key=0;key<3;key++){
  p_model_t m;p_init(&m,0,0,384,0);m.page=P_CARD;m.focus=1;m.album_has_photo=true;
  tap(&m,P_BOTTOM,10);assert(m.page==P_ALBUM&&!m.album_controls_visible);
  p_input(&m,(p_key_t)key,P_PRESS,20,0);assert(m.album_controls_visible&&m.page==P_ALBUM);
  p_input(&m,(p_key_t)key,P_LONG,900,0);p_input(&m,(p_key_t)key,P_RELEASE,950,0);
  assert(m.page==P_ALBUM&&m.album_controls_visible);
  tap(&m,P_BOTTOM,1000);assert(m.page==P_CARD&&m.focus==1);
 }
 p_model_t m;p_init(&m,0,0,384,0);m.page=P_ALBUM;m.album_has_photo=true;
 tap(&m,P_TOP,10);assert(m.album_controls_visible);p_tick(&m,5011);assert(!m.album_controls_visible);
 /* If Return disappears during a hold, that release must never leave the photo. */
 p_input(&m,P_BOTTOM,P_PRESS,6000,0);p_tick(&m,11000);p_input(&m,P_BOTTOM,P_RELEASE,11001,0);assert(m.page==P_ALBUM);
 m.album_has_photo=false;tap(&m,P_BOTTOM,11010);assert(m.page==P_CARD);
}
static void themes_apply_and_return_without_about(void){
 p_model_t m;p_init(&m,0,0,384,0);assert(m.theme==P_THEME_CYBER);
 m.page=P_MORE;m.focus=3;tap(&m,P_BOTTOM,10);assert(m.page==P_THEMES&&p_menu_count(&m)==4);
 for(unsigned theme=0;theme<P_THEME_COUNT;theme++){
  m.focus=(uint8_t)theme;m.dirty=false;tap(&m,P_BOTTOM,20+theme*10);
  assert(m.theme==theme&&m.page==P_THEMES&&m.dirty);
 }
 m.focus=3;tap(&m,P_BOTTOM,80);assert(m.page==P_MORE&&m.focus==3);
}
int main(void){photo_first_gesture_only_reveals_return();themes_apply_and_return_without_about();puts("ux: album gestures and theme navigation passed");}
