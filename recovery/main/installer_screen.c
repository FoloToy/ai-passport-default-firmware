#include "installer_screen.h"
#include "installer_glyphs.h"
#include "installer_wechat.h"
#include <stdio.h>
#include <string.h>
typedef struct { uint16_t bg,ink,accent,surface,line,action; } palette_t;
static const palette_t palettes[]={
    {0x0021,0xe71d,0x07ff,0x0884,0x236a,0x0021},
    {0x08e3,0xf7fe,0x6f54,0x1125,0x3a69,0x08e3},
    {0xff9d,0x490a,0xa1b1,0xfefb,0xd5b9,0xffff}
};
typedef struct { int y,h; uint16_t *px; } band_t;
static void rect(band_t *b,int x,int y,int w,int h,uint16_t color) {
    if(x<0 || x+w>240 || w<=0)return;
    int begin=y>b->y?y:b->y,end=y+h<b->y+b->h?y+h:b->y+b->h;
    for(int row=begin;row<end;row++)for(int i=0;i<w;i++)b->px[(row-b->y)*240+x+i]=color;
}
static uint32_t next(const unsigned char **p) {
    uint32_t c=*(*p)++;
    if(c<128)return c;
    unsigned n=c<224?1:2;c&=n==1?31:15;
    while(n-->0)c=(c<<6)|(*(*p)++ & 63);
    return c;
}
static const iglyph_t *glyph(uint32_t cp) {
    unsigned a=0,z=sizeof(iglyphs)/sizeof(*iglyphs);
    while(a<z){unsigned mid=(a+z)/2;if(iglyphs[mid].cp<cp)a=mid+1;else z=mid;}
    return a<sizeof(iglyphs)/sizeof(*iglyphs)&&iglyphs[a].cp==cp?&iglyphs[a]:0;
}
static int label_width(const char *s) {
    int width=0;const unsigned char *p=(const unsigned char*)s;
    while(*p){const iglyph_t *g=glyph(next(&p));if(g)width+=g->w;}
    return width;
}
static uint16_t ink(uint16_t bg,uint16_t fg,unsigned n) {
    if(n==3)return fg;
    unsigned r=((bg>>11)*(3-n)+(fg>>11)*n+1)/3;
    unsigned g=(((bg>>5)&63)*(3-n)+((fg>>5)&63)*n+1)/3;
    unsigned b=((bg&31)*(3-n)+(fg&31)*n+1)/3;
    return (r<<11)|(g<<5)|b;
}
static void label(band_t *b,int x,int y,const char *s,uint16_t color) {
    if(y>=b->y+b->h || y+24<=b->y)return;
    if(x<0)x=(240-label_width(s))/2;
    const unsigned char *p=(const unsigned char*)s;
    while(*p){
        const iglyph_t *g=glyph(next(&p));
        if(!g)continue;
        for(int row=0;row<24;row++){
            if(y+row<b->y || y+row>=b->y+b->h)continue;
            for(int i=0;i<g->w;i++){
                unsigned point=row*g->w+i;
                unsigned coverage=(igbits[g->off+point/4]>>(6-2*(point%4)))&3;
                if(x+i>=0 && x+i<240 && coverage){
                    uint16_t *p=&b->px[(row+y-b->y)*240+x+i];
                    *p=ink(*p,color,coverage);
                }
            }
        }
        x+=g->w;
    }
}
static bool locked(installer_status_t status) {
    return status==I_TRANSFER || status==I_DONE || status==I_PREPARING || status==I_UNAVAILABLE;
}

static bool app_code_available(const installer_screen_t *s) {
    return s->phone_connected && s->app_code && !locked(s->status);
}

bool installer_key(installer_screen_t *s, installer_key_t key) {
    if(locked(s->status))return false;
    if(key==INSTALL_KEY_CONFIRM){
        if(s->show_app_code)s->show_app_code=false;
        else if(app_code_available(s) && s->focus==1)s->show_app_code=true;
        else return s->can_exit;
    }else if(app_code_available(s) && !s->show_app_code)s->focus=1-s->focus;
    return false;
}

static void wechat_code(band_t *band)
{
    const int x = (240 - WECHAT_SIZE) / 2, y = 66;
    for (int row = band->y; row < band->y + band->h; ++row) {
        if (row < y || row >= y + WECHAT_SIZE) continue;
        for (int col = 0; col < WECHAT_SIZE; ++col) {
            size_t offset = (row - y) * WECHAT_SIZE + col;
            uint8_t indices = wechat_pixels[offset / 2];
            band->px[(row-band->y)*240+x+col] = wechat_palette[col % 2 ? indices & 15 : indices >> 4];
        }
    }
}

static bool in_round_rect(int px, int py, int x, int y, int w, int h, int r)
{
    if (px < x || px >= x + w || py < y || py >= y + h) return false;
    int dx = 0, dy = 0;
    if (px < x + r) dx = (x + r) - px;
    else if (px >= x + w - r) dx = px - (x + w - r - 1);
    if (py < y + r) dy = (y + r) - py;
    else if (py >= y + h - r) dy = py - (y + h - r - 1);
    return dx * dx + dy * dy <= r * r;
}

static void round_rect(band_t *b, int x, int y, int w, int h, int r, uint16_t color)
{
    int begin = y > b->y ? y : b->y;
    int end = y + h < b->y + b->h ? y + h : b->y + b->h;
    if (begin >= end) return;
    int x0 = x < 0 ? 0 : x, x1 = x + w > 240 ? 240 : x + w;
    for (int row = begin; row < end; ++row) {
        for (int col = x0; col < x1; ++col) {
            if (in_round_rect(col, row, x, y, w, h, r))
                b->px[(row - b->y) * 240 + col] = color;
        }
    }
}

static bool is_finder_cell(int col, int row, int size)
{
    return (col < 7 && row < 7) || (col >= size - 7 && row < 7) || (col < 7 && row >= size - 7);
}

static void draw_finder(band_t *b, int x, int y, int s, uint16_t dark, uint16_t light)
{
    int outer = 7 * s, mid = 5 * s, inner = 3 * s;
    round_rect(b, x, y, outer, outer, s + 2, dark);
    round_rect(b, x + s, y + s, mid, mid, s, light);
    round_rect(b, x + 2 * s, y + 2 * s, inner, inner, s / 2 + 1, dark);
}

static void app_code(band_t *band, const installer_code_t *qr, palette_t p)
{
    if (!qr || !qr->modules[0]) { wechat_code(band); return; }
    const int size = qrcodegen_getSize(qr->modules);
    const int scale = size <= 37 ? 4 : (148 / size);
    const int qr_px = size * scale;
    const int card_w = 168, card_h = 168;
    const int card_x = (240 - card_w) / 2, card_y = 67;
    const int qr_x = card_x + (card_w - qr_px) / 2;
    const int qr_y = card_y + (card_h - qr_px) / 2;

    /* Subtle viewfinder corner brackets in theme accent outside the card. */
    const int fx = card_x - 4, fy = card_y - 4, fw = card_w + 8, fh = card_h + 8;
    const int arm = 14, th = 2;
    rect(band, fx, fy, arm, th, p.accent);
    rect(band, fx, fy, th, arm, p.accent);
    rect(band, fx + fw - arm, fy, arm, th, p.accent);
    rect(band, fx + fw - th, fy, th, arm, p.accent);
    rect(band, fx, fy + fh - th, arm, th, p.accent);
    rect(band, fx, fy + fh - arm, th, arm, p.accent);
    rect(band, fx + fw - arm, fy + fh - th, arm, th, p.accent);
    rect(band, fx + fw - th, fy + fh - arm, th, arm, p.accent);

    /* Soft crisp off-white rounded card with 1px subtle border (no harsh raw white box). */
    const uint16_t paper = 0xf7be;
    const uint16_t module_ink = (p.bg == 0xff9d) ? 0x2926 : 0x08a3;
    round_rect(band, card_x - 1, card_y - 1, card_w + 2, card_h + 2, 15, p.line);
    round_rect(band, card_x, card_y, card_w, card_h, 14, paper);

    /* Crisp QR data modules (finder corners rendered separately with smooth rounded geometry). */
    for (int row = 0; row < size; ++row) {
        int top = qr_y + row * scale;
        if (top >= band->y + band->h || top + scale <= band->y) continue;
        for (int col = 0; col < size; ++col) {
            if (is_finder_cell(col, row, size)) continue;
            if (qrcodegen_getModule(qr->modules, col, row))
                rect(band, qr_x + col * scale, top, scale, scale, module_ink);
        }
    }

    /* Smooth rounded finder patterns at the three QR corners. */
    draw_finder(band, qr_x, qr_y, scale, module_ink, paper);
    draw_finder(band, qr_x + (size - 7) * scale, qr_y, scale, module_ink, paper);
    draw_finder(band, qr_x, qr_y + (size - 7) * scale, scale, module_ink, paper);

    /* Minimalist centered Passport emblem (~2% of QR area, well inside 25% ECC_Q). */
    const int cx = card_x + card_w / 2, cy = card_y + card_h / 2;
    round_rect(band, cx - 14, cy - 14, 28, 28, 7, paper);
    round_rect(band, cx - 11, cy - 11, 22, 22, 5, (p.bg == 0xff9d) ? 0x490a : p.bg);
    round_rect(band, cx - 7, cy - 7, 14, 14, 4, p.accent);
    round_rect(band, cx - 5, cy - 5, 10, 10, 3, (p.bg == 0xff9d) ? 0x490a : p.bg);
    round_rect(band, cx - 2, cy - 2, 4, 4, 1, p.accent);
}

static void entry(band_t *b, int y, const char *title, bool selected, palette_t p) {
    rect(b,16,y,208,46,selected?p.accent:p.line);
    if(!selected)rect(b,17,y+1,206,44,p.surface);
    label(b,-1,y+11,title,selected?p.action:p.ink);
}

unsigned update_actions(const update_screen_t *s,update_action_t a[3]){
    unsigned n=0;
    switch(s->stage){
        case U_OFFER:a[n++]=UA_INSTALL;break;
        case U_CURRENT:case U_ERROR:a[n++]=UA_RECHECK;a[n++]=UA_NETWORK;break;
        case U_JOIN:case U_CHECK:case U_BAD_WIFI:case U_PORTAL:case U_LAYOUT:break;
        case U_WRITE:case U_DONE:return 0;
    }
    if(s->can_exit)a[n++]=UA_RETURN;
    else if(s->stage!=U_JOIN && s->stage!=U_CHECK)a[n++]=UA_RESCUE;
    return n;
}
static void update_band(band_t *b,const installer_screen_t *s,palette_t p){
    const update_screen_t *u=&s->update;
    label(b,16,10,"Firmware Update",p.ink);
    rect(b,16,40,208,1,p.line);
    char line[64];
    switch(u->stage){
        case U_JOIN:
            label(b,-1,91,"Connecting Wi-Fi",p.accent);
            label(b,-1,132,"Trying saved network",p.ink);break;
        case U_PORTAL:case U_BAD_WIFI:
            label(b,-1,49,u->stage==U_BAD_WIFI?"Wi-Fi failed, retry":"Connect to hotspot",p.ink);
            label(b,-1,79,u->ssid,p.accent);
            snprintf(line,sizeof line,"Pass  %s",u->password);label(b,-1,105,line,p.ink);
            label(b,-1,145,"Open in browser",p.ink);
            label(b,-1,171,"192.168.4.1",p.accent);
            label(b,-1,200,"Select Wi-Fi & join",p.ink);break;
        case U_CHECK:
            label(b,-1,91,"Checking update",p.accent);
            label(b,-1,131,"Wi-Fi connected",p.ink);break;
        case U_CURRENT:case U_OFFER:
            label(b,-1,57,u->stage==U_OFFER?"Update available":"Up to date",p.accent);
            label(b,-1,93,"Current",p.ink);label(b,-1,119,u->installed,p.ink);
            if(u->stage==U_OFFER){label(b,-1,151,"New version",p.ink);label(b,-1,177,u->candidate,p.accent);}
            break;
        case U_WRITE:
            label(b,-1,83,u->percent<40?"Verifying package":"Installing update",p.accent);
            snprintf(line,sizeof line,"%u%%",u->percent);label(b,-1,126,line,p.ink);
            rect(b,20,168,200,8,p.line);rect(b,20,168,2*(int)u->percent,8,p.accent);
            label(b,-1,207,"Keep power & Wi-Fi on",p.ink);break;
        case U_DONE:label(b,-1,111,"Update complete",p.accent);label(b,-1,150,"Rebooting...",p.ink);break;
        case U_ERROR:label(b,-1,75,u->candidate[0]?"Install failed":"Check failed",p.accent);
            label(b,-1,112,"Check Wi-Fi & retry",p.ink);break;
        case U_LAYOUT:label(b,-1,78,"Full package needed",p.accent);
            label(b,-1,117,"Flash via PC USB",p.ink);break;
    }
    update_action_t actions[3];unsigned n=update_actions(u,actions);
    static const char *const names[]={"","Back","Change Wi-Fi","Check again","Install update","Switch Play via App"};
    for(unsigned i=0;i<n;i++){
        int y=281-(int)(n-i)*32;
        bool focus=i==s->focus;
        rect(b,16,y,208,29,focus?p.accent:p.surface);
        label(b,-1,y+2,names[actions[i]],focus?p.action:p.ink);
    }
    if(n)label(b,-1,290,n==1?"BOT Confirm":"UP/MID · BOT Confirm",p.ink);
}

void installer_band(const installer_screen_t *s,int y,int height,uint16_t *pixels)
{
    band_t b={y,height,pixels};
    palette_t p=palettes[s->theme<3?s->theme:0];
    for(int i=0;i<240*height;i++)pixels[i]=p.bg;
    if(s->updating){update_band(&b,s,p);return;}
    if(!locked(s->status) && s->can_exit){
        bool back=s->show_app_code || s->focus==0 || !app_code_available(s);
        rect(&b,12,5,54,25,back?p.accent:p.surface);
        label(&b,19,5,"Back",back?p.action:p.ink);
    }
    char id[28];snprintf(id,sizeof id,"ID %s",s->suffix);
    label(&b,132,6,id,p.ink);
    rect(&b,12,32,216,1,p.line);
    if(s->status==I_UNAVAILABLE){
        label(&b,-1,118,"Installer missing",p.accent);
        label(&b,-1,166,"Flash full firmware",p.ink);
        return;
    }
    if(!locked(s->status)){
        if(!s->phone_connected){
            /* Mini program and App share this one screen: same code, same pairing. */
            label(&b,-1,36,"Overwrites current play",p.accent);
            app_code(&b,s->app_code,p);
            label(&b,-1,247,"Scan QR in App",p.ink);
            char connect[64];snprintf(connect,sizeof connect,"Or pick ID %s",s->suffix);
            label(&b,-1,271,connect,p.accent);
            if(s->can_exit)label(&b,-1,296,"BOT Back",p.ink);
            return;
        }
        if(s->show_app_code && app_code_available(s)){
            label(&b,-1,38,"App Install QR",p.accent);app_code(&b,s->app_code,p);
            label(&b,-1,255,"In connected App",p.ink);
            label(&b,-1,279,"Tap Scan to Install",p.accent);return;
        }
    }

    const char *states[]={"Scan to Install","App Linked","Connecting Wi-Fi","Device Online","Installing","Complete","Wi-Fi Failed","Install Failed","Incompatible","Preparing"};
    bool writing=s->status==I_TRANSFER || s->status==I_DONE || s->status==I_PREPARING;
    rect(&b,14,64,212,36,p.surface);
    label(&b,-1,70,s->status==I_TRANSFER && s->percent<40 ? "Verifying Play" : states[s->status],p.accent);
    if(writing){
        char value[10]; snprintf(value,sizeof value,"%u%%",s->percent);
        label(&b,-1,145,value,p.ink);
        rect(&b,22,184,196,9,p.line);
        if(s->percent)rect(&b,22,184,196*(int)s->percent/100,9,p.accent);
        label(&b,-1,227,s->status==I_DONE?"Rebooting soon":"Keep device powered",p.ink);
        return;
    }
    if(s->status==I_ONLINE){
        label(&b,-1,141,"Pick a play in App",p.ink);
        label(&b,-1,180,"Tap Install",p.accent);
    }else if(s->status==I_WIFI){
        label(&b,-1,151,"Waiting for Wi-Fi",p.ink);
    }else if(s->status==I_INCOMPATIBLE || s->status==I_ERROR){
        label(&b,-1,141,s->status==I_INCOMPATIBLE?"Pick another play":"Retry in App",p.ink);
        label(&b,-1,180,"Tap Install",p.accent);
    }else{
        label(&b,-1,141,"Select 2.4 GHz Wi-Fi",p.ink);
        label(&b,-1,180,"Enter password & join",p.accent);
    }
    if(app_code_available(s)){
        entry(&b,223,"显示 App 安装码",s->focus==1,p);
        label(&b,-1,290,"上中切换 · 下键确认",p.ink);
    }else if(s->can_exit)label(&b,-1,292,"下键返回",p.ink);
}
