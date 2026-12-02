#pragma once
#include "passport_card_protocol.h"
#define CARD_FLASH_OFFSET 0x600000u
#define CARD_JPEG_OFFSET 0x1000u
#define CARD_FRAME_OFFSET 0x20000u
#define CARD_AVATAR_OFFSET 0x46000u
#define CARD_AVATAR_BYTES (96u * 156u * 2u)
typedef struct {
  bool (*erase)(void *, uint32_t, size_t);
  bool (*write)(void *, uint32_t, const void *, size_t);
  void *user;
  const uint8_t *mapped;
  size_t size;
} card_flash_t;
typedef struct {
  uint32_t seq, jpeg_len, jpeg_crc, frame_crc, avatar_crc;
  uint16_t width, height;
  uint8_t flags;
  bool valid;
} card_bank_t;
typedef struct {
  card_flash_t flash;
  card_bank_t banks[2], next;
  unsigned refs[2];
  int active, staging;
  uint32_t total, written, frame_written, frame_crc, input_crc;
  bool avatar, prepared;
} card_store_t;
bool card_store_init(card_store_t *s, card_flash_t flash);
int card_store_begin(card_store_t *s, uint32_t total, bool avatar);
int card_store_append(card_store_t *s, const uint8_t *data, size_t n);
int card_store_pixels(card_store_t *s, const uint8_t *data, size_t n);
int card_store_commit(card_store_t *s, uint16_t width, uint16_t height);
void card_store_abort(card_store_t *s);
const uint8_t *card_store_input(const card_store_t *s);
bool card_store_acquire(card_store_t *s, bool avatar, p_card_image_t *out);
void card_store_release(card_store_t *s, uint32_t generation);
