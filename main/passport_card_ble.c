/* GATT/name/72-byte identity mirror the default firmware demo; no provisioning,
 * broadcast profile packets, scanner, pairing keys, OTA or debug secret output.
 */
#include "passport_card_ble.h"
#include "passport_pad_gatt.h"
#include "passport_ble_host.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "host/ble_att.h"
#include "host/ble_gatt.h"
#include "host/ble_hs.h"
#include "host/util/util.h"
#include "nimble/nimble_port.h"
#include "nimble/nimble_port_freertos.h"
#include "services/gap/ble_svc_gap.h"
#include "services/gatt/ble_svc_gatt.h"
#include <stdatomic.h>
#include <string.h>
#define UUID(n)                                                                \
  BLE_UUID128_INIT(n, 0, 0, 0, 0, 0, 0, 0, 0x44, 0x52, 0x41, 0x43, 0x45, 0x41, \
                   0x52, 0x54)
static const ble_uuid128_t service = UUID(0), command = UUID(0x10),
                           status_uuid = UUID(0x11), identity_uuid = UUID(0x12);
static bool pad_profile; /* immutable until host teardown completes */
static struct ble_hs_cfg previous_host_config;
static bool pad_configured;
static void restore_host_config(void) {
  if (pad_configured) {
    ble_hs_cfg=previous_host_config;
    pad_configured=false;
  }
}
static uint8_t identity_blob[72], address_type;
static char device_name[25];
static struct ble_gatt_chr_def characteristics[4];
static struct ble_gatt_svc_def services[2];
static card_ble_callbacks_t callbacks;
static uint16_t notify_handle;
static atomic_uint connection = BLE_HS_CONN_HANDLE_NONE;
static atomic_bool initialized, synchronized, quiet, tearing_down, subscribed,
    host_stopped, fault;
static int gap_event(struct ble_gap_event *, void *);
static void advertise(void) {
  if (atomic_load(&quiet))
    return;
  struct ble_hs_adv_fields fields = {0};
  fields.flags = BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP;
  fields.name = (uint8_t *)device_name;
  fields.name_len = (uint8_t)strlen(device_name);
  fields.name_is_complete = 1;
  struct ble_gap_adv_params params = {.conn_mode = BLE_GAP_CONN_MODE_UND,
                                      .disc_mode = BLE_GAP_DISC_MODE_GEN};
  if ((pad_profile ? p_pad_gatt_advertisement(device_name) : ble_gap_adv_set_fields(&fields)) != 0 ||
      ble_gap_adv_start(address_type, NULL, BLE_HS_FOREVER, &params, gap_event,
                        NULL) != 0)
    atomic_store(&fault, true);
}
static int access(uint16_t conn, uint16_t attr,
                  struct ble_gatt_access_ctxt *ctxt, void *arg) {
  (void)attr;
  (void)arg;
  if (ctxt->op == BLE_GATT_ACCESS_OP_READ_CHR)
    return os_mbuf_append(ctxt->om, identity_blob, sizeof identity_blob) == 0
               ? 0
               : BLE_ATT_ERR_INSUFFICIENT_RES;
  if (ctxt->op != BLE_GATT_ACCESS_OP_WRITE_CHR || atomic_load(&quiet) ||
      conn != atomic_load(&connection))
    return BLE_ATT_ERR_UNLIKELY;
  uint16_t size = OS_MBUF_PKTLEN(ctxt->om), got = 0;
  uint8_t bytes[260];
  if (!size || size > sizeof bytes)
    return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
  if (ble_hs_mbuf_to_flat(ctxt->om, bytes, size, &got) != 0 || got != size)
    return BLE_ATT_ERR_UNLIKELY;
  if (callbacks.bytes)
    callbacks.bytes(callbacks.user, bytes, size);
  return 0;
}
static int notify_access(uint16_t conn, uint16_t attr,
                         struct ble_gatt_access_ctxt *ctxt, void *arg) {
  (void)conn;
  (void)attr;
  (void)ctxt;
  (void)arg;
  return BLE_ATT_ERR_READ_NOT_PERMITTED;
}
static int gap_event(struct ble_gap_event *event, void *arg) {
  (void)arg;
  switch (event->type) {
  case BLE_GAP_EVENT_CONNECT:
    if (event->connect.status == 0) {
      if (atomic_load(&quiet)) {
        ble_gap_terminate(event->connect.conn_handle,
                          BLE_ERR_REM_USER_CONN_TERM);
        break;
      }
      atomic_store(&connection, event->connect.conn_handle);
      atomic_store(&subscribed, false);
      ble_att_set_preferred_mtu(256);
      if (pad_profile) p_pad_gatt_open(event->connect.conn_handle);
      else if (callbacks.connection)
        callbacks.connection(callbacks.user, true);
    } else
      advertise();
    break;
  case BLE_GAP_EVENT_DISCONNECT:
    if (event->disconnect.conn.conn_handle == atomic_load(&connection)) {
      atomic_store(&connection, BLE_HS_CONN_HANDLE_NONE);
      atomic_store(&subscribed, false);
      if (pad_profile) p_pad_gatt_close();
      else if (!atomic_load(&quiet) && callbacks.connection)
        callbacks.connection(callbacks.user, false);
      advertise();
    }
    break;
  case BLE_GAP_EVENT_SUBSCRIBE:
    if (pad_profile) p_pad_gatt_subscribe(event->subscribe.conn_handle, event->subscribe.attr_handle, event->subscribe.cur_notify != 0);
    else if (event->subscribe.attr_handle == notify_handle)
      atomic_store(&subscribed, event->subscribe.cur_notify != 0);
    break;
  case BLE_GAP_EVENT_REPEAT_PAIRING:
    if (pad_profile) return p_pad_gatt_repair(event->repeat_pairing.conn_handle);
    break;
  case BLE_GAP_EVENT_ENC_CHANGE:
    if (pad_profile && event->enc_change.status) (void)ble_gap_terminate(event->enc_change.conn_handle,BLE_ERR_REM_USER_CONN_TERM);
    break;
  case BLE_GAP_EVENT_ADV_COMPLETE:
    advertise();
    break;
  default:
    break;
  }
  return 0;
}
static void sync_ready(void) {
  if ((pad_profile ? p_pad_gatt_address(&address_type) : ble_hs_id_infer_auto(0, &address_type)) == 0) {
    atomic_store(&fault, false);
    atomic_store(&synchronized, true);
    advertise();
  } else
    atomic_store(&fault, true);
}
static void reset(int reason) {
  (void)reason;
  if (pad_profile) p_pad_gatt_close();
  atomic_store(&synchronized, false);
  atomic_store(&fault, true);
}
static void host(void *arg) {
  (void)arg;
  nimble_port_run();
  nimble_port_freertos_deinit();
}
static bool start(const uint8_t *id, const char *sn, card_ble_callbacks_t cb, bool pad) {
  if (atomic_load(&tearing_down))
    return false;
  if (atomic_load(&initialized))
    return pad_profile == pad && !atomic_load(&quiet) && !atomic_load(&host_stopped);
  pad_profile = pad;
  if (id) memcpy(identity_blob, id, 72);
  memset(device_name, 0, sizeof device_name);
  size_t n = strlen(sn);
  if (n > 24)
    n = 24;
  memcpy(device_name, sn, n);
  callbacks = cb;
  atomic_store(&quiet, false);
  atomic_store(&synchronized, false);
  atomic_store(&host_stopped, false);
  atomic_store(&fault, false);
  atomic_store(&connection, BLE_HS_CONN_HANDLE_NONE);
  if (nimble_port_init() != 0)
    return false;
  memset(characteristics, 0, sizeof characteristics);
  memset(services, 0, sizeof services);
  characteristics[0] = (struct ble_gatt_chr_def){
      .uuid = &command.u,
      .access_cb = access,
      .flags = BLE_GATT_CHR_F_WRITE | BLE_GATT_CHR_F_WRITE_NO_RSP};
  characteristics[1] = (struct ble_gatt_chr_def){.uuid = &status_uuid.u,
                                                 .access_cb = notify_access,
                                                 .flags = BLE_GATT_CHR_F_NOTIFY,
                                                 .val_handle = &notify_handle};
  characteristics[2] = (struct ble_gatt_chr_def){.uuid = &identity_uuid.u,
                                                 .access_cb = access,
                                                 .flags = BLE_GATT_CHR_F_READ};
  services[0] = (struct ble_gatt_svc_def){.type = BLE_GATT_SVC_TYPE_PRIMARY,
                                          .uuid = &service.u,
                                          .characteristics = characteristics};
  ble_svc_gap_init();
  ble_svc_gatt_init();
  ble_hs_cfg.sync_cb = sync_ready;
  ble_hs_cfg.reset_cb = reset;
  const struct ble_gatt_svc_def *active = pad ? p_pad_gatt_services() : services;
  if (pad) {
    previous_host_config=ble_hs_cfg;
    pad_configured=true;
    p_pad_gatt_security();
  }
  if (ble_gatts_count_cfg(active) || ble_gatts_add_svcs(active) ||
      ble_svc_gap_device_name_set(device_name)) {
    restore_host_config();
    if (nimble_port_deinit()!=0) {
      atomic_store(&host_stopped,true);
      atomic_store(&quiet,true);
      atomic_store(&initialized,true);
    }
    return false;
  }
  atomic_store(&initialized, true);
  nimble_port_freertos_init(host);
  return true;
}
bool card_ble_start(const uint8_t id[72], const char *sn, card_ble_callbacks_t cb) {
  return start(id,sn,cb,false);
}
bool p_ble_start_pad(const char *name) {
  return start(NULL,name,(card_ble_callbacks_t){0},true);
}
void card_ble_notify(uint8_t type, uint8_t status) {
  if (pad_profile) return;
  unsigned conn = atomic_load(&connection);
  if (!atomic_load(&initialized) || atomic_load(&quiet) ||
      !atomic_load(&subscribed) || conn == BLE_HS_CONN_HANDLE_NONE)
    return;
  uint8_t bytes[] = {type, status};
  struct os_mbuf *packet = ble_hs_mbuf_from_flat(bytes, 2);
  if (packet)
    (void)ble_gatts_notify_custom((uint16_t)conn, notify_handle, packet);
}
static void quiet_host(void) {
  atomic_store(&quiet, true);
  if (!atomic_load(&initialized) || atomic_load(&tearing_down) ||
      atomic_load(&host_stopped))
    return;
  (void)ble_gap_adv_stop();
  unsigned conn = atomic_load(&connection);
  if (conn != BLE_HS_CONN_HANDLE_NONE)
    (void)ble_gap_terminate((uint16_t)conn, BLE_ERR_REM_USER_CONN_TERM);
}
static void teardown(void *arg) {
  (void)arg;
  bool stopped = atomic_load(&host_stopped) || nimble_port_stop() == 0;
  if (stopped) {
    atomic_store(&host_stopped, true);
    restore_host_config();
    if (nimble_port_deinit() == 0) {
      atomic_store(&initialized, false);
      atomic_store(&synchronized, false);
      atomic_store(&connection, BLE_HS_CONN_HANDLE_NONE);
    }
  }
  atomic_store(&tearing_down, false);
  vTaskDelete(NULL);
}
static bool stop_host(void) {
  if (!atomic_load(&initialized))
    return !atomic_load(&tearing_down);
  quiet_host();
  bool expected = false;
  if (atomic_compare_exchange_strong(&tearing_down, &expected, true) &&
      xTaskCreate(teardown, "card_ble_stop", 3072, NULL, 4, NULL) != pdPASS) {
    atomic_store(&tearing_down, false);
    return false;
  }
  uint64_t at = (uint64_t)esp_timer_get_time() / 1000;
  while ((atomic_load(&initialized) || atomic_load(&tearing_down)) &&
         (uint64_t)esp_timer_get_time() / 1000 - at < 1500)
    vTaskDelay(pdMS_TO_TICKS(5));
  return !atomic_load(&initialized) && !atomic_load(&tearing_down);
}
bool p_ble_host_ready(void) {
  return atomic_load(&initialized) && !atomic_load(&quiet) &&
         atomic_load(&synchronized) && !atomic_load(&fault);
}

bool p_ble_host_failed(void) { return atomic_load(&fault); }
bool card_ble_stop(void) { return !pad_profile ? stop_host() : true; }
void card_ble_quiet(void) { if (!pad_profile) quiet_host(); }
bool p_ble_stop_pad(void) { return pad_profile ? stop_host() : true; }
bool card_ble_ready(void) { return !pad_profile && p_ble_host_ready(); }
bool card_ble_failed(void) { return !pad_profile && p_ble_host_failed(); }
