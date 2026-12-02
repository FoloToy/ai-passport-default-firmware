#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
typedef struct {
  void (*bytes)(void *, const uint8_t *, size_t);
  void (*connection)(void *, bool);
  void *user;
} card_ble_callbacks_t;
bool card_ble_start(const uint8_t identity[72], const char *sn,
                    card_ble_callbacks_t callbacks);
void card_ble_quiet(void);
bool card_ble_stop(void);
void card_ble_notify(uint8_t type, uint8_t status);
bool card_ble_ready(void);

bool card_ble_failed(void);
