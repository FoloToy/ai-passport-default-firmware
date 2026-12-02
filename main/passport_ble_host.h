#pragma once
#include <stdbool.h>
/* Card and gamepad use the same host lifecycle, with distinct GATT identities. */
bool p_ble_start_pad(const char *name);
bool p_ble_host_ready(void);
bool p_ble_host_failed(void);
bool p_ble_stop_pad(void);
