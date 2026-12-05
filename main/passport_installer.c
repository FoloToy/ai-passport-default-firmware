#include "passport_installer.h"
#include "installer_handoff_io.h"
#include "esp_image_format.h"
#include "esp_partition.h"
#include "esp_app_desc.h"
#include "esp_system.h"
#include "bsp_display.h"
#include <string.h>

unsigned p_installer_returned(void)
{
    passport_boot_request_t request;
    if(!passport_read_request(&request))return 0;
    unsigned focus=passport_is_request(&request,PASSPORT_UPDATE_RETURN)?5:
                   passport_is_request(&request,PASSPORT_INSTALL_RETURN)?4:0;
    return focus && passport_clear_request()?focus:0;
}

static bool enter(unsigned theme,const char *version)
{
    const esp_partition_t *recovery = esp_partition_find_first(
        ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_TEST, "recovery");
    if (theme >= 3 || !recovery || recovery->address != PASSPORT_RECOVERY_ADDR ||
        recovery->size != PASSPORT_RECOVERY_BYTES) return false;

    // ESP-IDF stores the app descriptor at the start of the first image segment.
    esp_app_desc_t descriptor;
    if (esp_partition_read(recovery, 32, &descriptor, sizeof(descriptor)) != ESP_OK ||
        descriptor.magic_word != ESP_APP_DESC_MAGIC_WORD ||
        strncmp(descriptor.project_name, "Passport-Play-Installer", sizeof(descriptor.project_name)) != 0)
        return false;

    if(version){
        const char prefix[]="4.0-default.";
        if(strncmp(descriptor.version,prefix,sizeof prefix-1) || !memchr(descriptor.version,0,sizeof descriptor.version))return false;
        const char *revision=descriptor.version+sizeof prefix-1;
        unsigned number=0;
        for(;*revision;revision++){
            if(*revision<'0' || *revision>'9' || number>10000)return false;
            number=number*10+(*revision-'0');
        }
        if(number<4)return false;
    }
    esp_partition_pos_t position = {.offset = recovery->address, .size = recovery->size};
    esp_image_metadata_t metadata = {0};
    if (esp_image_verify(ESP_IMAGE_VERIFY, &position, &metadata) != ESP_OK ||
        !(version?passport_write_update(theme,version):passport_write_request(PASSPORT_INSTALL_REQUEST, theme))) return false;
    /* Keep the opening screen lit across the reset; the installer adopts the panel. */
    bsp_display_handoff();
    esp_restart();
    return true;
}

bool p_installer_enter(unsigned theme){return enter(theme,NULL);}
bool p_update_enter(unsigned theme,const char *version){return version && enter(theme,version);}
