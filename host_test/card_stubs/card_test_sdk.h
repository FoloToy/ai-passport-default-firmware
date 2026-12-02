#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#define ESP_OK 0
#define BLE_HS_CONN_HANDLE_NONE 65535
#define BLE_HS_FOREVER INT32_MAX
#define BLE_HS_ADV_F_DISC_GEN 2
#define BLE_HS_ADV_F_BREDR_UNSUP 4
#define BLE_GAP_CONN_MODE_UND 1
#define BLE_GAP_DISC_MODE_GEN 1
#define BLE_GATT_ACCESS_OP_READ_CHR 1
#define BLE_GATT_ACCESS_OP_WRITE_CHR 2
#define BLE_ATT_ERR_INSUFFICIENT_RES 17
#define BLE_ATT_ERR_UNLIKELY 14
#define BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN 13
#define BLE_ATT_ERR_READ_NOT_PERMITTED 2
#define BLE_GATT_CHR_F_WRITE 8
#define BLE_GATT_CHR_F_WRITE_NO_RSP 4
#define BLE_GATT_CHR_F_NOTIFY 16
#define BLE_GATT_CHR_F_READ 2
#define BLE_GATT_SVC_TYPE_PRIMARY 1
#define BLE_GAP_EVENT_CONNECT 0
#define BLE_GAP_EVENT_DISCONNECT 1
#define BLE_GAP_EVENT_SUBSCRIBE 2
#define BLE_GAP_EVENT_ADV_COMPLETE 3
#define BLE_ERR_REM_USER_CONN_TERM 19
#define BLE_UUID128_INIT(...)                                                  \
  {                                                                            \
    .u = {128}, .value = { __VA_ARGS__ }                                       \
  }
typedef struct {
  int type;
} ble_uuid_t;
typedef struct {
  ble_uuid_t u;
  uint8_t value[16];
} ble_uuid128_t;
struct os_mbuf {
  uint8_t data[300];
  uint16_t size;
};
#define OS_MBUF_PKTLEN(p) ((p)->size)
struct ble_gatt_access_ctxt {
  int op;
  struct os_mbuf *om;
};
struct ble_gatt_chr_def {
  const ble_uuid_t *uuid;
  int (*access_cb)(uint16_t, uint16_t, struct ble_gatt_access_ctxt *, void *);
  uint16_t flags;
  uint16_t *val_handle;
};
struct ble_gatt_svc_def {
  int type;
  const ble_uuid_t *uuid;
  const struct ble_gatt_chr_def *characteristics;
};
struct ble_hs_adv_fields {
  int flags;
  const uint8_t *name;
  const ble_uuid128_t *uuids128;
  int num_uuids128, uuids128_is_complete, appearance, appearance_is_present;
  uint8_t name_len, name_is_complete;
};
struct ble_gap_adv_params {
  int conn_mode, disc_mode;
};
struct ble_gap_event {
  int type;
  union {
    struct {
      int status;
      uint16_t conn_handle;
    } connect;
    struct {
      struct {
        uint16_t conn_handle;
      } conn;
    } disconnect;
    struct {
      uint16_t attr_handle, conn_handle;
      int cur_notify;
    } subscribe;
    struct { uint16_t conn_handle; int status; } enc_change,repeat_pairing;
  };
};
struct ble_hs_cfg {
  unsigned sm_sc, sm_bonding, sm_io_cap, sm_our_key_dist, sm_their_key_dist;
  int (*store_status_cb)(void *,void *);
  void (*sync_cb)(void);
  void (*reset_cb)(int);
};
extern struct ble_hs_cfg ble_hs_cfg;
int nimble_port_init(void);
int nimble_port_deinit(void);
int nimble_port_stop(void);
void nimble_port_run(void);
void nimble_port_freertos_init(void (*)(void *));
void nimble_port_freertos_deinit(void);
int ble_gap_adv_set_fields(const struct ble_hs_adv_fields *);
int ble_gap_adv_start(uint8_t, void *, int32_t,
                      const struct ble_gap_adv_params *,
                      int (*)(struct ble_gap_event *, void *), void *);
int ble_gap_adv_stop(void);
int ble_gap_terminate(uint16_t, uint8_t);
int ble_att_set_preferred_mtu(uint16_t);
int ble_hs_id_infer_auto(int, uint8_t *);
int ble_hs_mbuf_to_flat(struct os_mbuf *, void *, uint16_t, uint16_t *);
struct os_mbuf *ble_hs_mbuf_from_flat(const void *, uint16_t);
int os_mbuf_append(struct os_mbuf *, const void *, uint16_t);
int ble_gatts_count_cfg(const struct ble_gatt_svc_def *);
int ble_gatts_add_svcs(const struct ble_gatt_svc_def *);
int ble_gatts_notify_custom(uint16_t, uint16_t, struct os_mbuf *);
void ble_svc_gap_init(void);
void ble_svc_gatt_init(void);
int ble_svc_gap_device_name_set(const char *);
#define pdPASS 1
#define pdMS_TO_TICKS(n) (n)
typedef unsigned TickType_t;
int xTaskCreate(void (*)(void *), const char *, unsigned, void *, unsigned,
                void *);
void vTaskDelay(unsigned);
void vTaskDelete(void *);
int64_t esp_timer_get_time(void);

#define BLE_GAP_EVENT_ENC_CHANGE 4
#define BLE_GAP_EVENT_REPEAT_PAIRING 5
#define BLE_GATT_CHR_F_NOTIFY_INDICATE_ENC 0x8000
#define BLE_GATT_CHR_F_WRITE_ENC 0x200
#define BLE_HS_IO_NO_INPUT_OUTPUT 3
#define BLE_SM_PAIR_KEY_DIST_ENC 1
#define BLE_SM_PAIR_KEY_DIST_ID 2
#define BLE_OWN_ADDR_RANDOM 1
#define BLE_GAP_REPEAT_PAIRING_RETRY 1
#define BLE_GAP_REPEAT_PAIRING_IGNORE 2
#define ESP_MAC_BT 1
typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(p) ((void)(p))
#define portEXIT_CRITICAL(p) ((void)(p))
struct ble_gap_upd_params { int itvl_min,itvl_max,latency,supervision_timeout; };
struct ble_gap_conn_desc { int peer_id_addr; };
int esp_read_mac(uint8_t *,int);
int ble_hs_id_set_rnd(const uint8_t *);
int ble_gap_adv_rsp_set_fields(const struct ble_hs_adv_fields *);
int ble_gap_security_initiate(uint16_t);
int ble_gap_update_params(uint16_t,const struct ble_gap_upd_params *);
int ble_gap_conn_find(uint16_t,struct ble_gap_conn_desc *);
int ble_store_util_delete_peer(const int *);
int ble_store_util_status_rr(void *,void *);
