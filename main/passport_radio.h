#pragma once
#include "hr_core.h"
#include "passport_duel.h"
#include <stdbool.h>
#include <stdint.h>
/* Explicit room lifetime only. No association, STA netif, BLE or NVS access.
 * Start is idempotent; on success root initializes fresh core+RPS boot/session,
 * identity_enable, room_enable/join, then enables the sole audio owner room.
 * Stop disables audio gates, quiesces callbacks, releases per-room resources.
 * False stop means recovery is incomplete: do not enter sleep or start another
 * radio owner. Retry stop. esp-netif foundation is once-per-boot (IDF cannot
 * deinitialize it); event loop is deleted only when this adapter created it. */
bool p_radio_start(uint8_t mac[6]);
bool p_radio_stop(void);
/* Main-task only. Samples current esp_timer for queued RX rather than trusting
 * a main-loop sample older than callbacks. Always elects/ticks core and RPS.
 * HR_RPS receive order: route -> valid(before receive) -> hr_receive -> RPS.
 * Sole codec owner sees generation-tagged gates and fresh 20ms ADPCM blocks.
 * Model hardware_ok=false fails audio closed (including missing send callback).
 * Returns the radio clock after the last consumed packet. Membership must be
 * judged no earlier than this: a HELLO that arrived after the caller sampled
 * `now` would otherwise read as 4 billion ms old and the peer would vanish.
 */
uint32_t p_radio_poll(hr_core_t *core,p_duel_t *duel,uint32_t now);
unsigned p_radio_drops(void);
/* Recent valid voice only; discovery/idle grants do not count as user activity. */
bool p_radio_busy(void);
bool p_radio_ready(void);
