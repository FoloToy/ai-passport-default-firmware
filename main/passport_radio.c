/* AI PASSPORT APW2 transport. Lease scheduling, generation-tagged independent
 * ADPCM and callback aging adapt local FoloToy Aidol room firmware v0.7.11.
 * No JD assets, BLE, public profiles, NVS initialization or STA association.
 * Test-first: actual-adapter host tests compiled against stubs failed all18
 * start/rollback/receive cases before implementation. */
#include "passport_radio.h"
#include "passport_audio.h"
#include "hr_identity.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_now.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include <stdatomic.h>
#include <string.h>

#define RADIO_CHANNEL 6
#define RX_COUNT 24u

typedef struct {
 hr_identity_frame_t frame;
 uint8_t mac[6];
 int8_t rssi;
 uint32_t at;
} radio_rx_t;
static QueueHandle_t rx_queue;
static bool netif_initialized,event_owned,wifi_initialized,wifi_started,now_initialized;
static bool recv_registered,send_registered,ready,voice_seen;
static uint8_t own_mac[6];
static atomic_bool callbacks_enabled,sending;
static atomic_uint callbacks_active,drops;
static uint32_t send_at,voice_at,gate_serial,tx_generation,rx_generation;
static uint32_t old_tx_token,old_tx_request,old_tx_epoch,old_rx_token,old_rx_request,old_rx_epoch;
static uint8_t old_rx_speaker;

static uint32_t ms(void){return (uint32_t)(esp_timer_get_time()/1000);}
static uint32_t generation(void){if(!++gate_serial)++gate_serial;return gate_serial;}
static bool callback_enter(void) {
 atomic_fetch_add_explicit(&callbacks_active,1,memory_order_acq_rel);
 if(atomic_load_explicit(&callbacks_enabled,memory_order_acquire))return true;
 atomic_fetch_sub_explicit(&callbacks_active,1,memory_order_release);return false;
}
static void callback_exit(void){atomic_fetch_sub_explicit(&callbacks_active,1,memory_order_release);}
static void receive_callback(const esp_now_recv_info_t *info,const uint8_t *data,int length) {
 if(!callback_enter())return;
 radio_rx_t item={0};
 bool valid=info&&info->rx_ctrl&&info->src_addr&&data&&length>0&&length<=HR_IDENTITY_WIRE_MAX&&
            hr_identity_unpack(&item.frame,data,(size_t)length);
 if(valid)valid=item.frame.p.kind<=HR_VOICE||item.frame.p.kind==HR_RPS;
 if(valid) {
  item.at=ms();item.rssi=info->rx_ctrl->rssi;memcpy(item.mac,info->src_addr,6);
  if(!rx_queue||xQueueSend(rx_queue,&item,0)!=pdTRUE)atomic_fetch_add(&drops,1);
 } else atomic_fetch_add(&drops,1);
 callback_exit();
}
static void send_callback(const esp_now_send_info_t *info,esp_now_send_status_t status) {
 (void)info;if(!callback_enter())return;
 if(status!=ESP_NOW_SEND_SUCCESS)atomic_fetch_add(&drops,1);
 atomic_store(&sending,false);callback_exit();
}
bool p_radio_stop(void) {
 ready=false;atomic_store_explicit(&callbacks_enabled,false,memory_order_release);
 p_audio_set_gates(0,0);tx_generation=rx_generation=0;voice_seen=false;
 if(recv_registered&&esp_now_unregister_recv_cb()==ESP_OK)recv_registered=false;
 if(send_registered&&esp_now_unregister_send_cb()==ESP_OK)send_registered=false;
 if(now_initialized) {
  if(esp_now_deinit()!=ESP_OK)return false;
  now_initialized=false;recv_registered=send_registered=false;
 }
 /* Already-scheduled callbacks see disabled state. A callback which passed
    that check before stop is counted before its first queue access. */
 for(unsigned i=0;atomic_load_explicit(&callbacks_active,memory_order_acquire)&&i<50;i++)vTaskDelay(pdMS_TO_TICKS(5));
 if(atomic_load_explicit(&callbacks_active,memory_order_acquire))return false;
 if(wifi_started) {if(esp_wifi_stop()!=ESP_OK)return false;wifi_started=false;}
 if(wifi_initialized) {if(esp_wifi_deinit()!=ESP_OK)return false;wifi_initialized=false;}
 if(event_owned) {if(esp_event_loop_delete_default()!=ESP_OK)return false;event_owned=false;}
 if(rx_queue){vQueueDelete(rx_queue);rx_queue=NULL;}
 atomic_store(&sending,false);return true;
}
bool p_radio_start(uint8_t mac[6]) {
 if(!mac)return false;
 if(ready){memcpy(mac,own_mac,6);return true;}
 if(!p_radio_stop())return false;
 atomic_store(&drops,0);
 /* IDF5.5.3 documents esp_netif_deinit as unsupported. Keep this one global
    foundation once per boot; never create a default STA netif/interface. */
 if(!netif_initialized){if(esp_netif_init()!=ESP_OK)return false;netif_initialized=true;}
 esp_err_t e=esp_event_loop_create_default();
 if(e==ESP_OK)event_owned=true;else if(e!=ESP_ERR_INVALID_STATE)return false;
 wifi_init_config_t config=WIFI_INIT_CONFIG_DEFAULT();config.nvs_enable=0;
 if(esp_wifi_init(&config)!=ESP_OK)goto rollback;
 wifi_initialized=true;
 if(esp_wifi_set_storage(WIFI_STORAGE_RAM)!=ESP_OK||esp_wifi_set_mode(WIFI_MODE_STA)!=ESP_OK)goto rollback;
 if(esp_wifi_start()!=ESP_OK)goto rollback;
 wifi_started=true;
 if(esp_wifi_set_channel(RADIO_CHANNEL,WIFI_SECOND_CHAN_NONE)!=ESP_OK||
    esp_wifi_set_ps(WIFI_PS_NONE)!=ESP_OK||esp_wifi_get_mac(WIFI_IF_STA,own_mac)!=ESP_OK)goto rollback;
 rx_queue=xQueueCreate(RX_COUNT,sizeof(radio_rx_t));if(!rx_queue)goto rollback;
 if(esp_now_init()!=ESP_OK)goto rollback;
 now_initialized=true;
 if(esp_now_register_recv_cb(receive_callback)!=ESP_OK)goto rollback;
 recv_registered=true;
 if(esp_now_register_send_cb(send_callback)!=ESP_OK)goto rollback;
 send_registered=true;
 esp_now_peer_info_t peer={.channel=RADIO_CHANNEL,.ifidx=WIFI_IF_STA,.encrypt=false};
 memset(peer.peer_addr,255,6);if(esp_now_add_peer(&peer)!=ESP_OK)goto rollback;
 atomic_store(&sending,false);atomic_store_explicit(&callbacks_enabled,true,memory_order_release);
 ready=true;memcpy(mac,own_mac,6);return true;
rollback:
 (void)p_radio_stop();return false;
}
static void audio_gates(const hr_core_t *c,uint32_t now) {
 bool tx=ready&&c->hardware_ok&&hr_can_talk(c,now);
 if(tx) {
  if(!tx_generation||c->token!=old_tx_token||c->request!=old_tx_request||c->epoch!=old_tx_epoch) {
   tx_generation=generation();old_tx_token=c->token;old_tx_request=c->request;old_tx_epoch=c->epoch;
  }
 } else tx_generation=0;
 bool rx=ready&&c->hardware_ok&&!c->game_busy&&c->speaker&&c->speaker!=c->id&&
         hr_room_member(c,c->id,now)&&hr_room_member(c,c->host,now)&&hr_room_member(c,c->speaker,now)&&
         !hr_conflict(c,c->id,now)&&!hr_conflict(c,c->host,now)&&
         (c->floor_target==0||c->floor_target==c->id);
 if(rx) {
  if(!rx_generation||c->epoch!=old_rx_epoch||c->token!=old_rx_token||
     c->floor_request!=old_rx_request||c->speaker!=old_rx_speaker) {
   rx_generation=generation();old_rx_epoch=c->epoch;old_rx_token=c->token;
   old_rx_request=c->floor_request;old_rx_speaker=c->speaker;
  }
 } else rx_generation=0;
 p_audio_set_gates(tx_generation,rx_generation);
}
static unsigned peer_slot(const hr_core_t *c,const uint8_t mac[6]) {
 for(unsigned i=1;i<=HR_PLAYERS;i++)if(i!=c->id&&!memcmp(c->peers[i].mac,mac,6))return i;
 return 0;
}
static void tick_models(hr_core_t *c,p_duel_t *duel,uint32_t now) {
 hr_identity_elect(c,now);hr_tick(c,now);
 unsigned peer=peer_slot(c,duel->peer_mac);
 bool online=ready&&c->hardware_ok&&peer&&hr_room_member(c,(uint8_t)peer,now);
 p_duel_tick(duel,now,online,peer?c->peers[peer].boot:0);
 audio_gates(c,now);
}
static bool send_packet(const hr_core_t *c,const hr_packet_t *p) {
 uint8_t wire[HR_IDENTITY_WIRE_MAX];size_t length=hr_identity_pack(c,p,wire);
 if(!length)return false;
 static const uint8_t broadcast[6]={255,255,255,255,255,255};
 send_at=ms();atomic_store(&sending,true);
 if(esp_now_send(broadcast,wire,length)!=ESP_OK) {
  atomic_store(&sending,false);atomic_fetch_add(&drops,1);return false;
 }
 if(p->kind==HR_VOICE){voice_at=ms();voice_seen=true;}
 return true;
}
uint32_t p_radio_poll(hr_core_t *c,p_duel_t *duel,uint32_t main_now) {
 (void)main_now;uint32_t now=ms();tick_models(c,duel,now);
 if(!ready)return now;
 radio_rx_t item;
 for(unsigned i=0;i<RX_COUNT&&xQueueReceive(rx_queue,&item,0)==pdTRUE;i++) {
  /* Voice must be fresh. Presence and control keep their arrival time, so a
   * main loop delayed by a full repaint must not discard them and age peers out. */
  now=ms();
  if((uint32_t)(now-item.at)>(item.frame.p.kind==HR_VOICE?180u:1000u)){atomic_fetch_add(&drops,1);continue;}
  if(!hr_identity_route(c,&item.frame,item.mac,item.at))continue;
  hr_packet_t *p=&item.frame.p;
  bool rps_valid=hr_rps_valid(c,p,item.mac,item.at);
  bool voice=hr_receive(c,p,item.mac,item.rssi,item.at);
  if(rps_valid)(void)p_duel_receive(duel,item.mac,p->boot,p->audio,P_DUEL_WIRE_BYTES,item.at);
  if(voice) {
   hr_identity_elect(c,now);hr_tick(c,now);audio_gates(c,now);
   if(rx_generation&&p_audio_push_rx(p->audio,rx_generation,item.at)){voice_at=now;voice_seen=true;}
   else atomic_fetch_add(&drops,1);
  }
 }
 now=ms();tick_models(c,duel,now);
 if(atomic_load(&sending)) {
  if((uint32_t)(now-send_at)>1000){c->hardware_ok=false;p_audio_set_gates(0,0);tx_generation=rx_generation=0;}
  return now;
 }
 if(!c->hardware_ok)return now;
 hr_packet_t p;
 /* Preserve v0.7.7 fairness: core services the older HELLO/control deadline.
    Never prioritize discovery repeatedly over REQUEST/GRANT renewals. */
 if(hr_control(c,&p,now)){(void)send_packet(c,&p);return now;}
 unsigned target=peer_slot(c,duel->peer_mac);
 if(target&&hr_room_member(c,(uint8_t)target,now)) {
  uint8_t payload[HR_AUDIO]={0};
  if(p_duel_emit(duel,now,payload,sizeof(payload))&&hr_rps_packet(c,&p,(uint8_t)target,payload,now)) {
   (void)send_packet(c,&p);return now;
  }
 }
 if(!c->game_busy) {
  uint8_t payload[HR_AUDIO];uint32_t gate,at;
  if(p_audio_pop_tx(payload,&gate,&at)) {
   now=ms();
   if(gate&&gate==tx_generation&&(uint32_t)(now-at)<80&&hr_voice(c,&p,payload,now))(void)send_packet(c,&p);
   else atomic_fetch_add(&drops,1);
  }
 }
 return now;
}
unsigned p_radio_drops(void){return atomic_load(&drops);}
bool p_radio_busy(void){return ready&&voice_seen&&(uint32_t)(ms()-voice_at)<350;}
bool p_radio_ready(void){return ready;}
