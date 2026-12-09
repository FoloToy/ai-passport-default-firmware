#pragma once
#include "passport_card.h"
typedef struct {
  char name[48], title[48], intro[85], avatar[16];
  uint8_t img_mode;
} card_profile_t;
typedef struct {
  uint8_t bytes[260];
  uint16_t have, need;
  uint32_t at;
} card_frame_t;
uint32_t card_crc32_seed(uint32_t seed, const void *data, size_t size);
uint32_t card_crc32(const void *data, size_t size);
/* Wire frame types and control opcodes. */
enum {
  CARD_TYPE_CONFIG = 1,
  CARD_TYPE_IMAGE = 2,
  CARD_TYPE_SCORE = 3,
  CARD_TYPE_CONTROL = 7
};
enum {
  CARD_CONTROL_ENTER_INSTALLER = 1
};
/* Default-demo wire statuses, unchanged. */
enum {
  CARD_ACK = 0,
  CARD_DONE = 1,
  CARD_FRAME = 0x10,
  CARD_TIMEOUT = 0x11,
  CARD_SEQUENCE = 0x12,
  CARD_PARSE = 0x13,
  CARD_NO_FIELDS = 0x14,
  CARD_TOO_LONG = 0x15,
  CARD_STORAGE = 0x16,
  CARD_DECODE = 0x17,
  CARD_UNSUPPORTED = 0x18,
  CARD_FORMAT = 0x19,
  CARD_INCOMPLETE = 0x1a,
  CARD_BUSY = 0x1b,
  CARD_NOT_READY = 0x1c,
  CARD_AVATAR = 0x1d
};
/* 1 complete; 0 waiting; negative status. Single ATT write never crosses
 * frames. */
int card_frame_push(card_frame_t *f, const uint8_t *data, size_t n,
                    uint32_t now, uint8_t *type, const uint8_t **payload,
                    uint16_t *length);
int card_config(card_profile_t *profile, const uint8_t *json, size_t n);
int card_jpeg_probe(const uint8_t *data, size_t size, uint16_t *width,
                    uint16_t *height);
/* Read-only raw NVS parser: never calls an NVS init/write/repair routine. */
bool card_identity(const uint8_t *raw, size_t size, const uint8_t mac[6],
                   uint8_t blob[72]);
bool card_identity_and_link(const uint8_t *raw, size_t size, const uint8_t mac[6],
                            uint8_t blob[72], char *link, size_t cap);
