#pragma once
#include "passport_pad.h"
bool p_pad_ble_start(unsigned profile);
bool p_pad_ble_stop(void);
/* Call from the app task. BLE callbacks publish whole screen updates. */
void p_pad_ble_poll(uint32_t now, bool sensor, bool calibrated, p_pad_view_t *view);
void p_pad_ble_input(const p_pad_packet_t *input, uint32_t generation);
