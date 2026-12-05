#include "ui_min.h"
#include "update_mode.h"
#include "bsp_button.h"
#include "bsp_display.h"
#include "esp_lcd_panel_ops.h"
#include "esp_lcd_panel_io.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_log.h"
#include <stdio.h>
#include <string.h>

static uint16_t pixels[240*12];
static SemaphoreHandle_t sent,drawing;
static QueueHandle_t keys;
static portMUX_TYPE lock=portMUX_INITIALIZER_UNLOCKED;
static installer_screen_t screen;
static installer_code_t device_code;
static unsigned rev=1;

static bool flushed(esp_lcd_panel_io_handle_t io,esp_lcd_panel_io_event_data_t *evt,void *arg){
    (void)io;(void)evt;(void)arg;BaseType_t wake=pdFALSE;
    xSemaphoreGiveFromISR(sent,&wake);return wake==pdTRUE;
}
static void key(bsp_btn_t k,bsp_btn_ev_t ev,void *arg){
    (void)arg;if(ev==BSP_BTN_RELEASE)(void)xQueueSend(keys,&k,0);
}
static void render(void *arg) {
    (void)arg;
    bool armed=false;unsigned drawn=0,neutral=0;
    for(;;) {
        if(!armed){
            int mv=bsp_button_read_mv();neutral=mv>=1900?neutral+1:0;
            if(neutral>=4){xQueueReset(keys);armed=true;}
        }
        bsp_btn_t k;bool leave=false;
        while(armed && xQueueReceive(keys,&k,0)==pdTRUE){
            portENTER_CRITICAL(&lock);
            installer_key_t key=k==BSP_BTN_UP?INSTALL_KEY_UP:k==BSP_BTN_DOWN?INSTALL_KEY_MIDDLE:INSTALL_KEY_CONFIRM;
            update_action_t action=UA_NONE;
            update_stage_t stage=screen.update.stage;
            if(screen.updating){
                update_action_t actions[3];unsigned count=update_actions(&screen.update,actions);
                if(count && key==INSTALL_KEY_CONFIRM)action=actions[screen.focus];
                else if(count)screen.focus=(screen.focus+(key==INSTALL_KEY_UP?count-1:1))%count;
            }else leave=installer_key(&screen,key)||leave;
            rev++;
            portEXIT_CRITICAL(&lock);
            if(action!=UA_NONE)update_select(stage,action);
        }
        if(leave)(void)recovery_request_exit();
        portENTER_CRITICAL(&lock);
        installer_screen_t frame=screen;unsigned version=rev;
        portEXIT_CRITICAL(&lock);
        if(version!=drawn){
            if(xSemaphoreTake(drawing,portMAX_DELAY)!=pdTRUE)continue;
            for(int y=0;y<320;y+=12){
                int rows=y+12>320?320-y:12;
                installer_band(&frame,y,rows,pixels);
                for(int i=0;i<240*rows;i++)pixels[i]=__builtin_bswap16(pixels[i]);
                if(esp_lcd_panel_draw_bitmap(bsp_display_panel(),0,y,240,y+rows,pixels)!=ESP_OK)break;
                if(xSemaphoreTake(sent,pdMS_TO_TICKS(1000))!=pdTRUE)break;
                if(y+rows==320){
                    if(!drawn)ESP_LOGI("installer_ui","first frame on panel");
                    drawn=version;bsp_display_backlight(75);
                }
            }
            xSemaphoreGive(drawing);
        }
        vTaskDelay(pdMS_TO_TICKS(25));
    }
}
esp_err_t ui_min_init(unsigned theme,const char *name,bool can_exit) {
    screen=(installer_screen_t){.theme=theme,.can_exit=can_exit,.status=I_WAIT};
    if(installer_make_app_code(name,&device_code))screen.app_code=&device_code;
    if(name && strlen(name)>=4)snprintf(screen.suffix,sizeof screen.suffix,"%.4s",name+strlen(name)-4);
    esp_err_t err=bsp_display_init();if(err!=ESP_OK)return err;
    sent=xSemaphoreCreateBinary();drawing=xSemaphoreCreateMutex();keys=xQueueCreate(6,sizeof(bsp_btn_t));
    if(!sent || !drawing || !keys)return ESP_ERR_NO_MEM;
    esp_lcd_panel_io_callbacks_t cb={.on_color_trans_done=flushed};
    err=esp_lcd_panel_io_register_event_callbacks(bsp_display_io(),&cb,NULL);
    if(err!=ESP_OK)return err;
    err=bsp_button_init(key,NULL);if(err!=ESP_OK)return err;
    return xTaskCreate(render,"installer_ui",4096,NULL,2,NULL)==pdPASS?ESP_OK:ESP_ERR_NO_MEM;
}
void ui_min_handoff(void){
    /* Never released: the restart follows. Without a display there is nothing to keep. */
    if(drawing && xSemaphoreTake(drawing,pdMS_TO_TICKS(1500))==pdTRUE)bsp_display_handoff();
}
void ui_min_show(installer_status_t status,unsigned percent,bool can_exit,bool connected) {
    if(percent>100)percent=100;
    portENTER_CRITICAL(&lock);
    if(screen.status!=status || screen.percent!=percent || screen.can_exit!=can_exit || screen.phone_connected!=connected){
        screen.status=status; screen.percent=percent; screen.can_exit=can_exit;
        if(screen.phone_connected!=connected || status==I_TRANSFER || status==I_PREPARING || status==I_DONE){
            screen.show_app_code=false;
            if(screen.channel!=CHANNEL_MENU)screen.focus=0;
        }
        if(screen.channel==CHANNEL_MENU && !can_exit && screen.focus==2)screen.focus=0;
        screen.phone_connected=connected;
        rev++;
    }
    portEXIT_CRITICAL(&lock);
}

void ui_min_update(const update_screen_t *update){
    portENTER_CRITICAL(&lock);
    if(!screen.updating || screen.update.stage!=update->stage || screen.update.can_exit!=update->can_exit)screen.focus=0;
    screen.updating=true;screen.update=*update;rev++;
    portEXIT_CRITICAL(&lock);
}
