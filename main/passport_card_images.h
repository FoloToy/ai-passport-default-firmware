#pragma once
#include "passport_card_store.h"
int card_decode_image(card_store_t *store, bool avatar, uint16_t *width,
                      uint16_t *height);
