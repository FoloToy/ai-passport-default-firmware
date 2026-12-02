#pragma once
#include "esp_err.h"
#include "esp_lcd_types.h"
#include <stdbool.h>
#include <stdint.h>
typedef struct _lv_display_t {int unused;} lv_display_t;
typedef struct {int unused;} lv_event_t;
typedef struct {int unused;} lvgl_port_cfg_t;
#define ESP_LVGL_PORT_INIT_CONFIG() ((lvgl_port_cfg_t){0})
typedef struct {
 esp_lcd_panel_handle_t panel_handle;esp_lcd_panel_io_handle_t io_handle;
 uint32_t buffer_size;bool double_buffer;unsigned hres,vres;
 struct {bool swap_xy,mirror_x,mirror_y;} rotation;
 struct {bool buff_dma,swap_bytes;} flags;
} lvgl_port_display_cfg_t;
#define LV_EVENT_REFR_READY 1
esp_err_t lvgl_port_init(const lvgl_port_cfg_t *config);
lv_display_t *lvgl_port_add_disp(const lvgl_port_display_cfg_t *config);
bool lvgl_port_lock(int timeout);
void lvgl_port_unlock(void);
esp_err_t lvgl_port_stop(void);
esp_err_t lvgl_port_resume(void);
void lv_display_add_event_cb(lv_display_t *display,void (*callback)(lv_event_t *),int event,void *user);
void *lv_screen_active(void);
void lv_obj_invalidate(void *object);

typedef struct {int32_t x1,y1,x2,y2;} lv_area_t;
void lv_obj_invalidate_area(void *object,const lv_area_t *area);
