#pragma once
#include "esp_err.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
typedef struct {int8_t rssi;} wifi_pkt_rx_ctrl_t;
typedef struct {uint8_t *src_addr;uint8_t *des_addr;wifi_pkt_rx_ctrl_t *rx_ctrl;} esp_now_recv_info_t;
typedef struct {int unused;} esp_now_send_info_t;
typedef enum {ESP_NOW_SEND_SUCCESS,ESP_NOW_SEND_FAIL} esp_now_send_status_t;
typedef void (*esp_now_recv_cb_t)(const esp_now_recv_info_t *,const uint8_t *,int);
typedef void (*esp_now_send_cb_t)(const esp_now_send_info_t *,esp_now_send_status_t);
typedef struct {uint8_t peer_addr[6];uint8_t channel;int ifidx;bool encrypt;} esp_now_peer_info_t;
esp_err_t esp_now_init(void);
esp_err_t esp_now_deinit(void);
esp_err_t esp_now_register_recv_cb(esp_now_recv_cb_t callback);
esp_err_t esp_now_register_send_cb(esp_now_send_cb_t callback);
esp_err_t esp_now_unregister_recv_cb(void);
esp_err_t esp_now_unregister_send_cb(void);
esp_err_t esp_now_add_peer(const esp_now_peer_info_t *peer);
esp_err_t esp_now_send(const uint8_t *peer,const uint8_t *data,size_t length);
