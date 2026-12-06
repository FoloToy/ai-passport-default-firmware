#include "esp_app_desc.h"
#include "esp_partition.h"
#include "installer_handoff_io.h"
#include "passport_installer.h"
#include <assert.h>
#include <stdio.h>

static esp_partition_t recovery = {PASSPORT_RECOVERY_ADDR, PASSPORT_RECOVERY_BYTES};
static esp_app_desc_t descriptor = {.magic_word = ESP_APP_DESC_MAGIC_WORD};
static bool present = true, intact = true, write_fails;
static uint8_t sector[4096];
static unsigned erases, resets, handoffs;

const esp_partition_t *esp_partition_find_first(int type, int subtype, const char *label)
{
    assert(type == ESP_PARTITION_TYPE_APP && subtype == ESP_PARTITION_SUBTYPE_APP_TEST);
    assert(!strcmp(label, "recovery"));
    return present ? &recovery : NULL;
}

esp_err_t esp_partition_read(const esp_partition_t *part, size_t at, void *out, size_t n)
{
    assert(part == &recovery && at == 32 && n == sizeof descriptor);
    memcpy(out, &descriptor, n);
    return ESP_OK;
}

int esp_image_verify(int mode, const esp_partition_pos_t *part, esp_image_metadata_t *metadata)
{
    assert(mode == ESP_IMAGE_VERIFY && part->offset == PASSPORT_RECOVERY_ADDR);
    assert(part->size == PASSPORT_RECOVERY_BYTES && metadata);
    return intact ? ESP_OK : ESP_FAIL;
}

int esp_flash_read(void *chip, void *out, uint32_t at, size_t n)
{
    assert(!chip && at == PASSPORT_REQUEST_ADDR && n <= sizeof sector);
    memcpy(out, sector, n);
    return ESP_OK;
}

int esp_flash_write(void *chip, const void *in, uint32_t at, uint32_t n)
{
    assert(!chip && at == PASSPORT_REQUEST_ADDR && n == sizeof(passport_boot_request_t));
    if (write_fails) return ESP_FAIL;
    memcpy(sector, in, n);
    return ESP_OK;
}

int esp_flash_erase_region(void *chip, uint32_t at, uint32_t n)
{
    assert(!chip && at == PASSPORT_REQUEST_ADDR && n == sizeof sector);
    memset(sector, 0xff, n);
    ++erases;
    return ESP_OK;
}

void bsp_display_handoff(void) { ++handoffs; }
/* The display is handed off exactly once, immediately before each reset. */
void esp_restart(void) { assert(handoffs == resets + 1); ++resets; }

int main(void)
{
    memset(sector, 0xff, sizeof sector);
    assert(!p_installer_returned());
    present = false;
    assert(!p_installer_enter(0));
    present = true;
    assert(!p_installer_enter(0)); // Unexpected firmware in the recovery slot.
    strcpy(descriptor.project_name, "Passport-Play-Installer");
    recovery.size -= 4096;
    assert(!p_installer_enter(0));
    recovery.size += 4096;
    intact = false;
    assert(!p_installer_enter(0));
    intact = true;
    assert(!p_installer_enter(3));
    assert(erases == 0 && resets == 0 && handoffs == 0);
    write_fails = true;
    assert(!p_installer_enter(2) && resets == 0 && handoffs == 0);
    write_fails = false;
    for (unsigned theme = 0; theme < 3; ++theme) {
        passport_boot_request_t request;
        assert(p_installer_enter(theme) && resets == theme + 1);
        assert(passport_read_request(&request) && passport_is_request(&request, PASSPORT_INSTALL_REQUEST));
        assert(request.theme == theme && !p_installer_returned());
        assert(passport_clear_request());
        assert(passport_write_request(PASSPORT_INSTALL_RETURN, theme));
        assert(p_installer_returned()==2 && !p_installer_returned());
    }
    strcpy(descriptor.version,"4.0-default.3");assert(!p_update_enter(1,"0.9.0-preview.1"));
    strcpy(descriptor.version,"4.0-default.4");assert(p_update_enter(1,"0.9.0-preview.1"));
    passport_boot_request_t update;
    assert(passport_read_request(&update) && passport_is_request(&update,PASSPORT_INSTALL_REQUEST));
    assert(update.purpose==PASSPORT_UPDATE_MAGIC && update.purpose_check==~update.purpose && !strcmp(update.version,"0.9.0-preview.1"));
    assert(passport_write_request(PASSPORT_UPDATE_RETURN,1) && p_installer_returned()==3 && !p_installer_returned());
    puts("Menu admission, three theme handoffs, failed writes and one-shot return verified.");
    return 0;
}
