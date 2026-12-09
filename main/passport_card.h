#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
/* Default demo / mini-program TRAE protocol. No settings or identity writes. */
#define P_CARD_NAME_BYTES 48
#define P_CARD_ROLE_BYTES 40
#define P_CARD_SUBTITLE_BYTES 56
#define P_CARD_JPEG_MAX 126976u
#define P_CARD_BANK_BYTES 0x50000u
#define P_CARD_STORE_BYTES (2u * P_CARD_BANK_BYTES)
#define P_CARD_LINK_CAP 272
typedef struct {
  char name[P_CARD_NAME_BYTES], role[P_CARD_ROLE_BYTES],
      subtitle[P_CARD_SUBTITLE_BYTES];
  char title[48], intro[85]; /* Standard-client canonical details; role/subtitle
                                are legacy aliases. */
  char avatar_name[16], sn[25];
  uint32_t revision, photo_generation, pending_photo_generation;
  bool ready, ble_ready, ble_error, connected, receiving, decoding, has_photo,
      legacy_photo, error;
} p_card_info_t;
typedef enum {
  P_CARD_RGB565 = 1,
  P_CARD_RGB565A8 = 2,
  P_CARD_I8 = 3
} p_card_pixels_t;
typedef struct {
  const uint8_t *pixels;
  size_t bytes;
  uint16_t width, height, stride;
  p_card_pixels_t format;
  uint32_t generation;
} p_card_image_t;
/* Init only reads protected identity, loads own profile/photo; starts no BLE.
 */
bool p_card_init(void);
/* Main must stop room radio before enabling BLE on no-PSRAM C3. */
bool p_card_start(void);
/* Bounded shutdown; false retains resources and must veto deep sleep. */
bool p_card_stop(void);
void p_card_snapshot(p_card_info_t *out);
/* Private, per-device link for the on-device connection screen only. Never log it or export it in screenshots. */
bool p_card_binding_url(char *out, size_t cap);
bool p_card_busy(void);
/* True clears the activity flag; BLE traffic is input for the idle timer. */
bool p_card_take_activity(void);
bool p_card_take_installer_request(void);
/* Reads persisted custom RTTTL boot music from NVS (0 if unset/default). */
size_t p_card_load_boot_score(char *out, size_t cap);
/* Returns true once after BLE saves or clears a boot score; *out_len is 0 on clear. */
bool p_card_take_score_update(char *out, size_t cap, size_t *out_len,
                              bool *preview);
/* avatar-01..avatar-08 are immutable I8 96x156 (generation=0, no lease).
 * name="custom" acquires the selected custom RGB565 frame, generation>0.
 * Release every acquired custom avatar via p_card_photo_release(gen), exactly
 * like a photo, only after deleting/rebinding its LVGL image under the lock. */
bool p_card_builtin_avatar(const char *name, p_card_image_t *out);
bool p_card_avatar(const char *name, p_card_image_t *out);
/* Acquire exactly once per visible photo. Release under LVGL lock only after
 * changing/deleting its image source, so uploads never erase visible pixels. */
bool p_card_photo_acquire(p_card_image_t *out);
void p_card_photo_release(uint32_t generation);
/* Call after root UI has bound/rendered a newly received generation. This is
 * the protocol's final [0x02,DONE]; storage/decode alone is not display
 * success. */
void p_card_photo_presented(uint32_t generation);
