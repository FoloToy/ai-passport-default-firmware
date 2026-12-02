#pragma once
#include <stdbool.h>
#include <stdint.h>
#define UPDATE_PROJECT_ID 2270
#define UPDATE_ORIGIN "https://ai-passport.folotoy.cn"
#define UPDATE_PLAY_URL UPDATE_ORIGIN "/api/plays/id/2270"
#define UPDATE_DOWNLOAD_PATH "/api/download/community/community-52fee465"
#define UPDATE_DOWNLOAD_URL UPDATE_ORIGIN UPDATE_DOWNLOAD_PATH
#define UPDATE_APP_OFFSET 0x10000u
typedef struct { uint32_t size; uint8_t sha[32]; char version[32]; } update_release_t;
bool update_version_order(const char *candidate,const char *installed,int *order);
bool update_parse_release(const char *json,update_release_t *release);
/* Raw bytes starting at offset 32 of the ESP application. */
bool update_read_descriptor(const uint8_t descriptor[80],char version[32]);
