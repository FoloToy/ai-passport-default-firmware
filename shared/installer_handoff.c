#include "installer_handoff_io.h"
#include "esp_flash.h"
#include <string.h>
bool passport_read_request(passport_boot_request_t *request) {
    return esp_flash_read(NULL,request,PASSPORT_REQUEST_ADDR,sizeof(*request))==ESP_OK;
}
bool passport_clear_request(void) {
    return esp_flash_erase_region(NULL,PASSPORT_REQUEST_ADDR,0x1000)==ESP_OK;
}
static bool write_verified(passport_boot_request_t r) {
    passport_boot_request_t check;
    return passport_clear_request() &&
           esp_flash_write(NULL,&r,PASSPORT_REQUEST_ADDR,sizeof r)==ESP_OK &&
           passport_read_request(&check) && !memcmp(&r,&check,sizeof r);
}

bool passport_write_request(uint32_t tag,unsigned theme) {
    return write_verified(passport_new_request(tag,theme));
}
bool passport_write_update(unsigned theme,const char *version) {
    passport_boot_request_t r=passport_new_request(PASSPORT_INSTALL_REQUEST,theme);
    if(!version || !*version || strlen(version)>=sizeof r.version)return false;
    r.purpose=PASSPORT_UPDATE_MAGIC;r.purpose_check=~r.purpose;
    strcpy(r.version,version);
    return write_verified(r);
}
