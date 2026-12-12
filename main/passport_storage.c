#include "passport_storage.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "esp_log.h"
#include <stdlib.h>
#include <string.h>

static nvs_handle_t handle;
static bool available;
static int active_slot=-1;
static uint32_t sequence;
static const char *const keys[]={"slot0","slot1"};

bool p_storage_load(p_model_t *m,uint64_t now) {
    if(available)nvs_close(handle);
    available=false;handle=0;active_slot=-1;sequence=0;
    esp_err_t e=nvs_flash_init();
    if(e!=ESP_OK){
        /* A full/old global NVS must never cause an erase of unrelated device data. */
        ESP_LOGW("passport_save","NVS unavailable without erase: %s",esp_err_to_name(e));
        return false;
    }
    e=nvs_open("passport_off",NVS_READWRITE,&handle);
    if(e!=ESP_OK)return false;
    available=true;
    uint8_t *slots=calloc(2,P_SAVE_CAP);
    if(!slots)return false;
    size_t sizes[2]={P_SAVE_CAP,P_SAVE_CAP};bool present=false;
    for(unsigned i=0;i<2;i++){
        e=nvs_get_blob(handle,keys[i],slots+i*P_SAVE_CAP,&sizes[i]);
        if(e!=ESP_ERR_NVS_NOT_FOUND)present=true;
        if(e!=ESP_OK)sizes[i]=0;
    }
    active_slot=p_save_restore(m,slots,sizes[0],slots+P_SAVE_CAP,sizes[1],now,&sequence);
    uint8_t saved_lang=0; size_t lang_len=sizeof(saved_lang);
    if(nvs_get_blob(handle,"lang",&saved_lang,&lang_len)==ESP_OK && lang_len==sizeof(saved_lang) && saved_lang<P_LANG_COUNT) m->lang=(p_lang_t)saved_lang;
    uint8_t maze_buf[P_MAZE_SAVE_BYTES]; size_t maze_len=sizeof(maze_buf);
    if(nvs_get_blob(handle,"maze_v1",maze_buf,&maze_len)==ESP_OK) (void)p_maze_save_decode(&m->maze,maze_buf,maze_len);
    uint8_t cal_buf[P_IMU_CAL_SAVE_BYTES]; size_t cal_len=sizeof(cal_buf);
    if(nvs_get_blob(handle,"imu_cal_v1",cal_buf,&cal_len)==ESP_OK) (void)p_imu_cal_decode(&m->imu_cal,cal_buf,cal_len);
    free(slots);
    if(present&&active_slot<0){
        ESP_LOGW("passport_save","No valid current-catalog record; using defaults");
        m->dirty=true;return false;
    }
    return true;
}

bool p_storage_save(p_model_t *m,uint64_t now) {
    if(!available)return false;
    uint8_t *buf=malloc(P_SAVE_CAP*2);
    if(!buf)return false;
    size_t size=p_save_encode(m,sequence+1,now,buf,P_SAVE_CAP);
    int target=active_slot==0?1:0;
    bool ok=false;
    uint8_t lang_val=(uint8_t)m->lang;
    nvs_set_blob(handle,"lang",&lang_val,sizeof(lang_val));
    if(size&&nvs_set_blob(handle,keys[target],buf,size)==ESP_OK&&nvs_commit(handle)==ESP_OK){
        size_t read_size=P_SAVE_CAP;
        if(nvs_get_blob(handle,keys[target],buf+P_SAVE_CAP,&read_size)==ESP_OK&&read_size==size&&memcmp(buf,buf+P_SAVE_CAP,size)==0){
            sequence++;active_slot=target;m->dirty=false;ok=true;
        }
    }
    free(buf);return ok;
}

bool p_storage_save_maze(p_model_t *m) {
    if(!available||!m)return false;
    uint8_t buf[P_MAZE_SAVE_BYTES*2];
    size_t size=p_maze_save_encode(&m->maze,buf,P_MAZE_SAVE_BYTES);
    if(!size)return false;
    bool ok=false;
    if(nvs_set_blob(handle,"maze_v1",buf,size)==ESP_OK&&nvs_commit(handle)==ESP_OK){
        size_t read_size=P_MAZE_SAVE_BYTES;
        if(nvs_get_blob(handle,"maze_v1",buf+P_MAZE_SAVE_BYTES,&read_size)==ESP_OK&&
           read_size==size&&memcmp(buf,buf+P_MAZE_SAVE_BYTES,size)==0){
            m->maze.save_dirty=false;ok=true;
        }
    }
    return ok;
}

bool p_storage_save_imu_cal(p_model_t *m) {
    if(!available||!m)return false;
    uint8_t buf[P_IMU_CAL_SAVE_BYTES*2];
    size_t size=p_imu_cal_encode(&m->imu_cal,buf,P_IMU_CAL_SAVE_BYTES);
    if(!size)return false;
    bool ok=false;
    if(nvs_set_blob(handle,"imu_cal_v1",buf,size)==ESP_OK&&nvs_commit(handle)==ESP_OK){
        size_t read_size=P_IMU_CAL_SAVE_BYTES;
        if(nvs_get_blob(handle,"imu_cal_v1",buf+P_IMU_CAL_SAVE_BYTES,&read_size)==ESP_OK&&
           read_size==size&&memcmp(buf,buf+P_IMU_CAL_SAVE_BYTES,size)==0){
            m->imu_cal.save_dirty=false;ok=true;
        }
    }
    return ok;
}
