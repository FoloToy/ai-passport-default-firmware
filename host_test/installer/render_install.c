#include "installer_screen.h"
#include "installer_handoff.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
static void save(const char *dir,const char *page,installer_screen_t frame) {
    const char *prefix = strcmp(page,"second")==0 ? "qa-installer" : "installer";
    char dest[512];snprintf(dest,sizeof dest,"%s/%s-%u-%s.ppm",dir,prefix,frame.theme,page);
    FILE *f=fopen(dest,"wb");assert(f);fputs("P6\n240 320\n255\n",f);
    uint16_t px[240*12];
    for(int y=0;y<320;y+=12){
        int h=y+12<=320?12:320-y;installer_band(&frame,y,h,px);
        for(int i=0;i<h*240;i++){
            uint16_t c=px[i];uint8_t rgb[]={(uint8_t)(((c>>11)&31)*255/31),(uint8_t)(((c>>5)&63)*255/63),(uint8_t)((c&31)*255/31)};
            fwrite(rgb,1,3,f);
        }
    }
    fclose(f);
}
int main(int argc,char **argv) {
    assert(argc==2);mkdir(argv[1],0755);
    for(unsigned theme=0;theme<3;theme++){
        passport_boot_request_t req=passport_new_request(PASSPORT_INSTALL_REQUEST,theme);
        assert(passport_is_request(&req,PASSPORT_INSTALL_REQUEST)&&!passport_is_request(&req,PASSPORT_INSTALL_RETURN));
        req.theme_check++;assert(!passport_is_request(&req,PASSPORT_INSTALL_REQUEST));
        installer_code_t qr;
        assert(!installer_make_app_code("",&qr));
        assert(!installer_make_app_code("A7B2",&qr));
        assert(!installer_make_app_code("00112233H7B2",&qr));
        assert(installer_make_app_code("00112233A7B2",&qr));
        installer_screen_t frame={.theme=theme,.status=I_WAIT,.can_exit=true,.suffix="A7B2",.app_code=&qr};
        assert(frame.channel==CHANNEL_MENU);
        save(argv[1],"choose",frame);
        assert(!installer_key(&frame,INSTALL_KEY_UP));
        assert(installer_key(&frame,INSTALL_KEY_CONFIRM));
        assert(!installer_key(&frame,INSTALL_KEY_MIDDLE));
        assert(!installer_key(&frame,INSTALL_KEY_CONFIRM) && frame.channel==CHANNEL_WECHAT);
        save(argv[1],"wait",frame);
        assert(!installer_key(&frame,INSTALL_KEY_CONFIRM) && frame.channel==CHANNEL_MENU);
        installer_key(&frame,INSTALL_KEY_MIDDLE);installer_key(&frame,INSTALL_KEY_CONFIRM);
        assert(frame.channel==CHANNEL_APP && !frame.phone_connected);
        save(argv[1],"app-wait",frame);
        installer_key(&frame,INSTALL_KEY_MIDDLE);assert(frame.focus==0 && !frame.show_app_code);
        frame.status=I_ONLINE;frame.phone_connected=true;
        save(argv[1],"online",frame);
        installer_key(&frame,INSTALL_KEY_MIDDLE);installer_key(&frame,INSTALL_KEY_CONFIRM);
        assert(frame.show_app_code);save(argv[1],"qr",frame);
        installer_key(&frame,INSTALL_KEY_CONFIRM);assert(!frame.show_app_code);
        frame.status=I_CONNECTED;frame.focus=0;save(argv[1],"wifi",frame);
        frame.status=I_WIFI_ERROR;save(argv[1],"wifi-failed",frame);
        frame.status=I_INCOMPATIBLE;save(argv[1],"incompatible",frame);
        frame.status=I_TRANSFER;frame.percent=62;frame.can_exit=false;frame.phone_connected=false;
        assert(!installer_key(&frame,INSTALL_KEY_CONFIRM) && frame.channel==CHANNEL_APP);
        save(argv[1],"progress",frame);
        frame=(installer_screen_t){.theme=theme,.status=I_WAIT,.can_exit=false,.suffix="A7B2",.app_code=&qr};
        installer_key(&frame,INSTALL_KEY_UP);assert(frame.focus==1);
        assert(!installer_key(&frame,INSTALL_KEY_CONFIRM) && frame.channel==CHANNEL_APP);
        frame.phone_connected=true;frame.status=I_ONLINE;
        installer_key(&frame,INSTALL_KEY_MIDDLE);installer_key(&frame,INSTALL_KEY_CONFIRM);
        assert(frame.show_app_code && installer_make_app_code("8899aabba7b2",&qr));
        save(argv[1],"second",frame);
        frame.updating=true;
        frame.update=(update_screen_t){.stage=U_PORTAL,.can_exit=true,.ssid="AI-PASSPORT-A7B2",.password="12345678",.installed="0.9.0-preview.1",.candidate="0.10.0-preview.1"};
        frame.focus=0;save(argv[1],"update-wifi",frame);
        frame.update.stage=U_OFFER;save(argv[1],"update-offer",frame);
        update_action_t a[3];assert(update_actions(&frame.update,a)==2 && a[0]==UA_INSTALL && a[1]==UA_RETURN);
        frame.update.stage=U_CURRENT;assert(update_actions(&frame.update,a)==3 && a[0]==UA_RECHECK);
        save(argv[1],"update-current",frame);
        frame.update.stage=U_WRITE;frame.update.percent=62;assert(!update_actions(&frame.update,a));save(argv[1],"update-write",frame); /* same suffix, different device */
    }
}
