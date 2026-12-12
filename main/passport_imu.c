#include "passport_imu.h"
#include "bsp_qmi8658a.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <string.h>

static portMUX_TYPE lock=portMUX_INITIALIZER_UNLOCKED;
static TaskHandle_t owner;
static p_imu_mode_t requested;
static uint32_t request_id;
static bool stopped=true;
static p_imu_report_t report;
static p_imu_cal_t shared_cal;
static uint32_t cal_generation=1;

void p_imu_set_calibration(const p_imu_cal_t *cal) {
    portENTER_CRITICAL(&lock);
    if(cal && cal->valid && p_imu_cal_values_valid(cal->accel_bias,cal->gyro_bias)){
        shared_cal=*cal;
    }else{
        p_imu_cal_clear(&shared_cal);
    }
    cal_generation++;
    portEXIT_CRITICAL(&lock);
}

static void worker(void *unused) {
    (void)unused;
    uint32_t seen=0,seen_cal=0,retry_at=0,last_good=0;
    p_motion_filter_t filter={0};
    p_pad_motion_t detector={0};
    p_shake_counter_t counter={0};
    p_imu_runtime_cal_t rt_cal={0};
    TickType_t sample_tick=xTaskGetTickCount();
    bool opened=false;
    for(;;) {
        p_imu_cal_t cal_copy={0};
        bool cal_updated=false;
        portENTER_CRITICAL(&lock);
        uint32_t generation=request_id;
        p_imu_mode_t mode=requested;
        if(seen_cal!=cal_generation){
            cal_copy=shared_cal;
            seen_cal=cal_generation;
            cal_updated=true;
        }
        portEXIT_CRITICAL(&lock);
        if(cal_updated){
            p_imu_runtime_cal_init(&rt_cal,&cal_copy);
            detector=(p_pad_motion_t){0};
        }
        if(seen!=generation) {
            filter=(p_motion_filter_t){0};detector=(p_pad_motion_t){0};counter=(p_shake_counter_t){0};
            seen=generation;retry_at=0;sample_tick=xTaskGetTickCount();
        }
        if(mode==IMU_OFF) {
            if(opened && bsp_qmi8658a_stop()!=ESP_OK){vTaskDelay(pdMS_TO_TICKS(25));continue;}
            opened=false;
            portENTER_CRITICAL(&lock);stopped=requested==IMU_OFF;portEXIT_CRITICAL(&lock);
            ulTaskNotifyTake(pdTRUE,portMAX_DELAY);continue;
        }
        uint32_t now=(uint32_t)(esp_timer_get_time()/1000);
        if(!opened && (!retry_at||(int32_t)(now-retry_at)>=0)) {
            opened=bsp_qmi8658a_init()==ESP_OK;
            now=(uint32_t)(esp_timer_get_time()/1000);
            last_good=now;retry_at=now+3500;
        }
        bsp_qmi8658a_sample_t sample;
        esp_err_t err=opened?bsp_qmi8658a_read(&sample):ESP_ERR_NOT_FOUND;
        now=(uint32_t)(esp_timer_get_time()/1000);
        p_motion_event_t e={0};
        p_pad_packet_t stroke={0};
        p_pad_drive_t drive={.sampled_at=now};
        p_face_t face=P_FACE_UNKNOWN;
        bool jolt=false;
        if(err==ESP_OK) {
            last_good=now;
            float cal_a[3],cal_g[3];
            p_imu_runtime_cal_apply(&rt_cal,now,sample.accel_g,sample.gyro_dps,cal_a,cal_g);
            if(mode==IMU_PAD){
                drive=p_pad_motion_sample(&detector,now,cal_a,cal_g,&stroke);
            }
            else if(mode==IMU_MAZE || mode==IMU_CAL){
                bool av=drive_pose_sample(&detector.pose,now,cal_a,cal_g);
                drive.sampled_at=now;drive.axes_valid=av;drive.roll=detector.pose.roll;drive.pitch=detector.pose.pitch;
            }
            else if(mode==IMU_TIMER)face=p_face_from_accel(cal_a);
            else if(mode!=IMU_PROBE){
                e=p_motion_sample(&filter,now,cal_a,cal_g);
                jolt=mode==IMU_DUEL && p_shake_count(&counter,now,cal_a);
            }
        } else if(opened && now-last_good>300) {
            if(bsp_qmi8658a_stop()!=ESP_OK){vTaskDelay(pdMS_TO_TICKS(25));continue;}
            opened=false;filter=(p_motion_filter_t){0};detector=(p_pad_motion_t){0};counter=(p_shake_counter_t){0};retry_at=now+1200;
        }
        portENTER_CRITICAL(&lock);
        if(seen==request_id) {
            report.status=!opened?P_SENSOR_MISSING:
                (mode==IMU_PAD || mode==IMU_MAZE || mode==IMU_CAL) && now-last_good>230?P_SENSOR_STARTING:P_SENSOR_READY;
            report.calibrated=opened && mode==IMU_PAD && detector.badminton.calibrated;
            report.drive=drive;
            if(mode==IMU_CAL && err==ESP_OK){
                memcpy(report.raw_accel_g,sample.accel_g,sizeof report.raw_accel_g);
                memcpy(report.raw_gyro_dps,sample.gyro_dps,sizeof report.raw_gyro_dps);
                report.raw_sample_valid=true;
            }
            if(stroke.length){report.stroke=stroke;report.stroke_ms=now;}
            report.moving=mode==IMU_FORTUNE && err==ESP_OK && e.moving;
            if(mode==IMU_FORTUNE && report.shake_ms<2100)report.shake_ms+=e.shake_ms;
            if(mode==IMU_DUEL && e.lifted&&!report.lifted){report.lifted=true;report.lift_ms=e.onset_ms;}
            if(jolt && report.shakes<UINT16_MAX)report.shakes++;
            report.face=(uint8_t)face;
        }
        portEXIT_CRITICAL(&lock);
        if(opened && (mode==IMU_PAD || mode==IMU_MAZE || mode==IMU_CAL)){
            TickType_t tick=xTaskGetTickCount();
            TickType_t period=pdMS_TO_TICKS(mode==IMU_PAD?10:20);
            if(tick-sample_tick>period*2)sample_tick=tick;
            vTaskDelayUntil(&sample_tick,period);
        }else ulTaskNotifyTake(pdTRUE,pdMS_TO_TICKS(!opened?150:mode==IMU_TIMER?100:15));
    }
}
p_imu_report_t p_imu_poll(p_imu_mode_t mode) {
    if(!owner && mode!=IMU_OFF && xTaskCreate(worker,"passport_imu",3584,NULL,5,&owner)!=pdPASS)
        return (p_imu_report_t){.status=P_SENSOR_MISSING};
    portENTER_CRITICAL(&lock);
    bool change=requested!=mode;
    if(change) {
        requested=mode;request_id++;stopped=false;
        report=(p_imu_report_t){.status=P_SENSOR_STARTING};
    }
    p_imu_report_t copy=report;report.shake_ms=0;report.lifted=false;report.stroke.length=0;report.shakes=0;report.raw_sample_valid=false;
    portEXIT_CRITICAL(&lock);
    if(change && owner)xTaskNotifyGive(owner);
    return copy;
}
bool p_imu_stop(void) {
    (void)p_imu_poll(IMU_OFF);
    for(unsigned i=0;i<100;i++) {
        portENTER_CRITICAL(&lock);bool done=stopped;portEXIT_CRITICAL(&lock);
        if(done)return true;
        vTaskDelay(pdMS_TO_TICKS(10));
    }
    return false;
}
