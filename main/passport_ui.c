#include "passport_ui.h"
#include "passport_content.h"
#include "passport_card.h"
#include "passport_art.h"
#include "passport_motion_art.h"
#include "passport_theme_art.h"
#include "passport_minicode.h"
#include "passport_play_art.h"
#include "passport_fonts.h"
#include "lvgl.h"
#include "passport_boot_art.inc"
#include "src/misc/lv_text_private.h"
#include "src/misc/cache/instance/lv_image_cache.h"
#include <stdio.h>
#include <string.h>

/* Colors are shared by every native screen; photographs and QR modules keep
 * their original bytes. Light themes use an explicit dark-on-light ink pair. */
typedef struct {uint32_t bg,ink,muted,accent,secondary,positive,surface,line,selected;} palette_t;
static const palette_t palettes[P_THEME_COUNT]={
 {0x070b17,0xeffbff,0xb6cadd,0x25f4ff,0xff39b4,0xd8ff59,0x10273a,0x23445f,0x070b17},
 {0x0b1e15,0xf1f7ec,0xabcab6,0x56e7a2,0x9de1bd,0xa7e9a1,0x10281d,0x83b38e,0x082819},
 {0xfff5f8,0x4e1833,0x815b70,0xbd3c78,0xad7bbb,0x934575,0xfff4f9,0xe3bcd7,0xffffff}
};
static p_theme_t ui_theme=P_THEME_CYBER;
#define PAL (palettes[ui_theme])
#define BG PAL.bg
#define INK PAL.ink
#define MUTED PAL.muted
#define PINK PAL.secondary
#define CYAN PAL.accent
#define LIME PAL.positive
#define PALE PAL.surface
#define LINE PAL.line
#define SELECTED_INK PAL.selected
static bool simple_theme(void){return ui_theme!=P_THEME_CYBER;}
static int corner_radius(void){return ui_theme==P_THEME_PINK?12:8;}

static lv_obj_t *root;
static struct {lv_obj_t *label;int top,height;} actions[12];
static unsigned action_count;
static uint32_t last_revision=UINT32_MAX;
static uint64_t last_second=UINT64_MAX, last_motion=UINT64_MAX;
static int last_battery=-2;
static int last_page=-1;
static p_card_info_t card_info;
static bool last_card_ble;
static uint32_t last_card_revision=UINT32_MAX,photo_lease,avatar_lease;
static lv_image_dsc_t photo_dsc,avatar_dsc;
uint32_t p_ui_photo_generation(void){return photo_lease;}
static lv_obj_t *boot_logo;
static int boot_top;
static lv_obj_t *jar_image,*shake_fill,*duel_sprite;
static bool last_revealed;
static unsigned drawn_focus,shown_jar_ms,duel_pose;
static p_sensor_status_t drawn_sensor;
static p_duel_phase_t drawn_duel_phase;
static p_duel_result_t drawn_result;
static uint64_t pose_start;

static lv_obj_t *box(int x,int y,int w,int h,uint32_t color,int radius) {
    lv_obj_t *o=lv_obj_create(root);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o,x,y);lv_obj_set_size(o,w,h);
    lv_obj_set_style_bg_color(o,lv_color_hex(color),0);
    lv_obj_set_style_bg_opa(o,LV_OPA_COVER,0);
    lv_obj_set_style_radius(o,radius,0);
    lv_obj_remove_flag(o,LV_OBJ_FLAG_SCROLLABLE);
    return o;
}

static lv_obj_t *text(int x,int y,int w,const char *s,const lv_font_t *font,uint32_t color,lv_text_align_t align) {
    lv_obj_t *o=lv_label_create(root);
    lv_obj_remove_style_all(o);
    lv_obj_set_style_text_font(o,font,0);
    lv_obj_set_style_text_color(o,lv_color_hex(color),0);
    lv_obj_set_style_text_align(o,align,0);
    lv_obj_set_style_text_line_space(o,2,0);
    lv_label_set_long_mode(o,LV_LABEL_LONG_WRAP);
    lv_obj_set_pos(o,x,y);lv_obj_set_width(o,w);lv_label_set_text(o,s);
    return o;
}

static void center(int y,const char *s,const lv_font_t *font,uint32_t color) {
    text(20,y,200,s,font,color,LV_TEXT_ALIGN_CENTER);
}

static void art(int x,int y,const lv_image_dsc_t *image) {
    lv_obj_t *o=lv_image_create(root);
    lv_image_set_src(o,image);lv_obj_set_pos(o,x,y);
}
static void theme_icon(unsigned id,int x,int y,uint32_t color) {
    lv_obj_t *o=lv_image_create(root);
    lv_image_set_src(o,&p_theme_icons[id]);lv_obj_set_pos(o,x,y);
    lv_obj_set_style_image_recolor(o,lv_color_hex(color),0);
    lv_obj_set_style_image_recolor_opa(o,LV_OPA_COVER,0);
}

/* Points live until root children are deleted; no transform layers or canvas. */
static lv_point_precise_t stroke_points[256];
static unsigned stroke_used;
static void stroke(int x,int y,const lv_point_precise_t *points,unsigned n,uint32_t color,int width) {
    if(stroke_used+n>256)return;
    lv_point_precise_t *saved=&stroke_points[stroke_used];
    memcpy(saved,points,n*sizeof(*saved));stroke_used+=n;
    lv_obj_t *o=lv_line_create(root);lv_obj_remove_style_all(o);
    lv_line_set_points(o,saved,n);lv_obj_set_pos(o,x,y);
    lv_obj_set_style_line_color(o,lv_color_hex(color),0);
    lv_obj_set_style_line_width(o,width,0);
    lv_obj_set_style_line_rounded(o,false,0);
}
static void cut_frame(int x,int y,int w,int h,uint32_t color,int width) {
    if(simple_theme()){
        lv_obj_t *o=box(x,y,w,h,BG,corner_radius());
        lv_obj_set_style_bg_opa(o,LV_OPA_TRANSP,0);
        lv_obj_set_style_border_color(o,lv_color_hex(color),0);
        lv_obj_set_style_border_width(o,width,0);return;
    }
    const lv_point_precise_t p[]={{7,0},{w-8,0},{w-1,7},{w-1,h-8},{w-8,h-1},{7,h-1},{0,h-8},{0,7},{7,0}};
    stroke(x,y,p,9,color,width);
}
static void slashes(int x,int y,uint32_t color) {
    if(simple_theme())return;
    for(int i=0;i<3;i++){
        const lv_point_precise_t p[]={{0,5},{4,0}};stroke(x+i*5,y,p,2,color,2);
    }
}
static void footer(const char *s) {
    text(12,295,216,s,&p_font_16,MUTED,LV_TEXT_ALIGN_CENTER);
    if(!simple_theme()){box(8,302,2,6,LIME,0);box(230,302,2,6,LIME,0);}
}
static void panel(int x,int y,int w,int h,bool selected) {
    if(simple_theme()){
        lv_obj_t *o=box(x,y,w,h,selected?CYAN:PALE,corner_radius());
        lv_obj_set_style_border_width(o,1,0);
        lv_obj_set_style_border_color(o,lv_color_hex(selected?(ui_theme==P_THEME_GREEN?0xb5ffd6:0xc95c94):LINE),0);
        if(selected){
            lv_obj_set_style_bg_color(o,lv_color_hex(ui_theme==P_THEME_GREEN?0x62efac:0xc84b87),0);
            lv_obj_set_style_bg_grad_color(o,lv_color_hex(ui_theme==P_THEME_GREEN?0x31d58b:0xb63270),0);
            lv_obj_set_style_bg_grad_dir(o,LV_GRAD_DIR_VER,0);
        }
        return;
    }
    cut_frame(x,y,w,h,selected?CYAN:0x386c94,selected?3:1);
    if(selected){
        const lv_point_precise_t p[]={{0,0},{8,0},{13,5}};stroke(x+w-21,y+2,p,3,PINK,3);
    }
}
/* At 240 px, a chamfered panel is indistinguishable from the tiny battery head.
 * Use an unbroken two-pixel body, a protruding terminal and an exact number. */
static void battery_status(int value) {
    bool valid=value>=0&&value<=100;
    char label[8]="--";
    if(valid)snprintf(label,sizeof label,"%d%%",value);
    text(126,6,59,label,&p_font_20,valid?INK:MUTED,LV_TEXT_ALIGN_RIGHT);
    lv_obj_t *body=box(190,9,33,15,BG,0);
    lv_obj_set_style_radius(body,2,0);
    lv_obj_set_style_border_width(body,2,0);
    lv_obj_set_style_border_color(body,lv_color_hex(INK),0);
    lv_obj_set_style_border_opa(body,LV_OPA_COVER,0);
    box(223,13,4,7,INK,0);
    if(!valid){box(200,15,12,2,MUTED,0);return;}
    int lit=(value+24)/25;
    for(int i=0;i<4;i++) box(194+i*7,13,5,7,i<lit?(value<=15?PINK:simple_theme()?0xa4ef57:LIME):LINE,0);
}
static void header(const char *title,int battery) {
    if(simple_theme()){
        text(14,7,146,"AI PASSPORT",&p_font_16,ui_theme==P_THEME_PINK?INK:0x9de1ad,LV_TEXT_ALIGN_LEFT);
        battery_status(battery);box(14,30,212,1,LINE,0);
        text(17,37,206,title,&p_font_24,INK,LV_TEXT_ALIGN_CENTER);return;
    }
    cut_frame(4,4,232,313,CYAN,1);
    const lv_point_precise_t top[]={{0,7},{7,0},{20,0}};stroke(4,4,top,3,CYAN,2);
    const lv_point_precise_t rail[]={{7,0},{7,34},{0,41}};stroke(228,237,rail,3,PINK,2);
    const lv_point_precise_t base[]={{0,0},{35,0},{40,5},{65,5}};stroke(144,311,base,4,PINK,2);
    text(19,6,154,"AI PASSPORT",&p_font_16,CYAN,LV_TEXT_ALIGN_LEFT);
    battery_status(battery);
    const lv_point_precise_t divider[]={{0,3},{8,3},{12,0},{216,0},{224,5}};stroke(8,27,divider,5,CYAN,1);
    const lv_font_t *title_font=&p_font_24;
    text(17,36,206,title,title_font,INK,LV_TEXT_ALIGN_CENTER);
    if(strlen(title)<=12){slashes(15,47,PINK);slashes(211,47,PINK);}
}
static void button_at(int x,int y,int w,int h,bool selected,const char *label,bool centered) {
    if(simple_theme()){
        box(x,y,w,h,selected?CYAN:PALE,corner_radius());
        if(!selected)cut_frame(x,y,w,h,LINE,1);
    } else if(selected) {
        box(x,y,w,h,CYAN,0);
        const lv_point_precise_t notch[]={{0,6},{6,0}};stroke(x,y,notch,2,PINK,3);
        box(x+w-9,y+h-4,6,3,PINK,0);
    }else cut_frame(x,y,w,h,0x4880a3,1);
    if(!simple_theme()&&!centered&&selected)box(x+7,y+6,3,h-12,0x006477,0);
    int pad=centered?3:15;
    int label_height=p_font_20.line_height;
    if(strchr(label,'\n'))label_height=2*label_height+2;
    lv_obj_t *label_obj=text(x+pad,y+(h-label_height)/2,w-pad-(centered?3:5),label,&p_font_20,selected?SELECTED_INK:INK,centered?LV_TEXT_ALIGN_CENTER:LV_TEXT_ALIGN_LEFT);
    if(action_count<12){actions[action_count].label=label_obj;actions[action_count].top=y;actions[action_count++].height=h;}
}
static void row(unsigned i,unsigned focus,int y,int h,const char *label){button_at(17,y,206,h,i==focus,label,false);}
static void nav_hint(void){footer("上中切换 · 下键确认");}
static void compact_header(const char *title,bool back,bool linked) {
    if(!simple_theme())cut_frame(4,4,232,313,CYAN,1);
    text(18,7,160,"AI PASSPORT",&p_font_16,ui_theme==P_THEME_PINK?INK:ui_theme==P_THEME_GREEN?0x9de1ad:CYAN,LV_TEXT_ALIGN_LEFT);
    battery_status(last_battery);
    if(linked)text(14,40,67,"已连接",&p_font_20,CYAN,LV_TEXT_ALIGN_LEFT);
    else button_at(14,35,64,32,back,"返回",true);
    text(85,34,137,title,&p_font_24,INK,LV_TEXT_ALIGN_RIGHT);
    box(17,70,205,1,LINE,0);
}
static void compact_title(const char *title,bool back){compact_header(title,back,false);}
static lv_obj_t *one_line(int x,int y,int w,const char *value,const lv_font_t *font,uint32_t color) {
    lv_obj_t *o=text(x,y,w,value,font,color,LV_TEXT_ALIGN_LEFT);
    lv_label_set_long_mode(o,LV_LABEL_LONG_SCROLL_CIRCULAR);
    lv_obj_set_height(o,font->line_height);
    return o;
}
/* Native-sized antialiased masks retain the reference's curved book, photo,
 * tomato and filled silhouettes. No runtime raster scaling is needed. */
static void home_symbol(unsigned id,int x,int y,bool selected){
    uint32_t color=selected?SELECTED_INK:ui_theme==P_THEME_PINK?PINK:INK;
    if(id==P_ICON_TOMATO&&ui_theme==P_THEME_PINK&&!selected){
        theme_icon(P_ICON_TOMATO_FILL,x,y,0xd85891);
        theme_icon(P_ICON_TOMATO_LEAF,x,y,0x70b475);
    }else theme_icon(id,x,y,color);
}
/* A tilted Passport with a display, three side keys and two motion trails. */
static void controller_mark(int x,int y,uint32_t color,uint32_t detail) {
    const lv_point_precise_t body[]={{13,4},{29,0},{34,3},{40,28},{37,33},{21,37},{17,34},{11,9},{13,4}};
    const lv_point_precise_t lcd[]={{16,9},{29,6},{32,20},{20,23},{16,9}};
    const lv_point_precise_t key[]={{24,29},{30,27}};
    const lv_point_precise_t wave1[]={{5,13},{3,18},{4,24}};
    const lv_point_precise_t wave2[]={{1,10},{0,12}};
    stroke(x,y,body,9,color,2);stroke(x,y,lcd,5,detail,2);stroke(x,y,key,2,color,2);
    stroke(x,y,wave1,3,detail,2);stroke(x,y,wave2,2,color,2);
}
static void home(const p_model_t *m,int battery,uint64_t now) {
    header("即刻开玩",battery);
    if(ui_theme==P_THEME_PINK){theme_icon(P_ICON_STAR,40,44,PINK);theme_icon(P_ICON_STAR,188,44,PINK);}
    const char *names[]={"摇一摇抽签","名片相册","番茄钟","多人房间","体感手柄","更多玩法"};
    const lv_image_dsc_t *icons[]={NULL,&p_art_nav_card,&p_art_nav_timer,
        &p_art_nav_room,NULL,&p_art_nav_video};
    for(unsigned i=0;i<6;i++){
        int x=13+(int)(i%2)*110,y=simple_theme()?72+(int)(i/2)*73:67+(int)(i/2)*75;
        bool selected=i==m->focus;
        if(simple_theme()){
            panel(x,y,104,69,selected);
            if(i==4)controller_mark(x+32,y+4,selected?SELECTED_INK:INK,selected?SELECTED_INK:PINK);
            else if(i)home_symbol(i==5?P_ICON_MORE:i,x+34,y+5,selected);else art(x+32,y+2,&p_fortune_icon[ui_theme]);
        }else {if(i==4)controller_mark(x+32,y+5,CYAN,PINK);else if(i)art(x+20,y-2,icons[i]);else art(x+32,y+3,&p_fortune_icon[ui_theme]);panel(x,y,104,72,selected);}
        text(x+1,y+(simple_theme()?45:47),102,names[i],&p_font_20,simple_theme()&&selected?SELECTED_INK:INK,LV_TEXT_ALIGN_CENTER);
    }
    if(m->storage_error)footer("进度暂未保存");
    else if(m->timer_state==P_TIMER_RUNNING){
        char hint[64];unsigned s=(p_remaining(m,now)+999)/1000;
        snprintf(hint,sizeof(hint),"%s %02u:%02u · 下键进入",m->phase==P_FOCUS?"专注中":"休息中",s/60,s%60);
        footer(hint);
    }else if(simple_theme()){
        box(13,293,214,24,ui_theme==P_THEME_GREEN?0x183b2a:0xefdaeb,9);
        text(26,295,188,"上中切换 · 下键确认",&p_font_20,INK,LV_TEXT_ALIGN_CENTER);
        if(ui_theme==P_THEME_PINK){theme_icon(P_ICON_STAR,14,299,PINK);theme_icon(P_ICON_STAR,214,299,PINK);}
    }else nav_hint();
}

static const char motion_only[] = "本功能仅支持 motion 版";

static void motion_only_hint(int y, uint32_t color) {
    text(6,y,228,motion_only,&p_font_20,color,LV_TEXT_ALIGN_CENTER);
}

static void shake_frame(unsigned ms, bool onboarding) {
    static const int8_t dx[]={0,-4,-8,-4,0,5,9,4};
    static const int8_t dy[]={0,-3,0,-2,0,-3,0,-1};
    unsigned pose=(ms/62)%8;
    lv_obj_set_pos(jar_image,70+dx[pose],(onboarding ? 103 : 106)+dy[pose]);
    lv_obj_set_width(shake_fill,ms?1+(int)(ms*181/P_FORTUNE_TARGET_MS):1);
    if(ms)lv_obj_remove_flag(shake_fill,LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(shake_fill,LV_OBJ_FLAG_HIDDEN);
    shown_jar_ms=ms;
}
static void fortune(const p_model_t *m) {
    bool result=m->fortune.revealed;
    bool onboarding=m->fortune.tutorial;
    const char *title=result?"幸运签":"摇一摇抽签";
    if(onboarding)header(title,last_battery);
    else compact_title(title,!result||m->focus==1);
    if(result) {
        uint32_t paper=ui_theme==P_THEME_GREEN?0xe4f2d8:ui_theme==P_THEME_PINK?0xffe8ef:0xffeac0;
        uint32_t ink=ui_theme==P_THEME_GREEN?0x183e31:ui_theme==P_THEME_PINK?0x67314b:0x432f42;
        uint32_t seal=ui_theme==P_THEME_GREEN?0x257957:ui_theme==P_THEME_PINK?0xaf4775:0xa84935;
        box(17,84,206,151,paper,8);
        box(24,91,192,2,seal,0);box(24,224,192,2,seal,0);
        for(unsigned i=0;i<2;i++){box(13+(int)i*206,143,9,16,BG,6);}
        const char *answer=p_answers[m->fortune.index%p_answer_count];
        unsigned count=0;
        for(const unsigned char *p=(const unsigned char*)answer;*p;p++)if((*p&0xc0)!=0x80)count++;
        char display[64];
        if(count>6){
            const unsigned char *split=(const unsigned char*)answer;unsigned chars=0;
            while(*split&&chars<(count+1)/2){split++;while((*split&0xc0)==0x80)split++;chars++;}
            /* Keep familiar two-character phrases intact at the balanced break. */
            const unsigned char *before=split-1,*after=split+1;
            while((*before&0xc0)==0x80)before--;
            while((*after&0xc0)==0x80)after++;
            static const char *const words[]={"自己","一个","一点","彼此","消化","朋友","时间","问题","需要","标准","方向","选择","想法","考虑","经验","感受","机会","节奏","喜欢","支持","行动","答案","愿意","清楚","现在","今天","明天","不必","可以","温柔"};
            size_t pair_bytes=(size_t)(after-before);
            for(unsigned i=0;i<sizeof words/sizeof *words;i++)if(strlen(words[i])==pair_bytes&&!memcmp(before,words[i],pair_bytes)){split=before;break;}
            snprintf(display,sizeof display,"%.*s\n%s",(int)(split-(const unsigned char*)answer),answer,(const char*)split);
        }else snprintf(display,sizeof display,"%s",answer);
        lv_point_t size;lv_text_get_size(&size,display,&p_font_answers_32,0,2,202,LV_TEXT_FLAG_NONE);
        text(19,159-size.y/2,202,display,&p_font_answers_32,ink,LV_TEXT_ALIGN_CENTER);
        if(onboarding){
            button_at(13,252,104,36,m->focus==0,"再抽一次",true);
            button_at(123,252,104,36,m->focus==1,"进入首页",true);
        }else button_at(27,251,186,38,m->focus==0,"再抽一次",true);
        nav_hint();
    } else {
        bool available=m->sensor!=P_SENSOR_MISSING;
        if(available)center(onboarding?65:78,"先想好你的问题",&p_font_20,INK);
        jar_image=lv_image_create(root);lv_image_set_src(jar_image,&p_fortune_jar[ui_theme]);
        lv_obj_set_pos(jar_image,70,onboarding?103:106);
        if(available){
            center(257,"摇一摇抽签",&p_font_20,INK);
            box(27,291,186,10,ui_theme==P_THEME_GREEN?0x315440:ui_theme==P_THEME_PINK?0xe7c5d6:LINE,5);
            shake_fill=box(29,293,1,6,CYAN,3);
            shown_jar_ms=UINT32_MAX;
            shake_frame(m->fortune.progress_ms,onboarding);
        }else {
            motion_only_hint(257,INK);
            if(onboarding)center(288,"稍后自动跳过",&p_font_16,MUTED);
        }
    }
}

static bool describe_image(const p_card_image_t *im,lv_image_dsc_t *d) {
    if(!im||!im->pixels||!im->bytes||!im->width||!im->height)return false;
    memset(d,0,sizeof(*d));d->header.magic=LV_IMAGE_HEADER_MAGIC;
    d->header.cf=im->format==P_CARD_RGB565A8?LV_COLOR_FORMAT_RGB565A8:im->format==P_CARD_RGB565?LV_COLOR_FORMAT_RGB565:LV_COLOR_FORMAT_I8;
    d->header.w=im->width;d->header.h=im->height;d->header.stride=im->stride;
    d->data_size=(uint32_t)im->bytes;d->data=im->pixels;return true;
}
static const char *sync_state(void){
    return card_info.decoding?"正在处理照片":card_info.receiving?"正在接收":card_info.error?"同步未成功":card_info.connected?"手机已连接":card_info.ble_ready?"小程序可连接":"蓝牙未就绪";
}
/* The original card's status, portrait, copy and dock are independent of the
 * surrounding game's branded header. The return control is always top left. */
static void card_heading(const char *title,bool back){
    button_at(12,8,62,32,back,"返回",true);
    if(title)text(77,9,107,title,&p_font_20,INK,LV_TEXT_ALIGN_CENTER);
    if(!title)battery_status(last_battery);
    box(12,45,216,1,LINE,0);
}
static void card(const p_model_t *m) {
    card_heading(NULL,m->focus==2);
    const int mid=69;
    box(12,mid,96,156,0x0e1512,0);
    p_card_image_t avatar={0};
    if(p_card_avatar(card_info.avatar_name,&avatar)&&describe_image(&avatar,&avatar_dsc)){
        avatar_lease=avatar.generation;
        art(12+(96-(int)avatar.width)/2,mid+(156-(int)avatar.height)/2,&avatar_dsc);
    }
    else {if(avatar.generation)p_card_photo_release(avatar.generation);
        if(p_card_builtin_avatar("avatar-01",&avatar)&&describe_image(&avatar,&avatar_dsc))art(12,mid,&avatar_dsc);}
    one_line(118,mid+4,116,card_info.name[0]?card_info.name:"FoloToy",&p_font_20,INK);
    const char *title=card_info.title[0]?card_info.title:card_info.role;
    const char *intro=card_info.intro[0]?card_info.intro:card_info.subtitle;
    one_line(118,mid+40,116,title[0]?title:"NETRUNNER",&p_font_20,simple_theme()?CYAN:0x46c77d);
    lv_obj_t *bio=text(118,mid+68,116,intro[0]?intro:"探索 AI 的无限可能",&p_font_20,INK,LV_TEXT_ALIGN_LEFT);
    lv_obj_set_height(bio,87);lv_label_set_long_mode(bio,LV_LABEL_LONG_DOT);
    button_at(12,249,104,40,m->focus==0,"修改名片",true);
    button_at(124,249,104,40,m->focus==1,"电子相册",true);
    footer(sync_state());
}
/* Put the cyber accents on the outside of the white quiet zone. The bitmap
 * and dynamic QR payload are shared unchanged with the photo upload entry. */
static void card_code(int y){
    cut_frame(16,y-6,208,204,LINE,1);
    const lv_point_precise_t tl[]={{0,17},{0,7},{7,0},{28,0}};
    const lv_point_precise_t br[]={{0,17},{20,17},{28,9},{28,0}};
    stroke(16,y-6,tl,4,CYAN,3);stroke(195,y+179,br,4,PINK,3);
    /* Slim rails live entirely outside both the modules and their quiet zone. */
    box(8,y+36,2,116,LINE,0);box(230,y+36,2,116,LINE,0);
    for(int i=0;i<3;i++){box(8,y+40+8*i,3,4,CYAN,0);box(229,y+121+8*i,3,4,PINK,0);}
    box(22,y,196,192,0xffffff,0);
    char link[P_CARD_LINK_CAP];
    bool encoded=false;
    if(p_card_binding_url(link,sizeof link)){
        lv_obj_t *qr=lv_qrcode_create(root);
        lv_qrcode_set_size(qr,188);
        lv_qrcode_set_quiet_zone(qr,true);
        lv_qrcode_set_dark_color(qr,lv_color_black());
        lv_qrcode_set_light_color(qr,lv_color_white());
        encoded=lv_qrcode_update(qr,link,(uint32_t)strlen(link))==LV_RESULT_OK;
        if(encoded)lv_obj_set_pos(qr,26,y+2);else lv_obj_delete(qr);
    }
    /* Devices without valid factory binding data open the actual official mini program. */
    if(!encoded)art(24,y,&p_art_minicode);
}
static void card_connect(const p_model_t *m){
    card_heading("修改名片",!m->card_connection_dialog);
    if(!m->card_connection_dialog){
        card_code(50);
        center(249,"扫描二维码，\n连接小程序，\n修改名片信息。",&p_font_20,INK);
    }
    if(m->card_connection_dialog){
        /* Opaque dialog avoids translucent full-screen layers on the C3. */
        box(12,88,216,174,BG,simple_theme()?corner_radius():0);
        cut_frame(12,88,216,174,CYAN,2);
        text(20,106,200,"小程序已连接",&p_font_24,INK,LV_TEXT_ALIGN_CENTER);
        button_at(28,151,184,39,m->focus==0,"返回名片",true);
        button_at(28,205,184,39,m->focus==1,"取消",true);
    }
}
static void album(const p_model_t *m){
    p_card_image_t photo={0};
    if(card_info.has_photo&&p_card_photo_acquire(&photo)){
      if(describe_image(&photo,&photo_dsc)){
        photo_lease=photo.generation;
        art((240-(int)photo.width)/2,(320-(int)photo.height)/2,&photo_dsc);
        if(m->album_controls_visible)button_at(9,9,65,32,true,"返回",true);
        return;
      } else p_card_photo_release(photo.generation);
    }
    card_heading("电子相册",true);
    card_code(50);
    center(249,"目前没有照片",&p_font_20,INK);
    text(4,274,232,"扫描二维码，连接小程序\n传输照片。",&p_font_20,CYAN,LV_TEXT_ALIGN_CENTER);
}
static void timer(const p_model_t *m,uint64_t now) {
    compact_title(m->timer_state==P_TIMER_RUNNING?(m->phase==P_FOCUS?"正在专注":"正在休息"):m->timer_state==P_TIMER_PAUSED?"计时暂停":"番茄钟",m->focus==3);
    char buf[48];unsigned sec=(p_remaining(m,now)+999)/1000;
    snprintf(buf,sizeof buf,"%02u:%02u",sec/60,sec%60);center(74,buf,&p_font_64,CYAN);
    cut_frame(26,152,188,10,CYAN,1);
    uint32_t total=m->timer_state==P_TIMER_IDLE?p_phase_duration(m):m->timer_cycle_ms,rem=p_remaining(m,now);
    unsigned filled=total&&total>=rem?(unsigned)((uint64_t)(total-rem)*16/total):0;
    for(unsigned i=0;i<16;i++)box(31+(int)i*11,155,8,4,i<filled?LIME:LINE,0);
    const char *action=m->timer_state==P_TIMER_RUNNING?"暂停计时":m->timer_state==P_TIMER_PAUSED?"继续计时":m->phase==P_FOCUS?"开始专注":"开始休息";
    row(0,m->focus,171,35,action);row(1,m->focus,212,35,"重新开始");row(2,m->focus,253,35,"调整时长");
    if(m->storage_error)footer("设置暂未保存");else nav_hint();
}
static void timer_settings(const p_model_t *m) {
    bool focus=m->page==P_TIMER_FOCUS;char s[64];
    if(m->page==P_TIMER_SETTINGS) {
        compact_title("时长设置",m->focus==3);
        center(80,m->timer_state==P_TIMER_RUNNING||m->timer_state==P_TIMER_PAUSED?"修改从下轮生效":"为下一轮安排时间",&p_font_20,MUTED);
        snprintf(s,sizeof s,"专注  %u 分钟",m->timer_draft_focus_minutes);row(0,m->focus,125,36,s);
        snprintf(s,sizeof s,"休息  %u 分钟",m->timer_draft_break_minutes);row(1,m->focus,166,36,s);
        row(2,m->focus,230,40,"保存设置");
    } else {
        compact_title(focus?"专注时长":"休息时长",m->focus==5);
        snprintf(s,sizeof s,"%u",focus?m->timer_draft_focus_minutes:m->timer_draft_break_minutes);
        center(76,s,&p_font_64,CYAN);
        center(151,focus?"1 至 120 分钟":"1 至 60 分钟",&p_font_20,MUTED);
        const char *d[]={"-5","-1","+1","+5"};
        for(unsigned i=0;i<4;i++)button_at(17+(int)i*52,184,49,36,m->focus==i,d[i],true);
        row(4,m->focus,238,38,"确定时长");
    }
    nav_hint();
}
static void alarm(const p_model_t *m) {
    compact_title(m->phase==P_FOCUS?"专注完成":"休息结束",m->focus==2);art(88,80,&p_art_tomato_64);
    center(152,m->audio_error?"铃声暂不可用":m->alarm_active?"按任意键停止铃声":"准备好下一轮了吗",&p_font_20,m->audio_error?LIME:INK);
    row(0,m->focus,198,38,m->phase==P_FOCUS?"开始休息":"开始专注");
    row(1,m->focus,246,38,"再来一轮");nav_hint();
}
static void reset(const p_model_t *m) {
    compact_title("重新开始",m->focus==0);art(88,88,&p_art_tomato_64);
    center(169,"本轮将从头计时",&p_font_20,INK);
    row(1,m->focus,231,40,"重新开始");nav_hint();
}

/* Exact reference wordmark, black background and fixed brand pink. No theme
 * decoration, full-screen transforms, scanline or hidden home repaint. */
static void boot_update(const p_model_t *m,uint64_t now){
    uint64_t age=m->boot_visible&&now>=m->boot_started_ms?now-m->boot_started_ms:0;
    unsigned elapsed=age<2600?(unsigned)age:2600;
    int top=-31+(int)(175*elapsed/2600);
    if(top!=boot_top){lv_obj_set_y(boot_logo,top);boot_top=top;}
}
static void boot(const p_model_t *m,uint64_t now){
    lv_obj_t *viewport=box(0,0,240,320,0x000000,0);
    boot_logo=lv_image_create(viewport);lv_image_set_src(boot_logo,&p_boot_wordmark);
    lv_obj_set_style_image_recolor(boot_logo,lv_color_hex(0xf2006f),0);
    lv_obj_set_style_image_recolor_opa(boot_logo,LV_OPA_COVER,0);
    lv_obj_set_pos(boot_logo,48,-31);boot_top=-31;boot_update(m,now);
}

static void shuttle_mark(void) {
    const lv_point_precise_t cork[]={{4,30},{13,38},{10,43},{5,45},{1,42},{0,37},{4,30}};
    const lv_point_precise_t skirt[]={{4,30},{11,2},{16,5},{21,0},{26,5},{32,2},{35,7},{40,7},{39,14},{45,17},{13,38},{4,30}};
    const lv_point_precise_t quills[]={{10,32},{21,5},{10,32},{32,7},{10,32},{39,15}};
    stroke(99,101,cork,7,CYAN,3);stroke(99,101,skirt,12,CYAN,2);
    stroke(99,101,quills,6,PINK,1);
    box(78,148,18,2,LINE,0);box(86,154,10,2,PINK,0);
}
static void steering_wheel(void){
    box(93,92,54,54,CYAN,27);box(97,96,46,46,BG,23);
    const lv_point_precise_t rim[]={{0,0},{14,4},{21,14},{28,4},{42,0}};
    const lv_point_precise_t spoke[]={{0,0},{0,10}};
    stroke(99,113,rim,5,CYAN,3);stroke(120,129,spoke,2,CYAN,3);
    box(116,92,8,4,PINK,1);
}
static void controller_menu(const p_model_t *m) {
    bool missing=m->sensor==P_SENSOR_MISSING;
    compact_title("体感手柄",missing || m->focus==p_pad_profile_count);
    if(missing){
        controller_mark(99,110,CYAN,PINK);
        center(181,"本功能仅支持 motion 版",&p_font_20,INK);
        footer("下键返回");return;
    }
    if(m->focus==1)steering_wheel();else shuttle_mark();
    center(164,"选择要连接的玩法",&p_font_20,MUTED);
    unsigned first=m->focus<p_pad_profile_count && m->focus>0?m->focus-1:0;
    for(unsigned i=first;i<p_pad_profile_count && i<first+2;i++)
        row(i,m->focus,200+(int)(i-first)*40,37,p_pad_profiles[i].title);
    nav_hint();
}
static bool score_value(const char *s) {
    return strlen(s)<=6 && strchr(s,':') && strspn(s,"0123456789: ")==strlen(s);
}
static void controller_play(const p_model_t *m) {
    const p_pad_view_t *v=&m->pad;
    bool race=v->slot?v->mode!=PAD_COURT:m->pad_profile==1;
    compact_header(v->slot?p_pad_profiles[race?1:0].title:p_pad_profiles[m->pad_profile].title,true,v->slot && race);
    if(m->sensor==P_SENSOR_MISSING && !v->slot){
        center(142,"本功能仅支持 motion 版",&p_font_20,INK);footer("下键返回");return;
    }
    if(m->sensor==P_SENSOR_STARTING && !v->slot){
        center(142,"正在检测体感",&p_font_24,INK);footer("下键返回");return;
    }
    if(v->failed){
        center(134,"正在重试蓝牙",&p_font_24,PINK);footer("下键返回");return;
    }
    if(!v->slot){
        center(85,race?"在电脑上打开车库":"在电脑上打开球场",&p_font_20,INK);
        center(115,race?"点「连接手柄」":"点「配对 P1」",&p_font_20,INK);
        center(148,"选择同名手柄",&p_font_16,MUTED);
        cut_frame(16,173,208,49,CYAN,2);
        center(182,v->advertising?v->name:"正在开启蓝牙",&p_font_24,CYAN);
        center(229,race?"横握手柄，三键朝下":"双人时，另一台选 P2",&p_font_20,MUTED);
        footer("下键返回");return;
    }
    char player[16];snprintf(player,sizeof player,"P%u 已连接",v->slot);
    center(89,v->has_screen?v->screen.line[0]:player,&p_font_20,INK);
    const char *value=v->has_screen?v->screen.line[1]:"已配对";
    cut_frame(14,126,212,83,CYAN,2);
    bool score=score_value(value);
    center(score?141:153,value,score?&p_font_64:&p_font_20,CYAN);
    center(224,race?(v->has_screen?v->screen.line[2]:"左右转向，前压加速"):m->pad_calibrated?(v->has_screen?v->screen.line[2]:"等待球场"):"请平放手柄",&p_font_20,INK);
    footer(race?"网页断开后下键返回":"双击下键返回");
}

static void more(const p_model_t *m) {
    compact_title("更多玩法",m->focus==6);
    const char *items[]={"玩法教程","按键指南","声音与屏幕","主题"};
    for(unsigned i=0;i<4;i++)row(i,m->focus,73+(int)i*32,30,items[i]);
    row(4,m->focus,201,48,"通过 APP/小程序\n安装其他玩法");
    row(5,m->focus,252,31,"固件更新");
    nav_hint();
}
static void installer(const p_model_t *m) {
    bool update=m->page==P_UPDATE;
    compact_title(update?"固件更新":"安装其他玩法",!m->installer_failed || m->focus==1);
    if(m->installer_failed){
        center(108,update?"更新组件未就绪":"安装器未就绪",&p_font_24,PINK);
        center(157,"请使用完整固件包",&p_font_20,INK);
        row(0,m->focus,232,39,"重试");
    }else center(143,update?"正在打开固件更新":"正在打开安装模式",&p_font_20,CYAN);
}
static void video(void) {
    compact_title("玩法教程",true);
    int size=(int)p_art_guide_qr.header.w,x=(240-size)/2,y=83;
    cut_frame(x-5,y-4,size+10,size+9,CYAN,2);slashes(17,109,PINK);slashes(209,209,PINK);
    art(x,y,&p_art_guide_qr);
    center(277,"扫码打开官网教程",&p_font_20,INK);
}
static void guide(void) {
    compact_title("按键指南",true);
    const char *keys[]={"上键","中键","下键"};const char *actions[]={"上一项","下一项","确认进入"};
    for(int i=0;i<3;i++){
        int y=82+i*40;button_at(21,y,66,33,false,keys[i],true);
        text(104,y+2,112,actions[i],&p_font_20,i==2?CYAN:INK,LV_TEXT_ALIGN_LEFT);
    }
    center(211,"羽球挥拍 · 赛车转向",&p_font_20,INK);
    center(241,"玩法页显示退出方式",&p_font_20,INK);
}
static void settings(const p_model_t *m) {
    compact_title("声音与屏幕",m->focus==3);char volume[64],brightness[64];
    snprintf(volume,sizeof volume,"音量  %u%%",p_volume_percent(m));
    snprintf(brightness,sizeof brightness,"亮度  %u%%",(unsigned[]){30,60,100}[m->brightness_index%3]);
    row(0,m->focus,86,37,volume);row(1,m->focus,130,37,brightness);
    row(2,m->focus,174,37,"试听铃声");
    if(m->audio_error||m->storage_error)center(219,m->audio_error?"声音暂不可用":"设置暂未保存",&p_font_20,LIME);
    nav_hint();
}
static void themes(const p_model_t *m){
    compact_title("主题",m->focus==3);
    const char *names[]={"赛博朋克","科技绿","少女粉"};
    center(81,"选一个喜欢的颜色",&p_font_20,MUTED);
    for(unsigned i=0;i<P_THEME_COUNT;i++){
        int y=121+(int)i*51;
        row(i,m->focus,y,40,names[i]);
        if(i==(unsigned)m->theme){
            const lv_point_precise_t check[]={{0,5},{4,9},{13,0}};
            stroke(198,y+15,check,3,i==m->focus?SELECTED_INK:CYAN,2);
        }
    }
    if(m->storage_error)footer("主题暂未保存");else nav_hint();
}
static void signal_bars(int x,int y,int zone) {
    for(int i=0;i<3;i++)box(x+i*5,y+10-i*3,3,4+i*3,i<=zone?CYAN:LINE,0);
}
static void room(const p_model_t *m) {
    compact_title("多人房间",m->room.failed||m->focus==m->room.count+1);char line[80];
    if(m->room.failed){
        art(88,87,&p_art_radio_64);center(178,"房间未能启动",&p_font_20,LIME);
        footer("重新进入即可重试");return;
    }
    unsigned n=m->room.count>P_ROOM_PEERS?P_ROOM_PEERS:m->room.count;
    if(n<=1){
        art(88,77,&p_art_radio_64);snprintf(line,sizeof line,"同房间  %u / 6",n+1);center(145,line,&p_font_20,LIME);
    }else{
        snprintf(line,sizeof line,"同房间  %u / 6",n+1);center(76,line,&p_font_20,LIME);
    }
    /* Keep every row at normal size. A focused peer is always on-screen;
       the last row stays available to exit, including in a full room. */
    int talk_y=n<=1?174:103;
    row(0,m->focus,talk_y,32,m->room.talking?"正在说话 · 松开结束":m->room.requesting?"正在请求发言":m->room.receiving?"正在收听队友":"全体对讲");
    if(n==0)center(216,"等待另一台加入",&p_font_20,MUTED);
    unsigned start=n>3&&m->focus>3?(unsigned)m->focus-3:0;
    if(n>3&&start>n-3)start=n-3;
    for(unsigned j=0;j<3&&start+j<n;j++){
        unsigned k=start+j;const p_peer_view_t *q=&m->room.peers[k];int y=talk_y+38+(int)j*37;
        snprintf(line,sizeof line,"设备 %04X  %s",q->suffix,q->zone==2?"近":q->zone==1?"中":"远");
        row(k+1,m->focus,y,31,line);if(k+1!=m->focus)signal_bars(199,y+6,q->zone);
    }
    footer(m->room.audio_failed?"声音暂不可用":"长按上键对讲");
}
static void peer(const p_model_t *m) {
    char title[48];snprintf(title,sizeof title,"设备 %04X",m->room.game_peer_suffix);
    compact_title(title,m->focus==1);art(88,88,&p_art_radio_64);center(174,m->room.talking?"松开上键结束":"长按上键对讲",&p_font_20,INK);
    row(0,m->focus,236,40,"拔枪对决");nav_hint();
}
static void actor_frame(p_duel_result_t result,uint64_t now) {
    unsigned age=(unsigned)(now-pose_start);
    unsigned pose=result==DUEL_WIN?((age/270)%2):result==DUEL_LOSE?(age<360?2:3):0;
    if(pose!=duel_pose){
        lv_image_set_src(duel_sprite,&p_duel_actor[pose]);
        lv_obj_set_pos(duel_sprite,64,pose==1?70:76);
        duel_pose=pose;
    }
}
static void format_time(char *s,size_t n,uint32_t ms) {
    if(ms==P_DUEL_MISSED||ms==P_DUEL_PENDING)snprintf(s,n,"未出手");
    else snprintf(s,n,"%lu ms",(unsigned long)ms);
}
static void duel(const p_model_t *m,uint64_t now) {
    const p_room_view_t *v=&m->room;
    if(v->phase==DUEL_RULES && m->sensor==P_SENSOR_MISSING){
        compact_title("拔枪对决",true);
        art(64,85,&p_duel_actor[0]);
        motion_only_hint(230,INK);
        return;
    }
    compact_title("拔枪对决",m->focus+1u==p_menu_count(m));
    if(v->phase==DUEL_RESULT){
        duel_sprite=lv_image_create(root);duel_pose=UINT32_MAX;actor_frame(v->result,now);
        center(188,v->result==DUEL_WIN?"赢了！":v->result==DUEL_LOSE?"甘拜下风":"平局！",&p_font_24,CYAN);
        char self[26],peer_time[26],line[64];
        format_time(self,sizeof self,v->player_ms);format_time(peer_time,sizeof peer_time,v->peer_ms);
        snprintf(line,sizeof line,"你  %s",self);center(226,line,&p_font_20,INK);
        snprintf(line,sizeof line,"对手  %s",peer_time);center(255,line,&p_font_20,MUTED);
    }else if(v->phase==DUEL_COUNTDOWN){
        unsigned stage=v->stage;
        if(stage>0&&stage<4){
            char digit[2]={(char)('0'+stage),0};
            center(108,digit,&p_font_64,CYAN);
            center(220,"听到口令再提起",&p_font_20,INK);
        }else {
            art(64,72,&p_duel_actor[stage==4?1:0]);
            center(189,stage==4?"拔枪！":"准备好",&p_font_24,CYAN);
            center(234,v->player_ms!=P_DUEL_PENDING?"已记录，等对手":stage==4?"迅速提起通行证":"保持不动",&p_font_20,INK);
        }
    }else if(v->phase==DUEL_EXPIRED){
        center(137,"本局已取消",&p_font_24,INK);center(190,"返回房间可再邀请",&p_font_20,MUTED);
    }else {
        art(29,72,&p_duel_badge[0]);
        text(85,86,133,"对决规则",&p_font_24,CYAN,LV_TEXT_ALIGN_CENTER);
        center(136,"双方都按「开始」",&p_font_20,INK);
        center(164,"听到「拔枪」后",&p_font_20,INK);
        center(190,"迅速提起通行证",&p_font_20,INK);
        center(217,"动作快的一方获胜",&p_font_20,INK);
        if(v->player_ready)center(265,"已就绪，等待对手",&p_font_20,CYAN);
        else row(0,m->focus,255,39,m->sensor==P_SENSOR_READY?"开始":"正在连接传感器");
    }
}

void p_ui_init(void) {
    root=lv_obj_create(lv_screen_active());lv_obj_remove_style_all(root);
    lv_obj_set_size(root,240,320);lv_obj_set_pos(root,0,0);
    lv_obj_set_style_bg_color(root,lv_color_hex(BG),0);lv_obj_set_style_bg_opa(root,LV_OPA_COVER,0);
    lv_obj_remove_flag(root,LV_OBJ_FLAG_SCROLLABLE);last_revision=UINT32_MAX;last_page=-1;
}

void p_ui_render(const p_model_t *m,int battery,uint64_t now,bool force) {
    p_theme_t theme=(unsigned)m->theme<P_THEME_COUNT?m->theme:P_THEME_CYBER;
    if(theme!=ui_theme){ui_theme=theme;force=true;lv_obj_set_style_bg_color(root,lv_color_hex(BG),0);}
    bool card_page=m->page==P_CARD||m->page==P_ALBUM||m->page==P_CARD_CONNECT;
    if(card_page)p_card_snapshot(&card_info);
    /* Live scenes update small existing objects; no per-frame tree rebuild. */
    if(!force && last_page==(int)m->page) {
        if(m->page==P_FORTUNE && !last_revealed && !m->fortune.revealed &&
           drawn_sensor==m->sensor && battery==last_battery && m->focus==drawn_focus) {
            if(m->sensor!=P_SENSOR_MISSING && shown_jar_ms!=m->fortune.progress_ms)shake_frame(m->fortune.progress_ms,m->fortune.tutorial);
            last_revision=m->revision;return;
        }
        if(m->page==P_DUEL && m->room.phase==DUEL_RESULT && drawn_duel_phase==DUEL_RESULT &&
           drawn_result==m->room.result && m->revision==last_revision && battery==last_battery) {
            actor_frame(m->room.result,now);return;
        }
        if(m->page==P_BOOT) {boot_update(m,now);return;}
    }
    uint64_t second=m->timer_state==P_TIMER_RUNNING?now/1000:0;
    uint64_t motion=0;
    if(!force&&last_page==(int)m->page&&m->revision==last_revision&&second==last_second&&motion==last_motion&&battery==last_battery&&
       (!card_page||(last_card_revision==card_info.revision&&last_card_ble==card_info.ble_ready)))return;
    last_revision=m->revision;last_second=second;last_motion=motion;last_battery=battery;
    if(m->page==P_DUEL && (last_page!=P_DUEL || drawn_duel_phase!=DUEL_RESULT))pose_start=now;
    last_page=(int)m->page;last_revealed=m->fortune.revealed;
    drawn_sensor=m->sensor;drawn_focus=m->focus;drawn_duel_phase=m->room.phase;drawn_result=m->room.result;
    lv_obj_clean(root);stroke_used=0;action_count=0;
    lv_image_cache_drop(&avatar_dsc);lv_image_cache_drop(&photo_dsc);
    if(avatar_lease){p_card_photo_release(avatar_lease);avatar_lease=0;}
    if(photo_lease){p_card_photo_release(photo_lease);photo_lease=0;}
    if(card_page){last_card_revision=card_info.revision;last_card_ble=card_info.ble_ready;}
    switch(m->page){
    case P_HOME:home(m,battery,now);break;
    case P_FORTUNE:fortune(m);break;
    case P_CARD:card(m);break;
    case P_CARD_CONNECT:card_connect(m);break;
    case P_ALBUM:album(m);break;
    case P_WORDS:case P_WORD_CARD:case P_WORD_STATS:home(m,battery,now);break;
    case P_TIMER_SETTINGS:case P_TIMER_FOCUS:case P_TIMER_BREAK:timer_settings(m);break;
    case P_TIMER:timer(m,now);break;
    case P_TIMER_RESET:reset(m);break;
    case P_ALARM:alarm(m);break;
    case P_CONTROLLER:controller_menu(m);break;
    case P_PAD_PLAY:controller_play(m);break;
    case P_BOOT:boot(m,now);break;
    case P_MORE:more(m);break;
    case P_UPDATE:case P_INSTALLER:installer(m);break;
    case P_VIDEO:video();break;
    case P_GUIDE:guide();break;
    case P_SETTINGS:settings(m);break;
    case P_THEMES:themes(m);break;
    case P_ABOUT:case P_NOTICES:more(m);break; /* Retired telemetry IDs only. */
    case P_ROOM:room(m);break;
    case P_PEER:peer(m);break;
    case P_DUEL:duel(m,now);break;
    }
}

static bool glyphs(const char *s,const lv_font_t *font) {
    uint32_t i=0;
    while(s[i]){
        uint32_t cp=lv_text_encoded_next(s,&i);
        if(cp<32)continue;
        lv_font_glyph_dsc_t d;
        if(!lv_font_get_glyph_dsc(font,&d,cp,0)){
            fprintf(stderr,"Missing glyph U+%04x in text %s\n",(unsigned)cp,s);return false;
        }
    }
    return true;
}

bool p_ui_profile_glyphs(const char *value){return glyphs(value,&p_font_20);}

bool p_ui_content_glyphs(void) {
    for(unsigned i=0;i<p_answer_count;i++)if(!glyphs(p_answers[i],&p_font_answers_32))return false;
    return true;
}

bool p_ui_audit(void) {
    lv_obj_update_layout(root);
    for(unsigned i=0;i<action_count;i++){
        lv_area_t a;lv_obj_get_coords(actions[i].label,&a);
        if(a.y1<actions[i].top||a.y2>=actions[i].top+actions[i].height){
            fprintf(stderr,"Action text wraps out of button: %s at %ld..%ld\n",lv_label_get_text(actions[i].label),(long)a.y1,(long)a.y2);return false;
        }
    }
    for(uint32_t i=0;i<lv_obj_get_child_count(root);i++){
        lv_obj_t *o=lv_obj_get_child(root,(int)i);lv_area_t a;lv_obj_get_coords(o,&a);
        if(a.x1<0||a.y1<0||a.x2>=240||a.y2>=320){
            fprintf(stderr,"Object outside viewport: %ld,%ld..%ld,%ld\n",(long)a.x1,(long)a.y1,(long)a.x2,(long)a.y2);return false;
        }
        if(lv_obj_check_type(o,&lv_label_class)){
            const char *s=lv_label_get_text(o);
            if(!glyphs(s,lv_obj_get_style_text_font(o,0)))return false;
            if(last_page==P_FORTUNE&&lv_obj_get_style_text_font(o,0)==&p_font_answers_32&&(a.y1<100||a.y2>217)){
                fprintf(stderr,"Answer overlaps first action: %s, bottom=%ld\n",s,(long)a.y2);return false;
            }
        }
    }
    return true;
}
