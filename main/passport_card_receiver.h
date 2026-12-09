#pragma once
#include "passport_card_store.h"
#include "passport_rtttl.h"
typedef struct card_rx card_rx_t;
typedef struct {
  bool (*save_profile)(void *, const card_profile_t *);
  void (*notify)(void *, uint8_t type, uint8_t status);
  void (*start_decode)(void *, bool avatar, uint32_t session);
  void (*changed)(void *);
  void *user;
  void (*enter_installer)(void *);
  bool (*save_score)(void *, const char *score, size_t len);
} card_rx_ops_t;
struct card_rx {
  card_frame_t frame;
  card_profile_t profile;
  card_store_t *store;
  card_rx_ops_t ops;
  bool connected, receiving, decoding, avatar, score_receiving;
  uint16_t score_total, score_written;
  char score_buf[P_RTTTL_MAX];
  uint32_t session, job_session, at, pending_photo;
};
void card_rx_init(card_rx_t *, card_store_t *, const card_profile_t *,
                  card_rx_ops_t);
void card_rx_connect(card_rx_t *);
void card_rx_disconnect(card_rx_t *);
void card_rx_feed(card_rx_t *, const uint8_t *, size_t, uint32_t now);
void card_rx_tick(card_rx_t *, uint32_t now);
/* Decoder writes pixels, then reports result; receiver performs atomic commit.
 */
void card_rx_image_done(card_rx_t *, int status, uint16_t width,
                        uint16_t height);
void card_rx_presented(card_rx_t *, uint32_t generation);
