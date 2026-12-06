#pragma once
#include "installer_codes.h"
#include "update_screen.h"
typedef enum { I_WAIT, I_CONNECTED, I_WIFI, I_ONLINE, I_TRANSFER, I_DONE,
               I_WIFI_ERROR, I_ERROR, I_INCOMPATIBLE, I_PREPARING, I_UNAVAILABLE } installer_status_t;
typedef enum { INSTALL_KEY_UP, INSTALL_KEY_MIDDLE, INSTALL_KEY_CONFIRM } installer_key_t;
typedef struct {
    installer_status_t status;
    unsigned theme, percent;
    /* One entry for the WeChat mini program and the App: both connect over the
     * same BLE protocol. Once a phone is connected, focus 1 is "show App code". */
    unsigned focus;
    bool updating;
    update_screen_t update;
    bool show_app_code, phone_connected, can_exit;
    char suffix[5];
    const installer_code_t *app_code;
} installer_screen_t;

/* Returns true when the bottom key on "back" should leave the installer. */
bool installer_key(installer_screen_t *screen, installer_key_t key);
void installer_band(const installer_screen_t *screen,int y,int height,uint16_t *pixels);
