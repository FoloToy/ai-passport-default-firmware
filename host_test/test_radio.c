/* Tests the actual adapter, real APW2 core/identity/RPS and its interaction with
 * a single audio owner. The fake only supplies bounded queues and IDF transport. */
#include "passport_radio.h"
#include "passport_audio.h"
#include "hr_identity.h"
#include "esp_now.h"
#include "esp_wifi.h"
#include "freertos/queue.h"
#include <assert.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

struct fake_queue {unsigned cap,size,head,used;uint8_t bytes[];};
static const char *failure;
static uint32_t clock_ms;
static bool wifi_initialized,wifi_started,now_initialized,event_created,netif_created,stall_send;
static unsigned queue_count,tx_calls,pushes,pops;
static esp_now_recv_cb_t recv_cb,old_recv;
static esp_now_send_cb_t send_cb,old_send;
static uint8_t last_wire[250];static size_t last_length;
static uint32_t audio_tx,audio_rx;
static const uint8_t local_mac[6]={2,0,0,0,0,1},peer_mac[6]={2,0,0,0,0,2};
static bool fail(const char *name){return failure&&strcmp(failure,name)==0;}
int64_t esp_timer_get_time(void){return (int64_t)clock_ms*1000;}
void vTaskDelay(unsigned ticks){clock_ms+=ticks;}
esp_err_t esp_netif_init(void){if(fail("netif"))return ESP_FAIL;assert(!netif_created);netif_created=true;return ESP_OK;}
esp_err_t esp_event_loop_create_default(void){if(fail("event"))return ESP_FAIL;assert(!event_created);event_created=true;return ESP_OK;}
esp_err_t esp_event_loop_delete_default(void){if(fail("event_delete"))return ESP_FAIL;assert(event_created);event_created=false;return ESP_OK;}
esp_err_t esp_wifi_init(const wifi_init_config_t *cfg){assert(cfg->nvs_enable==0);if(fail("wifi_init"))return ESP_FAIL;assert(!wifi_initialized);wifi_initialized=true;return ESP_OK;}
esp_err_t esp_wifi_set_storage(int s){assert(s==WIFI_STORAGE_RAM);return fail("storage")?ESP_FAIL:ESP_OK;}
esp_err_t esp_wifi_set_mode(int m){assert(m==WIFI_MODE_STA);return fail("mode")?ESP_FAIL:ESP_OK;}
esp_err_t esp_wifi_start(void){if(fail("wifi_start"))return ESP_FAIL;assert(wifi_initialized&&!wifi_started);wifi_started=true;return ESP_OK;}
esp_err_t esp_wifi_set_channel(uint8_t c,int s){assert(c==6&&s==WIFI_SECOND_CHAN_NONE);return fail("channel")?ESP_FAIL:ESP_OK;}
esp_err_t esp_wifi_set_ps(int m){assert(m==WIFI_PS_NONE);return fail("ps")?ESP_FAIL:ESP_OK;}
esp_err_t esp_wifi_get_mac(int i,uint8_t out[6]){assert(i==WIFI_IF_STA);if(fail("mac"))return ESP_FAIL;memcpy(out,local_mac,6);return ESP_OK;}
esp_err_t esp_wifi_stop(void){if(fail("wifi_stop"))return ESP_FAIL;assert(wifi_started);wifi_started=false;return ESP_OK;}
esp_err_t esp_wifi_deinit(void){if(fail("wifi_deinit"))return ESP_FAIL;assert(wifi_initialized&&!wifi_started&&!now_initialized);wifi_initialized=false;return ESP_OK;}
esp_err_t esp_now_init(void){if(fail("now_init"))return ESP_FAIL;assert(wifi_started&&!now_initialized);now_initialized=true;return ESP_OK;}
esp_err_t esp_now_deinit(void){if(fail("now_deinit"))return ESP_FAIL;assert(now_initialized);now_initialized=false;recv_cb=NULL;send_cb=NULL;return ESP_OK;}
esp_err_t esp_now_register_recv_cb(esp_now_recv_cb_t cb){if(fail("recv_cb"))return ESP_FAIL;recv_cb=old_recv=cb;return ESP_OK;}
esp_err_t esp_now_register_send_cb(esp_now_send_cb_t cb){if(fail("send_cb"))return ESP_FAIL;send_cb=old_send=cb;return ESP_OK;}
esp_err_t esp_now_unregister_recv_cb(void){if(fail("unrecv"))return ESP_FAIL;recv_cb=NULL;return ESP_OK;}
esp_err_t esp_now_unregister_send_cb(void){if(fail("unsend"))return ESP_FAIL;send_cb=NULL;return ESP_OK;}
esp_err_t esp_now_add_peer(const esp_now_peer_info_t *p){for(unsigned i=0;i<6;i++)assert(p->peer_addr[i]==255);assert(p->channel==6&&!p->encrypt);return fail("peer")?ESP_FAIL:ESP_OK;}
esp_err_t esp_now_send(const uint8_t *to,const uint8_t *data,size_t n){for(unsigned i=0;i<6;i++)assert(to[i]==255);assert(n<=212&&now_initialized);if(fail("send"))return ESP_FAIL;memcpy(last_wire,data,n);last_length=n;tx_calls++;if(!stall_send&&send_cb)send_cb(NULL,ESP_NOW_SEND_SUCCESS);return ESP_OK;}
QueueHandle_t xQueueCreate(unsigned n,size_t size){if(fail("queue"))return NULL;struct fake_queue*q=calloc(1,sizeof(*q)+n*size);assert(q);q->cap=n;q->size=(unsigned)size;queue_count++;return q;}
int xQueueSend(QueueHandle_t q,const void *p,unsigned wait){(void)wait;assert(q&&queue_count);if(q->used==q->cap)return pdFALSE;memcpy(q->bytes+((q->head+q->used)%q->cap)*q->size,p,q->size);q->used++;return pdTRUE;}
int xQueueReceive(QueueHandle_t q,void *p,unsigned wait){(void)wait;assert(q&&queue_count);if(!q->used)return pdFALSE;memcpy(p,q->bytes+q->head*q->size,q->size);q->head=(q->head+1)%q->cap;q->used--;return pdTRUE;}
void vQueueDelete(QueueHandle_t q){assert(q&&queue_count);queue_count--;free(q);}
void p_audio_set_gates(uint32_t tx,uint32_t rx){audio_tx=tx;audio_rx=rx;}
bool p_audio_push_rx(const uint8_t data[164],uint32_t gen,uint32_t at){(void)data;(void)at;assert(gen&&gen==audio_rx);pushes++;return true;}
bool p_audio_pop_tx(uint8_t out[164],uint32_t *gen,uint32_t *at){if(!audio_tx||!pops)return false;pops--;memset(out,0,164);*gen=audio_tx;*at=clock_ms;return true;}

static void clean(void){assert(!p_radio_ready()&&!queue_count&&!wifi_initialized&&!wifi_started&&!now_initialized&&!event_created);assert(!audio_tx&&!audio_rx);}
static void lifecycle_case(void) {
 uint8_t mac[6];if(failure){assert(!p_radio_start(mac));clean();failure=NULL;}
 assert(p_radio_start(mac)&&p_radio_ready()&&!memcmp(mac,local_mac,6));
 assert(queue_count==1);assert(p_radio_start(mac)&&queue_count==1);
 assert(p_radio_stop());clean();assert(p_radio_stop());clean();
 /* A callback already scheduled when stop unregistered it sees disabled state. */
 uint8_t byte=0;wifi_pkt_rx_ctrl_t ctrl={.rssi=-60};esp_now_recv_info_t info={.src_addr=(uint8_t*)peer_mac,.rx_ctrl=&ctrl};
 if(old_recv)old_recv(&info,&byte,1);if(old_send)old_send(NULL,ESP_NOW_SEND_SUCCESS);clean();
 assert(p_radio_start(mac)&&p_radio_stop());clean();
}
static void setup(hr_core_t *c,p_duel_t *r,hr_core_t *peer) {
 uint8_t mac[6];assert(p_radio_start(mac));clock_ms=0;
 hr_init(c,2,mac,101,0);hr_identity_enable(c);hr_room_enable(c,0);hr_room_join(c,true,0);
 p_duel_init(r,mac,101,1000,0);hr_init(peer,2,peer_mac,202,0);hr_identity_enable(peer);hr_room_enable(peer,0);hr_room_join(peer,true,0);
}
static void inject(hr_core_t *from,hr_packet_t *p) {
 uint8_t bytes[212];size_t n=hr_identity_pack(from,p,bytes);assert(n);
 wifi_pkt_rx_ctrl_t ctrl={.rssi=-60};esp_now_recv_info_t info={.src_addr=from->mac,.rx_ctrl=&ctrl};assert(recv_cb);recv_cb(&info,bytes,(int)n);
}
static unsigned find(const hr_core_t*c,const uint8_t mac[6]){for(unsigned i=1;i<=6;i++)if(i!=c->id&&!memcmp(c->peers[i].mac,mac,6))return i;return 0;}
static void voice_generations_and_game_case(void) {
 hr_core_t c,peer;p_duel_t r;setup(&c,&r,&peer);hr_packet_t hello;
 assert(hr_control(&peer,&hello,0));inject(&peer,&hello);p_radio_poll(&c,&r,0);
 /* Local elected coordinator acquires a floor, then the real adapter pops an
    actual generation-tagged ADPCM frame and sends it through APW2. */
 clock_ms=1000;hr_press(&c,0,1000);pops=1;
 for(unsigned t=1000;t<1100&&pops;t++){clock_ms=t;p_radio_poll(&c,&r,0);}
 assert(pops==0&&audio_tx&&p_radio_busy());
 hr_identity_frame_t f;assert(hr_identity_unpack(&f,last_wire,last_length));
 assert(f.p.kind==HR_VOICE&&last_length==212);
 uint32_t first_generation=audio_tx;
 hr_release(&c,1100);clock_ms=1100;p_radio_poll(&c,&r,0);assert(!audio_tx);
 hr_press(&c,0,1900);pops=1;
 for(unsigned t=1900;t<2100&&pops;t++){clock_ms=t;p_radio_poll(&c,&r,0);}
 assert(pops==0&&audio_tx&&audio_tx!=first_generation);
 c.game_busy=true;pops=1;unsigned sent=tx_calls;
 for(unsigned t=2100;t<2200;t++){clock_ms=t;p_radio_poll(&c,&r,0);}
 assert(!audio_tx&&!audio_rx&&pops==1);assert(tx_calls>=sent);
 /* New remote request is granted only after the local floor is released. */
 c.game_busy=false;hr_release(&c,2200);
 for(unsigned t=2200;t<3000;t++){clock_ms=t;p_radio_poll(&c,&r,0);}
 peer.next_hello=3000;assert(hr_control(&peer,&hello,3000));clock_ms=3000;inject(&peer,&hello);p_radio_poll(&c,&r,0);
 hr_packet_t request={.kind=HR_REQUEST,.id=peer.id,.boot=peer.boot,.seq=++peer.seq,.request=9,.flags=3001};
 clock_ms=3001;inject(&peer,&request);p_radio_poll(&c,&r,0);
 assert(c.speaker==find(&c,peer_mac)&&audio_rx);
 hr_packet_t voice={.kind=HR_VOICE,.id=peer.id,.speaker=peer.id,.boot=peer.boot,.seq=++peer.seq,
                    .request=c.floor_request,.epoch=c.epoch,.token=c.token};
 clock_ms=3002;inject(&peer,&voice);p_radio_poll(&c,&r,0);assert(pushes==1&&p_radio_busy());
 c.game_busy=true;voice.seq=++peer.seq;clock_ms=3003;inject(&peer,&voice);p_radio_poll(&c,&r,0);
 assert(pushes==1&&!audio_tx&&!audio_rx);
 assert(p_radio_stop());clean();
}
static void receive_and_rps_case(void) {
 hr_core_t c,peer;p_duel_t r,remote;setup(&c,&r,&peer);hr_packet_t hello;
 assert(hr_control(&peer,&hello,0));clock_ms=100;inject(&peer,&hello);
 p_radio_poll(&c,&r,0);unsigned id=find(&c,peer_mac);assert(id&&hr_room_member(&c,(uint8_t)id,100));
 /* Feed this real outgoing HELLO to peer, then address a real RPS envelope. */
 hr_identity_frame_t f;assert(hr_identity_unpack(&f,last_wire,last_length));
 assert(hr_identity_route(&peer,&f,c.mac,100));(void)hr_receive(&peer,&f.p,c.mac,-60,100);
 p_duel_init(&remote,peer_mac,202,2000,100);assert(p_duel_invite(&remote,c.mac,101,P_GAME_DRAW,100));
 uint8_t payload[164]={0};assert(p_duel_emit(&remote,100,payload,sizeof(payload))==84);
 hr_packet_t invitation;assert(hr_rps_packet(&peer,&invitation,(uint8_t)find(&peer,c.mac),payload,100));
 inject(&peer,&invitation);clock_ms=101;p_radio_poll(&c,&r,0);
 assert(r.phase==DUEL_RULES&&!memcmp(r.peer_mac,peer_mac,6)&&r.peer_boot==202);
 unsigned drops=p_radio_drops();
 for(unsigned i=0;i<26;i++)inject(&peer,&hello);assert(p_radio_drops()>=drops+2);
 /* Presence survives a repaint-length delay; only frames older than 1 s are stale. */
 clock_ms=1200;p_radio_poll(&c,&r,0);assert(p_radio_drops()>=drops+26);
 /* With no further receive, poll must still expire stale room members/RPS. */
 clock_ms=4000;p_radio_poll(&c,&r,0);assert(r.phase==DUEL_EXPIRED&&!hr_room_member(&c,(uint8_t)id,4000));
 assert(!p_radio_busy());assert(p_radio_stop());clean();
}
static void send_stall_and_rollback_case(void) {
 hr_core_t c,peer;p_duel_t r;setup(&c,&r,&peer);stall_send=true;
 p_radio_poll(&c,&r,0);assert(tx_calls==1&&c.hardware_ok);
 clock_ms=1001;p_radio_poll(&c,&r,0);assert(!c.hardware_ok&&!audio_tx&&!audio_rx);
 assert(p_radio_stop());clean();
}
static void stop_failure_case(void) {
 uint8_t mac[6];assert(p_radio_start(mac));failure="wifi_stop";
 assert(!p_radio_stop()&&!p_radio_ready()&&!audio_tx&&!audio_rx);
 failure=NULL;assert(p_radio_stop());clean();assert(p_radio_start(mac)&&p_radio_stop());clean();
}
static const char *const start_failures[]={"netif","event","wifi_init","storage","mode","wifi_start","channel","ps","mac","queue","now_init","recv_cb","send_cb","peer"};
int main(void) {
 unsigned failed=0;
 for(unsigned i=0;i<sizeof(start_failures)/sizeof(start_failures[0])+5;i++) {
  fflush(NULL);pid_t child=fork();assert(child>=0);
  if(!child){
   if(i<14){failure=start_failures[i];lifecycle_case();}
   else if(i==14)lifecycle_case();else if(i==15)receive_and_rps_case();else if(i==16)send_stall_and_rollback_case();else if(i==17)stop_failure_case();else voice_generations_and_game_case();
   _exit(0);
  }
  int status;assert(waitpid(child,&status,0)==child);if(!WIFEXITED(status)||WEXITSTATUS(status)){failed++;fprintf(stderr,"radio case %u FAILED\n",i);}
 }
 printf("radio: %u/19 cases passed\n",19-failed);return failed?1:0;
}
