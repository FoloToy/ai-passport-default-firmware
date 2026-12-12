#include "passport_ui.h"
#include "passport_content.h"
#include "passport_card.h"
#include "passport_pad_zh.h"
#include "passport_art.h"
#include "passport_dodge_art.h"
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
#include <math.h>

/* Colors are shared by every native screen; photographs and QR modules keep
 * their original bytes. Light themes use an explicit dark-on-light ink pair. */
typedef struct {uint32_t bg,ink,muted,accent,secondary,positive,surface,line,selected;} palette_t;
static const palette_t palettes[P_THEME_COUNT]={
 {0x070b17,0xeffbff,0xb6cadd,0x25f4ff,0xff39b4,0xd8ff59,0x10273a,0x23445f,0x070b17},
 {0x0b1e15,0xf1f7ec,0xabcab6,0x56e7a2,0x9de1bd,0xa7e9a1,0x10281d,0x83b38e,0x082819},
 {0xfff5f8,0x4e1833,0x815b70,0xbd3c78,0xad7bbb,0x934575,0xfff4f9,0xe3bcd7,0xffffff}
};
static p_theme_t ui_theme=P_THEME_CYBER;
static p_lang_t ui_lang=P_LANG_EN;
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
#define TR(m, zh, en) (((m)->lang == P_LANG_EN) ? (en) : (zh))
static const char *pad_text(const p_model_t *m, const char *s, char *buf, size_t cap) { return m->lang == P_LANG_ZH ? p_pad_zh_text(s, buf, cap) : s; }
static bool simple_theme(void){return ui_theme!=P_THEME_CYBER;}
static int corner_radius(void){return ui_theme==P_THEME_PINK?12:8;}

static lv_obj_t *root;
static struct {lv_obj_t *label;int top,height;} actions[12];
static lv_obj_t *game_bear,*game_obs[3],*game_score_lbl;
static bool game_active;
static uint8_t game_drawn_lane,game_drawn_frame,game_drawn_art[3];
static uint16_t game_drawn_score;
static lv_obj_t *maze_ball,*maze_tilt_dot,*maze_time_lbl,*maze_cal_fill;
static bool maze_active,maze_drawn_trap;
static int16_t maze_drawn_bx,maze_drawn_by,maze_drawn_dx,maze_drawn_dy,maze_drawn_cal_w;
static uint32_t maze_drawn_tenths;
static lv_obj_t *cal_bubble,*cal_bar_fill;
static bool cal_active;
static int16_t cal_drawn_bx,cal_drawn_by,cal_drawn_bar_w;
static uint32_t cal_drawn_col;
static unsigned action_count;
static uint32_t last_revision=UINT32_MAX;
static uint64_t last_second=UINT64_MAX, last_motion=UINT64_MAX;
static int last_battery=-2;
static bool last_charging;
static int last_page=-1;
static p_card_info_t card_info;
static bool last_card_ble;
static uint32_t last_card_revision=UINT32_MAX,photo_lease,avatar_lease;
static lv_image_dsc_t photo_dsc,avatar_dsc;
uint32_t p_ui_photo_generation(void){return photo_lease;}
static lv_obj_t *boot_logo;
static int boot_top;
static lv_obj_t *jar_image,*shake_fill,*shake_hint,*drawn_stick,*drawn_slip,*ab_ring_outer;
static unsigned last_fortune_stage,shown_hint;
static int stick_from,stick_to,shown_stick_y,shown_open,stick_mouth,shown_ab_d;
static unsigned drawn_focus,shown_jar_ms;
static p_sensor_status_t drawn_sensor;

static lv_obj_t *box_in(lv_obj_t *parent,int x,int y,int w,int h,uint32_t color,int radius) {
    lv_obj_t *o=lv_obj_create(parent);
    lv_obj_remove_style_all(o);
    lv_obj_set_pos(o,x,y);lv_obj_set_size(o,w,h);
    lv_obj_set_style_bg_color(o,lv_color_hex(color),0);
    lv_obj_set_style_bg_opa(o,LV_OPA_COVER,0);
    lv_obj_set_style_radius(o,radius,0);
    lv_obj_remove_flag(o,LV_OBJ_FLAG_SCROLLABLE);
    return o;
}
static lv_obj_t *box(int x,int y,int w,int h,uint32_t color,int radius){return box_in(root,x,y,w,h,color,radius);}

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

static lv_obj_t *art(int x,int y,const lv_image_dsc_t *image) {
    lv_obj_t *o=lv_image_create(root);
    lv_image_set_src(o,image);lv_obj_set_pos(o,x,y);
    return o;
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
static void outer_frame(void) {
    lv_obj_t *o=box(4,4,232,312,BG,30);
    lv_obj_set_style_bg_opa(o,LV_OPA_TRANSP,0);
    lv_obj_set_style_border_color(o,lv_color_hex(CYAN),0);
    lv_obj_set_style_border_width(o,1,0);
}
static void slashes(int x,int y,uint32_t color) {
    if(simple_theme())return;
    for(int i=0;i<3;i++){
        const lv_point_precise_t p[]={{0,5},{4,0}};stroke(x+i*5,y,p,2,color,2);
    }
}
static void footer(const char *s) {
    text(12,294,216,s,&p_font_16,MUTED,LV_TEXT_ALIGN_CENTER);
    if(!simple_theme()){box(14,300,2,6,LIME,0);box(224,300,2,6,LIME,0);}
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
 * Use an unbroken two-pixel body, a protruding terminal and four level cells,
 * without a number. Charging replaces the cells with a bolt; at 20% or less a
 * single red cell is left, the usual "nearly empty" sign.
 * Before the first reading only the empty outline is shown, never a dash. */
static void battery_status(int value) {
    bool valid=value>=0&&value<=100;
    lv_obj_t *body=box(184,10,33,15,BG,0);
    lv_obj_set_style_radius(body,2,0);
    lv_obj_set_style_border_width(body,2,0);
    lv_obj_set_style_border_color(body,lv_color_hex(INK),0);
    lv_obj_set_style_border_opa(body,LV_OPA_COVER,0);
    box(217,14,4,7,INK,0);
    uint32_t charge=simple_theme()?(ui_theme==P_THEME_PINK?0x2f9b57:0xa4ef57):LIME;
    if(last_charging){
        const lv_point_precise_t bolt[]={{9,0},{2,6},{9,6},{2,12}};
        stroke(195,11,bolt,4,charge,3);return;
    }
    if(!valid)return;
    bool low=value<=20;
    int lit=low?1:(value+24)/25;
    uint32_t full=simple_theme()?0xa4ef57:LIME;
    for(int i=0;i<4;i++) box(188+i*7,14,5,7,i<lit?(low?0xff3b30:full):LINE,0);
}
static void header(const char *title,int battery) {
    if(simple_theme()){
        text(22,8,146,"AI PASSPORT",&p_font_16,ui_theme==P_THEME_PINK?INK:0x9de1ad,LV_TEXT_ALIGN_LEFT);
        battery_status(battery);box(14,31,212,1,LINE,0);
        text(17,37,206,title,&p_font_24,INK,LV_TEXT_ALIGN_CENTER);return;
    }
    outer_frame();
    const lv_point_precise_t rail[]={{7,0},{7,34},{0,41}};stroke(228,237,rail,3,PINK,2);
    text(24,8,146,"AI PASSPORT",&p_font_16,CYAN,LV_TEXT_ALIGN_LEFT);
    battery_status(battery);
    const lv_point_precise_t divider[]={{0,3},{8,3},{12,0},{216,0},{224,5}};stroke(8,28,divider,5,CYAN,1);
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
    lv_point_t lsz;lv_text_get_size(&lsz,label,&p_font_20,0,2,w-pad-(centered?3:5),LV_TEXT_FLAG_NONE);
    const lv_font_t *bf=(!strchr(label,'\n')&&lsz.y>p_font_20.line_height+4)?&p_font_16:&p_font_20;
    int label_height=bf->line_height;
    if(strchr(label,'\n'))label_height=2*label_height+2;
    lv_obj_t *label_obj=text(x+pad,y+(h-label_height)/2,w-pad-(centered?3:5),label,bf,selected?SELECTED_INK:INK,centered?LV_TEXT_ALIGN_CENTER:LV_TEXT_ALIGN_LEFT);
    if(action_count<12){actions[action_count].label=label_obj;actions[action_count].top=y;actions[action_count++].height=h;}
}
static void row(unsigned i,unsigned focus,int y,int h,const char *label){button_at(17,y,206,h,i==focus,label,false);}
static void nav_hint(const p_model_t *m){footer(TR(m,"上中切换 · 下键确认","UP/MID · OK"));}
static void compact_header(const p_model_t *m,const char *title,bool back,bool linked) {
    if(!simple_theme())outer_frame();
    text(24,8,146,"AI PASSPORT",&p_font_16,ui_theme==P_THEME_PINK?INK:ui_theme==P_THEME_GREEN?0x9de1ad:CYAN,LV_TEXT_ALIGN_LEFT);
    battery_status(last_battery);
    if(linked)text(14,40,67,TR(m,TR(m,"已连接","Connected"),"Linked"),&p_font_20,CYAN,LV_TEXT_ALIGN_LEFT);
    else button_at(14,35,64,32,back,TR(m,"返回","Back"),true);
    lv_point_t tsz;lv_text_get_size(&tsz,title,&p_font_24,0,2,140,LV_TEXT_FLAG_NONE);
    bool fit20=tsz.y>28;
    text(82,fit20?39:34,140,title,fit20?&p_font_20:&p_font_24,INK,LV_TEXT_ALIGN_RIGHT);
    box(17,70,205,1,LINE,0);
}
static void compact_title(const p_model_t *m,const char *title,bool back){compact_header(m,title,back,false);}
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
/* Maze + ball mark for Cyberpunk home tile and sensor status screens. */
static void maze_mark(int x,int y,bool dim) {
    uint32_t wall=dim?MUTED:CYAN,ball=dim?MUTED:PINK,goal=dim?MUTED:LIME;
    lv_obj_t *f=box(x,y,40,36,BG,5);
    lv_obj_set_style_border_width(f,2,0);
    lv_obj_set_style_border_color(f,lv_color_hex(wall),0);
    box(x+2,y+16,16,2,wall,0);
    box(x+16,y+8,2,10,wall,0);
    box(x+26,y+2,2,17,wall,0);
    box(x+14,y+25,13,2,wall,0);
    box(x+6,y+6,7,7,ball,4);
    lv_obj_t *g=box(x+27,y+22,8,8,BG,4);
    lv_obj_set_style_border_width(g,2,0);
    lv_obj_set_style_border_color(g,lv_color_hex(goal),0);
}
/* Tilt Maze (3) needs the QMI8658A; a standard board shows it dimmed. */
static bool motion_tile(const p_model_t *m,unsigned i){return m->standard_hw && i==3;}
static void home(const p_model_t *m,int battery,uint64_t now) {
    header(m->standard_hw?TR(m,"即刻开玩","Ready to Play"):"Motion Play",battery);
    if(ui_theme==P_THEME_PINK){theme_icon(P_ICON_STAR,30,44,PINK);theme_icon(P_ICON_STAR,198,44,PINK);}
    const char *names[]={
        m->standard_hw?TR(m,"答案之书","Answers"):TR(m,"灵感摇签","Fortune"),
        TR(m,"名片相册","Badge"),
        TR(m,TR(m,"番茄钟","Pomodoro"),"Pomodoro"),
        m->standard_hw?TR(m,"重力迷宫","Tilt Maze"):TR(m,"重力迷宫","Game"),
        m->standard_hw?TR(m,"小熊跑酷","Game"):TR(m,"体感手柄","Gamepad"),
        TR(m,TR(m,"更多玩法","More"),"More")
    };
    const lv_image_dsc_t *icons[]={NULL,&p_art_nav_card,&p_art_nav_timer,
        NULL,NULL,&p_art_nav_video};
    static const unsigned symbols[]={0,P_ICON_PHOTO,P_ICON_TOMATO,P_ICON_MAZE,0,P_ICON_MORE};
    const lv_font_t *nf=&p_font_20;
    for(unsigned i=0;i<6;i++){
        lv_point_t nsz;lv_text_get_size(&nsz,names[i],&p_font_20,0,2,102,LV_TEXT_FLAG_NONE);
        if(nsz.y>p_font_20.line_height+4){nf=&p_font_16;break;}
    }
    for(unsigned i=0;i<6;i++){
        int x=13+(int)(i%2)*110,y=simple_theme()?72+(int)(i/2)*73:67+(int)(i/2)*75;
        bool selected=i==m->focus;
        bool dim=motion_tile(m,i)&&!(simple_theme()&&selected);
        lv_obj_t *fortune_art;
        if(simple_theme()){
            panel(x,y,104,69,selected);
            if(i==4){if(m->standard_hw)art(x+20,y-1,&p_art_runner_bear);else controller_mark(x+32,y+4,selected?SELECTED_INK:dim?MUTED:INK,selected?SELECTED_INK:dim?MUTED:PINK);}
            else if(i)home_symbol(symbols[i],x+34,y+5,selected);
            else if(m->standard_hw){art(x+26,y+0,&p_art_answer_book);}
            else {fortune_art=art(x+32,y+2,&p_fortune_icon[ui_theme]);if(dim)lv_obj_set_style_image_opa(fortune_art,LV_OPA_40,0);}
        }else {
            if(i==4){if(m->standard_hw)art(x+20,y,&p_art_runner_bear);else controller_mark(x+32,y+5,dim?MUTED:CYAN,dim?MUTED:PINK);}
            else if(i==3){maze_mark(x+32,y+5,dim);}
            else if(i)art(x+20,y-2,icons[i]);
            else if(m->standard_hw){art(x+26,y+1,&p_art_answer_book);}
            else {fortune_art=art(x+32,y+3,&p_fortune_icon[ui_theme]);if(dim)lv_obj_set_style_image_opa(fortune_art,LV_OPA_40,0);}
            panel(x,y,104,72,selected);
        }
        text(x+1,y+(simple_theme()?45:47)+(nf==&p_font_16?2:0),102,names[i],nf,simple_theme()&&selected?SELECTED_INK:dim?MUTED:INK,LV_TEXT_ALIGN_CENTER);
    }
    const char *hint=motion_tile(m,m->focus)?TR(m,"此项需要 Motion 版","Requires Motion Edition"):TR(m,"上中切换 · 下键确认","UP/MID · BOT OK");
    if(m->storage_error)footer(TR(m,"进度暂未保存","Progress not saved"));
    else if(m->timer_state==P_TIMER_RUNNING){
        char hint[64];unsigned s=(p_remaining(m,now)+999)/1000;
        snprintf(hint,sizeof(hint),"%s %02u:%02u · %s",m->phase==P_FOCUS?TR(m,"专注中","Focus"):TR(m,"休息中","Break"),s/60,s%60,TR(m,"下键进入","Bottom: Open"));
        footer(hint);
    }else if(simple_theme()){
        box(18,292,204,24,ui_theme==P_THEME_GREEN?0x183b2a:0xefdaeb,12);
        text(33,295,174,hint,&p_font_16,INK,LV_TEXT_ALIGN_CENTER);
        if(ui_theme==P_THEME_PINK){theme_icon(P_ICON_STAR,23,298,PINK);theme_icon(P_ICON_STAR,205,298,PINK);}
    }else footer(hint);
}

static void welcome(const p_model_t *m,int battery) {
    header(TR(m,"欢迎体验","Welcome"),battery);
    if(ui_theme==P_THEME_PINK){theme_icon(P_ICON_STAR,30,44,PINK);theme_icon(P_ICON_STAR,198,44,PINK);}
    lv_obj_t *card_bg=box(44,72,152,98,PALE,10);
    lv_obj_set_style_border_width(card_bg,2,0);
    lv_obj_set_style_border_color(card_bg,lv_color_hex(CYAN),0);
    box(56,102,64,6,CYAN,2);
    box(114,82,6,26,CYAN,2);
    box(144,102,40,6,CYAN,2);
    box(84,132,78,6,CYAN,2);
    box(122,132,6,26,CYAN,2);
    box(64,83,12,12,PINK,6);
    lv_obj_t *trap=box(100,146,12,12,0x05070e,6);
    lv_obj_set_style_border_width(trap,2,0);
    lv_obj_set_style_border_color(trap,lv_color_hex(PINK),0);
    lv_obj_t *goal=box(164,142,16,16,BG,8);
    lv_obj_set_style_border_width(goal,2,0);
    lv_obj_set_style_border_color(goal,lv_color_hex(LIME),0);
    box(169,147,6,6,LIME,3);
    text(14,182,212,TR(m,"倾斜机身滚动小球，\n避开陷阱到达终点","Tilt to roll the ball\nand reach the goal"),&p_font_20,INK,LV_TEXT_ALIGN_CENTER);
    button_at(17,246,206,40,true,TR(m,"开始游戏","Start"),true);
    footer(TR(m,"点击右侧最下方按钮","Press bottom key"));
}

/* Shown when the shake or controller page has no sensor. A standard board is
 * told plainly it needs the Motion edition; a Motion board whose sensor stopped
 * answering is told to wait or restart, since the worker keeps retrying. */
#define MOTION_NEEDED(m) TR(m,"需要 Motion 版","Motion Only")
#define NO_SENSOR(m) TR(m,"这台设备没有体感传感器","No motion sensor on this unit")
#define SENSOR_SILENT(m) TR(m,"体感传感器未响应","Sensor not responding")
#define SENSOR_RETRY(m) TR(m,"稍候重试，或重启设备","Retry or reboot device")

static unsigned fortune_stage(const p_model_t *m){
    if(m->standard_hw)return (unsigned)m->ab.state;
    return m->fortune.revealed?2u:m->fortune.drawn?1u:0u;
}
static void shake_frame(unsigned ms, bool onboarding) {
    static const int8_t dx[]={0,-4,-8,-4,0,5,9,4};
    static const int8_t dy[]={0,-3,0,-2,0,-3,0,-1};
    /* The hint tracks progress, so a pause mid-shake reads as "keep going". */
    const char *hints[]={ui_lang==P_LANG_EN?"Shake Fortune":"摇一摇抽签",ui_lang==P_LANG_EN?"Keep shaking...":"继续摇…",ui_lang==P_LANG_EN?"Almost there...":"快出签了…"};
    unsigned pose=(ms/62)%8;
    lv_obj_set_pos(jar_image,70+dx[pose],(onboarding ? 103 : 106)+dy[pose]);
    lv_obj_set_width(shake_fill,ms?1+(int)(ms*181/P_FORTUNE_TARGET_MS):1);
    if(ms)lv_obj_remove_flag(shake_fill,LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(shake_fill,LV_OBJ_FLAG_HIDDEN);
    unsigned hint=!ms?0u:ms*10u<P_FORTUNE_TARGET_MS*6u?1u:2u;
    if(hint!=shown_hint){lv_label_set_text(shake_hint,hints[hint]);shown_hint=hint;}
    shown_jar_ms=ms;
}
/* The stick climbs out of the jar mouth, pauses, then opens into the slip the
 * answer is printed on; the reveal lands on exactly that rectangle. */
enum {STICK_RISE_MS=800,SLIP_OPEN_AT=950,SLIP_OPEN_MS=600};
_Static_assert(SLIP_OPEN_AT+SLIP_OPEN_MS<P_FORTUNE_DRAW_MS,"The open slip must rest before the answer appears");
static unsigned eased(uint64_t age,unsigned from,unsigned length,bool out) {
    if(age<=from)return 0;
    if(age>=from+length)return 1000;
    unsigned t=(unsigned)(age-from)*1000u/length,left=1000u-t;
    if(out)return 1000u-left*left/1000u*left/1000u;
    return t<500u?4u*t*t/1000u*t/1000u:1000u-4u*left*left/1000u*left/1000u;
}
static int lerp(int from,int to,unsigned permille){return from+(to-from)*(int)permille/1000;}
static void drawn_frame(const p_model_t *m,uint64_t now) {
    if(m->standard_hw){
        uint64_t age=now>m->ab.started_ms?now-m->ab.started_ms:0;
        int open=(int)eased(age,0,820u,false);
        if(open==shown_open)return;
        shown_open=open;
        int w=lerp(207,1,(unsigned)open);
        if(drawn_slip){lv_obj_set_width(drawn_slip,w);lv_obj_set_x(drawn_slip,223-w);}
        return;
    }
    uint64_t age=now>m->fortune_drawn_at?now-m->fortune_drawn_at:0;
    int y=lerp(stick_from,stick_to,eased(age,0,STICK_RISE_MS,true));
    if(y!=shown_stick_y){lv_obj_set_y(drawn_stick,y);shown_stick_y=y;}
    int open=(int)eased(age,SLIP_OPEN_AT,SLIP_OPEN_MS,false);
    if(open==shown_open)return;
    shown_open=open;
    if(!open){lv_obj_add_flag(drawn_slip,LV_OBJ_FLAG_HIDDEN);lv_obj_remove_flag(drawn_stick,LV_OBJ_FLAG_HIDDEN);}
    else {lv_obj_remove_flag(drawn_slip,LV_OBJ_FLAG_HIDDEN);lv_obj_add_flag(drawn_stick,LV_OBJ_FLAG_HIDDEN);}
    int top=72+stick_to;
    lv_obj_set_pos(drawn_slip,lerp(109,17,(unsigned)open),lerp(top,84,(unsigned)open));
    lv_obj_set_size(drawn_slip,lerp(22,206,(unsigned)open),lerp(stick_mouth-top,151,(unsigned)open));
    lv_obj_set_style_radius(drawn_slip,lerp(4,8,(unsigned)open),0);
    lv_obj_set_style_image_opa(jar_image,(lv_opa_t)(255*(1000-open)/1000),0);
}
#define BOOK_NIGHT  0x100E31
#define BOOK_INDIGO 0x29205D
#define BOOK_VIOLET 0x514284
#define BOOK_GOLD   0xEAC77D
#define BOOK_PAPER  0xFFF1D2
#define BOOK_BROWN  0x695137

static lv_obj_t *book_shape(int x,int y,int w,int h,uint32_t fill,uint32_t edge,int border,int radius) {
    lv_obj_t *s=box(x,y,w,h,fill,radius);
    lv_obj_set_style_border_color(s,lv_color_hex(edge),0);
    lv_obj_set_style_border_width(s,border,0);
    return s;
}
static void book_star(int x,int y,int r,uint32_t color) {
    box(x-r,y,2*r+1,1,color,0);
    box(x,y-r,1,2*r+1,color,0);
}
static void book_mic(int x,int y,uint32_t color) {
    box(x+12,y+4,12,21,color,6);
    box(x+7,y+16,2,11,color,1);
    box(x+27,y+16,2,11,color,1);
    box(x+7,y+26,22,2,color,1);
    box(x+17,y+28,2,7,color,0);
    box(x+11,y+35,14,2,color,1);
}
static int ab_ring_diameter(const p_model_t *m,uint64_t now) {
    int base=114+(int)(m->ab.level*30u/1000u);
    int tri=(int)((now/35u)%24u);
    if(tri>12)tri=24-tri;
    int d=base+tri;
    if(d>152)d=152;
    if(d<112)d=112;
    return d;
}
static void ab_listen_tick(const p_model_t *m,uint64_t now) {
    if(!ab_ring_outer)return;
    int d=ab_ring_diameter(m,now);
    if(d==shown_ab_d)return;
    shown_ab_d=d;
    lv_obj_set_size(ab_ring_outer,d,d);
    lv_obj_set_pos(ab_ring_outer,120-d/2,118-d/2);
    lv_obj_set_style_radius(ab_ring_outer,d/2,0);
}
static void answer_book(const p_model_t *m,uint64_t now) {
    box(0,0,240,320,BOOK_NIGHT,0);
    text(16,15,208,"THE BOOK OF ANSWERS",&p_font_16,BOOK_GOLD,LV_TEXT_ALIGN_CENTER);
    static const uint8_t stars[][3]={{14,55,3},{225,77,2},{14,148,2},{224,170,3},{15,229,2},{224,237,2}};
    for(unsigned i=0;i<sizeof stars/sizeof stars[0];i++)
        book_star(stars[i][0],stars[i][1],stars[i][2],i%2?BOOK_VIOLET:BOOK_GOLD);
    if(m->ab.state==P_AB_LISTENING) {
        int d=ab_ring_diameter(m,now);
        shown_ab_d=d;
        ab_ring_outer=book_shape(120-d/2,118-d/2,d,d,BOOK_VIOLET,BOOK_GOLD,2,d/2);
        lv_obj_set_style_bg_opa(ab_ring_outer,LV_OPA_40,0);
        book_shape(70,68,100,100,BOOK_INDIGO,BOOK_GOLD,2,50);
        book_mic(102,99,BOOK_GOLD);
        center(204,TR(m,"我在听，慢慢说","Listening..."),&p_font_20,BOOK_PAPER);
        center(234,TR(m,"至少两秒 · 说完松开上键","Hold 2s+, release to ask"),&p_font_16,0xC7BCD8);
        book_shape(30,272,180,34,BOOK_INDIGO,BOOK_GOLD,1,8);
        text(34,280,172,TR(m,"正在聆听你的声音…","Recording question..."),&p_font_16,BOOK_GOLD,LV_TEXT_ALIGN_CENTER);
        return;
    }
    if(m->ab.state==P_AB_TOO_SHORT || m->ab.state==P_AB_NO_VOICE) {
        bool short_err=m->ab.state==P_AB_TOO_SHORT;
        book_shape(72,62,96,96,BOOK_INDIGO,BOOK_GOLD,2,48);
        book_mic(102,91,BOOK_GOLD);
        center(174,short_err?TR(m,"再说完整一点","Speak a bit longer"):TR(m,"暂时没听见声音","Didn't catch voice"),&p_font_20,BOOK_PAPER);
        center(206,short_err?TR(m,"按住上键 2 秒以上\n再松开翻看答案","Hold Top key 2+ sec\nthen release for answer"):
            TR(m,"按住上键时请轻声\n说出你的问题","Ask your question aloud\nwhile holding Top"),&p_font_16,0xC7BCD8);
        book_shape(20,272,200,34,BOOK_INDIGO,BOOK_VIOLET,1,8);
        text(24,280,192,TR(m,"按住上键重问 · 下键返回","Hold Top · Bot Back"),&p_font_16,0xC7BCD8,LV_TEXT_ALIGN_CENTER);
        return;
    }
    if(m->ab.state==P_AB_ANSWER || m->ab.state==P_AB_PAGE_TURN) {
        book_shape(22,56,204,182,0x080721,0x080721,0,7);
        book_shape(18,50,206,182,0xCCAF7E,BOOK_GOLD,1,6);
        lv_obj_t *pg=book_shape(16,46,208,182,BOOK_PAPER,BOOK_GOLD,1,6);
        lv_obj_t *fr=box_in(pg,8,8,192,166,BOOK_PAPER,2);
        lv_obj_set_style_border_color(fr,lv_color_hex(0xD8BD8B),0);
        lv_obj_set_style_border_width(fr,1,0);
        text(24,60,192,"A SIGN FOR YOU",&p_font_16,BOOK_BROWN,LV_TEXT_ALIGN_CENTER);
        book_star(120,86,4,0xAD874D);
        if(m->ab.state==P_AB_ANSWER) {
            const char *answer=(m->lang==P_LANG_EN?p_answers_en:p_answers)[m->ab.answer_index%p_answer_count];
            unsigned count=0;
            for(const unsigned char *p=(const unsigned char*)answer;*p;p++)if((*p&0xc0)!=0x80)count++;
            char display[64];
            if(m->lang==P_LANG_ZH && count>6){
                const unsigned char *split=(const unsigned char*)answer;unsigned chars=0;
                while(*split&&chars<(count+1)/2){split++;while((*split&0xc0)==0x80)split++;chars++;}
                const unsigned char *before=split-1,*after=split+1;
                while((*before&0xc0)==0x80)before--;
                while((*after&0xc0)==0x80)after++;
                static const char *const words[]={"自己","一个","一点","彼此","消化","朋友","时间","问题","需要","标准","方向","选择","想法","考虑","经验","感受","机会","节奏","喜欢","支持","行动","答案","愿意","清楚","现在","今天","明天","不必","可以","温柔"};
                size_t pair_bytes=(size_t)(after-before);
                for(unsigned i=0;i<sizeof words/sizeof *words;i++)if(strlen(words[i])==pair_bytes&&!memcmp(before,words[i],pair_bytes)){split=before;break;}
                snprintf(display,sizeof display,"%.*s\n%s",(int)(split-(const unsigned char*)answer),answer,(const char*)split);
            }else snprintf(display,sizeof display,"%s",answer);
            const lv_font_t *af=&p_font_answers_32;
            lv_point_t size;lv_text_get_size(&size,display,af,0,2,180,LV_TEXT_FLAG_NONE);
            if(size.y>108){
                af=m->lang==P_LANG_EN?&p_font_24:&p_font_20;
                lv_text_get_size(&size,display,af,0,2,180,LV_TEXT_FLAG_NONE);
            }
            int ty=153-size.y/2;if(ty<100)ty=100;if(ty+size.y>210)ty=210-size.y;
            text(30,ty,180,display,af,BOOK_BROWN,LV_TEXT_ALIGN_CENTER);
            book_star(120,214,3,0xAD874D);
            text(10,240,220,TR(m,"把这一页，留给心里的你","Keep this sign for yourself"),&p_font_16,0xC7BCD8,LV_TEXT_ALIGN_CENTER);
            book_shape(14,272,134,34,BOOK_GOLD,BOOK_GOLD,0,8);
            text(18,280,126,TR(m,"按住上键再问","Hold Top: Again"),&p_font_16,BOOK_NIGHT,LV_TEXT_ALIGN_CENTER);
            book_shape(154,272,72,34,BOOK_INDIGO,BOOK_VIOLET,1,8);
            text(158,280,64,TR(m,"下键返回","Back"),&p_font_16,BOOK_PAPER,LV_TEXT_ALIGN_CENTER);
        }else {
            shown_open=-1;
            drawn_slip=book_shape(16,47,207,180,BOOK_INDIGO,BOOK_GOLD,1,4);
            drawn_frame(m,now);
            center(248,TR(m,"星光正在翻开这一页…","Turning the page..."),&p_font_20,BOOK_GOLD);
        }
        return;
    }
    book_shape(42,48,162,178,0x090923,0x090923,0,7);
    book_shape(39,42,160,177,0xC8AA76,BOOK_GOLD,1,5);
    book_shape(37,40,158,174,BOOK_INDIGO,BOOK_GOLD,1,5);
    box(44,41,1,172,BOOK_VIOLET,0);
    (void)book_shape(51,53,132,147,BOOK_INDIGO,0x9E814E,1,2);
    book_star(117,68,5,BOOK_GOLD);
    text(62,86,110,TR(m,"答案\n之书","BOOK OF\nANSWERS"),&p_font_20,BOOK_PAPER,LV_TEXT_ALIGN_CENTER);
    text(48,172,138,"ASK THE STARS",&p_font_16,BOOK_GOLD,LV_TEXT_ALIGN_CENTER);
    book_star(36,37,4,BOOK_GOLD);book_star(194,217,4,BOOK_GOLD);
    center(234,TR(m,"按住上键提问，说完松开","Hold Top key & ask aloud"),&p_font_16,0xC7BCD8);
    book_shape(14,272,134,34,BOOK_GOLD,BOOK_GOLD,0,8);
    text(18,280,126,TR(m,"按住上键提问","Hold Top: Ask"),&p_font_16,BOOK_NIGHT,LV_TEXT_ALIGN_CENTER);
    book_shape(154,272,72,34,BOOK_INDIGO,BOOK_VIOLET,1,8);
    text(158,280,64,TR(m,"下键返回","Back"),&p_font_16,BOOK_PAPER,LV_TEXT_ALIGN_CENTER);
}
static void fortune(const p_model_t *m,uint64_t now) {
    if(m->standard_hw){answer_book(m,now);return;}
    bool result=m->fortune.revealed;
    bool drawn=m->fortune.drawn && !result;
    bool onboarding=m->fortune.tutorial;
    const char *title=m->standard_hw?TR(m,"答案之书","Answer Book"):(result?TR(m,"幸运签","Fortune"):TR(m,"灵感摇签","Fortune"));
    if(onboarding)header(title,last_battery);
    else compact_title(m,title,(!result&&!drawn&&!m->standard_hw)||m->focus==1);
    if(result) {
        uint32_t paper=ui_theme==P_THEME_GREEN?0xe4f2d8:ui_theme==P_THEME_PINK?0xffe8ef:0xffeac0;
        uint32_t ink=ui_theme==P_THEME_GREEN?0x183e31:ui_theme==P_THEME_PINK?0x67314b:0x432f42;
        uint32_t seal=ui_theme==P_THEME_GREEN?0x257957:ui_theme==P_THEME_PINK?0xaf4775:0xa84935;
        box(17,84,206,151,paper,8);
        box(24,91,192,2,seal,0);box(24,224,192,2,seal,0);
        for(unsigned i=0;i<2;i++){box(13+(int)i*206,143,9,16,BG,6);}
        const char *answer=(m->lang==P_LANG_EN?p_answers_en:p_answers)[m->fortune.index%p_answer_count];
        unsigned count=0;
        for(const unsigned char *p=(const unsigned char*)answer;*p;p++)if((*p&0xc0)!=0x80)count++;
        char display[64];
        if(m->lang==P_LANG_ZH && count>6){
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
            button_at(13,252,124,36,m->focus==0,TR(m,"再抽一次","Draw Again"),true);
            button_at(143,252,84,36,m->focus==1,TR(m,"进入首页","Home"),true);
        }else button_at(27,251,186,38,m->focus==0,TR(m,"再抽一次","Draw Again"),true);
        nav_hint(m);
    } else if(drawn) {
        int jar_y=onboarding?103:106;
        uint32_t paper=ui_theme==P_THEME_GREEN?0xe4f2d8:ui_theme==P_THEME_PINK?0xffe8ef:0xffeac0;
        uint32_t seal=ui_theme==P_THEME_GREEN?0x257957:ui_theme==P_THEME_PINK?0xaf4775:0xa84935;
        jar_image=lv_image_create(root);lv_image_set_src(jar_image,&p_fortune_jar[ui_theme]);
        lv_obj_set_pos(jar_image,70,jar_y);
        /* Clipped at the rim, the chosen stick rises in front of the others. */
        stick_mouth=jar_y+67;
        lv_obj_t *mouth=box(0,72,240,stick_mouth-72,0,0);
        lv_obj_set_style_bg_opa(mouth,LV_OPA_TRANSP,0);
        stick_from=stick_mouth-72;stick_to=10;shown_stick_y=INT32_MIN;shown_open=-1;
        drawn_stick=box_in(mouth,109,stick_from,22,104,paper,4);
        box_in(drawn_stick,0,0,22,24,seal,4);
        box_in(drawn_stick,5,32,12,2,seal,0);
        drawn_slip=box(109,72+stick_to,22,stick_mouth-72-stick_to,paper,4);
        drawn_frame(m,now);
        center(257,TR(m,"签已摇出","Drawn!"),&p_font_20,CYAN);
        box(27,291,186,10,ui_theme==P_THEME_GREEN?0x315440:ui_theme==P_THEME_PINK?0xe7c5d6:LINE,5);
        box(29,293,182,6,CYAN,3);
    } else {
        bool available=m->standard_hw || m->sensor!=P_SENSOR_MISSING;
        if(available)center(onboarding?68:78,TR(m,"先想好你的问题","Think of a question"),&p_font_20,INK);
        jar_image=lv_image_create(root);lv_image_set_src(jar_image,&p_fortune_jar[ui_theme]);
        lv_obj_set_pos(jar_image,70,onboarding?103:106);
        if(m->standard_hw){
            button_at(27,251,186,38,m->focus==0,TR(m,"翻看答案","Get Answer"),true);
            nav_hint(m);
        }else if(available){
            shake_hint=text(20,257,200,TR(m,"摇一摇抽签","Shake Fortune"),&p_font_20,INK,LV_TEXT_ALIGN_CENTER);shown_hint=0;
            box(27,291,186,10,ui_theme==P_THEME_GREEN?0x315440:ui_theme==P_THEME_PINK?0xe7c5d6:LINE,5);
            shake_fill=box(29,293,1,6,CYAN,3);
            shown_jar_ms=UINT32_MAX;
            shake_frame(m->fortune.progress_ms,onboarding);
        }else {
            lv_obj_set_style_image_opa(jar_image,LV_OPA_40,0);
            if(m->standard_hw){
                center(254,MOTION_NEEDED(m),&p_font_20,CYAN);
                center(280,NO_SENSOR(m),&p_font_16,MUTED);
            }else if(onboarding){
                center(257,SENSOR_SILENT(m),&p_font_20,INK);
                center(288,TR(m,"稍后自动跳过","Skipping soon"),&p_font_16,MUTED);
            }else {
                center(254,SENSOR_SILENT(m),&p_font_20,INK);
                center(280,SENSOR_RETRY(m),&p_font_16,MUTED);
            }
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
static const char *sync_state(const p_model_t *m){
    return card_info.decoding?TR(m,"正在处理照片","Processing photo"):card_info.receiving?TR(m,"正在接收","Receiving"):card_info.error?TR(m,"同步未成功","Sync failed"):card_info.connected?TR(m,"手机已连接","Phone linked"):card_info.ble_ready?TR(m,"蓝牙可连接","BLE ready"):TR(m,"蓝牙未就绪","BLE off");
}
/* The original card's status, portrait, copy and dock are independent of the
 * surrounding game's branded header. The return control is always top left. */
static void card_heading(const p_model_t *m,const char *title,bool back){
    button_at(16,10,62,32,back,TR(m,"返回","Back"),true);
    if(title)text(81,11,100,title,&p_font_20,INK,LV_TEXT_ALIGN_CENTER);
    if(!title)battery_status(last_battery);
    box(12,46,216,1,LINE,0);
}
static void card(const p_model_t *m) {
    card_heading(m,NULL,m->focus==2);
    const int mid=69;
    /* The portrait well is dark only in the dark theme. */
    if(simple_theme()){
        lv_obj_t *well=box(12,mid,96,156,PALE,corner_radius());
        lv_obj_set_style_border_width(well,1,0);lv_obj_set_style_border_color(well,lv_color_hex(LINE),0);
    }else box(12,mid,96,156,0x0e1512,0);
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
    lv_obj_t *bio=text(118,mid+68,116,intro[0]?intro:TR(m,"探索 AI 的无限可能","Explore AI"),&p_font_20,INK,LV_TEXT_ALIGN_LEFT);
    lv_obj_set_height(bio,87);lv_label_set_long_mode(bio,LV_LABEL_LONG_DOT);
    button_at(12,249,104,40,m->focus==0,TR(m,"修改名片","Edit"),true);
    button_at(124,249,104,40,m->focus==1,TR(m,"电子相册","Album"),true);
    footer(sync_state(m));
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
    if(!p_card_binding_url(link,sizeof link)){
        if(card_info.sn[0])snprintf(link,sizeof link,"https://ai-passport.folotoy.com/ai-passport/?s=%.24s",card_info.sn);
        else snprintf(link,sizeof link,"https://ai-passport.folotoy.com/ai-passport/");
    }
    if(link[0]){
        lv_obj_t *qr=lv_qrcode_create(root);
        lv_qrcode_set_size(qr,188);
        lv_qrcode_set_quiet_zone(qr,true);
        lv_qrcode_set_dark_color(qr,lv_color_black());
        lv_qrcode_set_light_color(qr,lv_color_white());
        encoded=lv_qrcode_update(qr,link,(uint32_t)strlen(link))==LV_RESULT_OK;
        if(encoded)lv_obj_set_pos(qr,26,y+2);else lv_obj_delete(qr);
    }
    /* Last-resort fallback only if QR allocation fails. */
    if(!encoded)art(24,y,&p_art_minicode);
}
static void card_connect(const p_model_t *m){
    card_heading(m,TR(m,"修改名片","Edit Badge"),!m->card_connection_dialog);
    if(!m->card_connection_dialog){
        card_code(50);
        text(24,252,192,TR(m,"扫描二维码，\n用 APP/小程序\n修改名片信息。","Scan QR with App\nto edit your badge."),&p_font_16,INK,LV_TEXT_ALIGN_CENTER);
    }
    if(m->card_connection_dialog){
        /* Opaque dialog avoids translucent full-screen layers on the C3. */
        box(12,88,216,174,BG,simple_theme()?corner_radius():0);
        cut_frame(12,88,216,174,CYAN,2);
        text(20,106,200,TR(m,"已连接","Connected"),&p_font_24,INK,LV_TEXT_ALIGN_CENTER);
        button_at(28,151,184,39,m->focus==0,TR(m,"返回名片","Back to Badge"),true);
        button_at(28,205,184,39,m->focus==1,TR(m,"取消","Cancel"),true);
    }
}
static void album(const p_model_t *m){
    p_card_image_t photo={0};
    if(card_info.has_photo&&p_card_photo_acquire(&photo)){
      if(describe_image(&photo,&photo_dsc)){
        photo_lease=photo.generation;
        art((240-(int)photo.width)/2,(320-(int)photo.height)/2,&photo_dsc);
        if(m->album_controls_visible)button_at(16,12,64,32,true,TR(m,"返回","Back"),true);
        return;
      } else p_card_photo_release(photo.generation);
    }
    card_heading(m,TR(m,"电子相册","Album"),true);
    card_code(50);
    center(250,TR(m,"目前没有照片","No photos yet"),&p_font_20,INK);
    text(24,274,192,TR(m,"扫码连接 APP/小程序\n传输照片","Scan QR with App\nto upload photos"),&p_font_16,CYAN,LV_TEXT_ALIGN_CENTER);
}
static void timer(const p_model_t *m,uint64_t now) {
    compact_title(m,m->timer_state==P_TIMER_RUNNING?(m->phase==P_FOCUS?TR(m,"正在专注","Focusing"):TR(m,"正在休息","Resting")):m->timer_state==P_TIMER_PAUSED?TR(m,"计时暂停","Paused"):TR(m,"番茄钟","Pomodoro"),m->focus==3);
    char buf[48];unsigned sec=(p_remaining(m,now)+999)/1000;
    snprintf(buf,sizeof buf,"%02u:%02u",sec/60,sec%60);center(74,buf,&p_font_64,CYAN);
    cut_frame(26,152,188,10,CYAN,1);
    uint32_t total=m->timer_state==P_TIMER_IDLE?p_phase_duration(m):m->timer_cycle_ms,rem=p_remaining(m,now);
    unsigned filled=total&&total>=rem?(unsigned)((uint64_t)(total-rem)*16/total):0;
    for(unsigned i=0;i<16;i++)box(31+(int)i*11,155,8,4,i<filled?LIME:LINE,0);
    const char *action=m->timer_state==P_TIMER_RUNNING?TR(m,"暂停计时","Pause"):m->timer_state==P_TIMER_PAUSED?TR(m,"继续计时","Resume"):m->phase==P_FOCUS?TR(m,"开始专注","Start Focus"):TR(m,"开始休息","Start Break");
    row(0,m->focus,171,35,action);row(1,m->focus,212,35,TR(m,"重置计时","Reset"));row(2,m->focus,253,35,TR(m,"调整时长","Duration"));
    if(m->storage_error)footer(TR(m,"设置暂未保存","Not saved"));
    else if(m->sensor==P_SENSOR_READY)
        footer(m->timer_state==P_TIMER_RUNNING?TR(m,"屏幕扣下熄屏 · 翻开查看","Flip: sleep/wake"):
               m->timer_state==P_TIMER_PAUSED?(m->phase==P_FOCUS?TR(m,"屏幕扣下继续专注","Flip down: resume"):TR(m,"屏幕扣下继续休息","Flip down: resume")):
               m->phase==P_FOCUS?TR(m,"屏幕扣下开始专注","Flip down: focus"):TR(m,"屏幕扣下开始休息","Flip down: break"));
    else nav_hint(m);
}
static void timer_settings(const p_model_t *m) {
    bool focus=m->page==P_TIMER_FOCUS;char s[64];
    if(m->page==P_TIMER_SETTINGS) {
        compact_title(m,TR(m,"调整时长","Duration"),m->focus==2);
        bool started=m->timer_state==P_TIMER_RUNNING||m->timer_state==P_TIMER_PAUSED;
        center(84,started?TR(m,"本轮不变，下轮生效","Applies next round"):TR(m,"选中一项进入调整","Select to adjust"),&p_font_20,MUTED);
        snprintf(s,sizeof s,TR(m,"专注  %u 分钟","Focus  %u min"),m->focus_minutes);row(0,m->focus,130,40,s);
        snprintf(s,sizeof s,TR(m,"休息  %u 分钟","Break  %u min"),m->break_minutes);row(1,m->focus,180,40,s);
        nav_hint(m);
        return;
    }
    /* No focus to move: the three keys map straight to minus, plus and save. */
    compact_title(m,focus?TR(m,"专注时长","Focus Time"):TR(m,"休息时长","Break Time"),false);
    snprintf(s,sizeof s,"%u",focus?m->timer_draft_focus_minutes:m->timer_draft_break_minutes);
    center(78,s,&p_font_64,CYAN);
    center(150,focus?TR(m,"分钟（1 至 120）","Minutes (1-120)"):TR(m,"分钟（1 至 60）","Minutes (1-60)"),&p_font_20,MUTED);
    const char *keys[]={TR(m,"上键","TOP"),TR(m,"中键","MID"),TR(m,"下键","BOT")};
    const char *act_labels[]={TR(m,"减少","Less"),TR(m,"增加","More"),TR(m,"保存","Save")};
    for(int i=0;i<3;i++){
        int y=186+i*34;
        button_at(17,y,206,30,i==2,"",false);
        text(31,y+3,64,keys[i],&p_font_20,i==2?SELECTED_INK:MUTED,LV_TEXT_ALIGN_LEFT);
        text(95,y+3,114,act_labels[i],&p_font_20,i==2?SELECTED_INK:INK,LV_TEXT_ALIGN_RIGHT);
    }
    footer(TR(m,"每按一下 1 分钟 · 按住快调","Tap: 1m · Hold: fast"));
}
/* The cyber tomato is an opaque pixel-art tile drawn for the dark theme. Light
 * and green themes get the same theme-tinted tomato as their home screen, on a
 * round badge, so no dark square shows through. */
static void tomato_badge(int x,int y) {
    if(!simple_theme()){art(x,y,&p_art_tomato_64);return;}
    lv_obj_t *o=box(x-4,y-4,72,72,PALE,36);
    lv_obj_set_style_border_width(o,1,0);lv_obj_set_style_border_color(o,lv_color_hex(LINE),0);
    theme_icon(P_ICON_TOMATO_FILL,x+14,y+14,ui_theme==P_THEME_PINK?0xd85891:0xff6f61);
    theme_icon(P_ICON_TOMATO_LEAF,x+14,y+14,ui_theme==P_THEME_PINK?0x70b475:0x62efac);
}
static void alarm(const p_model_t *m) {
    compact_title(m,m->phase==P_FOCUS?TR(m,"专注完成","Focus Done"):TR(m,"休息结束","Break Done"),m->focus==2);tomato_badge(88,80);
    center(152,m->audio_error?TR(m,"铃声暂不可用","Audio unavailable"):m->alarm_active?TR(m,"按任意键停止铃声","Press any key to stop"):TR(m,"准备好下一轮了吗","Ready for next round?"),&p_font_20,m->audio_error?LIME:INK);
    row(0,m->focus,198,38,m->phase==P_FOCUS?TR(m,"开始休息","Start Break"):TR(m,"开始专注","Start Focus"));
    row(1,m->focus,246,38,TR(m,"再来一轮","Restart"));
    if(m->sensor==P_SENSOR_READY)footer(m->phase==P_FOCUS?TR(m,"屏幕扣下开始休息","Flip down: break"):TR(m,"屏幕扣下开始专注","Flip down: focus"));
    else nav_hint(m);
}
static void reset(const p_model_t *m) {
    compact_title(m,TR(m,"重置计时","Reset"),m->focus==0);tomato_badge(88,82);
    char s[48];unsigned minutes=(unsigned)(p_phase_duration(m)/60000u);
    snprintf(s,sizeof s,TR(m,"计时回到 %02u:00","Reset to %02u:00"),minutes);
    center(160,s,&p_font_20,INK);
    center(190,m->sensor==P_SENSOR_READY?TR(m,"按开始或扣下再计时","Start or flip face-down"):TR(m,"按「开始」再计时","Press Start to begin"),&p_font_20,MUTED);
    row(1,m->focus,234,40,TR(m,"确认重置","Confirm Reset"));nav_hint(m);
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

static bool score_value(const char *s) {
    return strlen(s)<=6 && strchr(s,':') && strspn(s,"0123456789: ")==strlen(s);
}
/* Holding the bottom key is the one exit while a page owns the pad. The bar fills
 * from the hint to the exit, so a short game press never quits by surprise. */
static lv_obj_t *exit_fill;
static int exit_track;
static void exit_tick(const p_model_t *m,uint64_t now) {
    if(!exit_fill)return;
    uint64_t age=now>m->pad_hold_since?now-m->pad_hold_since:0;
    unsigned span=P_PAD_EXIT_MS-P_PAD_EXIT_HINT_MS,past=age>P_PAD_EXIT_HINT_MS?(unsigned)(age-P_PAD_EXIT_HINT_MS):0;
    if(past>span)past=span;
    lv_obj_set_width(exit_fill,1+(exit_track-1)*(int)past/(int)span);
}
static void exit_overlay(const p_model_t *m,uint64_t now,int w,int h) {
    int x=24,y=h/2-46,width=w-48;
    lv_obj_t *o=box(x,y,width,92,BG,10);
    lv_obj_set_style_border_width(o,2,0);lv_obj_set_style_border_color(o,lv_color_hex(PINK),0);
    text(x,y+16,width,TR(m,"继续按住退出…","Hold to exit..."),&p_font_20,INK,LV_TEXT_ALIGN_CENTER);
    exit_track=width-48;box(x+24,y+60,exit_track,8,LINE,4);
    exit_fill=box(x+24,y+60,1,8,PINK,4);exit_tick(m,now);
}

/* Page-described widget screen (PAD_CAP_WIDGETS, wire-compatible with Tideline).
 * The page picks widgets, labels, sources and grip; the device owns geometry, so a
 * new game needs no firmware update. Key cells sit beside the physical keys. */
static bool widget_on;
static lv_obj_t *widget_fill[PAD_WIDGET_MAX],*widget_number[PAD_WIDGET_MAX],*widget_cell[3],*widget_guard;
static int32_t widget_shown[PAD_WIDGET_MAX],widget_track[PAD_WIDGET_MAX];
static uint8_t widget_keys;
static int widget_guard_index,widget_guard_count;
static bool widget_guard_shown;
/* KEYS labels read "bottom|middle|top" key: left to right in the racing grip. */
static const uint8_t label_bits[3]={4,2,1};
static void set_rotation(unsigned rotation) {
    lv_display_t *d=lv_obj_get_display(root);
    if(lv_display_get_rotation(d)!=(lv_display_rotation_t)rotation)lv_display_set_rotation(d,(lv_display_rotation_t)rotation);
    int w=rotation&1?320:240,h=rotation&1?240:320;
    if(lv_obj_get_width(root)!=w||lv_obj_get_height(root)!=h)lv_obj_set_size(root,w,h);
}
static uint8_t held_keys(const p_model_t *m) {
    uint8_t held=0;
    for(unsigned i=0;i<3;i++)if(m->pressed[i]&&!m->suppress_release[i])held|=(uint8_t)(1u<<i);
    return held;
}
static bool widget_source(const p_model_t *m,uint8_t src,float *out) {
    if(src<PAD_VALUE_SLOTS){*out=m->pad.values[src];return true;}
    if(!m->pad_axes_valid)return false;
    *out=src==PAD_SRC_ROLL?m->pad_roll:m->pad_pitch;return true;
}
static void widget_tick(const p_model_t *m) {
    const pad_layout_t *l=&m->pad.layout;
    if(widget_guard) {
        const pad_widget_t *g=&l->widget[widget_guard_index];float v=0;
        bool bad=widget_source(m,g->src,&v) && fabsf(v)>(g->range?g->range:60);
        widget_guard_count=bad==widget_guard_shown?0:widget_guard_count+1;
        /* About 300 ms to show and 200 ms to clear at the 50 Hz render loop. */
        if(widget_guard_count>=(bad?15:10)) {
            widget_guard_shown=bad;widget_guard_count=0;
            if(bad)lv_obj_remove_flag(widget_guard,LV_OBJ_FLAG_HIDDEN);else lv_obj_add_flag(widget_guard,LV_OBJ_FLAG_HIDDEN);
        }
    }
    for(unsigned i=0;i<l->count;i++) {
        const pad_widget_t *wd=&l->widget[i];float v=0;
        bool known=widget_source(m,wd->src,&v);
        if(widget_number[i]) {
            int32_t n=known?(int32_t)lroundf(v):INT32_MIN;
            if(n!=widget_shown[i]){widget_shown[i]=n;if(known)lv_label_set_text_fmt(widget_number[i],"%ld",(long)n);else lv_label_set_text(widget_number[i],"--");}
        } else if(widget_fill[i]) {
            float f=known?v/(wd->range?wd->range:100):0;
            int32_t x,width,half=widget_track[i]/2;
            if(wd->type==PAD_W_BAR){f=fmaxf(-1,fminf(1,f));int32_t px=(int32_t)lroundf(f*half);x=px<0?half+px:half;width=px<0?-px:px;}
            else{f=fmaxf(0,fminf(1,f));x=0;width=(int32_t)lroundf(f*widget_track[i]);}
            if(x*1000+width!=widget_shown[i]){widget_shown[i]=x*1000+width;lv_obj_set_x(widget_fill[i],x);lv_obj_set_width(widget_fill[i],width);}
        }
    }
    uint8_t held=held_keys(m);
    if(widget_cell[0] && held!=widget_keys) {
        widget_keys=held;
        for(unsigned k=0;k<3;k++)lv_obj_set_style_bg_color(widget_cell[k],lv_color_hex(held&label_bits[k]?PINK:PALE),0);
    }
}
static lv_obj_t *clip_line(int x,int y,int w,const char *s,const lv_font_t *font,uint32_t color) {
    lv_obj_t *o=text(x,y,w,s,font,color,LV_TEXT_ALIGN_LEFT);
    lv_label_set_long_mode(o,LV_LABEL_LONG_MODE_CLIP);lv_obj_set_height(o,font->line_height);
    return o;
}
static void widget_screen(const p_model_t *m,uint64_t now) {
    const p_pad_view_t *v=&m->pad;const pad_layout_t *l=&v->layout;
    unsigned r=l->rotation&3u;set_rotation(r);widget_on=true;
    int w=r&1?320:240,h=r&1?240:320,keys=-1,rows=0;
    widget_guard_index=-1;
    for(unsigned i=0;i<l->count;i++){
        widget_shown[i]=INT32_MIN;
        if(l->widget[i].type==PAD_W_KEYS)keys=(int)i;
        else if(l->widget[i].type==PAD_W_GUARD)widget_guard_index=(int)i;
        else rows++;
    }
    /* Keys lie on the right edge when upright: rotation 1 puts them at the bottom. */
    int strip=keys<0?0:r&1?44:72;
    int x0=14+(r==2?strip:0),x1=w-14-(r==0?strip:0),y0=8+(r==3?strip:0),y1=h-8-(r==1?strip:0);
    char title[24],line0[48],line1[48],line2[48];
    snprintf(title,sizeof title,TR(m,"P%u · 体感手柄","P%u · Gamepad"),v->slot);
    clip_line(x0,y0,x1-x0,v->has_screen?pad_text(m,v->screen.line[0],line0,sizeof line0):title,&p_font_20,CYAN);
    int top=y0+28;
    if(v->has_screen){
        const char *value=pad_text(m,v->screen.line[1],line1,sizeof line1);
        bool digits=value[0]&&strspn(value,"0123456789 :.-/")==strlen(value);
        clip_line(x0,top,x1-x0,value,digits?&p_font_24:&p_font_20,INK);
        clip_line(x0,top+30,x1-x0,pad_text(m,v->screen.line[2],line2,sizeof line2),&p_font_20,MUTED);top+=60;
    }
    int row_h=rows?(y1-top)/rows:0;if(row_h>40)row_h=40;
    int caption=76,content=x0+caption+8,content_w=x1-content;
    for(unsigned i=0,row_i=0;i<l->count;i++){
        const pad_widget_t *wd=&l->widget[i];
        widget_fill[i]=widget_number[i]=NULL;
        if(wd->type==PAD_W_KEYS||wd->type==PAD_W_GUARD)continue;
        int y=top+(int)row_i++*row_h;
        char wlabel[48];pad_text(m,wd->label,wlabel,sizeof wlabel);
        if(wd->type==PAD_W_TEXT){clip_line(x0,y+(row_h-24)/2,x1-x0,wlabel,&p_font_20,wd->range?INK:MUTED);continue;}
        clip_line(x0,y+(row_h-24)/2,caption,wlabel,&p_font_20,MUTED);
        if(wd->type==PAD_W_NUMBER){widget_number[i]=clip_line(content,y+(row_h-28)/2,content_w,"--",&p_font_24,INK);continue;}
        lv_obj_t *track=box(content,y+(row_h-10)/2,content_w,10,LINE,5);widget_track[i]=content_w;
        if(wd->type==PAD_W_BAR)box_in(track,content_w/2-1,0,2,10,MUTED,0);
        widget_fill[i]=box_in(track,0,0,0,10,PINK,5);
    }
    widget_cell[0]=NULL;
    if(keys>=0){
        char labels[48];pad_text(m,l->widget[keys].label,labels,sizeof labels);
        const char *part[3]={labels,"",""};char *rest=labels;
        for(unsigned k=1;k<3&&rest;k++){char *bar=strchr(rest,'|');if(bar){*bar='\0';part[k]=rest=bar+1;}else rest=NULL;}
        for(unsigned k=0;k<3;k++){
            /* Physical slot of the key labelled k, counted left to right or top to bottom. */
            unsigned slot=(r==1||r==2)?k:2-k;int cx,cy,cw,ch;
            if(r&1){cw=(w-40)/3;ch=36;cx=14+(int)slot*(cw+6);cy=r==1?h-ch-6:6;}
            else{cw=strip-12;ch=52;cx=r==0?w-cw-6:6;cy=h/2-ch*3/2-6+(int)slot*(ch+6);}
            widget_cell[k]=box(cx,cy,cw,ch,PALE,6);
            lv_obj_set_style_border_width(widget_cell[k],1,0);lv_obj_set_style_border_color(widget_cell[k],lv_color_hex(LINE),0);
            lv_obj_t *t=clip_line(cx+2,cy+(ch-24)/2,cw-4,part[k],&p_font_20,INK);lv_obj_set_style_text_align(t,LV_TEXT_ALIGN_CENTER,0);
        }
        widget_keys=0xff;
    }
    widget_guard=NULL;widget_guard_shown=false;widget_guard_count=0;
    if(widget_guard_index>=0){
        char guard_label[48];pad_text(m,l->widget[widget_guard_index].label,guard_label,sizeof guard_label);
        widget_guard=box(x0,h/2-34,x1-x0,68,PINK,10);
        lv_obj_t *t=lv_label_create(widget_guard);lv_obj_remove_style_all(t);
        lv_obj_set_style_text_font(t,&p_font_20,0);lv_obj_set_style_text_color(t,lv_color_hex(BG),0);
        lv_obj_set_style_text_align(t,LV_TEXT_ALIGN_CENTER,0);lv_label_set_long_mode(t,LV_LABEL_LONG_MODE_CLIP);
        lv_obj_set_pos(t,0,22);lv_obj_set_size(t,x1-x0,p_font_20.line_height);
        lv_label_set_text(t,guard_label);
        lv_obj_add_flag(widget_guard,LV_OBJ_FLAG_HIDDEN);
    }
    widget_tick(m);
    if(m->pad_exit_hint)exit_overlay(m,now,w,h);
}

/* One generic controller. Before a page connects it only explains how to find it.
 * A linked zone page without a game gets the keys for choosing one; once a game
 * claims the pad everything shown comes from the page, or a neutral mode summary. */
static int game_lane_y(uint8_t lane){return 76+(int)lane*70;}
static const lv_image_dsc_t *const dodge_art[4]={
    &p_dodge_luggage,&p_dodge_robot,&p_dodge_plant,&p_dodge_books
};
static void bear_game_tick(const p_model_t *m) {
    if(!game_active || !game_bear)return;
    uint8_t frame=(uint8_t)((m->game.steps/4u)%2u);
    if(frame!=game_drawn_frame){
        game_drawn_frame=frame;
        lv_image_set_src(game_bear,frame?&p_bobo_walk_left:&p_bobo_walk_right);
    }
    if(m->game.lane!=game_drawn_lane){
        game_drawn_lane=m->game.lane;
        lv_obj_set_y(game_bear,game_lane_y(game_drawn_lane)+14);
    }
    for(unsigned i=0;i<3;i++){
        if(!game_obs[i])continue;
        if(m->game.obs_active[i]){
            uint8_t a=m->game.obs_art[i]%4u;
            if(game_drawn_art[i]!=a){game_drawn_art[i]=a;lv_image_set_src(game_obs[i],dodge_art[a]);}
            lv_obj_remove_flag(game_obs[i],LV_OBJ_FLAG_HIDDEN);
            lv_obj_set_pos(game_obs[i],m->game.obs_x[i],game_lane_y(m->game.obs_lane[i])+2);
        }else lv_obj_add_flag(game_obs[i],LV_OBJ_FLAG_HIDDEN);
    }
    if(game_score_lbl && m->game.score!=game_drawn_score){
        game_drawn_score=m->game.score;
        char buf[32];snprintf(buf,sizeof buf,TR(m,"本局 %u   最好 %u","SCORE %u   BEST %u"),(unsigned)game_drawn_score,(unsigned)m->game.best);
        lv_label_set_text(game_score_lbl,buf);
    }
}
static void bear_game(const p_model_t *m) {
    if(!simple_theme())outer_frame();
    text(22,12,196,TR(m,"障碍躲避","Obstacle Dodge"),&p_font_24,INK,LV_TEXT_ALIGN_LEFT);
    char sbuf[36];snprintf(sbuf,sizeof sbuf,TR(m,"本局 %u   最好 %u","SCORE %u   BEST %u"),(unsigned)m->game.score,(unsigned)m->game.best);
    game_score_lbl=text(22,44,196,sbuf,&p_font_16,MUTED,LV_TEXT_ALIGN_LEFT);
    for(unsigned lane=0;lane<3;lane++){
        lv_obj_t *ln=box(6,game_lane_y((uint8_t)lane),228,66,PALE,10);
        lv_obj_set_style_border_color(ln,lv_color_hex(LINE),0);
        lv_obj_set_style_border_width(ln,1,0);
    }
    if(!m->game.running || m->game.over || m->game.paused){
        lv_obj_t *ov=box(14,66,212,222,BG,12);
        lv_obj_set_style_border_color(ov,lv_color_hex(m->game.over?PINK:CYAN),0);
        lv_obj_set_style_border_width(ov,2,0);
        if(!m->game.running){
            art(80,72,&p_bobo_wave);
            text(22,154,196,TR(m,"博博的小小冒险","Bobo's Adventure"),&p_font_20,CYAN,LV_TEXT_ALIGN_CENTER);
            text(22,180,196,TR(m,"上/下换道 · 确定暂停","UP/MID lane · OK pause"),&p_font_16,MUTED,LV_TEXT_ALIGN_CENTER);
            for(unsigned i=0;i<2;i++){
                const char *lbl=i==0?TR(m,"开始冒险","Start"):TR(m,"返回玩法","Back");
                button_at(24,206+(int)i*40,192,34,i==m->focus,lbl,false);
            }
            footer(TR(m,"上中切换 · 下键确认","UP/MID · OK"));
            return;
        }
        const char *title=m->game.paused?TR(m,"休息一下","Paused"):TR(m,"下次，再走远一点","Game Over");
        text(24,80,192,title,&p_font_20,CYAN,LV_TEXT_ALIGN_LEFT);
        char detail[64];
        if(m->game.over)snprintf(detail,sizeof detail,TR(m,"这次躲过了 %u 个障碍","Dodged %u obstacles"),(unsigned)m->game.score);
        else snprintf(detail,sizeof detail,"%s",TR(m,"画面已暂停，慢慢选","Take a breather"));
        text(24,110,192,detail,&p_font_16,MUTED,LV_TEXT_ALIGN_LEFT);
        unsigned count=m->game.paused?3u:2u;
        for(unsigned i=0;i<count;i++){
            const char *lbl=i==count-1?TR(m,"返回玩法","Back"):
                m->game.paused?(i==0?TR(m,"继续冒险","Resume"):TR(m,"重新开始","Restart")):
                TR(m,"再来一次","Play Again");
            unsigned sel=m->game.paused?m->game.pause_focus:m->focus;
            button_at(24,150+(int)i*42,192,34,i==sel,lbl,false);
        }
        footer(TR(m,"上中切换 · 下键确认","UP/MID · OK"));
        return;
    }
    game_bear=lv_image_create(root);
    lv_image_set_src(game_bear,&p_bobo_walk_right);
    lv_obj_set_pos(game_bear,24,game_lane_y(m->game.lane)+14);
    for(unsigned i=0;i<3;i++){
        game_obs[i]=lv_image_create(root);
        uint8_t a=m->game.obs_art[i]%4u;
        game_drawn_art[i]=a;
        lv_image_set_src(game_obs[i],dodge_art[a]);
        if(!m->game.obs_active[i])lv_obj_add_flag(game_obs[i],LV_OBJ_FLAG_HIDDEN);
    }
    game_active=true;game_drawn_lane=m->game.lane;game_drawn_frame=0;game_drawn_score=m->game.score;
    bear_game_tick(m);
    footer(TR(m,"上/中换道 · 下键暂停","UP/MID lane · Bottom pause"));
}
static void maze_tick_ui(const p_model_t *m,uint64_t now) {
    if(!maze_active)return;
    if(maze_ball){
        int16_t bx=(int16_t)(P_MAZE_ORIGIN_X + (int)lroundf(m->maze.ball_x) - 5);
        int16_t by=(int16_t)(P_MAZE_ORIGIN_Y + (int)lroundf(m->maze.ball_y) - 5);
        if(bx!=maze_drawn_bx || by!=maze_drawn_by){
            maze_drawn_bx=bx;maze_drawn_by=by;
            lv_obj_set_pos(maze_ball,bx,by);
        }
        if(m->maze.trap_flash!=maze_drawn_trap){
            maze_drawn_trap=m->maze.trap_flash;
            lv_obj_set_style_bg_color(maze_ball,lv_color_hex(maze_drawn_trap?PINK:(simple_theme()?INK:CYAN)),0);
        }
    }
    if(maze_tilt_dot){
        int16_t dx=(int16_t)(160 + (int)lroundf(m->maze.tilt_x * 6.0f));
        int16_t dy=(int16_t)(18 + (int)lroundf(m->maze.tilt_y * 6.0f));
        if(dx!=maze_drawn_dx || dy!=maze_drawn_dy){
            maze_drawn_dx=dx;maze_drawn_dy=dy;
            lv_obj_set_pos(maze_tilt_dot,dx,dy);
        }
    }
    if(maze_time_lbl){
        uint32_t tenths=m->maze.level_ms/100u;
        if(tenths!=maze_drawn_tenths){
            maze_drawn_tenths=tenths;
            char tbuf[16];
            snprintf(tbuf,sizeof tbuf,"%u.%us",(unsigned)(tenths/10u),(unsigned)(tenths%10u));
            lv_label_set_text(maze_time_lbl,tbuf);
        }
    }
    if(maze_cal_fill){
        int16_t cw=(int16_t)((152u * (unsigned)m->maze.cal_progress_pct) / 100u);
        if(cw!=maze_drawn_cal_w){
            maze_drawn_cal_w=cw;
            lv_obj_set_width(maze_cal_fill,cw);
        }
    }
    (void)now;
}
static void maze_game(const p_model_t *m,uint64_t now) {
    if(m->standard_hw || m->sensor==P_SENSOR_MISSING){
        bool standard=m->standard_hw;
        compact_title(m,TR(m,"重力迷宫","Tilt Maze"),true);
        maze_mark(100,92,standard);
        center(144,standard?MOTION_NEEDED(m):SENSOR_SILENT(m),&p_font_24,standard?CYAN:PINK);
        text(6,184,228,standard?NO_SENSOR(m):SENSOR_RETRY(m),&p_font_20,INK,LV_TEXT_ALIGN_CENTER);
        if(standard)center(218,TR(m,"其他功能都能正常使用","Other features work normally"),&p_font_16,MUTED);
        footer(TR(m,"下键返回","Bottom: Back"));
        return;
    }
    if(m->sensor==P_SENSOR_STARTING && !m->maze.running){
        compact_title(m,TR(m,"重力迷宫","Tilt Maze"),true);
        center(146,TR(m,"正在检测体感","Checking sensor"),&p_font_24,INK);
        footer(TR(m,"下键返回","Bottom: Back"));
        return;
    }
    if(!m->maze.running){
        compact_title(m,TR(m,"重力迷宫","Tilt Maze"),m->focus==2);
        maze_mark(100,82,false);
        char title_buf[48],best_buf[48],lvl_buf[32];
        snprintf(title_buf,sizeof title_buf,TR(m,"第 %u 关 · %s","Lv %u · %s"),
                 (unsigned)(m->maze.level+1u),p_maze_title(m->maze.level,m->lang==P_LANG_EN));
        center(124,title_buf,&p_font_20,INK);
        uint32_t best=m->maze.best_ms[m->maze.level];
        if(best){
            uint32_t bt=best/100u;
            snprintf(best_buf,sizeof best_buf,TR(m,"最快纪录 %u.%us","Best %u.%us"),(unsigned)(bt/10u),(unsigned)(bt%10u));
            center(150,best_buf,&p_font_16,CYAN);
        }else center(150,TR(m,"倾斜控制 · 避开陷阱到终点","Tilt to steer · Reach goal"),&p_font_16,MUTED);
        row(0,m->focus,180,38,TR(m,"开始游戏","Start"));
        snprintf(lvl_buf,sizeof lvl_buf,TR(m,"选择关卡  %u / %u","Level  %u / %u"),
                 (unsigned)(m->maze.level+1u),(unsigned)P_MAZE_LEVEL_COUNT);
        row(1,m->focus,226,38,lvl_buf);
        nav_hint(m);
        return;
    }
    if(!simple_theme())outer_frame();
    char lbuf[20],tbuf[16];
    snprintf(lbuf,sizeof lbuf,"L%u/%u",(unsigned)(m->maze.level+1u),(unsigned)P_MAZE_LEVEL_COUNT);
    text(20,10,60,lbuf,&p_font_20,CYAN,LV_TEXT_ALIGN_LEFT);
    uint32_t tenths=m->maze.level_ms/100u;
    snprintf(tbuf,sizeof tbuf,"%u.%us",(unsigned)(tenths/10u),(unsigned)(tenths%10u));
    maze_time_lbl=text(76,10,70,tbuf,&p_font_20,INK,LV_TEXT_ALIGN_CENTER);
    lv_obj_t *gauge=box(152,10,20,20,PALE,10);
    lv_obj_set_style_border_width(gauge,1,0);
    lv_obj_set_style_border_color(gauge,lv_color_hex(LINE),0);
    maze_tilt_dot=box(160,18,4,4,PINK,2);
    battery_status(last_battery);
    if(m->maze.zero_toast_until_ms && now<m->maze.zero_toast_until_ms){
        lv_obj_t *toast=box(58,8,124,24,CYAN,6);
        lv_obj_t *tl=lv_label_create(toast);lv_obj_remove_style_all(tl);
        lv_obj_set_style_text_font(tl,&p_font_16,0);
        lv_obj_set_style_text_color(tl,lv_color_hex(SELECTED_INK),0);
        lv_obj_set_style_text_align(tl,LV_TEXT_ALIGN_CENTER,0);
        lv_obj_set_pos(tl,0,4);lv_obj_set_width(tl,124);
        lv_label_set_text(tl,TR(m,"水平已校准","Zeroed"));
    }

    lv_obj_t *arena=box(P_MAZE_ORIGIN_X-1,P_MAZE_ORIGIN_Y-1,P_MAZE_W+2,P_MAZE_H+2,simple_theme()?PALE:0x0a1322,4);
    lv_obj_set_style_border_width(arena,1,0);
    lv_obj_set_style_border_color(arena,lv_color_hex(LINE),0);

    p_maze_layout_t lay;
    p_maze_extract_layout(m->maze.level,&lay);
    uint32_t wall_col=simple_theme()?(ui_theme==P_THEME_GREEN?0x429b6e:0xc85c94):0x226a8f;
    for(uint8_t i=0;i<lay.wall_count;i++){
        box(P_MAZE_ORIGIN_X+lay.walls[i].x,P_MAZE_ORIGIN_Y+lay.walls[i].y,lay.walls[i].w,lay.walls[i].h,wall_col,1);
    }
    for(uint8_t i=0;i<lay.trap_count;i++){
        lv_obj_t *tr=box(P_MAZE_ORIGIN_X+(int)lroundf(lay.traps[i].x)-6,P_MAZE_ORIGIN_Y+(int)lroundf(lay.traps[i].y)-6,12,12,0x05070e,6);
        lv_obj_set_style_border_width(tr,2,0);
        lv_obj_set_style_border_color(tr,lv_color_hex(PINK),0);
    }
    for(uint8_t i=0;i<lay.bumper_count;i++){
        lv_obj_t *bm=box(P_MAZE_ORIGIN_X+(int)lroundf(lay.bumpers[i].x)-5,P_MAZE_ORIGIN_Y+(int)lroundf(lay.bumpers[i].y)-5,10,10,CYAN,5);
        lv_obj_set_style_border_width(bm,2,0);
        lv_obj_set_style_border_color(bm,lv_color_hex(LIME),0);
    }
    lv_obj_t *gl=box(P_MAZE_ORIGIN_X+(int)lroundf(lay.goal.x)-7,P_MAZE_ORIGIN_Y+(int)lroundf(lay.goal.y)-7,14,14,BG,7);
    lv_obj_set_style_border_width(gl,2,0);
    lv_obj_set_style_border_color(gl,lv_color_hex(LIME),0);
    box(P_MAZE_ORIGIN_X+(int)lroundf(lay.goal.x)-2,P_MAZE_ORIGIN_Y+(int)lroundf(lay.goal.y)-2,4,4,LIME,2);

    if(m->maze.paused || m->maze.cleared){
        lv_obj_t *ov=box(16,66,208,214,BG,12);
        lv_obj_set_style_border_width(ov,2,0);
        lv_obj_set_style_border_color(ov,lv_color_hex(m->maze.cleared?LIME:CYAN),0);
        if(m->maze.cleared){
            bool final_lvl=m->maze.level+1u>=P_MAZE_LEVEL_COUNT;
            center(82,final_lvl?TR(m,"全部通关！","All Clear!"):TR(m,"过关啦！","Level Clear!"),&p_font_24,LIME);
            char info[48];
            snprintf(info,sizeof info,m->maze.new_best?TR(m,"用时 %u.%us · 新纪录","Time %u.%us · Best!"):TR(m,"用时 %u.%us","Time %u.%us"),
                     (unsigned)(tenths/10u),(unsigned)(tenths%10u));
            center(120,info,&p_font_20,INK);
            button_at(28,162,184,38,m->focus==0,final_lvl?TR(m,"再玩一轮","Play Again"):TR(m,"下一关","Next Level"),true);
            button_at(28,212,184,38,m->focus==1,m->maze.onboarding?TR(m,"AI PASSPORT 新手教程","AI PASSPORT Guide"):TR(m,"返回首页","Home"),true);
        }else{
            center(76,TR(m,"已暂停","Paused"),&p_font_20,CYAN);
            button_at(28,108,184,32,m->focus==0,TR(m,"继续游戏","Resume"),true);
            button_at(28,146,184,32,m->focus==1,TR(m,"重玩本关","Restart"),true);
            button_at(28,184,184,32,m->focus==2,TR(m,"校准水平","Zero Tilt"),true);
            button_at(28,222,184,32,m->focus==3,TR(m,"返回首页","Home"),true);
        }
        nav_hint(m);
        return;
    }

    int16_t bx=(int16_t)(P_MAZE_ORIGIN_X+(int)lroundf(m->maze.ball_x)-5);
    int16_t by=(int16_t)(P_MAZE_ORIGIN_Y+(int)lroundf(m->maze.ball_y)-5);
    maze_ball=box(bx,by,10,10,m->maze.trap_flash?PINK:(simple_theme()?INK:CYAN),5);
    box_in(maze_ball,2,2,3,3,0xffffff,2);
    if(m->maze.calibrating){
        lv_obj_t *cb=box(28,126,184,64,BG,10);
        lv_obj_set_style_border_width(cb,2,0);
        lv_obj_set_style_border_color(cb,lv_color_hex(CYAN),0);
        center(137,m->maze.cal_from_start?TR(m,"稳住握姿 · 准备开球","Hold steady · Ready"):TR(m,"稳住握姿 · 正在校零","Hold steady · Zeroing"),&p_font_16,INK);
        lv_obj_t *track=box(44,166,152,10,LINE,5);
        int16_t cw=(int16_t)((152u * (unsigned)m->maze.cal_progress_pct) / 100u);
        maze_cal_fill=box_in(track,0,0,cw,10,CYAN,5);
        maze_drawn_cal_w=cw;
    }
    maze_active=true;
    maze_drawn_bx=bx;maze_drawn_by=by;
    maze_drawn_dx=160+(int16_t)lroundf(m->maze.tilt_x*6.0f);
    maze_drawn_dy=18+(int16_t)lroundf(m->maze.tilt_y*6.0f);
    lv_obj_set_pos(maze_tilt_dot,maze_drawn_dx,maze_drawn_dy);
    maze_drawn_tenths=tenths;maze_drawn_trap=m->maze.trap_flash;
    footer(m->maze.calibrating?TR(m,"请稳住机身，马上开始","Hold steady to start"):TR(m,"上键校零 · 下键暂停","TOP Zero · BOT Pause"));
}
static void imu_cal_tick_ui(const p_model_t *m) {
    if(!cal_active)return;
    if(cal_bubble){
        int16_t bx=(int16_t)(114 + (int)lroundf(m->imu_flat_cal.bubble_x * 28.0f));
        int16_t by=(int16_t)(114 + (int)lroundf(m->imu_flat_cal.bubble_y * 28.0f));
        if(bx!=cal_drawn_bx || by!=cal_drawn_by){
            cal_drawn_bx=bx;cal_drawn_by=by;
            lv_obj_set_pos(cal_bubble,bx,by);
        }
        bool centered=hypotf(m->imu_flat_cal.bubble_x,m->imu_flat_cal.bubble_y)<=0.35f;
        uint32_t col=(m->imu_flat_cal.phase==P_CAL_DONE || centered)?LIME:
                     (m->imu_flat_cal.phase==P_CAL_SAMPLING || m->imu_flat_cal.phase==P_CAL_SETTLING)?CYAN:PINK;
        if(col!=cal_drawn_col){
            cal_drawn_col=col;
            lv_obj_set_style_bg_color(cal_bubble,lv_color_hex(col),0);
        }
    }
    if(cal_bar_fill){
        int16_t bw=(int16_t)((176u * (unsigned)m->imu_flat_cal.progress_pct) / 100u);
        if(bw!=cal_drawn_bar_w){
            cal_drawn_bar_w=bw;
            lv_obj_set_width(cal_bar_fill,bw);
        }
    }
}
static void imu_cal_page(const p_model_t *m) {
    if(m->standard_hw || m->sensor==P_SENSOR_MISSING){
        bool standard=m->standard_hw;
        compact_title(m,TR(m,"体感校准","Calibrate IMU"),true);
        lv_obj_t *ring=box(88,88,64,64,PALE,32);
        lv_obj_set_style_border_width(ring,2,0);
        lv_obj_set_style_border_color(ring,lv_color_hex(LINE),0);
        box(115,115,10,10,standard?MUTED:PINK,5);
        center(164,standard?MOTION_NEEDED(m):SENSOR_SILENT(m),&p_font_24,standard?CYAN:PINK);
        text(6,202,228,standard?NO_SENSOR(m):SENSOR_RETRY(m),&p_font_20,INK,LV_TEXT_ALIGN_CENTER);
        if(standard)center(236,TR(m,"其他功能都能正常使用","Other features work normally"),&p_font_16,MUTED);
        footer(TR(m,"下键返回","Bottom: Back"));
        return;
    }
    if(m->sensor==P_SENSOR_STARTING){
        compact_title(m,TR(m,"体感校准","Calibrate IMU"),true);
        center(146,TR(m,"正在检测体感","Checking sensor"),&p_font_24,INK);
        footer(TR(m,"下键返回","Bottom: Back"));
        return;
    }
    p_cal_phase_t ph=m->imu_flat_cal.phase;
    bool onboard=m->imu_cal_onboarding;
    bool busy=(ph==P_CAL_SETTLING || ph==P_CAL_SAMPLING);
    bool back_sel=false;
    if(!busy){
        if(onboard)back_sel=(ph==P_CAL_IDLE && m->focus==1);
        else back_sel=(ph==P_CAL_DONE)?(m->focus==2):(m->imu_cal.valid?(m->focus==2):(m->focus==1));
    }
    if(onboard){
        if(!simple_theme())outer_frame();
        text(24,8,146,"AI PASSPORT",&p_font_16,ui_theme==P_THEME_PINK?INK:ui_theme==P_THEME_GREEN?0x9de1ad:CYAN,LV_TEXT_ALIGN_LEFT);
        battery_status(last_battery);
        if(ph==P_CAL_IDLE)button_at(14,35,64,32,back_sel,TR(m,"跳过","Skip"),true);
        text(85,34,137,TR(m,"体感校准","Calibrate IMU"),&p_font_24,INK,LV_TEXT_ALIGN_RIGHT);
        box(17,70,205,1,LINE,0);
    }else if(busy){
        if(!simple_theme())outer_frame();
        text(24,8,146,"AI PASSPORT",&p_font_16,ui_theme==P_THEME_PINK?INK:ui_theme==P_THEME_GREEN?0x9de1ad:CYAN,LV_TEXT_ALIGN_LEFT);
        battery_status(last_battery);
        text(85,34,137,TR(m,"体感校准","Calibrate IMU"),&p_font_24,INK,LV_TEXT_ALIGN_RIGHT);
        box(17,70,205,1,LINE,0);
    }else{
        compact_title(m,TR(m,"体感校准","Calibrate IMU"),back_sel);
    }
    uint32_t ring_col=ph==P_CAL_DONE?LIME:busy?CYAN:LINE;
    lv_obj_t *ring=box(78,78,84,84,PALE,42);
    lv_obj_set_style_border_width(ring,2,0);
    lv_obj_set_style_border_color(ring,lv_color_hex(ring_col),0);
    box(86,119,68,2,LINE,0);
    box(119,86,2,68,LINE,0);
    lv_obj_t *inner=box(109,109,22,22,PALE,11);
    lv_obj_set_style_border_width(inner,1,0);
    lv_obj_set_style_border_color(inner,lv_color_hex(ph==P_CAL_DONE?LIME:CYAN),0);
    int16_t bx=(int16_t)(114 + (int)lroundf(m->imu_flat_cal.bubble_x * 28.0f));
    int16_t by=(int16_t)(114 + (int)lroundf(m->imu_flat_cal.bubble_y * 28.0f));
    bool centered=hypotf(m->imu_flat_cal.bubble_x,m->imu_flat_cal.bubble_y)<=0.35f;
    uint32_t bcol=(ph==P_CAL_DONE || centered)?LIME:busy?CYAN:PINK;
    cal_bubble=box(bx,by,12,12,bcol,6);
    cal_drawn_bx=bx;cal_drawn_by=by;cal_drawn_col=bcol;
    cal_active=true;
    if(ph==P_CAL_DONE){
        center(170,TR(m,"校准完成","Calibrated!"),&p_font_20,LIME);
        center(196,onboard?TR(m,"水平已归零，现在去玩迷宫","Ready for Tilt Maze!"):TR(m,"已保存，所有体感玩法生效","Saved for all motion plays"),&p_font_16,MUTED);
        button_at(24,224,192,30,m->focus==0,onboard?TR(m,"开始重力迷宫","Start Maze"):TR(m,"完成","Done"),true);
        button_at(24,258,192,28,m->focus==1,TR(m,"重新校准","Recalibrate"),true);
        nav_hint(m);
        return;
    }
    if(ph==P_CAL_SETTLING){
        center(174,TR(m,"请松手，保持平放","Hands off, keep flat"),&p_font_20,CYAN);
        lv_obj_t *track=box(32,208,176,12,LINE,6);
        cal_bar_fill=box_in(track,0,0,0,12,CYAN,6);
        cal_drawn_bar_w=0;
        center(232,TR(m,"即将开始采样，请勿触碰","Starting soon, don't touch"),&p_font_16,MUTED);
        footer(TR(m,"屏幕朝上平放桌面","Lay flat, screen up"));
        return;
    }
    if(ph==P_CAL_SAMPLING){
        center(174,TR(m,"正在校准，请勿触碰","Calibrating, don't touch"),&p_font_20,CYAN);
        lv_obj_t *track=box(32,208,176,12,LINE,6);
        int16_t bw=(int16_t)((176u * (unsigned)m->imu_flat_cal.progress_pct) / 100u);
        cal_bar_fill=box_in(track,0,0,bw,12,CYAN,6);
        cal_drawn_bar_w=bw;
        center(232,TR(m,"约 2 秒自动完成","Finishing in ~2s"),&p_font_16,MUTED);
        footer(TR(m,"保持屏幕朝上平放","Keep flat, screen up"));
        return;
    }
    if(m->imu_flat_cal.moved_warning)center(168,TR(m,"检测到晃动，请放平重试","Moved, lay flat & retry"),&p_font_20,PINK);
    else if(m->imu_flat_cal.not_flat_warning || m->imu_flat_cal.error_warning)center(168,TR(m,"未放平，请屏幕朝上平放","Not flat, lay screen up"),&p_font_20,PINK);
    else center(168,TR(m,"屏幕朝上平放桌面","Lay flat on table"),&p_font_20,INK);
    center(195,(!onboard && m->imu_cal.valid)?TR(m,"已校准 · 放平后点击重校","Calibrated · Lay flat & start"):TR(m,"放平后按最下方键开始","Lay flat, press OK to start"),&p_font_16,MUTED);
    if(!onboard && m->imu_cal.valid){
        button_at(24,224,192,30,m->focus==0,TR(m,"开始校准","Start Calibration"),true);
        button_at(24,258,192,28,m->focus==1,TR(m,"恢复默认校准","Reset Default"),true);
        nav_hint(m);
    }else{
        button_at(24,232,192,38,m->focus==0,TR(m,"开始校准","Start Calibration"),true);
        footer(onboard?TR(m,"放平后按下键开始","Lay flat, press OK"):TR(m,"放平后按最下方键开始","Lay flat, press OK"));
    }
}
static void controller_play(const p_model_t *m,uint64_t now) {
    if(m->standard_hw){bear_game(m);return;}
    const p_pad_view_t *v=&m->pad;
    if(v->slot && v->layout.count){widget_screen(m,now);return;}
    bool live=v->slot || v->linked;
    compact_header(m,TR(m,"体感手柄","Gamepad"),!live,live);
    if(!v->slot && v->linked){
        controller_mark(99,82,CYAN,PINK);
        center(130,TR(m,"已连接网页","Web Linked"),&p_font_24,INK);
        cut_frame(14,170,212,78,CYAN,2);
        center(182,TR(m,"在网页上选择游戏","Pick a game on web"),&p_font_20,CYAN);
        text(8,212,224,TR(m,"上中切换 · 下键进入","UP/MID · OK"),&p_font_20,INK,LV_TEXT_ALIGN_CENTER);
        footer(TR(m,"长按下键 3 秒退出","Hold bottom key 3s"));
        if(m->pad_exit_hint)exit_overlay(m,now,240,320);
        return;
    }
    if(!v->slot){
        if(m->sensor==P_SENSOR_MISSING){
            bool standard=m->standard_hw;
            controller_mark(99,88,standard?MUTED:CYAN,standard?MUTED:PINK);
            center(140,standard?MOTION_NEEDED(m):SENSOR_SILENT(m),&p_font_24,standard?CYAN:PINK);
            text(6,182,228,standard?NO_SENSOR(m):SENSOR_RETRY(m),&p_font_20,INK,LV_TEXT_ALIGN_CENTER);
            if(standard)center(214,TR(m,"其他功能都能正常使用","Other features work normally"),&p_font_16,MUTED);
            footer(TR(m,"下键返回","Bottom: Back"));return;
        }
        if(m->sensor==P_SENSOR_STARTING){center(142,TR(m,"正在检测体感","Checking sensor"),&p_font_24,INK);footer(TR(m,"下键返回","Bottom: Back"));return;}
        if(v->failed){center(134,TR(m,"正在重试蓝牙","Retrying BLE"),&p_font_24,PINK);footer(TR(m,"下键返回","Bottom: Back"));return;}
        lv_obj_t *guide=text(6,80,228,TR(m,"进入 AI PASSPORT 官网\n或 APP 体感游戏专区\n点击「连接手柄」并选择","Open AI PASSPORT App\nMotion Arcade and tap\nConnect Gamepad"),&p_font_20,INK,LV_TEXT_ALIGN_CENTER);
        lv_obj_set_style_text_line_space(guide,7,0);
        cut_frame(16,176,208,52,CYAN,2);
        center(186,v->advertising?v->name:TR(m,"正在开启蓝牙","Starting BLE"),&p_font_24,CYAN);
        center(242,TR(m,"支持电脑网页 / 安卓 APP","Web & Android App"),&p_font_16,MUTED);
        footer(TR(m,"下键返回","Bottom: Back"));return;
    }
    const char *modes[]={TR(m,"挥拍模式","Racket"),TR(m,"驾驶模式","Drive"),TR(m,"驾驶模式","Drive"),TR(m,"体感模式","Motion")};
    char player[16],line0[48],line1[48],line2[48];
    snprintf(player,sizeof player,TR(m,"P%u 已连接","P%u Linked"),v->slot);
    center(89,v->has_screen?pad_text(m,v->screen.line[0],line0,sizeof line0):player,&p_font_20,INK);
    const char *value=v->has_screen?pad_text(m,v->screen.line[1],line1,sizeof line1):modes[v->mode<4?v->mode:3];
    cut_frame(14,126,212,83,CYAN,2);
    bool score=score_value(value);
    center(score?141:153,value,score?&p_font_64:&p_font_20,CYAN);
    const char *hint=v->mode==PAD_COURT && !m->pad_calibrated?TR(m,"请平放手柄","Hold flat"):v->has_screen?pad_text(m,v->screen.line[2],line2,sizeof line2):
        v->mode==PAD_COURT?TR(m,"挥动手柄击球","Swing to hit"):v->mode==PAD_MOTION?TR(m,"动作由网页识别","Motion tracked"):TR(m,"横握，左右倾斜转向","Tilt sideways to steer");
    center(224,hint,&p_font_20,INK);
    footer(TR(m,"长按下键 3 秒退出","Hold bottom key 3s"));
    if(m->pad_exit_hint)exit_overlay(m,now,240,320);
}

static void more(const p_model_t *m) {
    compact_title(m,TR(m,"更多玩法","More"),m->focus==6);
    row(0,m->focus,74,32,TR(m,"声音与屏幕","Settings"));
    row(1,m->focus,109,32,TR(m,"主题","Themes"));
    row(2,m->focus,144,32,TR(m,"体感校准","Calibrate IMU"));
    row(3,m->focus,179,32,TR(m,"新手教程","Quickstart"));
    row(4,m->focus,214,32,TR(m,"换一个玩法","Switch Play"));
    row(5,m->focus,249,32,TR(m,"固件更新","Firmware Update"));
    nav_hint(m);
}
/* Another firmware replaces this one completely, so the phone installer is
 * only opened after one explicit confirmation that says how to come back. */
static void installer(const p_model_t *m) {
    bool update=m->page==P_UPDATE;
    bool asking=!update && !m->installer_failed && !m->installer_confirmed;
    compact_title(m,update?TR(m,"固件更新","Firmware Update"):TR(m,"换一个玩法","Switch Play"),asking||m->installer_failed?m->focus==1:true);
    if(m->installer_failed){
        center(108,update?TR(m,"更新组件未就绪","Updater missing"):TR(m,"安装器未就绪","Installer missing"),&p_font_24,PINK);
        center(157,TR(m,"请使用完整固件包","Use full firmware"),&p_font_20,INK);
        row(0,m->focus,232,39,TR(m,"重试","Retry"));
    }else if(asking){
        center(86,TR(m,"新玩法会完全覆盖\n现在的全部功能","New play will replace\ncurrent features"),&p_font_20,PINK);
        center(146,TR(m,"想换回来：用 APP/小程序\n安装「默认固件」","Restore via App:\nDefault Firmware"),&p_font_16,MUTED);
        row(0,m->focus,206,42,TR(m,"继续换玩法","Continue"));
        nav_hint(m);
    }else center(143,update?TR(m,"正在打开固件更新","Opening updater..."):TR(m,"正在打开安装模式","Opening installer..."),&p_font_20,CYAN);
}
/* Each edition's QR opens its own getting-started guide. */
static void tutorial(const p_model_t *m) {
    const char *url=m->standard_hw?"https://ai-passport.folotoy.com/guides/getting-started/":"https://ai-passport.folotoy.com/guides/p20/getting-started/";
    compact_title(m,TR(m,"新手教程","Quickstart"),true);
    cut_frame(24,78,192,190,CYAN,2);slashes(15,109,PINK);slashes(211,209,PINK);
    box(28,82,184,182,0xffffff,0);
    lv_obj_t *qr=lv_qrcode_create(root);
    lv_qrcode_set_size(qr,176);
    lv_qrcode_set_quiet_zone(qr,true);
    lv_qrcode_set_dark_color(qr,lv_color_black());
    lv_qrcode_set_light_color(qr,lv_color_white());
    if(lv_qrcode_update(qr,url,(uint32_t)strlen(url))==LV_RESULT_OK)lv_obj_set_pos(qr,32,85);
    else lv_obj_delete(qr);
    center(277,TR(m,"扫一扫看教程","Scan for Guide"),&p_font_20,INK);
}
static void settings(const p_model_t *m) {
    compact_title(m,TR(m,TR(m,"声音与屏幕","Settings"),"Settings"),m->focus==4);char volume[64],brightness[64];
    snprintf(volume,sizeof volume,TR(m,"音量  %u%%","Volume  %u%%"),p_volume_percent(m));
    snprintf(brightness,sizeof brightness,TR(m,"亮度  %u%%","Bright  %u%%"),(unsigned[]){30,60,100}[m->brightness_index%3]);
    row(0,m->focus,78,36,volume);row(1,m->focus,120,36,brightness);
    row(2,m->focus,162,36,TR(m,"试听铃声","Test Chime"));
    row(3,m->focus,204,36,TR(m,"语言  中文","Lang  English"));
    if(m->audio_error||m->storage_error)center(248,m->audio_error?TR(m,"声音暂不可用","Audio unavailable"):TR(m,TR(m,"设置暂未保存","Not saved"),"Not saved"),&p_font_20,LIME);
    nav_hint(m);
}
static void themes(const p_model_t *m){
    compact_title(m,TR(m,"主题","Themes"),m->focus==3);
    const char *names[]={TR(m,"赛博朋克","Cyberpunk"),TR(m,"科技绿","Emerald"),TR(m,"少女粉","Sakura")};
    center(81,TR(m,"选一个喜欢的颜色","Choose a theme"),&p_font_20,MUTED);
    for(unsigned i=0;i<P_THEME_COUNT;i++){
        int y=121+(int)i*51;
        row(i,m->focus,y,40,names[i]);
        if(i==(unsigned)m->theme){
            const lv_point_precise_t check[]={{0,5},{4,9},{13,0}};
            stroke(198,y+15,check,3,i==m->focus?SELECTED_INK:CYAN,2);
        }
    }
    if(m->storage_error)footer(TR(m,"主题暂未保存","Theme not saved"));else nav_hint(m);
}
void p_ui_init(void) {
    root=lv_obj_create(lv_screen_active());lv_obj_remove_style_all(root);
    lv_obj_set_size(root,240,320);lv_obj_set_pos(root,0,0);
    lv_obj_set_style_bg_color(root,lv_color_hex(BG),0);lv_obj_set_style_bg_opa(root,LV_OPA_COVER,0);
    lv_obj_remove_flag(root,LV_OBJ_FLAG_SCROLLABLE);last_revision=UINT32_MAX;last_page=-1;
}

void p_ui_render(const p_model_t *m,int battery,bool charging,uint64_t now,bool force) {
    if(charging!=last_charging){last_charging=charging;force=true;}
    p_theme_t theme=(unsigned)m->theme<P_THEME_COUNT?m->theme:P_THEME_CYBER;
    if(m->lang!=ui_lang){ui_lang=m->lang;force=true;}
    if(theme!=ui_theme){ui_theme=theme;force=true;lv_obj_set_style_bg_color(root,lv_color_hex(BG),0);}
    bool card_page=m->page==P_CARD||m->page==P_ALBUM||m->page==P_CARD_CONNECT;
    if(card_page)p_card_snapshot(&card_info);
    /* Live scenes update small existing objects; no per-frame tree rebuild. */
    if(!force && last_page==(int)m->page) {
        if(m->standard_hw && m->page==P_FORTUNE && last_fortune_stage==(unsigned)m->ab.state && battery==last_battery) {
            if(m->ab.state==P_AB_LISTENING){ab_listen_tick(m,now);last_revision=m->revision;return;}
            if(m->ab.state==P_AB_PAGE_TURN){drawn_frame(m,now);last_revision=m->revision;return;}
        }
        if(!m->standard_hw && m->page==P_FORTUNE && !last_fortune_stage && !fortune_stage(m) &&
           drawn_sensor==m->sensor && battery==last_battery && m->focus==drawn_focus) {
            if(m->sensor!=P_SENSOR_MISSING && shown_jar_ms!=m->fortune.progress_ms)shake_frame(m->fortune.progress_ms,m->fortune.tutorial);
            last_revision=m->revision;return;
        }
        if(!m->standard_hw && m->page==P_FORTUNE && last_fortune_stage==1 && fortune_stage(m)==1 && battery==last_battery) {
            drawn_frame(m,now);last_revision=m->revision;return;
        }
        if(m->page==P_BOOT) {boot_update(m,now);return;}
        if(m->standard_hw && m->page==P_PAD_PLAY && m->revision==last_revision && game_active){
            bear_game_tick(m);return;
        }
        if(m->page==P_MAZE && m->revision==last_revision && maze_active){
            maze_tick_ui(m,now);return;
        }
        if(m->page==P_IMU_CAL && m->revision==last_revision && cal_active){
            imu_cal_tick_ui(m);return;
        }
        /* Live pad values and the exit bar never rebuild the tree. */
        if(m->page==P_PAD_PLAY && m->revision==last_revision && (widget_on || (exit_fill && battery==last_battery))) {
            if(widget_on)widget_tick(m);
            exit_tick(m,now);return;
        }
    }
    /* Only pages that print the countdown repaint each second. */
    uint64_t second=m->timer_state==P_TIMER_RUNNING&&(m->page==P_TIMER||m->page==P_HOME)?now/1000:0;
    uint64_t motion=0;
    if(!force&&last_page==(int)m->page&&m->revision==last_revision&&second==last_second&&motion==last_motion&&battery==last_battery&&
       (!card_page||(last_card_revision==card_info.revision&&last_card_ble==card_info.ble_ready)))return;
    last_revision=m->revision;last_second=second;last_motion=motion;last_battery=battery;
    last_page=(int)m->page;last_fortune_stage=fortune_stage(m);
    drawn_sensor=m->sensor;drawn_focus=m->focus;
    lv_obj_clean(root);stroke_used=0;action_count=0;ab_ring_outer=NULL;shown_ab_d=0;
    exit_fill=NULL;widget_on=false;widget_guard=NULL;widget_cell[0]=NULL;
    game_active=false;game_bear=NULL;game_score_lbl=NULL;memset(game_obs,0,sizeof game_obs);
    maze_active=false;maze_ball=NULL;maze_tilt_dot=NULL;maze_time_lbl=NULL;maze_cal_fill=NULL;
    cal_active=false;cal_bubble=NULL;cal_bar_fill=NULL;
    memset(widget_fill,0,sizeof widget_fill);memset(widget_number,0,sizeof widget_number);
    if(!(m->page==P_PAD_PLAY && m->pad.slot && m->pad.layout.count))set_rotation(0);
    lv_image_cache_drop(&avatar_dsc);lv_image_cache_drop(&photo_dsc);
    if(avatar_lease){p_card_photo_release(avatar_lease);avatar_lease=0;}
    if(photo_lease){p_card_photo_release(photo_lease);photo_lease=0;}
    if(card_page){last_card_revision=card_info.revision;last_card_ble=card_info.ble_ready;}
    switch(m->page){
    case P_HOME:home(m,battery,now);break;
    case P_WELCOME:welcome(m,battery);break;
    case P_FORTUNE:fortune(m,now);break;
    case P_CARD:card(m);break;
    case P_CARD_CONNECT:card_connect(m);break;
    case P_ALBUM:album(m);break;
    case P_WORDS:case P_WORD_CARD:case P_WORD_STATS:home(m,battery,now);break;
    case P_TIMER_SETTINGS:case P_TIMER_FOCUS:case P_TIMER_BREAK:timer_settings(m);break;
    case P_TIMER:timer(m,now);break;
    case P_TIMER_RESET:reset(m);break;
    case P_ALARM:alarm(m);break;
    case P_CONTROLLER:case P_PAD_PLAY:controller_play(m,now);break;
    case P_MAZE:maze_game(m,now);break;
    case P_IMU_CAL:imu_cal_page(m);break;
    case P_BOOT:boot(m,now);break;
    case P_MORE:more(m);break;
    case P_UPDATE:case P_INSTALLER:installer(m);break;
    case P_TUTORIAL:tutorial(m);break;
    case P_SETTINGS:settings(m);break;
    case P_THEMES:themes(m);break;
    case P_ABOUT:case P_NOTICES:more(m);break; /* Retired telemetry IDs only. */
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
    for(unsigned i=0;i<p_answer_count;i++)if(!glyphs(p_answers[i],&p_font_answers_32)||!glyphs(p_answers_en[i],&p_font_answers_32))return false;
    return true;
}

bool p_ui_audit(void) {
    lv_obj_update_layout(root);
    int32_t width=lv_obj_get_width(root),height=lv_obj_get_height(root);
    for(unsigned i=0;i<action_count;i++){
        lv_area_t a;lv_obj_get_coords(actions[i].label,&a);
        if(a.y1<actions[i].top||a.y2>=actions[i].top+actions[i].height){
            fprintf(stderr,"Action text wraps out of button: %s at %ld..%ld\n",lv_label_get_text(actions[i].label),(long)a.y1,(long)a.y2);return false;
        }
    }
    for(uint32_t i=0;i<lv_obj_get_child_count(root);i++){
        lv_obj_t *o=lv_obj_get_child(root,(int)i);lv_area_t a;lv_obj_get_coords(o,&a);
        if(a.x1<0||a.y1<0||a.x2>=width||a.y2>=height){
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
