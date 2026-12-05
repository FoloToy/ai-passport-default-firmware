#include "update_mode.h"
#include "update_portal.h"
#include "install_engine.h"
#include "installer_handoff_io.h"
#include "ui_min.h"
#include "wifi_install.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/queue.h"
#include "freertos/task.h"
#include <stdio.h>
#include <string.h>

typedef enum { EV_KEY,EV_JOINED,EV_LOST,EV_BAD,EV_JOIN } event_kind_t;
typedef struct { event_kind_t kind; update_stage_t stage; update_action_t action; } event_t;
static QueueHandle_t events;
static update_screen_t view;
static update_release_t release;
static char suffix[5];
static unsigned active_theme;
static bool portal_open,wifi_ready;
static void show(update_stage_t stage){
    view.stage=stage;view.can_exit=stage!=U_WRITE && stage!=U_DONE && wifi_install_app_available();
    ui_min_update(&view);
}
static void wifi_event(install_event_t kind,uint32_t val,const char *text,int8_t rssi){
    (void)val;(void)text;(void)rssi;
    event_t e={0};
    switch(kind){
        case INSTALL_EVENT_WIFI_CONNECTED:e.kind=EV_JOINED;break;
        case INSTALL_EVENT_WIFI_LOST:e.kind=EV_LOST;break;
        case INSTALL_EVENT_WIFI_FAILED:e.kind=EV_BAD;break;
        case INSTALL_EVENT_WIFI_CONNECTING:e.kind=EV_JOIN;break;
        default:return;
    }
    (void)xQueueSend(events,&e,0);
}
static void portal(bool retry){
    if(!portal_open){
        if(update_portal_open(suffix,view.ssid,view.password)!=ESP_OK){show(U_ERROR);return;}
        portal_open=true;
    }
    show(retry?U_BAD_WIFI:U_PORTAL);
}
static void check(void){
    if(!wifi_install_connected()){portal(false);return;}
    if(portal_open){update_portal_close();portal_open=false;}
    memset(&release,0,sizeof release);
    view.candidate[0]=0;show(U_CHECK);
    int order;
    esp_err_t err=update_check(&release);
    if(err!=ESP_OK || !update_version_order(release.version,view.installed,&order)){
        show(U_ERROR);return;
    }
    strcpy(view.candidate,release.version);
    show(order>0?U_OFFER:U_CURRENT);
}
static void progress(unsigned n){
    if(view.percent!=n){view.percent=n;ui_min_update(&view);}
}
static void install(void){
    if(!wifi_install_connected()){portal(false);return;}
    if(!wifi_install_reserve())return;
    view.percent=0;show(U_WRITE);
    install_source_t source={.url=UPDATE_DOWNLOAD_URL,.total_size=release.size,.sha256=release.sha,
        .app_offset=UPDATE_APP_OFFSET,.expected_version=release.version};
    esp_err_t err=installer_apply(&source,progress);
    if(err!=ESP_OK){wifi_install_cancel_leave();show(err==ESP_ERR_NOT_SUPPORTED?U_LAYOUT:U_ERROR);return;}
    show(U_DONE);
    vTaskDelay(pdMS_TO_TICKS(1000));
    if(passport_write_request(PASSPORT_UPDATE_RETURN,active_theme) || passport_clear_request()){ui_min_handoff();esp_restart();}
    wifi_install_cancel_leave();show(U_ERROR);
}
static void run(void *arg){
    (void)arg;
    wifi_ready=wifi_install_init(wifi_event)==ESP_OK;
    if(!wifi_ready){show(U_ERROR);}
    else if(!wifi_install_has_saved())portal(false);
    event_t e;
    for(;;){
        if(xQueueReceive(events,&e,portMAX_DELAY)!=pdTRUE)continue;
        if(e.kind==EV_KEY){
            if(e.stage!=view.stage)continue;
            switch(e.action){
                case UA_NETWORK:if(wifi_ready)portal(false);else esp_restart();break;
                case UA_RESCUE:
                    if(!view.can_exit && passport_clear_request())esp_restart();
                    break;
                case UA_RECHECK:if(wifi_ready)check();else esp_restart();break;
                case UA_INSTALL:if(view.stage==U_OFFER)install();break;
                default:break;
            }
        }else if(e.kind==EV_JOINED && wifi_install_connected())check();
        else if(e.kind==EV_BAD && !wifi_install_connected())portal(portal_open);
        else if(e.kind==EV_JOIN)show(U_JOIN);
        else if(e.kind==EV_LOST && !wifi_install_connected() &&
                (view.stage==U_OFFER || view.stage==U_CURRENT || view.stage==U_ERROR))portal(false);
    }
}
void update_select(update_stage_t stage,update_action_t action){
    /* The UI can leave immediately during DNS/TLS timeouts or a saved-network
     * retry. The same reservation excludes exit throughout the flash transaction. */
    if(action==UA_RETURN){(void)recovery_request_exit();return;}
    event_t e={.kind=EV_KEY,.stage=stage,.action=action};
    if(events && action!=UA_NONE)(void)xQueueSend(events,&e,0);
    else if(action==UA_RESCUE && passport_clear_request())esp_restart();
}
esp_err_t update_mode_start(const char *device,const char *installed,unsigned theme){
    if(!device || strlen(device)<4 || !installed || strnlen(installed,32)>=32)return ESP_ERR_INVALID_ARG;
    snprintf(suffix,sizeof suffix,"%s",device+strlen(device)-4);
    strcpy(view.installed,installed);
    active_theme=theme;show(U_JOIN);
    events=xQueueCreate(14,sizeof(event_t));
    if(!events)return ESP_ERR_NO_MEM;
    if(xTaskCreate(run,"default_update",12288,NULL,4,NULL)!=pdPASS){
        vQueueDelete(events);events=NULL;return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}
