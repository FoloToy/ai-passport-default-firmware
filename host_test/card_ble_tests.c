#include "card_test_sdk.h"
#include "passport_card_ble.h"
#include "passport_pad_ble.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
struct ble_hs_cfg ble_hs_cfg;
static bool pad_test;
static uint8_t last_packet[PAD_MOTION_BYTES];
static int encrypted,stored,scan_name,param_updates;
static int live, host_running, init_calls, stop_calls, deinit_calls, fail_init,
    fail_stop, fail_deinit, fail_task;
static unsigned connects, disconnects, received, packets;
static int64_t clock_ms;
static int (*gap)(struct ble_gap_event *, void *);
static void (*pending_task)(void *);
static const struct ble_gatt_svc_def *table;
int nimble_port_init(void) {
  init_calls++;
  if (fail_init-- > 0)
    return -1;
  assert(!live);
  live = host_running = 1;
  return 0;
}
int nimble_port_deinit(void) {
  assert(live);
  deinit_calls++;
  if (fail_deinit-- > 0)
    return -1;
  live = 0;
  return 0;
}
int nimble_port_stop(void) {
  assert(live);
  stop_calls++;
  if (fail_stop-- > 0)
    return -1;
  host_running = 0;
  return 0;
}
void nimble_port_run(void) {}
void nimble_port_freertos_init(void (*fn)(void *)) {
  (void)fn;
  ble_hs_cfg.sync_cb();
}
void nimble_port_freertos_deinit(void) {}
int ble_gap_adv_set_fields(const struct ble_hs_adv_fields *f) {
  assert(live && host_running);
  if(!pad_test)assert(f->name_len==12);
  else {
    const uint8_t uuid[]={0xa0,0x17,0x41,0xde,0x6c,0x0c,0xdf,0xb6,0x71,0x4b,0xf9,0x46,1,0,0xc1,0x97};
    assert(!f->name_len && f->appearance==0x03c4 && f->num_uuids128==1 && f->uuids128_is_complete);
    assert(!memcmp(f->uuids128->value,uuid,16));
  }
  return 0;
}
int ble_gap_adv_start(uint8_t type, void *a, int32_t t,
                      const struct ble_gap_adv_params *p,
                      int (*cb)(struct ble_gap_event *, void *), void *u) {
  (void)type;
  (void)a;
  (void)t;
  (void)p;
  (void)u;
  assert(live && host_running);
  gap = cb;
  return 0;
}
int ble_gap_adv_stop(void) {
  assert(live && host_running);
  return 0;
}
int ble_gap_terminate(uint16_t conn, uint8_t reason) {
  (void)reason;
  assert(live && host_running);
  struct ble_gap_event e = {.type = BLE_GAP_EVENT_DISCONNECT,
                            .disconnect.conn.conn_handle = conn};
  gap(&e, NULL);
  return 0;
}
int ble_att_set_preferred_mtu(uint16_t mtu) {
  assert(mtu == 256);
  return 0;
}
int ble_hs_id_infer_auto(int unused, uint8_t *type) {
  (void)unused;
  *type = 0;
  return 0;
}
int ble_hs_mbuf_to_flat(struct os_mbuf *m, void *out, uint16_t n,
                        uint16_t *got) {
  memcpy(out, m->data, n);
  *got = n;
  return 0;
}
static struct os_mbuf packet;
struct os_mbuf *ble_hs_mbuf_from_flat(const void *p, uint16_t n) {
  memcpy(packet.data, p, n);
  packet.size = n;
  return &packet;
}
int os_mbuf_append(struct os_mbuf *m, const void *p, uint16_t n) {
  assert(n <= sizeof m->data);
  memcpy(m->data, p, n);
  m->size = n;
  return 0;
}
int ble_gatts_count_cfg(const struct ble_gatt_svc_def *s) {
  assert(live);
  (void)s;
  return 0;
}
int ble_gatts_add_svcs(const struct ble_gatt_svc_def *s) {
  table = s;
  *s[0].characteristics[pad_test?0:1].val_handle = 42;
  return 0;
}
int ble_gatts_notify_custom(uint16_t conn, uint16_t handle, struct os_mbuf *m) {
  assert(live && host_running && conn == 7 && handle == 42 && (pad_test ? m->size<=sizeof last_packet : m->size==2));
  if(pad_test)memcpy(last_packet,m->data,m->size);
  packets++;
  return 0;
}
void ble_svc_gap_init(void) {}
void ble_svc_gatt_init(void) {}
int ble_svc_gap_device_name_set(const char *name) {
  assert(!strcmp(name,pad_test?"Passport-A12B":"001122aabbcc"));
  return 0;
}
int xTaskCreate(void (*fn)(void *), const char *name, unsigned stack, void *arg,
                unsigned priority, void *out) {
  (void)name;
  (void)stack;
  (void)arg;
  (void)priority;
  (void)out;
  if (fail_task-- > 0)
    return 0;
  assert(!pending_task);
  pending_task = fn;
  return 1;
}
void vTaskDelay(unsigned n) {
  clock_ms += n;
  if (pending_task) {
    void (*fn)(void *) = pending_task;
    pending_task = NULL;
    fn(NULL);
  }
}
void vTaskDelete(void *p) { (void)p; }
int64_t esp_timer_get_time(void) { return clock_ms * 1000; }
int esp_read_mac(uint8_t *m,int type){assert(type==ESP_MAC_BT);memcpy(m,(uint8_t[]){2,3,4,5,0xa1,0x2b},6);return 0;}
int ble_hs_id_set_rnd(const uint8_t *m){assert(m[0]==0x2b && m[5]==0xc2);return 0;}
int ble_gap_adv_rsp_set_fields(const struct ble_hs_adv_fields *f){
 assert(f->name_is_complete && f->name_len==13 && !memcmp(f->name,"Passport-A12B",13));scan_name++;return 0;
}
int ble_gap_security_initiate(uint16_t conn){assert(conn==7);encrypted++;return 0;}
int ble_gap_update_params(uint16_t conn,const struct ble_gap_upd_params *p){assert(conn==7&&p->itvl_min==6&&p->itvl_max==12);param_updates++;return 0;}
int ble_gap_conn_find(uint16_t c,struct ble_gap_conn_desc *d){(void)c;d->peer_id_addr=15;return 0;}
int ble_store_util_delete_peer(const int *a){return *a!=15;}
int ble_store_util_status_rr(void *e,void *a){(void)e;(void)a;return 0;}
void ble_store_config_init(void){stored++;}

static void connection(void *u, bool connected) {
  (void)u;
  if (connected)
    connects++;
  else
    disconnects++;
}
static void bytes(void *u, const uint8_t *p, size_t n) {
  (void)u;
  assert(n == 4 && p[0] == 1);
  received++;
}
static void start(void) {
  uint8_t identity[72] = {1};
  assert(card_ble_start(identity, "001122aabbcc",
                        (card_ble_callbacks_t){bytes, connection, NULL}));
  assert(card_ble_ready());
}
static void connect(void) {
  struct ble_gap_event e = {.type = BLE_GAP_EVENT_CONNECT,
                            .connect = {.status = 0, .conn_handle = 7}};
  assert(gap);
  gap(&e, NULL);
}
static int pad_write(uint16_t conn,const uint8_t *bytes,size_t n){
 struct os_mbuf m={.size=(uint16_t)n};memcpy(m.data,bytes,n);
 struct ble_gatt_access_ctxt c={.op=BLE_GATT_ACCESS_OP_WRITE_CHR,.om=&m};
 return table[0].characteristics[1].access_cb(conn,0,&c,NULL);
}
static void pad_transport(void){
 pad_test=true;assert(p_pad_ble_start());assert(stored&&scan_name&&!ble_hs_cfg.sm_sc&&!ble_hs_cfg.sm_bonding);
 assert(!(table[0].characteristics[0].flags & BLE_GATT_CHR_F_NOTIFY_INDICATE_ENC));
 assert(!(table[0].characteristics[1].flags & BLE_GATT_CHR_F_WRITE_ENC));
 assert(table[0].characteristics[0].flags & BLE_GATT_CHR_F_NOTIFY);
 assert(table[0].characteristics[1].flags & BLE_GATT_CHR_F_WRITE);
 assert(((const ble_uuid128_t*)table[0].characteristics[1].uuid)->value[12]==3);
 connect();assert(!encrypted && !param_updates);uint8_t claim[]={1,1,2};
 assert(pad_write(7,claim,3)!=0);
 struct ble_gap_event e={.type=BLE_GAP_EVENT_SUBSCRIBE,.subscribe={.conn_handle=7,.attr_handle=42,.cur_notify=1}};
 gap(&e,NULL);assert(param_updates==1);assert(pad_write(6,claim,3)!=0);assert(pad_write(7,claim,3)==0);
 p_pad_view_t v={0};p_pad_ble_poll(200,true,true,&v);
 assert(v.slot==2&&v.linked&&v.advertising&&!v.has_screen&&!strcmp(v.name,"Passport-A12B"));
 const uint8_t caps=PAD_CAP_RACE|PAD_CAP_AXES|PAD_CAP_WIDGETS|PAD_CAP_MOTION;
 assert(!memcmp(last_packet,(uint8_t[]){1,1,2,3|caps},4));
 uint8_t line[]={16,55,'P','2'};assert(!pad_write(7,line,sizeof line));
 line[0]=17;line[2]='7';line[3]='0';assert(!pad_write(7,line,sizeof line));
 p_pad_ble_poll(300,true,true,&v);assert(!v.has_screen);
 line[0]=18;line[2]='O';line[3]='K';assert(!pad_write(7,line,sizeof line));
 p_pad_ble_poll(400,true,true,&v);assert(v.has_screen&&!strcmp(v.screen.line[2],"OK"));
 p_pad_ble_input(&(p_pad_packet_t){{2,0xfe,1,0x7f},4},v.generation);assert(!memcmp(last_packet,(uint8_t[]){2,0xfe,1,0x7f},4));
 uint32_t court_generation=v.generation;
 uint8_t drive_claim[]={1,1,2,PAD_RACE_AXES};assert(!pad_write(7,drive_claim,4));
 p_pad_ble_poll(500,true,true,&v);assert(v.mode==PAD_RACE_AXES&&!v.has_screen&&v.generation!=court_generation);
 assert(last_packet[3]==(3|caps|PAD_IN_RACE));
 p_pad_packet_t drive={{5,1,2,3,4,7,1},7};unsigned sent=packets;
 p_pad_ble_input(&drive,court_generation);p_pad_ble_input(&(p_pad_packet_t){{PAD_BUTTON,1},2},v.generation);assert(packets==sent);
 p_pad_ble_input(&drive,v.generation);assert(packets==sent+1&&!memcmp(last_packet,drive.bytes,7));
 drive_claim[3]=PAD_RACE;assert(!pad_write(7,drive_claim,4));p_pad_ble_poll(600,true,true,&v);
 assert(v.mode==PAD_RACE);sent=packets;p_pad_ble_input(&drive,v.generation);assert(packets==sent);
 drive_claim[3]=PAD_MOTION;assert(!pad_write(7,drive_claim,4));p_pad_ble_poll(620,true,true,&v);
 assert(v.mode==PAD_MOTION&&last_packet[3]==(3|caps));
 uint8_t widget[]={PAD_WIDGET,1,0,PAD_W_TEXT,0,0,'H','I'},layout[]={PAD_LAYOUT,1,1,0},values[]={PAD_VALUES,7,0};
 assert(!pad_write(7,widget,sizeof widget)&&!pad_write(7,layout,4)&&!pad_write(7,values,3));
 p_pad_ble_poll(640,true,true,&v);assert(v.layout.count==1&&!strcmp(v.layout.widget[0].label,"HI")&&v.values[0]==7);
 sent=packets;p_pad_ble_input(&drive,v.generation);assert(packets==sent);
 p_pad_packet_t frame={{PAD_MOTION_FRAME,1,2,3,4,5,6,7,8,9,10,11,12,4,1},PAD_MOTION_BYTES};
 p_pad_ble_input(&frame,v.generation);assert(packets==sent+1&&!memcmp(last_packet,frame.bytes,PAD_MOTION_BYTES));
 assert(!pad_write(7,claim,3));p_pad_ble_poll(700,true,true,&v);assert(v.mode==PAD_COURT);
 sent=packets;p_pad_ble_input(&frame,v.generation);assert(packets==sent);
 /* An expired claim keeps the link; the zone page goes on choosing with buttons. */
 p_pad_ble_poll(16000,true,true,&v);assert(!v.slot&&!v.has_screen&&v.linked);
 unsigned before=packets;p_pad_ble_input(&(p_pad_packet_t){{3,1},2},v.generation);
 assert(packets==before+1&&!memcmp(last_packet,(uint8_t[]){3,1},2));
 p_pad_ble_input(&frame,v.generation);p_pad_ble_input(&(p_pad_packet_t){{2,0xfe,1,0x7f},4},v.generation);
 assert(packets==before+1);
 clock_ms=16050;assert(!pad_write(7,claim,3));p_pad_ble_poll(16100,true,true,&v);assert(v.slot==2&&v.linked);
 uint32_t claimed_generation=v.generation;uint8_t release[]={1,1,0};assert(!pad_write(7,release,3));
 p_pad_ble_poll(16200,true,true,&v);assert(!v.slot&&v.linked&&v.generation!=claimed_generation);
 e.subscribe.cur_notify=0;gap(&e,NULL);p_pad_ble_poll(16300,true,true,&v);assert(!v.linked);
 before=packets;p_pad_ble_input(&(p_pad_packet_t){{3,1},2},v.generation);assert(packets==before);
 assert(p_pad_ble_stop());pad_test=false;start();assert(!ble_hs_cfg.sm_bonding);assert(card_ble_stop());
}
int main(int argc, char **argv) {
  assert(argc == 2);
  if(!strcmp(argv[1],"gamepad")){pad_transport();}
  else if (!strcmp(argv[1], "quiet")) {
    start();
    connect();
    assert(connects == 1);
    card_ble_quiet();
    assert(disconnects == 0);
    assert(card_ble_stop());
  } else if (!strcmp(argv[1], "lifecycle")) {
    fail_init = 1;
    uint8_t id[72] = {1};
    assert(!card_ble_start(id, "001122aabbcc",
                           (card_ble_callbacks_t){bytes, connection, NULL}));
    start();
    start();
    assert(init_calls == 2);
    fail_stop = 1;
    assert(!card_ble_stop());
    assert(!card_ble_start(id, "001122aabbcc", (card_ble_callbacks_t){0}));
    assert(card_ble_stop());
    assert(stop_calls == 2 && deinit_calls == 1 && !live);
    start();
    fail_deinit = 1;
    assert(!card_ble_stop());
    int previous = stop_calls;
    assert(card_ble_stop());
    assert(stop_calls == previous && !live);
  } else if (!strcmp(argv[1], "gatt")) {
    start();
    connect();
    card_ble_notify(1, 1);
    assert(!packets);
    struct ble_gap_event e = {
        .type = BLE_GAP_EVENT_SUBSCRIBE,
        .subscribe = {.attr_handle = 42, .cur_notify = 1}};
    gap(&e, NULL);
    card_ble_notify(1, 1);
    assert(packets == 1);
    struct os_mbuf m = {.size = 4, .data = {1, 1, 0, 0}};
    struct ble_gatt_access_ctxt c = {.op = BLE_GATT_ACCESS_OP_WRITE_CHR,
                                     .om = &m};
    assert(table[0].characteristics[0].access_cb(7, 0, &c, NULL) == 0 &&
           received == 1);
    c.op = BLE_GATT_ACCESS_OP_READ_CHR;
    assert(table[0].characteristics[2].access_cb(7, 0, &c, NULL) == 0 &&
           m.size == 72 && m.data[0] == 1 && m.data[1] == 0);
    e = (struct ble_gap_event){.type = BLE_GAP_EVENT_DISCONNECT,
                               .disconnect.conn.conn_handle = 7};
    gap(&e, NULL);
    assert(disconnects == 1);
    assert(card_ble_stop());
  } else
    return 2;
  puts("card BLE actual transport boundary PASS");
  return 0;
}
