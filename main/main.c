#include "passport_model.h"
#include "passport_imu.h"
#include "passport_pad_ble.h"
#include "passport_installer.h"
#include "passport_content.h"
#include "passport_ui.h"
#include "passport_audio.h"
#include "passport_storage.h"
#include "passport_room_app.h"
#include "passport_radio.h"
#include "passport_power.h"
#include "passport_runtime.h"
#include "bsp_display.h"
#include "bsp_button.h"
#include "bsp_battery.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "esp_timer.h"
#include "esp_system.h"
#include "esp_random.h"
#include "esp_sleep.h"
#include "esp_log.h"
#include <stdatomic.h>
#include <string.h>

/* Implemented by the UI owner: actual bound album pixels, never a requested
 * upload generation or the built-in placeholder. Read under the LVGL lock. */
extern uint32_t p_ui_photo_generation(void);
typedef struct {p_key_t key;p_event_t event;} input_t;
static QueueHandle_t inputs;
static atomic_bool input_overflow;
static p_model_t model;
static p_power_t power;
static p_runtime_t runtime;
static uint64_t now_ms(void){return (uint64_t)esp_timer_get_time()/1000;}
static bool still_idle(void*unused){
    return uxQueueMessagesWaiting(inputs)==0&&!atomic_load(&input_overflow)&&p_runtime_idle(unused);
}
static void button(bsp_btn_t index,bsp_btn_ev_t event,void*user){
    (void)user;input_t input;
    if(!p_key_from_bsp_index((unsigned)index,&input.key))return;
    if(event==BSP_BTN_PRESS)input.event=P_PRESS;
    else if(event==BSP_BTN_RELEASE)input.event=P_RELEASE;
    else if(event==BSP_BTN_LONG)input.event=P_LONG;
    else return;
    if(xQueueSend(inputs,&input,0)!=pdTRUE)atomic_store(&input_overflow,true);
}
static void completed_frames(uint64_t now){
    uint32_t ticket=runtime.photo_ticket;
    if(ticket&&bsp_lvgl_presented(ticket))p_runtime_presented(&runtime,ticket,now);
}
void app_main(void){
    ESP_LOGI("passport","Offline v%s",P_FIRMWARE_VERSION);
    uint64_t now=now_ms();p_init(&model,0,0,(uint16_t)p_answer_count,now);
    p_power_init(&power,now);p_runtime_init(&runtime,&model,now);
    model.storage_error=!p_storage_load(&model,now);
    unsigned return_focus=p_installer_returned();
    if(return_focus){model.page=P_MORE;model.home_focus=5;model.focus=return_focus;}
    else if(esp_sleep_get_wakeup_cause()==ESP_SLEEP_WAKEUP_UNDEFINED)p_boot_begin(&model);
    model.audio_error=!p_audio_init();
    inputs=xQueueCreate(32,sizeof(input_t));
    if(!inputs){ESP_LOGE("passport","Cannot allocate input queue");return;}
    ESP_ERROR_CHECK(bsp_display_init());
    if(!bsp_lvgl_init()){ESP_LOGE("passport","Cannot start display");return;}
    const bool battery_ready=bsp_battery_init()==ESP_OK;
    int battery=battery_ready?bsp_battery_soc():-1;
    ESP_ERROR_CHECK(bsp_button_init(button,NULL));
    if(bsp_lvgl_lock(-1)){p_ui_init();p_ui_render(&model,battery,now,true);bsp_lvgl_arm_first_frame();bsp_lvgl_unlock();}
    const uint8_t levels[]={30,60,100};bsp_display_backlight(0);
    uint8_t previous_brightness=0;bool previous_card_error=false;
    uint64_t next_save=0,next_battery=now+20000,next_stats=now+60000;
    for(;;){
        now=now_ms();bool boot_was_active=model.page==P_BOOT,activity=false;
        bool was_armed=power.armed,input_ready=p_power_input_ready(&power,bsp_button_read_mv(),now);
        if(!input_ready||!was_armed){
            xQueueReset(inputs);memset(model.pressed,0,sizeof model.pressed);memset(model.suppress_release,0,sizeof model.suppress_release);
        }
        if(atomic_exchange(&input_overflow,false)){
            xQueueReset(inputs);p_runtime_overflow(&runtime,now);
            ESP_LOGW("passport","Input overflow: pending input cleared");
        }
        input_t input;
        while(xQueueReceive(inputs,&input,0)==pdTRUE){
            if(!input_ready||!was_armed)continue;
            now=now_ms();activity=true;
            if(input.event==P_PRESS)p_audio_stop();
            p_runtime_input(&runtime,input.key,input.event,now,esp_random());
        }
        now=now_ms();
        if(bsp_lvgl_first_frame_ready())p_boot_visible(&model,now);
        if(model.boot_sound_pending){p_audio_boot(p_volume_percent(&model));model.boot_sound_pending=false;}
        p_tick(&model,now);
        if(boot_was_active&&model.page!=P_BOOT)p_audio_stop_boot();
        activity=p_runtime_update(&runtime,now)||activity;
        now=now_ms();
        p_imu_mode_t motion_mode=model.page==P_FORTUNE&&!model.fortune.revealed?IMU_FORTUNE:
            model.page==P_DUEL && (model.room.phase==DUEL_RULES||model.room.phase==DUEL_COUNTDOWN)?IMU_DUEL:
            model.page==P_CONTROLLER?IMU_PROBE:model.page==P_PAD_PLAY?IMU_PAD:IMU_OFF;
        p_imu_report_t motion=p_imu_poll(motion_mode,model.pad_profile);
        if(motion_mode!=IMU_OFF && model.sensor!=motion.status){
            model.sensor=motion.status;
            if(model.page==P_CONTROLLER && model.focus>=p_menu_count(&model))model.focus=0;
            model.revision++;
        }
        if(motion_mode==IMU_PAD){
            runtime.drive=motion.drive;
            if(model.pad_calibrated!=motion.calibrated){model.pad_calibrated=motion.calibrated;model.revision++;}
            if(runtime.pad_active && model.pad.slot && model.pad.mode==PAD_COURT && motion.calibrated && motion.stroke.length &&
               (int32_t)(motion.stroke_ms-model.pad.claimed_at)>=0 &&
               (int32_t)((uint32_t)now-motion.stroke_ms)<250)
                p_pad_ble_input(&motion.stroke,model.pad.generation);
        }
        if(motion_mode==IMU_FORTUNE && motion.shake_ms) {
            p_model_shake(&model,motion.shake_ms,esp_random(),now);activity=true;
        } else if(motion_mode==IMU_DUEL)p_room_lift(motion.lifted,motion.lift_ms,(uint32_t)now,motion.status);
        p_audio_shake(motion_mode==IMU_FORTUNE && !model.fortune.revealed &&
                      motion.status==P_SENSOR_READY && motion.moving, p_volume_percent(&model));
        /* Must follow input/expiry/session processing: an upload whose page was
         * left, superseded or cancelled may not receive a false display DONE. */
        completed_frames(now);
        if(p_radio_busy()){model.last_input_ms=now;model.display_dim=model.display_off=false;}
        if(model.ring_pending||model.test_chime_pending){p_audio_play(p_volume_percent(&model));model.ring_pending=model.test_chime_pending=false;}
        bool audio_failed;
        if(p_audio_take_status(&audio_failed)&&model.audio_error!=audio_failed){model.audio_error=audio_failed;model.revision++;}
        if(previous_card_error!=runtime.card_failed){
            previous_card_error=runtime.card_failed;
            if(previous_card_error)ESP_LOGW("passport","Card transport unavailable; offline features remain usable, retry is bounded");
        }
        uint8_t brightness=!bsp_lvgl_first_frame_ready()||model.display_off?0:model.display_dim?10:levels[model.brightness_index];
        if(brightness!=previous_brightness){bsp_display_backlight(brightness);previous_brightness=brightness;}
        if(now>=next_battery){battery=battery_ready?bsp_battery_soc():-1;next_battery=now+20000;}
        if(!model.display_off&&bsp_lvgl_lock(50)){
            p_ui_render(&model,battery,now,false);
            uint32_t actual_photo=p_ui_photo_generation();
            uint32_t ticket=0;
            if(p_runtime_needs_frame(&runtime,actual_photo)){
                ticket=bsp_lvgl_present_ticket();
            }
            p_runtime_rendered(&runtime,actual_photo,ticket);
            bsp_lvgl_unlock();
        }
        if((model.page==P_INSTALLER || model.page==P_UPDATE) && !model.installer_failed){
            if(model.dirty || model.timer_state==P_TIMER_RUNNING)(void)p_storage_save(&model,now);
            bool entered=model.page==P_UPDATE?p_update_enter(model.theme,P_FIRMWARE_VERSION):p_installer_enter(model.theme);
            if(!entered){model.installer_failed=true;model.revision++;}
        }
        if(model.dirty&&now>=next_save){
            bool ok=p_storage_save(&model,now);
            if(model.storage_error==ok){model.storage_error=!ok;model.revision++;}
            next_save=now+(ok?1000:5000);
        }
        bool held=model.pressed[0]||model.pressed[1]||model.pressed[2];
        bool busy=held||model.timer_state==P_TIMER_RUNNING||model.alarm_active||p_room_busy()||p_audio_busy()||
                  model.page==P_BOOT||p_runtime_busy(&runtime);
        if(p_power_update(&power,now,activity,busy)){
            bool saved=!model.dirty||p_storage_save(&model,now);
            if(saved&&p_imu_stop())p_power_sleep(p_runtime_stop,p_runtime_resume,still_idle,&runtime);
            else {model.storage_error=true;model.revision++;}
            now=now_ms();p_power_defer(&power,now);power.armed=power.neutral=false;previous_brightness=255;
        }
        if(now>=next_stats){
            ESP_LOGI("passport","page=%u timer=%u heap=%lu min_heap=%lu",(unsigned)model.page,(unsigned)model.timer_state,
                     (unsigned long)esp_get_free_heap_size(),(unsigned long)esp_get_minimum_free_heap_size());next_stats=now+60000;
        }
        vTaskDelay(pdMS_TO_TICKS(p_room_page(model.page)?5:20));
    }
}
