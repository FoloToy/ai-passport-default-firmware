#include "passport_pad_ble.h"
#include "passport_pad_gatt.h"
#include "passport_ble_host.h"
#include "esp_mac.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "host/ble_att.h"
#include "host/util/util.h"
#include <stdio.h>
#include <string.h>

#define PAD_UUID(n) BLE_UUID128_INIT(0xa0,0x17,0x41,0xde,0x6c,0x0c,0xdf,0xb6,0x71,0x4b,0xf9,0x46,n,0x00,0xc1,0x97)
static const ble_uuid128_t service = PAD_UUID(1), input = PAD_UUID(2), output = PAD_UUID(3);
static portMUX_TYPE lock = portMUX_INITIALIZER_UNLOCKED;
static p_pad_session_t session;
static uint16_t connection = BLE_HS_CONN_HANDLE_NONE, input_handle;
static bool subscribed;
static uint32_t generation;
static char name[24];
static uint8_t mac[6];
void ble_store_config_init(void);

static int access(uint16_t conn, uint16_t attr, struct ble_gatt_access_ctxt *ctx, void *arg) {
    (void)attr; (void)arg;
    if (ctx->op != BLE_GATT_ACCESS_OP_WRITE_CHR) return BLE_ATT_ERR_READ_NOT_PERMITTED;
    uint8_t data[20];
    uint16_t length = OS_MBUF_PKTLEN(ctx->om), got;
    if (length > sizeof data || length < 2 ||
        ble_hs_mbuf_to_flat(ctx->om, data, length, &got) || got != length)
        return BLE_ATT_ERR_INVALID_ATTR_VALUE_LEN;
    uint32_t now = (uint32_t)(esp_timer_get_time()/1000);
    portENTER_CRITICAL(&lock);
    bool active = conn == connection && subscribed;
    if (active) {
        uint8_t before=session.slot, mode=session.mode;
        bool expired=p_pad_lease_expired(&session,now);
        p_pad_write(&session,data,got,now);
        if (before!=session.slot || mode!=session.mode || expired) generation++;
    }
    portEXIT_CRITICAL(&lock);
    return active ? 0 : BLE_ATT_ERR_UNLIKELY;
}
static const struct ble_gatt_chr_def chars[] = {
    {.uuid=&input.u, .access_cb=access, .val_handle=&input_handle,
     .flags=BLE_GATT_CHR_F_NOTIFY},
    {.uuid=&output.u, .access_cb=access, .flags=BLE_GATT_CHR_F_WRITE},
    {0}
};
static const struct ble_gatt_svc_def services[] = {
    {.type=BLE_GATT_SVC_TYPE_PRIMARY, .uuid=&service.u, .characteristics=chars}, {0}
};
const struct ble_gatt_svc_def *p_pad_gatt_services(void) { return services; }
void p_pad_gatt_security(void) {
    /* Unencrypted Web Bluetooth GATT: Windows Chromium/Edge rejects CCCD
     * writes before its asynchronous system pairing toast completes. */
    ble_hs_cfg.sm_io_cap = BLE_HS_IO_NO_INPUT_OUTPUT;
    ble_hs_cfg.sm_bonding = 0;
    ble_hs_cfg.sm_sc = 0;
    ble_hs_cfg.sm_our_key_dist = 0;
    ble_hs_cfg.sm_their_key_dist = 0;
    ble_hs_cfg.store_status_cb = ble_store_util_status_rr;
    ble_store_config_init();
}
int p_pad_gatt_address(uint8_t *type) {
    /* Stable separate identity keeps bonded hosts' GATT caches apart from the card service. */
    uint8_t addr[6];
    for (unsigned i=0; i<6; i++) addr[i]=mac[5-i];
    addr[5] |= 0xc0;
    *type = BLE_OWN_ADDR_RANDOM;
    return ble_hs_id_set_rnd(addr);
}
int p_pad_gatt_advertisement(const char *label) {
    struct ble_hs_adv_fields adv = {
        .flags=BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP,
        .uuids128=&service, .num_uuids128=1, .uuids128_is_complete=1,
        .appearance=0x03c4, .appearance_is_present=1
    };
    struct ble_hs_adv_fields scan = {
        .name=(const uint8_t *)label, .name_len=(uint8_t)strlen(label), .name_is_complete=1
    };
    int error = ble_gap_adv_set_fields(&adv);
    return error ? error : ble_gap_adv_rsp_set_fields(&scan);
}
void p_pad_gatt_open(uint16_t conn) {
    portENTER_CRITICAL(&lock);
    connection=conn; generation++; subscribed=false; session=(p_pad_session_t){0};
    portEXIT_CRITICAL(&lock);
}
int p_pad_gatt_repair(uint16_t conn) {
    struct ble_gap_conn_desc desc;
    if (!ble_gap_conn_find(conn, &desc) && !ble_store_util_delete_peer(&desc.peer_id_addr))
        return BLE_GAP_REPEAT_PAIRING_RETRY;
    return BLE_GAP_REPEAT_PAIRING_IGNORE;
}
void p_pad_gatt_subscribe(uint16_t conn, uint16_t handle, bool notify) {
    bool just_subscribed = false;
    portENTER_CRITICAL(&lock);
    if (conn == connection && handle == input_handle) {
        just_subscribed = notify && !subscribed;
        subscribed=notify;
        if (!notify){session=(p_pad_session_t){0};generation++;}
    }
    portEXIT_CRITICAL(&lock);
    if (just_subscribed) {
        struct ble_gap_upd_params params = {.itvl_min=12, .itvl_max=24, .latency=0, .supervision_timeout=400};
        (void)ble_gap_update_params(conn,&params);
    }
}
void p_pad_gatt_close(void) {
    portENTER_CRITICAL(&lock);
    connection=BLE_HS_CONN_HANDLE_NONE; generation++; subscribed=false; session=(p_pad_session_t){0};
    portEXIT_CRITICAL(&lock);
}
bool p_pad_ble_start(void) {
    if (esp_read_mac(mac,ESP_MAC_BT)!=ESP_OK) return false;
    snprintf(name,sizeof name,"%s-%02X%02X",P_PAD_RADIO_PREFIX,mac[4],mac[5]);
    return p_ble_start_pad(name);
}
bool p_pad_ble_stop(void) {
    p_pad_gatt_close();
    return p_ble_stop_pad();
}
static void notify(uint16_t conn, const p_pad_packet_t *packet) {
    if (!packet->length || conn==BLE_HS_CONN_HANDLE_NONE) return;
    struct os_mbuf *m=ble_hs_mbuf_from_flat(packet->bytes,packet->length);
    if (m) (void)ble_gatts_notify_custom(conn,input_handle,m);
}
void p_pad_ble_poll(uint32_t now, bool sensor, bool calibrated, p_pad_view_t *view) {
    portENTER_CRITICAL(&lock);
    uint16_t conn=connection;
    bool was_claimed=session.slot!=0;
    p_pad_packet_t packet=p_pad_status(&session,now,sensor,calibrated);
    bool expired=was_claimed && !session.slot;
    if(expired)generation++;
    view->generation=generation;
    view->claimed_at=session.claimed_at;
    view->slot=session.slot;view->mode=session.mode;view->has_screen=session.has_screen;view->screen=session.screen;
    view->layout=session.layout;memcpy(view->values,session.values,sizeof view->values);
    view->linked=conn!=BLE_HS_CONN_HANDLE_NONE && subscribed;
    portEXIT_CRITICAL(&lock);
    memcpy(view->name,name,sizeof name);
    view->advertising=p_ble_host_ready();
    view->failed=p_ble_host_failed();
    /* An expired claim only ends the game session: the page keeps the link and the
     * player leaves with a long press or by disconnecting. */
    notify(conn,&packet);
}
void p_pad_ble_input(const p_pad_packet_t *packet, uint32_t expected) {
    portENTER_CRITICAL(&lock);
    uint8_t kind=packet->bytes[0];
    bool matches=session.mode==PAD_COURT ? (kind==PAD_SWING || kind==PAD_BUTTON) :
                 session.mode==PAD_MOTION ? kind==PAD_MOTION_FRAME :
                 kind==(session.mode==PAD_RACE_AXES?PAD_DRIVE_AXES:PAD_DRIVE);
    bool owned=session.slot ? matches : kind==PAD_BUTTON;
    uint16_t conn=owned && subscribed && generation==expected ? connection : BLE_HS_CONN_HANDLE_NONE;
    portEXIT_CRITICAL(&lock);
    notify(conn,packet);
}
