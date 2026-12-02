#pragma once
#include "esp_err.h"
#include <stddef.h>
#include <stdint.h>
typedef void *i2c_master_bus_handle_t;
typedef void *i2c_master_dev_handle_t;
typedef struct {unsigned dev_addr_length,device_address,scl_speed_hz;} i2c_device_config_t;
#define I2C_ADDR_BIT_LEN_7 0
#define ESP_ERR_NOT_FINISHED 0x10c
esp_err_t i2c_master_probe(void *,uint8_t,int);
esp_err_t i2c_master_bus_add_device(void *,const i2c_device_config_t *,void **);
esp_err_t i2c_master_bus_rm_device(void *);
esp_err_t i2c_master_transmit_receive(void *,const uint8_t *,size_t,uint8_t *,size_t,int);
esp_err_t i2c_master_transmit(void *,const uint8_t *,size_t,int);
