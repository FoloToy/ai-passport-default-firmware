#include "passport_ui.h"
#include "passport_content.h"
#include "passport_play_art.h"
#include "passport_art.h"
#include "ui_card_fixture.h"
#include "lvgl.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static unsigned char pixels[240*320*3],incremental[240*320*3];
static unsigned no_trail_checks;
static size_t lowest_ui_free=SIZE_MAX;static uint16_t buffer[240*20];
static bool has_text(lv_obj_t *o,const char *v){
 if(lv_obj_check_type(o,&lv_label_class)&&!strcmp(lv_label_get_text(o),v))return true;
 for(uint32_t i=0;i<lv_obj_get_child_count(o);i++)if(has_text(lv_obj_get_child(o,(int)i),v))return true;
 return false;
}
__attribute__((unused)) static bool has_image(lv_obj_t *o,const lv_image_dsc_t *src){
 if(lv_obj_check_type(o,&lv_image_class)&&lv_image_get_src(o)==src)return true;
 for(uint32_t i=0;i<lv_obj_get_child_count(o);i++)if(has_image(lv_obj_get_child(o,(int)i),src))return true;
 return false;
}
static bool has_corner_return(lv_obj_t *scene) {
 for(uint32_t i=0;i<lv_obj_get_child_count(scene);i++){
  lv_obj_t *o=lv_obj_get_child(scene,(int)i);
  if(lv_obj_check_type(o,&lv_label_class)&&!strcmp(lv_label_get_text(o),"返回")){
   lv_area_t a;lv_obj_get_coords(o,&a);return a.x1<24&&a.x2<85&&a.y2<68;
  }
 }
 return false;
}
static void fortune_jar_bounds(lv_obj_t *scene) {
 bool found=false;
 for(uint32_t i=0;i<lv_obj_get_child_count(scene);i++){
  lv_obj_t *o=lv_obj_get_child(scene,(int)i);
  if(!lv_obj_check_type(o,&lv_image_class)||lv_obj_get_width(o)!=100)continue;
  lv_area_t a;lv_obj_get_coords(o,&a);
  assert(a.x1>=17&&a.x2<=222&&a.y1>=75&&a.y2<258);
  assert(lv_obj_get_height(o)==145);found=true;
 }
 assert(found&&"Simple themes need the illustrated fortune jar, not a flat placeholder");
}
static const unsigned char *pixel_at(int x,int y){return pixels+3*(240*y+x);}
static void flush(lv_display_t *d,const lv_area_t *a,uint8_t *p){
 /* Widget screens rotate the logical display (hardware swap_xy on the device). */
 int w=lv_display_get_horizontal_resolution(d),h=lv_display_get_vertical_resolution(d);
 for(int y=a->y1;y<=a->y2;y++)for(int x=a->x1;x<=a->x2;x++){
  unsigned v=(unsigned)p[0]|(unsigned)p[1]<<8;p+=2;assert(x>=0&&x<w&&y>=0&&y<h);
  unsigned i=(unsigned)(y*w+x)*3;pixels[i]=(v>>11)*255/31;pixels[i+1]=((v>>5)&63)*255/63;pixels[i+2]=(v&31)*255/31;
 } lv_display_flush_ready(d);
}
static void draw(lv_display_t *d,p_model_t *m,uint64_t now,bool force){
 p_ui_render(m,86,false,now,force);lv_refr_now(d);assert(p_ui_audit());assert(lv_mem_test()==LV_RESULT_OK);
 lv_mem_monitor_t usage;lv_mem_monitor(&usage);if(usage.free_size<lowest_ui_free)lowest_ui_free=usage.free_size;assert(usage.free_size>8000);
}
static void no_trail(lv_display_t *d,lv_obj_t *scene){
 memcpy(incremental,pixels,sizeof pixels);lv_obj_invalidate(scene);lv_refr_now(d);
 if(memcmp(incremental,pixels,sizeof pixels)){
  for(unsigned i=0;i<sizeof pixels;i++)if(incremental[i]!=pixels[i]){fprintf(stderr,"Stale pixel at %u,%u channel%u: %u != %u\n",i/3%240,i/3/240,i%3,incremental[i],pixels[i]);break;}
  assert(!"Incremental render differs from full redraw");
 }
 no_trail_checks++;
}
static void full_photo_pixels(void){
 p_card_image_t im;assert(p_card_photo_acquire(&im)&&im.width==240&&im.height==320);
 const uint16_t *src=(const uint16_t*)im.pixels;
 for(unsigned i=0;i<240*320;i++){
  unsigned v=src[i];assert(pixels[3*i]==(v>>11)*255/31&&pixels[3*i+1]==((v>>5)&63)*255/63&&pixels[3*i+2]==(v&31)*255/31);
 }
 p_card_photo_release(im.generation);
}
static void save_pixels(const char *dir,const char *name){
 char path[1024];snprintf(path,sizeof path,"%s/%s.ppm",dir,name);
 lv_display_t *d=lv_display_get_default();
 FILE *f=fopen(path,"wb");assert(f);
 fprintf(f,"P6\n%ld %ld\n255\n",(long)lv_display_get_horizontal_resolution(d),(long)lv_display_get_vertical_resolution(d));
 assert(fwrite(pixels,1,sizeof pixels,f)==sizeof pixels);fclose(f);
}
static void shot(lv_display_t *d,const char *dir,const char *name,p_model_t *m,uint64_t now){
 draw(d,m,now,true);save_pixels(dir,name);
}
static lv_obj_t *boot_wordmark(lv_obj_t *o){
 if(lv_obj_check_type(o,&lv_image_class)&&lv_obj_get_width(o)==144&&lv_obj_get_height(o)==31)return o;
 for(uint32_t i=0;i<lv_obj_get_child_count(o);i++){lv_obj_t *found=boot_wordmark(lv_obj_get_child(o,(int)i));if(found)return found;}
 return NULL;
}
static void plain_boot_pixels(unsigned age){
 int top=-31+(int)(175*(age<2600?age:2600)/2600);
 for(int y=0;y<320;y++)for(int x=0;x<240;x++)if(x<48||x>=192||y<top||y>=top+31){
  const unsigned char *p=pixel_at(x,y);assert(p[0]==0&&p[1]==0&&p[2]==0);
 }
}
static void fresh(p_model_t *m){p_init(m,0,0,(uint16_t)p_answer_count,0);}
static void fresh_zh(p_model_t *m){fresh(m);m->lang=P_LANG_ZH;}
#define CAP(name,at) shot(d,argv[1],name,&m,at)
int main(int argc,char **argv){
 assert(argc==2||argc==3);lv_init();lv_display_t *d=lv_display_create(240,320);assert(d);
 lv_display_set_color_format(d,LV_COLOR_FORMAT_RGB565);lv_display_set_buffers(d,buffer,NULL,sizeof buffer,LV_DISPLAY_RENDER_MODE_PARTIAL);
 lv_display_set_flush_cb(d,flush);p_ui_init();bool boot_only=argc==3&&!strcmp(argv[2],"--boot-only");if(!boot_only)assert(p_ui_content_glyphs());
 FILE *alphabet=fopen(PASSPORT_ACCEPTED_ALPHABET,"rb");assert(alphabet);
 static char alphabet_text[32000];size_t alphabet_len=fread(alphabet_text,1,sizeof(alphabet_text)-1,alphabet);assert(feof(alphabet)&&alphabet_len>18000);fclose(alphabet);
 if(!boot_only)assert(p_ui_profile_glyphs(alphabet_text));p_model_t m;fresh(&m);
 if(argc==3&&!strcmp(argv[2],"--first-run")){
  const char *notice="体感传感器未响应";
  for(unsigned theme=0;theme<P_THEME_COUNT;theme++){
   char name[80];m.theme=(p_theme_t)theme;m.lang=P_LANG_EN;m.page=P_WELCOME;m.focus=0;
   snprintf(name,sizeof name,"theme-%u-first-welcome",theme);CAP(name,0);
   lv_obj_t *scene=lv_obj_get_child(lv_screen_active(),0);
   assert(has_text(scene,"Welcome")&&has_text(scene,"Start")&&has_text(scene,"Press bottom key"));
   m.lang=P_LANG_ZH;
   CAP("theme-zh-welcome",0);
   assert(has_text(scene,"欢迎体验")&&has_text(scene,"开始游戏"));
   m.page=P_MAZE;m.sensor=P_SENSOR_READY;p_maze_start_level(&m.maze,0,0);
   snprintf(name,sizeof name,"theme-%u-maze-play",theme);CAP(name,100);
   m.maze.calibrating=false;m.maze.zero_valid=true;
   snprintf(name,sizeof name,"theme-%u-maze-live",theme);CAP(name,200);
   m.page=P_IMU_CAL;m.sensor=P_SENSOR_READY;p_imu_flat_cal_reset(&m.imu_flat_cal,false);m.imu_cal_onboarding=true;m.focus=0;
   snprintf(name,sizeof name,"theme-%u-cal-onboard",theme);CAP(name,100);
   m.imu_cal_onboarding=false;
   snprintf(name,sizeof name,"theme-%u-cal-wait",theme);CAP(name,100);
   m.imu_flat_cal.moved_warning=true;snprintf(name,sizeof name,"theme-%u-cal-moved",theme);CAP(name,100);
   m.imu_flat_cal.moved_warning=false;m.imu_flat_cal.not_flat_warning=true;snprintf(name,sizeof name,"theme-%u-cal-notflat",theme);CAP(name,100);
   m.imu_flat_cal.not_flat_warning=false;m.imu_flat_cal.phase=P_CAL_SETTLING;
   snprintf(name,sizeof name,"theme-%u-cal-settling",theme);CAP(name,100);
   m.imu_flat_cal.phase=P_CAL_SAMPLING;m.imu_flat_cal.progress_pct=55;
   snprintf(name,sizeof name,"theme-%u-cal-sampling",theme);CAP(name,100);
   m.imu_flat_cal.phase=P_CAL_DONE;m.imu_flat_cal.progress_pct=100;m.imu_cal.valid=true;m.focus=0;
   snprintf(name,sizeof name,"theme-%u-cal-done",theme);CAP(name,100);
   m.imu_flat_cal.phase=P_CAL_IDLE;m.focus=1;snprintf(name,sizeof name,"theme-%u-cal-reset",theme);CAP(name,100);
   m.imu_cal.valid=false;
   m.page=P_MAZE;m.sensor=P_SENSOR_READY;p_maze_start_level(&m.maze,0,0);m.maze.calibrating=false;m.maze.zero_valid=true;
   m.maze.paused=true;m.focus=0;snprintf(name,sizeof name,"theme-%u-maze-pause",theme);CAP(name,100);
   m.maze.paused=false;m.maze.cleared=true;m.maze.new_best=true;m.maze.onboarding=true;m.focus=1;
   snprintf(name,sizeof name,"theme-%u-maze-clear-onboard",theme);CAP(name,100);
   assert(has_text(scene,"下一关")&&has_text(scene,"AI PASSPORT 新手教程")&&!has_text(scene,"返回首页"));
   m.maze.onboarding=false;m.focus=0;
   snprintf(name,sizeof name,"theme-%u-maze-clear",theme);CAP(name,100);
   assert(has_text(scene,"下一关")&&has_text(scene,"返回首页")&&!has_text(scene,"AI PASSPORT 新手教程"));
   p_maze_reset_all(&m.maze);m.page=P_HOME;m.focus=3;
   snprintf(name,sizeof name,"theme-%u-home-maze",theme);CAP(name,0);
   assert(has_text(scene,"重力迷宫")&&!has_text(scene,"新手教程"));
   m.lang=P_LANG_EN;
   CAP("theme-en-home-maze",0);
   assert(has_text(scene,"Game")&&!has_text(scene,"Quickstart"));
   m.lang=P_LANG_ZH;
   m.page=P_FORTUNE;m.focus=0;
   m.fortune.tutorial=false;m.fortune.revealed=false;m.fortune.progress_ms=0;m.sensor=P_SENSOR_READY;
   snprintf(name,sizeof name,"theme-%u-first-fortune",theme);CAP(name,0);
   scene=lv_obj_get_child(lv_screen_active(),0);
   assert(has_corner_return(scene)&&has_text(scene,"摇一摇抽签"));
   p_model_shake(&m,950,0,1000);
   snprintf(name,sizeof name,"theme-%u-first-shaking",theme);CAP(name,1000);
   memcpy(incremental,pixels,sizeof pixels);
   p_tick(&m,1800);draw(d,&m,1800,false);
   assert(m.fortune.progress_ms==950 && !memcmp(incremental,pixels,sizeof pixels));
   m.sensor=P_SENSOR_MISSING;
   snprintf(name,sizeof name,"theme-%u-sensor-silent-fortune",theme);CAP(name,0);
   assert(has_corner_return(scene)&&has_text(scene,notice)&&has_text(scene,"稍候重试，或重启设备"));
   m.standard_hw=true;snprintf(name,sizeof name,"theme-%u-standard-fortune",theme);CAP(name,0);
   assert(has_text(scene,"THE BOOK OF ANSWERS")&&has_text(scene,"按住上键提问")&&!has_text(scene,notice));
   m.standard_hw=false;
  }
  lv_deinit();puts("First launch and daily entry validated in three themes.");return 0;
 }
 if(argc==3&&!strcmp(argv[2],"--en-screens")){
  m.lang=P_LANG_EN;m.theme=P_THEME_CYBER;m.standard_hw=false;
  m.page=P_HOME;m.focus=0;CAP("en-home",0);CAP("en-theme-cyber",0);
  m.theme=P_THEME_GREEN;CAP("en-theme-green",0);
  m.theme=P_THEME_PINK;CAP("en-theme-pink",0);
  m.theme=P_THEME_CYBER;
  m.page=P_FORTUNE;m.sensor=P_SENSOR_READY;m.fortune.tutorial=false;m.fortune.revealed=false;m.fortune.drawn=false;CAP("en-fortune",0);
  m.fortune.revealed=true;m.fortune.index=0;CAP("en-fortune-result",0);
  m.fortune.tutorial=true;m.fortune.revealed=false;CAP("en-fortune-onboard",0);
  m.fortune.revealed=true;m.focus=0;CAP("en-fortune-onboard-result",0);
  m.fortune.tutorial=false;m.fortune.revealed=false;m.focus=0;
  m.page=P_CARD;CAP("en-card",0);
  m.page=P_TIMER;CAP("en-timer",0);
  m.page=P_TUTORIAL;CAP("en-tutorial",0);
  m.page=P_MAZE;m.sensor=P_SENSOR_READY;p_maze_start_level(&m.maze,0,0);
  m.maze.cleared=true;m.maze.new_best=true;m.maze.onboarding=true;m.focus=1;CAP("en-maze-clear-onboard",100);
  {lv_obj_t *s=lv_obj_get_child(lv_screen_active(),0);assert(has_text(s,"Next Level")&&has_text(s,"View Guide")&&!has_text(s,"Home"));}
  m.maze.onboarding=false;m.focus=0;CAP("en-maze-clear",100);
  {lv_obj_t *s=lv_obj_get_child(lv_screen_active(),0);assert(has_text(s,"Next Level")&&has_text(s,"Home")&&!has_text(s,"View Guide"));}
  p_maze_reset_all(&m.maze);
  m.page=P_PAD_PLAY;m.sensor=P_SENSOR_READY;strcpy(m.pad.name,"Passport-1234");m.pad.advertising=true;CAP("en-pad",0);
  m.page=P_MORE;m.focus=0;CAP("en-more",0);
  m.page=P_INSTALLER;m.installer_confirmed=false;CAP("en-installer-qr",0);
  m.standard_hw=true;m.sensor=P_SENSOR_MISSING;
  m.page=P_HOME;m.focus=4;CAP("en-std-home",0);
  m.theme=P_THEME_GREEN;CAP("en-std-home-green",0);
  m.theme=P_THEME_PINK;CAP("en-std-home-pink",0);
  m.theme=P_THEME_CYBER;
  m.page=P_PAD_PLAY;m.game.running=false;m.focus=0;CAP("en-std-dodge-ready",0);
  m.page=P_FORTUNE;m.ab.state=P_AB_IDLE;CAP("en-std-ab-idle",0);
  m.ab.state=P_AB_LISTENING;m.ab.level=650;CAP("en-std-ab-listen",200);
  m.ab.state=P_AB_TOO_SHORT;CAP("en-std-ab-short",0);
  m.ab.state=P_AB_ANSWER;m.ab.answer_index=0;CAP("en-std-ab-answer",0);
  for(unsigned i=0;i<p_answer_count;i++){m.ab.answer_index=(uint16_t)i;draw(d,&m,0,true);}
  lv_deinit();return 0;
 }
 if(argc==3&&!strcmp(argv[2],"answers-only")){
  m.lang=P_LANG_ZH;
  m.page=P_FORTUNE;m.sensor=P_SENSOR_READY;CAP("02-fortune",0);
  lv_obj_t *answer_scene=lv_obj_get_child(lv_screen_active(),0);assert(has_corner_return(answer_scene));
  assert(has_text(answer_scene,"先想好你的问题"));m.fortune.revealed=true;CAP("03-fortune-result",0);
  unsigned longest=0;
  for(unsigned i=0;i<p_answer_count;i++){
   m.fortune.index=i;draw(d,&m,0,true);
   if(strlen(p_answers[i])>strlen(p_answers[longest]))longest=i;
  }
  m.fortune.index=(uint16_t)longest;CAP("03d-answer-longest",0);
  lv_mem_monitor_t mem;lv_mem_monitor(&mem);assert(mem.free_size>10000);
  printf("Answer-only native240x320: %u fortune slips, all glyphs/bounds, only header return. Free=%lu/49152.\n",p_answer_count,(unsigned long)mem.free_size);
  lv_deinit();return 0;
 }
 p_boot_begin(&m);CAP("00-boot-start",0);plain_boot_pixels(0);
 lv_obj_t *mark=boot_wordmark(lv_screen_active());assert(mark);lv_area_t mark_area;lv_obj_get_coords(mark,&mark_area);
 assert(mark_area.x1==48&&mark_area.y1==-31); /* complete upstream travel, not28px drift */
 p_boot_visible(&m,0);
 lv_obj_t *scene=lv_obj_get_child(lv_screen_active(),0);lv_obj_t *first=lv_obj_get_child(scene,0);
 for(unsigned i=1;i<=100;i++){
  draw(d,&m,i*33,false);assert(lv_obj_get_child(scene,0)==first);
  if(boot_only){char frame[40];snprintf(frame,sizeof frame,"boot-frame-%03u",i);save_pixels(argv[1],frame);}
 }
 const unsigned boot_at[]={650,1300,1950,2600,3150};
 for(unsigned i=0;i<5;i++){
  char name[64];snprintf(name,sizeof name,"00-boot-%04u",boot_at[i]);CAP(name,boot_at[i]);plain_boot_pixels(boot_at[i]);
  mark=boot_wordmark(lv_screen_active());assert(mark);lv_obj_get_coords(mark,&mark_area);
  assert(mark_area.x1==48&&mark_area.y1==-31+(int)(175*(boot_at[i]<2600?boot_at[i]:2600)/2600));
 }
 CAP("00-boot",2700);if(boot_only){lv_mem_monitor_t boot_mem;lv_mem_monitor(&boot_mem);printf("Boot100stableframes+6positions;LVGL max_used=%lu free=%lu\n",(unsigned long)boot_mem.max_used,(unsigned long)boot_mem.free_size);
 fresh(&m);m.lang=P_LANG_ZH;m.page=P_SETTINGS;CAP("17-settings-95",0);assert(has_text(scene,"音量  95%"));
 lv_deinit();return 0;}fresh(&m);
 /* Audit all 17 pages in English first */
 const p_page_t en_pages[]={P_HOME,P_FORTUNE,P_CARD,P_ALBUM,P_TIMER,P_TIMER_SETTINGS,P_TIMER_FOCUS,P_TIMER_BREAK,P_TIMER_RESET,P_ALARM,P_CONTROLLER,P_MAZE,P_IMU_CAL,P_MORE,P_TUTORIAL,P_SETTINGS,P_THEMES,P_INSTALLER};
 for(unsigned i=0;i<sizeof en_pages/sizeof *en_pages;i++){m.page=en_pages[i];m.focus=0;m.sensor=P_SENSOR_READY;m.timer_draft_focus_minutes=25;m.timer_draft_break_minutes=5;draw(d,&m,0,true);}
 m.lang=P_LANG_ZH;
 const p_page_t pages[]={P_HOME,P_FORTUNE,P_CARD,P_ALBUM,P_TIMER,P_TIMER_SETTINGS,P_TIMER_FOCUS,P_TIMER_BREAK,P_TIMER_RESET,P_ALARM,P_CONTROLLER,P_MAZE,P_IMU_CAL,P_MORE,P_TUTORIAL,P_SETTINGS,P_THEMES,P_INSTALLER};
 const char *names[]={"01-home","02-fortune","04-card","05-album-empty","09-timer","10a-timer-settings","10b-focus","10c-break","11-reset","12-alarm","13-controller","13b-maze","13c-imu-cal","14-more","15-tutorial","17-settings","18-themes","40-install-confirm"};
 p_card_info_t card={.ready=true,.ble_ready=true};fixture_card(card);
 for(unsigned i=0;i<sizeof pages/sizeof *pages;i++){
  m.page=pages[i];m.focus=0;m.sensor=P_SENSOR_READY;m.timer_draft_focus_minutes=25;m.timer_draft_break_minutes=5;
  CAP(names[i],0);if(pages[i]!=P_HOME)assert(has_corner_return(scene));
  for(unsigned j=0;j<p_menu_count(&m);j++){m.focus=j;draw(d,&m,0,true);}
 }
 m.page=P_CARD;m.focus=0;snprintf(card.name,sizeof card.name,"星际旅行者");snprintf(card.avatar_name,sizeof card.avatar_name,"avatar-01");
 snprintf(card.title,sizeof card.title,"像素画师");snprintf(card.intro,sizeof card.intro,"收集沿途的星光");card.connected=true;fixture_card(card);CAP("06-card-synced",0);
 assert(has_text(scene,card.name)&&has_text(scene,card.title)&&has_text(scene,card.intro)&&has_text(scene,"电子相册")&&has_text(scene,"修改名片")&&!has_text(scene,"PASSPORT")&&!has_text(scene,"AI PASSPORT"));
 m.page=P_CARD_CONNECT;fixture_has_binding(false);CAP("06a-card-connect",0);
 assert(has_corner_return(scene)&&has_text(scene,"扫描二维码，\n用 APP/小程序\n修改名片信息。"));
 fixture_has_binding(true);CAP("qa-demo-binding",0);
 m.page=P_ALBUM;CAP("qa-demo-binding-album",0);assert(has_text(scene,"目前没有照片")&&!p_ui_photo_generation());
 fixture_has_binding(false);
 m.page=P_HOME;
 const int levels[]={-1,0,1,15,25,26,50,75,95,100};
 for(unsigned i=0;i<sizeof levels/sizeof *levels;i++){
  int v=levels[i];p_ui_render(&m,v,false,0,true);lv_refr_now(d);assert(p_ui_audit());
  char expected[8];snprintf(expected,sizeof expected,"%d%%",v);assert(!has_text(scene,expected)&&!has_text(scene,"--"));
  assert(pixel_at(219,17)[1]>220&&pixel_at(219,11)[1]<80&&pixel_at(185,17)[1]>220);
  /* Four green cells by quarters; 20% or less leaves one red cell, even at 0%. */
  if(v>=0){
   int lit=v<=20?1:(v+24)/25;
   for(int b=0;b<4;b++){const unsigned char *p=pixel_at(190+7*b,17);assert((p[0]>170)==(b<lit));}
   assert((pixel_at(190,17)[1]<100)==(v<=20));
  }
  /* An unknown level is an empty outline: no dash and no lit cell. */
  else for(int x=188;x<213;x++)assert(pixel_at(x,17)[1]<80);
 }
 /* Charging shows a bolt instead of level cells; the level is never a number. */
 p_ui_render(&m,50,true,0,false);lv_refr_now(d);assert(p_ui_audit()&&!has_text(scene,"50%"));save_pixels(argv[1],"01b-home-charging");
 {unsigned lit=0;for(int y=12;y<23;y++)for(int x=188;x<213;x++)lit+=pixel_at(x,y)[1]>200;assert(lit>12&&lit<120);}
 assert(pixel_at(190,17)[1]<80&&pixel_at(211,14)[1]<80);
 p_ui_render(&m,-1,true,0,false);lv_refr_now(d);assert(p_ui_audit()&&!has_text(scene,"--"));
 p_ui_render(&m,50,false,0,false);lv_refr_now(d);assert(pixel_at(190,17)[0]>170);
 p_ui_render(&m,15,false,0,false);lv_refr_now(d);save_pixels(argv[1],"01c-home-low-battery");
 m.page=P_TUTORIAL;CAP("15-tutorial",0);assert(has_text(scene,"新手教程")&&has_text(scene,"扫一扫看教程"));
 m.page=P_INSTALLER;m.installer_confirmed=false;m.focus=0;CAP("40-install-confirm",0);
 assert(has_text(scene,"换一个玩法")&&has_text(scene,"继续换玩法")&&has_text(scene,"新玩法会完全覆盖\n现在的全部功能"));
 m.installer_confirmed=true;CAP("40b-install-opening",0);assert(has_text(scene,"正在打开安装模式")&&!has_text(scene,"继续换玩法"));
 m.installer_confirmed=false;m.page=P_HOME;
 card.has_photo=true;card.photo_generation=11;fixture_card(card);m.page=P_ALBUM;CAP("07-album-photo",0);
 assert(fixture_leases()==1&&p_ui_photo_generation()==11&&!has_text(scene,"返回"));full_photo_pixels();
 m.album_has_photo=true;p_input(&m,P_BOTTOM,P_PRESS,10,0);draw(d,&m,10,false);assert(has_corner_return(scene));save_pixels(argv[1],"07a-album-return");
 p_input(&m,P_BOTTOM,P_RELEASE,11,0);assert(m.page==P_ALBUM);
 p_tick(&m,5011);draw(d,&m,5011,false);assert(!has_text(scene,"返回"));full_photo_pixels();
 card.photo_generation=12;fixture_card(card);draw(d,&m,5012,false);
 assert(fixture_leases()==1&&p_ui_photo_generation()==12);m.page=P_HOME;draw(d,&m,0,false);assert(!fixture_leases()&&!p_ui_photo_generation());
 m.page=P_FORTUNE;m.fortune.revealed=true;m.focus=0;CAP("03-fortune-result",0);
 for(unsigned i=0;i<p_answer_count;i++){m.fortune.index=i;draw(d,&m,0,true);}
 m.fortune.revealed=false;m.sensor=P_SENSOR_MISSING;CAP("03c-sensor-missing",0);
 fresh_zh(&m);m.page=P_TIMER;m.timer_state=P_TIMER_RUNNING;m.deadline_ms=m.remaining_ms=1500000;CAP("10-timer-running",123000);
 /* Face-down hints appear only with a working motion sensor (Motion edition). */
 assert(!has_text(scene,"屏幕扣下熄屏 · 翻开查看"));
 m.sensor=P_SENSOR_READY;CAP("10-timer-running-face",123000);assert(has_text(scene,"屏幕扣下熄屏 · 翻开查看"));
 m.timer_state=P_TIMER_PAUSED;m.remaining_ms=900000;CAP("10-timer-paused-face",0);assert(has_text(scene,"屏幕扣下继续专注"));
 fresh_zh(&m);m.page=P_TIMER;m.sensor=P_SENSOR_MISSING;CAP("09-timer-standard",0);
 assert(has_text(scene,"上中切换 · 下键确认")&&!has_text(scene,"屏幕扣下开始专注"));
 m.sensor=P_SENSOR_READY;CAP("09-timer-face",0);assert(has_text(scene,"屏幕扣下开始专注"));
 m.page=P_ALARM;m.alarm_active=true;CAP("12-alarm-face",0);assert(has_text(scene,"屏幕扣下开始休息"));
 fresh_zh(&m);m.page=P_FORTUNE;m.sensor=P_SENSOR_READY;
 for(unsigned f=0;f<7;f++){char name[40];m.fortune.progress_ms=f*205;m.revision++;
  snprintf(name,sizeof name,"03-shake-%u",f);draw(d,&m,12000+f*205,false);no_trail(d,scene);save_pixels(argv[1],name);}
 memcpy(incremental,pixels,sizeof pixels);draw(d,&m,25000,false);
 assert(!memcmp(incremental,pixels,sizeof pixels));
 /* Progress words replace the bare prompt; a drawn stick rises incrementally, then holds still. */
 m.fortune.progress_ms=P_FORTUNE_TARGET_MS-1;m.revision++;draw(d,&m,26000,false);assert(has_text(scene,"快出签了…"));
 m.fortune.progress_ms=P_FORTUNE_TARGET_MS;m.fortune.drawn=true;m.fortune_drawn_at=30000;m.revision++;
 draw(d,&m,30000,false);assert(has_text(scene,"签已摇出")&&!has_text(scene,"先想好你的问题")&&!p_menu_count(&m));
 static const unsigned drawn_at[]={0,250,500,800,1100,1300,1600};
 static unsigned char previous_frame[sizeof pixels];
 for(unsigned f=0;f<7;f++){char name[40];draw(d,&m,30000+drawn_at[f],false);no_trail(d,scene);
  if(f)assert(memcmp(previous_frame,pixels,sizeof pixels)&&"The stick and slip keep moving until the slip rests");
  memcpy(previous_frame,pixels,sizeof pixels);snprintf(name,sizeof name,"03b-drawn-%u",f);save_pixels(argv[1],name);}
 draw(d,&m,30000+P_FORTUNE_DRAW_MS-1,false);assert(!memcmp(previous_frame,pixels,sizeof pixels));
 m.fortune.drawn=false;m.fortune.progress_ms=0;m.revision++;
 m.page=P_ALARM;m.audio_error=true;draw(d,&m,0,true);assert(has_text(scene,"铃声暂不可用"));
 /* Every screen/focus in each theme, plus live 48KiB redraw/photograph checks. */
 for(unsigned theme=0;theme<P_THEME_COUNT;theme++){
  char name[80];fresh_zh(&m);m.theme=(p_theme_t)theme;card.has_photo=false;fixture_card(card);
  for(unsigned i=0;i<sizeof pages/sizeof *pages;i++){
   m.page=pages[i];m.focus=0;m.sensor=P_SENSOR_READY;m.timer_draft_focus_minutes=25;m.timer_draft_break_minutes=5;
   snprintf(name,sizeof name,"theme-%u-%s",theme,names[i]);CAP(name,0);
   if(theme&&m.page==P_FORTUNE)fortune_jar_bounds(scene);
   if(m.page!=P_HOME)assert(has_corner_return(scene));
   assert(!has_text(scene,"关于设备")&&!has_text(scene,"玩法视频"));
   for(unsigned f=0;f<p_menu_count(&m);f++){m.focus=f;draw(d,&m,0,true);}
  }
  m.page=P_CARD_CONNECT;m.focus=0;snprintf(name,sizeof name,"theme-%u-card-connect",theme);CAP(name,0);
  fixture_has_binding(true);snprintf(name,sizeof name,"qa-theme-%u-card",theme);CAP(name,0);
  m.page=P_ALBUM;snprintf(name,sizeof name,"qa-theme-%u-album",theme);CAP(name,0);fixture_has_binding(false);
  m.page=P_CARD_CONNECT;m.card_connection_dialog=true;m.focus=0;
  snprintf(name,sizeof name,"theme-%u-connected",theme);CAP(name,0);
  assert(has_text(scene,"已连接")&&!has_text(scene,"小程序已连接")&&has_text(scene,"返回名片")&&has_text(scene,"取消"));
  m.focus=1;draw(d,&m,0,true);m.card_connection_dialog=false;
  m.page=P_PAD_PLAY;m.sensor=P_SENSOR_READY;m.pad=(p_pad_view_t){.advertising=true,.name="Passport-A7B2"};
  snprintf(name,sizeof name,"theme-%u-race-pair",theme);CAP(name,0);
  assert(has_text(scene,"进入 AI PASSPORT 官网\n或 APP 体感游戏专区\n点击「连接手柄」并选择")&&has_text(scene,"Passport-A7B2"));
  m.pad.linked=true;snprintf(name,sizeof name,"theme-%u-pad-linked",theme);CAP(name,0);
  assert(has_text(scene,"在网页上选择游戏")&&has_text(scene,"长按下键 3 秒退出")&&!has_text(scene,"Passport-A7B2"));
  m.pad.slot=1;m.pad.mode=PAD_RACE_AXES;m.pad.has_screen=true;m.pad.screen=(pad_screen_t){.line={"P1 / GARAGE","CAR","MID: ENTER"}};
  snprintf(name,sizeof name,"theme-%u-race-live",theme);CAP(name,0);
  assert(has_text(scene,"P1 海湾车库")&&has_text(scene,"车型")&&has_text(scene,"中键进入"));
  /* Legacy English widget payloads are translated to Chinese on-device too. */
  m.pad.screen=(pad_screen_t){.line={"P1 LAP 2/3 POS 2/6","88 KM/H","ITEM: BOOST"}};
  m.pad.layout=(pad_layout_t){.count=5,.rotation=1,.revision=1,.widget={
   {PAD_W_BAR,0,100,"STEER"},{PAD_W_BAR,1,100,"GAS"},{PAD_W_NUMBER,2,0,"KM/H"},
   {PAD_W_KEYS,0,0,"ITEM|R >|< L"},{PAD_W_GUARD,PAD_SRC_ROLL,70,"KEYS DOWN!"}}};
  m.pad.values[0]=-40;m.pad.values[1]=75;m.pad.values[2]=88;m.pad_axes_valid=true;m.pad_roll=5;
  snprintf(name,sizeof name,"theme-%u-race-widgets",theme);CAP(name,0);
  assert(lv_display_get_horizontal_resolution(d)==320&&has_text(scene,"道具")&&has_text(scene,"88")&&has_text(scene,"转向")&&has_text(scene,"油门")&&has_text(scene,"时速"));
  m.pad.values[2]=123;m.pressed[P_BOTTOM]=true;draw(d,&m,20,false);no_trail(d,scene);assert(has_text(scene,"123"));
  m.pressed[P_BOTTOM]=false;
  if(!theme){
   m.pad_roll=90;for(unsigned f=0;f<16;f++){draw(d,&m,40+f*20,false);}no_trail(d,scene);
   save_pixels(argv[1],"pad-widget-guard");
   m.pad_roll=5;for(unsigned f=0;f<11;f++){draw(d,&m,400+f*20,false);}no_trail(d,scene);
   m.pad.layout.rotation=3;m.revision++;CAP("pad-widget-rot3",0);assert(lv_display_get_horizontal_resolution(d)==320);
   m.pad.layout.rotation=0;m.pad.layout.revision=2;m.revision++;CAP("pad-widget-rot0",0);
   assert(lv_display_get_horizontal_resolution(d)==240&&has_text(scene,"左"));
   m.pad.layout.rotation=1;m.pad_hold_since=1000;m.pressed[P_BOTTOM]=true;m.pad_exit_hint=true;m.revision++;
   for(unsigned f=0;f<4;f++){draw(d,&m,1600+f*700,false);no_trail(d,scene);}
   assert(has_text(scene,"继续按住退出…"));save_pixels(argv[1],"pad-widget-exit");
   m.pad_exit_hint=false;m.pressed[P_BOTTOM]=false;m.pad_hold_since=0;
  }
  m.page=P_HOME;m.revision++;draw(d,&m,0,true);
  assert(lv_display_get_horizontal_resolution(d)==240&&lv_display_get_vertical_resolution(d)==320);
  m.pad=(p_pad_view_t){0};m.pad_axes_valid=false;m.pad_roll=0;
  m.page=P_MORE;m.focus=2;snprintf(name,sizeof name,"theme-%u-install-menu",theme);CAP(name,0);
  assert(has_text(scene,"体感校准")&&has_text(scene,"新手教程")&&has_text(scene,"换一个玩法")&&!has_text(scene,"下载 APP")&&!has_text(scene,"玩法教程")&&!has_text(scene,"按键指南"));
  m.page=P_INSTALLER;m.installer_confirmed=false;m.focus=0;snprintf(name,sizeof name,"theme-%u-install-confirm",theme);CAP(name,0);
  m.installer_confirmed=true;snprintf(name,sizeof name,"theme-%u-install-opening",theme);CAP(name,0);m.installer_confirmed=false;
  m.page=P_INSTALLER;m.installer_failed=true;m.focus=0;snprintf(name,sizeof name,"theme-%u-install-error",theme);CAP(name,0);m.installer_failed=false;
  m.page=P_CARD;snprintf(name,sizeof name,"theme-%u-card-synced",theme);CAP(name,0);
  m.page=P_FORTUNE;m.focus=0;m.fortune.tutorial=false;m.fortune.revealed=false;m.sensor=P_SENSOR_READY;
  snprintf(name,sizeof name,"theme-%u-fortune-prompt",theme);CAP(name,0);
  m.fortune.revealed=true;snprintf(name,sizeof name,"theme-%u-fortune-revealed",theme);CAP(name,0);assert(!has_text(scene,"第 001 签") && has_text(scene,"返回") && !has_text(scene,"进入首页"));
  m.fortune.revealed=false;m.revision++;
  for(unsigned f=0;f<7;f++){m.fortune.progress_ms=f*205;m.revision++;draw(d,&m,12000+f*125,false);if(theme)fortune_jar_bounds(scene);no_trail(d,scene);snprintf(name,sizeof name,"theme-%u-shake-%u",theme,f);save_pixels(argv[1],name);}
  m.fortune.drawn=true;m.fortune_drawn_at=40000;m.revision++;draw(d,&m,40300,false);if(theme)fortune_jar_bounds(scene);
  no_trail(d,scene);snprintf(name,sizeof name,"theme-%u-drawn",theme);save_pixels(argv[1],name);m.fortune.drawn=false;
  m.page=P_ALBUM;card.has_photo=true;card.photo_generation=100+theme;fixture_card(card);draw(d,&m,0,true);full_photo_pixels();
  fresh_zh(&m);m.theme=(p_theme_t)theme;m.page=P_HOME;m.focus=4;
  snprintf(name,sizeof name,"theme-%u-controller-home",theme);CAP(name,0);assert(has_text(scene,"体感手柄")&&has_text(scene,"重力迷宫")&&!has_text(scene,"新手教程")&&!has_text(scene,"多人房间"));
  m.focus=3;snprintf(name,sizeof name,"theme-%u-maze-home",theme);CAP(name,0);
  m.page=P_TUTORIAL;snprintf(name,sizeof name,"theme-%u-tutorial",theme);CAP(name,0);m.page=P_HOME;m.focus=4;
  m.page=P_PAD_PLAY;m.sensor=P_SENSOR_MISSING;snprintf(name,sizeof name,"theme-%u-pad-sensor-silent",theme);CAP(name,0);
  assert(has_text(scene,"体感传感器未响应")&&!has_text(scene,"需要 Motion 版"));
  /* A standard Passport on this firmware: same six entries, Motion-only ones explain themselves. */
  fresh_zh(&m);m.theme=(p_theme_t)theme;p_model_hardware(&m,false);m.page=P_HOME;m.focus=0;
  snprintf(name,sizeof name,"theme-%u-std-home",theme);CAP(name,0);
  assert(has_text(scene,"即刻开玩")&&!has_text(scene,"Motion Play")&&has_text(scene,"答案之书")&&has_text(scene,"小熊跑酷"));
  m.focus=4;snprintf(name,sizeof name,"theme-%u-std-home-pad",theme);CAP(name,0);assert(has_text(scene,"小熊跑酷"));
  m.focus=2;snprintf(name,sizeof name,"theme-%u-std-home-timer",theme);CAP(name,0);
  assert(has_text(scene,"上中切换 · 下键确认")&&!has_text(scene,"此项需要 Motion 版"));
  p_input(&m,P_MIDDLE,P_PRESS,1,0);p_input(&m,P_MIDDLE,P_RELEASE,2,0);p_input(&m,P_BOTTOM,P_PRESS,3,0);p_input(&m,P_BOTTOM,P_RELEASE,4,0);
  assert(m.page==P_MAZE);snprintf(name,sizeof name,"theme-%u-std-maze",theme);CAP(name,0);
  assert(has_text(scene,"需要 Motion 版"));
  p_back(&m,5);m.focus=4;p_input(&m,P_BOTTOM,P_PRESS,6,0);p_input(&m,P_BOTTOM,P_RELEASE,7,0);
  assert(m.page==P_PAD_PLAY&&m.sensor==P_SENSOR_MISSING);snprintf(name,sizeof name,"theme-%u-std-pad",theme);CAP(name,0);
  assert(has_text(scene,"障碍躲避")&&has_text(scene,"开始冒险"));
  p_back(&m,8);m.focus=0;p_input(&m,P_BOTTOM,P_PRESS,9,0);p_input(&m,P_BOTTOM,P_RELEASE,10,0);
  assert(m.page==P_FORTUNE&&m.sensor==P_SENSOR_MISSING);snprintf(name,sizeof name,"theme-%u-std-fortune",theme);CAP(name,0);
  assert(has_text(scene,"THE BOOK OF ANSWERS")&&has_text(scene,"按住上键提问，说完松开")&&has_text(scene,"下键返回"));
  if(theme==0){
   m.ab.state=P_AB_LISTENING;m.ab.level=700;CAP("theme-0-std-ab-listen",250);
   m.ab.state=P_AB_TOO_SHORT;CAP("theme-0-std-ab-short",0);
   m.ab.state=P_AB_ANSWER;m.ab.answer_index=0;CAP("theme-0-std-ab-answer",0);
   m.ab.state=P_AB_IDLE;
  }
  m.page=P_TIMER;snprintf(name,sizeof name,"theme-%u-std-timer",theme);CAP(name,0);
  assert(has_text(scene,"上中切换 · 下键确认")&&!has_text(scene,"屏幕扣下开始专注"));
  m.page=P_TIMER_RESET;m.focus=1;snprintf(name,sizeof name,"theme-%u-std-reset",theme);CAP(name,0);assert(has_text(scene,"按「开始」再计时"));
  fresh_zh(&m);m.theme=(p_theme_t)theme;m.page=P_TUTORIAL;draw(d,&m,0,true);assert(has_text(scene,"扫一扫看教程"));
  m.page=P_HOME;m.focus=4;
  m.page=P_PAD_PLAY;m.sensor=P_SENSOR_READY;strcpy(m.pad.name,"Passport-1234");m.pad.advertising=true;
  snprintf(name,sizeof name,"theme-%u-pad-pair",theme);CAP(name,0);
  assert(has_text(scene,"Passport-1234")&&has_corner_return(scene));
  m.pad.slot=2;m.pad_calibrated=true;m.pad.has_screen=true;
  strcpy(m.pad.screen.line[0],"P2 潮汐羽球");strcpy(m.pad.screen.line[1],"4 : 2");strcpy(m.pad.screen.line[2],"准备接球");
  snprintf(name,sizeof name,"theme-%u-pad-score",theme);CAP(name,0);
  assert(has_text(scene,"4 : 2")&&has_text(scene,"准备接球")&&has_text(scene,"长按下键 3 秒退出"));
  for(unsigned j=0;j<24;j++){m.pad.screen.line[1][0]=(char)('0'+j%8);m.revision++;draw(d,&m,j*20,false);no_trail(d,scene);}
  m.pad_hold_since=1000;m.pressed[P_BOTTOM]=true;m.pad_exit_hint=true;m.revision++;
  for(unsigned f=0;f<4;f++){draw(d,&m,1600+f*700,false);no_trail(d,scene);}
  assert(has_text(scene,"继续按住退出…"));snprintf(name,sizeof name,"theme-%u-pad-exit",theme);save_pixels(argv[1],name);
  m.pad_exit_hint=false;m.pressed[P_BOTTOM]=false;m.pad_hold_since=0;
  m.pad.has_screen=false;m.pad.mode=PAD_MOTION;m.revision++;
  snprintf(name,sizeof name,"theme-%u-pad-motion",theme);CAP(name,0);assert(has_text(scene,"体感模式"));
  m.page=P_HOME;draw(d,&m,0,true);assert(!fixture_leases());
 }
 /* The branded splash is identical in all themes, including pink's light UI. */
 unsigned char reference_boot[240*320*3];
 for(unsigned t=0;t<P_THEME_COUNT;t++){
  fresh_zh(&m);m.theme=(p_theme_t)t;p_boot_begin(&m);p_boot_visible(&m,0);draw(d,&m,2600,true);plain_boot_pixels(2600);
  if(!t)memcpy(reference_boot,pixels,sizeof pixels);else assert(!memcmp(reference_boot,pixels,sizeof pixels));
  char name[40];snprintf(name,sizeof name,"theme-%u-boot",t);save_pixels(argv[1],name);
 }
 fresh_zh(&m);
 for(unsigned i=0;i<1000;i++){m.theme=(p_theme_t)(i%P_THEME_COUNT);m.page=pages[i%(sizeof pages/sizeof *pages)];m.focus=(uint8_t)(i%p_menu_count(&m));draw(d,&m,i*50,true);lv_tick_inc(50);lv_timer_handler();}
 ;lv_mem_monitor_t mem;lv_mem_monitor(&mem);assert(mem.free_size>10000);
 printf("Native 240x320, %u answers, three controller themes and full UI sweep. Heap free=%lu, peak=%lu.\n",p_answer_count,(unsigned long)mem.free_size,(unsigned long)mem.max_used);
 printf("Incremental/full redraw comparisons: %u exact matches; minimum UI heap free=%zu/49152.\n",no_trail_checks,lowest_ui_free);
 lv_deinit();return 0;
}
