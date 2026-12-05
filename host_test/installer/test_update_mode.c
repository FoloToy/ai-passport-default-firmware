#include "freertos/queue.h"
#include "freertos/task.h"
#include "install_engine.h"
#include "installer_handoff.h"
#include "update_mode.h"
#include "wifi_install.h"
#include <assert.h>
#include <setjmp.h>
#include <stdio.h>
#include <string.h>

static update_screen_t screen;
static install_event_cb_t event_cb;
static void (*worker)(void *);
static jmp_buf done;
static bool online,saved,portal,interrupted,returned,reserved;
static unsigned step,checks,writes,scenario;
static const char *remote="0.9.0-preview.2";
static unsigned item_size,head,tail;
static uint8_t queue_buffer[32][32];
QueueHandle_t xQueueCreate(unsigned n,unsigned size){assert(n<=32&&size<=32);item_size=size;return (QueueHandle_t)queue_buffer;}
void vQueueDelete(QueueHandle_t q){(void)q;}
int xQueueSend(QueueHandle_t q,const void *p,uint32_t tick){(void)q;(void)tick;assert(tail<32);memcpy(queue_buffer[tail++],p,item_size);return pdTRUE;}
int xTaskCreate(void (*fn)(void*),const char *n,unsigned stack,void *arg,unsigned priority,TaskHandle_t *task){
    (void)n;(void)stack;(void)arg;(void)priority;(void)task;worker=fn;return pdPASS;
}
void vTaskDelay(uint32_t t){(void)t;}
void esp_restart(void){longjmp(done,1);}
bool wifi_install_app_available(void){return !interrupted;}
bool wifi_install_reserve(void){if(reserved)return false;reserved=true;return true;}
bool wifi_install_try_leave(void){return !interrupted && wifi_install_reserve();}
void wifi_install_cancel_leave(void){reserved=false;}
bool passport_write_request(uint32_t tag,unsigned theme){assert(tag==PASSPORT_UPDATE_RETURN && theme==2);returned=true;return true;}
bool passport_clear_request(void){return true;}
bool recovery_request_exit(void){
    if(!wifi_install_try_leave())return false;
    returned=true;esp_restart();return true;
}
void ui_min_update(const update_screen_t *u){screen=*u;}
static unsigned handoffs;
void ui_min_handoff(void){assert(screen.stage==U_DONE);handoffs++;}
bool wifi_install_has_saved(void){return saved;}
bool wifi_install_connected(void){return online;}
esp_err_t wifi_install_init(install_event_cb_t cb){event_cb=cb;return ESP_OK;}
esp_err_t update_portal_open(const char *suffix,char ssid[20],char password[9]){
    assert(!strcmp(suffix,"A7B2"));strcpy(ssid,"AI-PASSPORT-A7B2");strcpy(password,"12345678");portal=true;return ESP_OK;
}
void update_portal_close(void){assert(portal);portal=false;}
esp_err_t update_check(update_release_t *r){
    checks++;assert(online && !portal);if(scenario==4)update_select(U_CHECK,UA_RETURN);if(scenario==2 && checks==1)return ESP_FAIL;
    r->size=127000;r->sha[0]=0x45;strcpy(r->version,remote);return ESP_OK;
}
esp_err_t installer_apply(const install_source_t *s,install_progress_t progress){
    assert(screen.stage==U_WRITE && !screen.can_exit && !strcmp(s->expected_version,remote) && s->sha256[0]==0x45);
    assert(!strcmp(s->url,UPDATE_DOWNLOAD_URL)&&s->app_offset==UPDATE_APP_OFFSET&&s->total_size==127000);
    assert(reserved && !recovery_request_exit());writes++;progress(40);assert(screen.percent==40);
    if(scenario==2 && writes==1){interrupted=true;return ESP_FAIL;}
    interrupted=false;progress(99);return ESP_OK;
}
static void simulate(void){
    if(scenario==1){
        switch(step++){
            case 0:assert(screen.stage==U_JOIN);event_cb(INSTALL_EVENT_WIFI_FAILED,0,NULL,0);return;
            case 1:assert(portal && screen.stage==U_PORTAL);event_cb(INSTALL_EVENT_WIFI_CONNECTING,0,NULL,0);return;
            case 2:assert(screen.stage==U_JOIN);event_cb(INSTALL_EVENT_WIFI_FAILED,0,NULL,0);return;
            case 3:assert(portal && screen.stage==U_BAD_WIFI);online=true;event_cb(INSTALL_EVENT_WIFI_CONNECTED,0,NULL,0);return;
            case 4:assert(screen.stage==U_CURRENT && !writes);update_select(U_CURRENT,UA_NETWORK);return;
            case 5:assert(portal && screen.stage==U_PORTAL);update_select(U_PORTAL,UA_RETURN);return;
        }
    }else if(scenario==2){
        switch(step++){
            case 0:assert(screen.stage==U_PORTAL);online=true;event_cb(INSTALL_EVENT_WIFI_CONNECTED,0,NULL,0);return;
            case 1:assert(screen.stage==U_ERROR && !writes);update_select(U_ERROR,UA_RECHECK);return;
            case 2:assert(screen.stage==U_OFFER && !writes);update_select(U_CURRENT,UA_INSTALL);return;
            case 3:assert(screen.stage==U_OFFER && !writes);update_select(U_OFFER,UA_INSTALL);return;
            case 4:assert(screen.stage==U_ERROR && !screen.can_exit && writes==1);update_select(U_ERROR,UA_RECHECK);return;
            case 5:assert(screen.stage==U_OFFER);update_select(U_OFFER,UA_INSTALL);return;
        }
    }else{
        switch(step++){
            case 0:assert(screen.stage==U_JOIN && !portal);online=true;event_cb(INSTALL_EVENT_WIFI_CONNECTED,0,NULL,0);return;
            case 1:assert(screen.stage==U_OFFER && !writes);online=false;event_cb(INSTALL_EVENT_WIFI_LOST,0,NULL,0);return;
            case 2:assert(screen.stage==U_PORTAL && !writes);update_select(U_PORTAL,UA_RETURN);return;
        }
    }
    assert(0);
}
int xQueueReceive(QueueHandle_t q,void *out,uint32_t t){(void)q;(void)t;if(head==tail)simulate();assert(head<tail);memcpy(out,queue_buffer[head++],item_size);return pdTRUE;}
int main(int argc,char **argv){
    assert(argc==2);scenario=argv[1][0]-'0';saved=scenario!=2;
    if(scenario==1)remote="0.6.2-preview.2";
    assert(update_mode_start("Tideline-A7B2","0.9.0-preview.1",2)==ESP_OK);
    if(!setjmp(done))worker(NULL);
    assert(returned);
    if(scenario==2)assert(writes==2 && !interrupted && screen.stage==U_DONE && handoffs==1);
    else assert(!writes && !handoffs);
    return 0;
}
