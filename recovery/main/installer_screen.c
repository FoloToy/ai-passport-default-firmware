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
    return s->channel==CHANNEL_APP && s->phone_connected && s->app_code && !locked(s->status);
}

bool installer_key(installer_screen_t *s, installer_key_t key) {
    if(locked(s->status))return false;
    if(s->channel==CHANNEL_MENU){
        unsigned count=s->can_exit ? 3u : 2u;
        if(key==INSTALL_KEY_CONFIRM){
            if(s->focus==2)return s->can_exit;
            s->channel=s->focus==0 ? CHANNEL_WECHAT : CHANNEL_APP;
            s->focus=0;
        }else s->focus=(s->focus+(key==INSTALL_KEY_UP ? count-1 : 1))%count;
    }else if(key==INSTALL_KEY_CONFIRM){
        if(s->show_app_code)s->show_app_code=false;
        else if(app_code_available(s) && s->focus==1)s->show_app_code=true;
        else {
            s->focus=s->channel==CHANNEL_APP ? 1 : 0;
            s->channel=CHANNEL_MENU;
        }
    }else if(app_code_available(s) && !s->show_app_code)s->focus=1-s->focus;
    return false;
}

static void wechat_code(band_t *band)
{
    const int x = (240 - WECHAT_SIZE) / 2, y = 70;
    for (int row = band->y; row < band->y + band->h; ++row) {
        if (row < y || row >= y + WECHAT_SIZE) continue;
        for (int col = 0; col < WECHAT_SIZE; ++col) {
            size_t offset = (row - y) * WECHAT_SIZE + col;
            uint8_t indices = wechat_pixels[offset / 2];
            band->px[(row-band->y)*240+x+col] = wechat_palette[col % 2 ? indices & 15 : indices >> 4];
        }
    }
}

static void app_code(band_t *band, const installer_code_t *qr)
{
    if (!qr || !qr->modules[0]) return;
    const int quiet = 4, size = qrcodegen_getSize(qr->modules);
    const int scale = 184 / (size + quiet * 2);
    const int width = (size + quiet * 2) * scale;
    const int x = (240 - width)/2, y = 66 + (184 - width)/2;
    rect(band, x, y, width, width, 0xffff);
    for (int row = 0; row < size; ++row) {
        int top = y + (row + quiet) * scale;
        if (top >= band->y + band->h || top + scale <= band->y) continue;
        for (int col = 0; col < size; ++col)
            if (qrcodegen_getModule(qr->modules, col, row))
                rect(band, x + (col + quiet)*scale, top, scale, scale, 0);
    }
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
    label(b,16,10,"固件更新",p.ink);
    rect(b,16,40,208,1,p.line);
    char line[64];
    switch(u->stage){
        case U_JOIN:
            label(b,-1,91,"正在连接 Wi-Fi",p.accent);
            label(b,-1,132,"正在尝试已选网络",p.ink);break;
        case U_PORTAL:case U_BAD_WIFI:
            label(b,-1,49,u->stage==U_BAD_WIFI?"连接失败，请重新配网":"用手机连接设备热点",p.ink);
            label(b,-1,79,u->ssid,p.accent);
            snprintf(line,sizeof line,"密码  %s",u->password);label(b,-1,105,line,p.ink);
            label(b,-1,145,"在手机浏览器打开",p.ink);
            label(b,-1,171,"192.168.4.1",p.accent);
            label(b,-1,200,"选择 Wi-Fi 并连接",p.ink);break;
        case U_CHECK:
            label(b,-1,91,"正在检查新版",p.accent);
            label(b,-1,131,"已连接 Wi-Fi",p.ink);break;
        case U_CURRENT:case U_OFFER:
            label(b,-1,57,u->stage==U_OFFER?"有新版本":"暂无更高版本",p.accent);
            label(b,-1,93,"当前版本",p.ink);label(b,-1,119,u->installed,p.ink);
            if(u->stage==U_OFFER){label(b,-1,151,"可更新至",p.ink);label(b,-1,177,u->candidate,p.accent);}
            break;
        case U_WRITE:
            label(b,-1,83,u->percent<40?"正在校验更新包":"正在安装更新",p.accent);
            snprintf(line,sizeof line,"%u%%",u->percent);label(b,-1,126,line,p.ink);
            rect(b,20,168,200,8,p.line);rect(b,20,168,2*(int)u->percent,8,p.accent);
            label(b,-1,207,"请保持供电和网络",p.ink);break;
        case U_DONE:label(b,-1,111,"更新完成",p.accent);label(b,-1,150,"正在重新启动",p.ink);break;
        case U_ERROR:label(b,-1,75,u->candidate[0]?"安装未完成":"检查失败",p.accent);
            label(b,-1,112,"请检查网络后重试",p.ink);break;
        case U_LAYOUT:label(b,-1,78,"需要完整固件包",p.accent);
            label(b,-1,117,"请使用电脑刷入",p.ink);break;
    }
    update_action_t actions[3];unsigned n=update_actions(u,actions);
    static const char *const names[]={"","返回","更换 Wi-Fi","重新检查","安装新版","手机安装其他玩法"};
    for(unsigned i=0;i<n;i++){
        int y=281-(int)(n-i)*32;
        bool focus=i==s->focus;
        rect(b,16,y,208,29,focus?p.accent:p.surface);
        label(b,-1,y+2,names[actions[i]],focus?p.action:p.ink);
    }
    if(n)label(b,-1,290,n==1?"下键确认":"上中切换 · 下键确认",p.ink);
}

void installer_band(const installer_screen_t *s,int y,int height,uint16_t *pixels)
{
    band_t b={y,height,pixels};
    palette_t p=palettes[s->theme<3?s->theme:0];
    for(int i=0;i<240*height;i++)pixels[i]=p.bg;
    if(s->updating){update_band(&b,s,p);return;}
    bool menu=s->channel==CHANNEL_MENU;
    if(!locked(s->status) && (!menu || s->can_exit)){
        bool back=menu ? s->focus==2 : s->show_app_code || s->focus==0;
        rect(&b,12,5,54,25,back?p.accent:p.surface);
        label(&b,19,5,"返回",back?p.action:p.ink);
    }
    char id[28];snprintf(id,sizeof id,"设备 %s",s->suffix);
    label(&b,132,6,id,p.ink);
    rect(&b,12,32,216,1,p.line);
    if(s->status==I_UNAVAILABLE){
        label(&b,-1,118,"安装器未就绪",p.accent);
        label(&b,-1,166,"请重新刷入完整固件",p.ink);
        return;
    }
    if(!locked(s->status)){
        if(menu){
            label(&b,-1,59,"选择安装方式",p.ink);
            entry(&b,111,"微信小程序安装",s->focus==0,p);
            entry(&b,173,"手机 APP 安装",s->focus==1,p);
            label(&b,-1,290,"上中切换 · 下键确认",p.ink);return;
        }
        if(!s->phone_connected){
            if(s->channel==CHANNEL_WECHAT){
                label(&b,-1,38,"微信小程序安装",p.accent);
                wechat_code(&b);
                label(&b,-1,251,"微信扫一扫打开小程序",p.ink);
            }else{
                label(&b,-1,61,"手机 APP 安装",p.accent);
                label(&b,-1,121,"打开 AI Passport App",p.ink);
                label(&b,-1,228,"安卓 App 可从官网下载",p.ink);
                label(&b,-1,253,"ai-passport.folotoy.cn",p.ink);
            }
            char connect[64];snprintf(connect,sizeof connect,"在「设备」选尾号 %s",s->suffix);
            label(&b,-1,s->channel==CHANNEL_WECHAT?275:176,connect,p.accent);
            label(&b,-1,297,"下键返回",p.ink);return;
        }
        if(s->show_app_code && app_code_available(s)){
            label(&b,-1,38,"App 安装码",p.accent);app_code(&b,s->app_code);
            label(&b,-1,255,"在已连接的 App 中",p.ink);
            label(&b,-1,279,"点「扫一扫安装」",p.accent);return;
        }
    }

    const char *states[]={"扫码安装","手机已连接","正在连接 Wi-Fi","设备已联网","正在安装","安装完成","Wi-Fi 未连接","安装未完成","玩法不兼容","正在准备固件"};
    bool writing=s->status==I_TRANSFER || s->status==I_DONE || s->status==I_PREPARING;
    rect(&b,14,64,212,36,p.surface);
    label(&b,-1,70,s->status==I_TRANSFER && s->percent<40 ? "正在校验玩法" : states[s->status],p.accent);
    if(writing){
        char value[10]; snprintf(value,sizeof value,"%u%%",s->percent);
        label(&b,-1,145,value,p.ink);
        rect(&b,22,184,196,9,p.line);
        if(s->percent)rect(&b,22,184,196*(int)s->percent/100,9,p.accent);
        label(&b,-1,227,s->status==I_DONE?"即将重启":"请保持设备开机",p.ink);
        return;
    }
    if(s->status==I_ONLINE){
        label(&b,-1,141,"在手机上打开玩法社区",p.ink);
        label(&b,-1,180,"选玩法，点「安装」",p.accent);
    }else if(s->status==I_WIFI){
        label(&b,-1,151,"请等设备连上 Wi-Fi",p.ink);
    }else if(s->status==I_INCOMPATIBLE || s->status==I_ERROR){
        label(&b,-1,141,s->status==I_INCOMPATIBLE?"请在手机上换个玩法":"请在手机上重新选玩法",p.ink);
        label(&b,-1,180,"再点「安装」",p.accent);
    }else{
        label(&b,-1,141,"手机选 2.4 GHz Wi-Fi",p.ink);
        label(&b,-1,180,"输入密码，点连接",p.accent);
    }
    if(app_code_available(s)){
        entry(&b,223,"显示 App 安装码",s->focus==1,p);
        label(&b,-1,290,"上中切换 · 下键确认",p.ink);
    }else label(&b,-1,292,"下键返回",p.ink);
}
