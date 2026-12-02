#pragma once
#include "host/ble_hs.h"
#include "host/ble_gatt.h"
#include "passport_pad.h"
/* Hooks used only while the shared NimBLE host owns the gamepad profile. */
const struct ble_gatt_svc_def *p_pad_gatt_services(void);
void p_pad_gatt_security(void);
int p_pad_gatt_address(uint8_t *type);
int p_pad_gatt_advertisement(const char *name);
void p_pad_gatt_open(uint16_t conn);
void p_pad_gatt_subscribe(uint16_t conn, uint16_t attr, bool notify);
void p_pad_gatt_close(void);
int p_pad_gatt_repair(uint16_t conn);
