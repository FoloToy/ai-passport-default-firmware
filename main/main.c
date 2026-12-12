#include "passport_model.h"
#include "passport_imu.h"
#include "passport_pad_ble.h"
#include "passport_installer.h"
#include "passport_content.h"
#include "passport_ui.h"
#include "passport_audio.h"
#include "passport_card.h"
#include "passport_rtttl.h"
#include "passport_storage.h"
#include "passport_power.h"
#include "passport_runtime.h"
#include "passport_battery.h"
#include "bsp_display.h"
#include "bsp_button.h"
#include "bsp_battery.h"
#include "bsp_qmi8658a.h"
#include "driver/usb_serial_jtag.h"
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
static p_battery_t gauge;
/* Returns true when the header must be redrawn. */
static bool battery_poll(uint64_t now){
    switch(p_battery_next(&gauge,now)){
    case P_BATTERY_INIT:p_battery_init_result(&gauge,now,bsp_battery_init()==ESP_OK);return false;
    case P_BATTERY_READ:{
        int soc=bsp_battery_soc(),mv=bsp_battery_mv();
        bool usb=usb_serial_jtag_is_connected();
        bool changed=p_battery_sample(&gauge,now,soc,mv,usb);
        if(changed)ESP_LOGI("passport","battery soc=%d mv=%d usb=%d charging=%d",soc,mv,usb,p_battery_charging(&gauge));
        return changed;
    }
    default:return false;
    }
}
/* Motion and standard Passports share this firmware; only the Motion board
 * carries a QMI8658A. A few short retries keep a slow bus from demoting it. */
static bool motion_board(void){
    for(unsigned attempt=0;attempt<3;attempt++){
        if(bsp_qmi8658a_present())return true;
        vTaskDelay(pdMS_TO_TICKS(30));
    }
    return false;
}
void app_main(void){
    ESP_LOGI("passport","Offline v%s",P_FIRMWARE_VERSION);
    uint64_t now=now_ms();p_init(&model,0,0,(uint16_t)p_answer_count,now);
    p_power_init(&power,now);p_runtime_init(&runtime,&model,now);
    model.storage_error=!p_storage_load(&model,now);
    p_imu_set_calibration(&model.imu_cal);
    if(model.imu_cal.valid){
        ESP_LOGI("imu_cal","loaded accel_bias=(%.4f,%.4f,%.4f) gyro_bias=(%.2f,%.2f,%.2f)",
                 (double)model.imu_cal.accel_bias[0],(double)model.imu_cal.accel_bias[1],(double)model.imu_cal.accel_bias[2],
                 (double)model.imu_cal.gyro_bias[0],(double)model.imu_cal.gyro_bias[1],(double)model.imu_cal.gyro_bias[2]);
    }
    ESP_LOGI("maze","boot stats unlocked=%u clears=%lu traps=%lu best=[%lu,%lu,%lu,%lu,%lu,%lu]",
             (unsigned)model.maze.unlocked_level,(unsigned long)model.maze.total_clears,
             (unsigned long)model.maze.trap_falls,
             (unsigned long)model.maze.best_ms[0],(unsigned long)model.maze.best_ms[1],
             (unsigned long)model.maze.best_ms[2],(unsigned long)model.maze.best_ms[3],
             (unsigned long)model.maze.best_ms[4],(unsigned long)model.maze.best_ms[5]);
    unsigned return_focus=p_installer_returned();
    if(return_focus){model.page=P_MORE;model.home_focus=5;model.focus=return_focus;}
    else if(esp_sleep_get_wakeup_cause()==ESP_SLEEP_WAKEUP_UNDEFINED)p_boot_begin(&model);
    ESP_LOGI("passport","start page=%u focus=%u installer_return=%u",(unsigned)model.page,(unsigned)model.focus,return_focus);
    model.audio_error=!p_audio_init();
    static char boot_rtttl[P_RTTTL_MAX];
    size_t boot_rtttl_len=p_card_load_boot_score(boot_rtttl,sizeof boot_rtttl);
    if(boot_rtttl_len)p_audio_set_boot_score(boot_rtttl,boot_rtttl_len);
    inputs=xQueueCreate(32,sizeof(input_t));
    if(!inputs){ESP_LOGE("passport","Cannot allocate input queue");return;}
    /* Cold-init display cleanly when returning from installer to prevent white-screen glitches. */
    ESP_ERROR_CHECK(bsp_display_init());
    if(!bsp_lvgl_init()){ESP_LOGE("passport","Cannot start display");return;}
    p_battery_init(&gauge,now);(void)battery_poll(now);(void)battery_poll(now_ms());
    bool motion_hw=motion_board();p_model_hardware(&model,motion_hw);
    ESP_LOGI("passport","hardware=%s",motion_hw?"motion":"standard (no QMI8658A)");
    ESP_ERROR_CHECK(bsp_button_init(button,NULL));
    if(bsp_lvgl_lock(-1)){p_ui_init();p_ui_render(&model,p_battery_level(&gauge),p_battery_charging(&gauge),now,true);bsp_lvgl_arm_first_frame();bsp_lvgl_unlock();}
    const uint8_t levels[]={30,60,100};bsp_display_backlight(0);
    uint8_t previous_brightness=0;bool previous_card_error=false;
    uint64_t next_save=0,next_stats=now+60000;
    uint32_t handoff_ticket=0;uint64_t handoff_at=0;
    p_page_t logged_page=model.page;
    bool ab_listening=false;
    uint32_t logged_maze_clears=model.maze.total_clears;
    uint32_t logged_maze_traps=model.maze.trap_falls;
    uint8_t logged_maze_level=255;
    uint64_t logged_maze_zero_toast=model.maze.zero_toast_until_ms;
    for(;;){
        now=now_ms();bool boot_was_active=model.page==P_BOOT,activity=false;const uint64_t loop_start=now;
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
        size_t updated_score_len=0;bool preview_score=false;
        if(p_card_take_score_update(boot_rtttl,sizeof boot_rtttl,&updated_score_len,&preview_score)){
            p_audio_set_boot_score(boot_rtttl,updated_score_len);
            if(preview_score&&updated_score_len)p_audio_play_score(boot_rtttl,updated_score_len,p_volume_percent(&model));
            else if(!updated_score_len)p_audio_stop();
        }
        now=now_ms();
        bool shaking_page=model.page==P_FORTUNE&&!model.fortune.revealed&&!model.fortune.drawn;
        p_imu_mode_t motion_mode=model.standard_hw?IMU_OFF:shaking_page?IMU_FORTUNE:
            model.page==P_PAD_PLAY?IMU_PAD:
            model.page==P_MAZE?IMU_MAZE:
            model.page==P_IMU_CAL?IMU_CAL:
            model.page==P_TIMER||model.page==P_ALARM?IMU_TIMER:IMU_OFF;
        p_imu_report_t motion=p_imu_poll(motion_mode);
        if(motion_mode!=IMU_OFF && model.sensor!=motion.status){
            model.sensor=motion.status;
            model.revision++;
        }
        if(motion_mode==IMU_TIMER && motion.status==P_SENSOR_READY){
            uint32_t before=model.revision;
            p_model_face(&model,motion.face==P_FACE_DOWN,now);
            activity=activity||model.revision!=before;
        }
        if(motion_mode==IMU_PAD){
            runtime.drive=motion.drive;
            model.pad_roll=motion.drive.roll;model.pad_pitch=motion.drive.pitch;model.pad_axes_valid=motion.drive.axes_valid;
            if(model.pad_calibrated!=motion.calibrated){model.pad_calibrated=motion.calibrated;model.revision++;}
            if(runtime.pad_active && model.pad.slot && model.pad.mode==PAD_COURT && motion.calibrated && motion.stroke.length &&
               (int32_t)(motion.stroke_ms-model.pad.claimed_at)>=0 &&
               (int32_t)((uint32_t)now-motion.stroke_ms)<250)
                p_pad_ble_input(&motion.stroke,model.pad.generation);
        }
        if(motion_mode==IMU_FORTUNE && motion.shake_ms) {
            p_model_shake(&model,motion.shake_ms,esp_random(),now);activity=true;
        }
        p_audio_shake(motion_mode==IMU_FORTUNE && shaking_page &&
                      motion.status==P_SENSOR_READY && motion.moving, p_volume_percent(&model));
        if(motion_mode==IMU_MAZE && motion.status==P_SENSOR_READY){
            p_model_maze_pose(&model,motion.drive.roll,motion.drive.pitch,motion.drive.axes_valid,now);
            p_maze_tick(&model,now);
            if(model.maze.running && !model.maze.paused && !model.maze.cleared &&
               (model.maze.calibrating || model.maze.vx*model.maze.vx + model.maze.vy*model.maze.vy > 36.0f))activity=true;
        }
        if(motion_mode==IMU_CAL && motion.status==P_SENSOR_READY && motion.raw_sample_valid){
            p_model_imu_cal_sample(&model,motion.raw_accel_g,motion.raw_gyro_dps,
                                   motion.drive.roll,motion.drive.pitch,motion.drive.axes_valid,now);
            if(model.imu_flat_cal.phase==P_CAL_SETTLING || model.imu_flat_cal.phase==P_CAL_SAMPLING)activity=true;
        }
        if(model.imu_cal_changed){
            model.imu_cal_changed=false;
            p_imu_set_calibration(&model.imu_cal);
            ESP_LOGI("imu_cal","applied valid=%u accel=(%.4f,%.4f,%.4f) gyro=(%.2f,%.2f,%.2f)",
                     model.imu_cal.valid?1u:0u,
                     (double)model.imu_cal.accel_bias[0],(double)model.imu_cal.accel_bias[1],(double)model.imu_cal.accel_bias[2],
                     (double)model.imu_cal.gyro_bias[0],(double)model.imu_cal.gyro_bias[1],(double)model.imu_cal.gyro_bias[2]);
        }
        if(model.page==P_MAZE && model.maze.running && logged_maze_level!=model.maze.level){
            logged_maze_level=model.maze.level;
            ESP_LOGI("maze","start level=%u unlocked=%u best_ms=%lu",(unsigned)model.maze.level+1u,
                     (unsigned)model.maze.unlocked_level+1u,(unsigned long)model.maze.best_ms[model.maze.level]);
        }else if(model.page!=P_MAZE || !model.maze.running){
            logged_maze_level=255;
        }
        if(model.maze.zero_toast_until_ms!=logged_maze_zero_toast){
            logged_maze_zero_toast=model.maze.zero_toast_until_ms;
            if(logged_maze_zero_toast && model.maze.zero_valid){
                ESP_LOGI("maze","rezero roll=%.1f pitch=%.1f",(double)model.maze.zero_roll,(double)model.maze.zero_pitch);
            }
        }
        if(model.maze.trap_falls!=logged_maze_traps){
            logged_maze_traps=model.maze.trap_falls;
            ESP_LOGI("maze","trap level=%u attempts=%u trap_falls=%lu t_ms=%lu respawn=(%.0f,%.0f)",
                     (unsigned)model.maze.level+1u,(unsigned)model.maze.attempts,
                     (unsigned long)model.maze.trap_falls,(unsigned long)model.maze.level_ms,
                     (double)model.maze.respawn_x,(double)model.maze.respawn_y);
        }
        if(model.maze.total_clears!=logged_maze_clears){
            logged_maze_clears=model.maze.total_clears;
            ESP_LOGI("maze","clear level=%u time_ms=%lu best_ms=%lu new_best=%u clears=%lu unlocked=%u",
                     (unsigned)model.maze.level+1u,(unsigned long)model.maze.level_ms,
                     (unsigned long)model.maze.best_ms[model.maze.level],model.maze.new_best?1u:0u,
                     (unsigned long)model.maze.total_clears,(unsigned)model.maze.unlocked_level+1u);
        }
        if(model.standard_hw && model.page==P_PAD_PLAY){
            p_game_tick(&model,esp_random(),now);
            if(model.game.running && !model.game.paused && !model.game.over)activity=true;
        }
        if(model.standard_hw && model.page==P_FORTUNE){
            bool want_listen = model.ab.state==P_AB_LISTENING && !model.ab.pending_release;
            if(want_listen && !ab_listening){
                p_audio_ab_start();
                ab_listening=true;
            }
            if(ab_listening){
                if(model.ab.state==P_AB_LISTENING && model.ab.pending_release){
                    uint32_t voiced=0;int32_t peak=-9600;bool err=false;
                    p_audio_ab_stop(&voiced,&peak,&err);
                    ab_listening=false;
                    p_model_ab_complete(&model,voiced,peak,err,esp_random(),now);
                }else if(model.ab.state==P_AB_LISTENING){
                    model.ab.level=p_audio_ab_level();
                    activity=true;
                }else{
                    p_audio_ab_stop(NULL,NULL,NULL);
                    ab_listening=false;
                }
            }
        }else if(ab_listening){
            p_audio_ab_stop(NULL,NULL,NULL);
            ab_listening=false;
        }
        if(model.cue_pending){p_audio_cue((p_cue_t)model.cue_pending,p_volume_percent(&model));model.cue_pending=P_CUE_NONE;}
        /* Must follow input/expiry/session processing: an upload whose page was
         * left, superseded or cancelled may not receive a false display DONE. */
        completed_frames(now);
        if(model.ring_pending||model.test_chime_pending){p_audio_play(p_volume_percent(&model));model.ring_pending=model.test_chime_pending=false;}
        bool audio_failed;
        if(p_audio_take_status(&audio_failed)&&model.audio_error!=audio_failed){model.audio_error=audio_failed;model.revision++;}
        if(previous_card_error!=runtime.card_failed){
            previous_card_error=runtime.card_failed;
            if(previous_card_error)ESP_LOGW("passport","Card transport unavailable; offline features remain usable, retry is bounded");
        }
        uint8_t brightness=!bsp_lvgl_first_frame_ready()||model.display_off||model.face_down?0:model.display_dim?10:levels[model.brightness_index];
        if(brightness!=previous_brightness){bsp_display_backlight(brightness);previous_brightness=brightness;}
        (void)battery_poll(now);
        bool opening=((model.page==P_INSTALLER && model.installer_confirmed) || model.page==P_UPDATE) && !model.installer_failed;
        if(!opening)handoff_ticket=0;
        if(!model.display_off&&bsp_lvgl_lock(50)){
            p_ui_render(&model,p_battery_level(&gauge),p_battery_charging(&gauge),now,false);
            uint32_t actual_photo=p_ui_photo_generation();
            uint32_t ticket=0;
            if(p_runtime_needs_frame(&runtime,actual_photo)){
                ticket=bsp_lvgl_present_ticket();
            }
            p_runtime_rendered(&runtime,actual_photo,ticket);
            if(opening&&!handoff_ticket){handoff_ticket=bsp_lvgl_present_ticket();handoff_at=now;}
            bsp_lvgl_unlock();
        }
        /* Restart only once the "opening" frame is on the panel and LVGL is
         * stopped, so the installer inherits a complete, still picture. */
        if(opening && handoff_ticket && (bsp_lvgl_presented(handoff_ticket) || now-handoff_at>=1000) &&
           bsp_lvgl_suspend(200)){
            if(model.dirty || model.timer_state==P_TIMER_RUNNING)(void)p_storage_save(&model,now);
            if(model.maze.save_dirty)(void)p_storage_save_maze(&model);
            if(model.imu_cal.save_dirty)(void)p_storage_save_imu_cal(&model);
            bool entered=model.page==P_UPDATE?p_update_enter(model.theme,P_FIRMWARE_VERSION):p_installer_enter(model.theme);
            bsp_lvgl_resume();
            if(!entered){model.installer_failed=true;model.revision++;}
            handoff_ticket=0;
        }
        if((model.dirty || model.maze.save_dirty || model.imu_cal.save_dirty)&&now>=next_save){
            bool ok=!model.dirty||p_storage_save(&model,now);
            if(model.maze.save_dirty && !p_storage_save_maze(&model))ok=false;
            if(model.imu_cal.save_dirty && !p_storage_save_imu_cal(&model))ok=false;
            if(model.storage_error==ok){model.storage_error=!ok;model.revision++;}
            next_save=now+(ok?1000:5000);
        }
        bool held=model.pressed[0]||model.pressed[1]||model.pressed[2];
        bool busy=held||model.timer_state==P_TIMER_RUNNING||model.alarm_active||p_audio_busy()||
                  model.page==P_BOOT||p_runtime_busy(&runtime);
        if(p_power_update(&power,now,activity,busy)){
            bool saved=(!model.dirty||p_storage_save(&model,now))&&(!model.maze.save_dirty||p_storage_save_maze(&model))&&
                       (!model.imu_cal.save_dirty||p_storage_save_imu_cal(&model));
            if(saved&&p_imu_stop())p_power_sleep(p_runtime_stop,p_runtime_resume,still_idle,&runtime);
            else {model.storage_error=true;model.revision++;}
            now=now_ms();p_power_defer(&power,now);power.armed=power.neutral=false;previous_brightness=255;
        }
        if(now>=next_stats){
            ESP_LOGI("passport","page=%u timer=%u heap=%lu min_heap=%lu",(unsigned)model.page,(unsigned)model.timer_state,
                     (unsigned long)esp_get_free_heap_size(),(unsigned long)esp_get_minimum_free_heap_size());next_stats=now+60000;
        }
        uint64_t spent=now_ms()-loop_start;
        if(model.page!=logged_page){
            ESP_LOGI("passport","page %u->%u focus=%u",(unsigned)logged_page,(unsigned)model.page,(unsigned)model.focus);
            logged_page=model.page;
        }
        if(spent>=120)ESP_LOGW("passport","slow loop %ums page=%u",(unsigned)spent,(unsigned)model.page);
        vTaskDelay(pdMS_TO_TICKS(!model.standard_hw && model.page==P_PAD_PLAY ? 5 : 20));
    }
}
