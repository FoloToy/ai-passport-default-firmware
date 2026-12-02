#pragma once
#include <stdint.h>
#include <stdbool.h>
#define PASSPORT_ID_START 0x356000u
#define PASSPORT_ID_END 0x35a000u
#define PASSPORT_JOURNAL_MAGIC 0x49505234u
#define PASSPORT_REQUEST_ADDR 0x6ba000u
#define PASSPORT_RECOVERY_ADDR 0x6c0000u
#define PASSPORT_RECOVERY_BYTES 0x140000u
#define PASSPORT_INSTALL_REQUEST 0x4d495350u
#define PASSPORT_INSTALL_RETURN  0x52505350u

#define PASSPORT_UPDATE_MAGIC 0x55504431u
#define PASSPORT_UPDATE_RETURN 0x55505231u
/* First four words remain compatible with the existing bootloader. */
typedef struct { uint32_t tag, check, theme, theme_check, purpose, purpose_check; char version[32]; } passport_boot_request_t;
static inline passport_boot_request_t passport_new_request(uint32_t tag,unsigned theme) {
    return (passport_boot_request_t){.tag=tag,.check=~tag,.theme=theme,.theme_check=~theme};
}
static inline bool passport_is_request(const passport_boot_request_t *r,uint32_t tag) {
    return r->tag==tag && r->check==~tag && r->theme<3 && r->theme_check==~r->theme;
}
