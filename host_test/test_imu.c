/* Production QMI8658A driver with a register-level I2C fixture. */
#include "bsp_qmi8658a.h"
#include "bsp_i2c.h"
#include "freertos/task.h"
#include <assert.h>
#include <stdarg.h>
#include <string.h>
static uint8_t address,who=5,timestamp=1,regs[256];
static bool opened,tearing;
static unsigned writes;
static int bus,dev;
void imu_test_log(const char *tag,const char *fmt,...){(void)tag;(void)fmt;}
const char *esp_err_to_name(esp_err_t err){(void)err;return "fixture";}
esp_err_t bsp_i2c_init(void){return ESP_OK;}
void *bsp_i2c_bus(void){return &bus;}
void vTaskDelay(TickType_t n){(void)n;}
esp_err_t i2c_master_probe(void *b,uint8_t a,int timeout){
    assert(b==&bus&&timeout>0);return a==address?ESP_OK:ESP_ERR_NOT_FOUND;
}
esp_err_t i2c_master_bus_add_device(void *b,const i2c_device_config_t *c,void **d){
    assert(!opened&&b==&bus&&c->device_address==address&&c->scl_speed_hz==100000);
    opened=true;*d=&dev;return ESP_OK;
}
esp_err_t i2c_master_bus_rm_device(void *d){assert(opened&&d==&dev);opened=false;return ESP_OK;}
esp_err_t i2c_master_transmit(void *d,const uint8_t *p,size_t n,int timeout){
    assert(opened&&d==&dev&&n==2&&timeout>0);writes++;regs[p[0]]=p[1];return ESP_OK;
}
esp_err_t i2c_master_transmit_receive(void *d,const uint8_t *p,size_t n,uint8_t *v,size_t size,int timeout){
    assert(opened&&d==&dev&&n==1&&timeout>0);memset(v,0,size);
    switch(*p){
    case 0:v[0]=who;break;
    case 0x4d:v[0]=0x80;break;
    case 0x30:assert(size==3);v[0]=timestamp;if(tearing)timestamp++;break;
    case 0x35:assert(size==12);v[1]=0x20;v[5]=0xe0;v[7]=0x19;break;
    default:assert(false);
    }return ESP_OK;
}
int main(void){
    bsp_qmi8658a_sample_t s;
    assert(bsp_qmi8658a_init()==ESP_ERR_NOT_FOUND&&!opened&&!writes);
    address=0x6b;who=0x93;assert(bsp_qmi8658a_init()==ESP_ERR_NOT_FOUND&&!opened&&!writes);
    who=5;
    for(unsigned i=0;i<2;i++){
        address=(uint8_t)(0x6a+i);
        assert(bsp_qmi8658a_init()==ESP_OK&&bsp_qmi8658a_address()==address);
        assert(regs[2]==0x40&&regs[3]==0x15&&regs[4]==0x55&&regs[8]==3);
        assert(bsp_qmi8658a_read(&s)==ESP_ERR_NOT_FINISHED);
        timestamp++;assert(bsp_qmi8658a_read(&s)==ESP_OK);
        assert(s.accel_g[0]==1.f && s.accel_g[2]==-1.f && s.gyro_dps[0]==100.f);
        tearing=true;timestamp++;assert(bsp_qmi8658a_read(&s)==ESP_ERR_NOT_FINISHED);tearing=false;
        assert(bsp_qmi8658a_stop()==ESP_OK && !opened && regs[8]==0 && !bsp_qmi8658a_address());
    }
}
