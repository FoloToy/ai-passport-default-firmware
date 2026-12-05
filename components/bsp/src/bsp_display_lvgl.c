// components/bsp/src/bsp_display_lvgl.c
// LVGL 接入单独成文件:不用 LVGL 的开发者删掉本文件 + idf_component.yml 里的两条依赖即可。
#include "bsp_display.h"
#include "bsp_pins.h"
#include "esp_lvgl_port.h"
#include "esp_log.h"
#include "esp_lcd_panel_ops.h"
#include <stdatomic.h>
#if __has_include("lvgl_private.h")
#include "lvgl_private.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#define BSP_YIELDING_FLUSH_WAIT 1
#endif

static const char *TAG = "bsp_lvgl";

static lv_display_t *s_disp;
static atomic_bool s_first_ready;
static atomic_uint s_present_completed;
static uint32_t s_present_serial,s_present_pending;
static bool s_present_armed;
static bool s_first_armed, s_first_registered, s_suspended;
static unsigned s_first_failures;

#ifdef BSP_YIELDING_FLUSH_WAIT
/* Without a wait callback LVGL spins on `flushing` at its task priority for
 * every SPI chunk. On the single-core C3 a full repaint then starves the main
 * loop (input, radio presence, IMU) for its whole duration; sleep instead. */
static void flush_wait(lv_display_t *disp) {
    while (disp->flushing) vTaskDelay(1);
}
#endif

lv_display_t *bsp_lvgl_init(void) {
    if (s_disp) return s_disp;
    if (!bsp_display_panel()) {
        ESP_LOGE(TAG, "请先成功调用 bsp_display_init()");
        return NULL;
    }

    const lvgl_port_cfg_t pc = ESP_LVGL_PORT_INIT_CONFIG();
    if (lvgl_port_init(&pc) != ESP_OK) {
        ESP_LOGE(TAG, "lvgl_port_init 失败");
        return NULL;
    }

    const lvgl_port_display_cfg_t dc = {
        .panel_handle = bsp_display_panel(),
        .io_handle    = bsp_display_io(),
        // ⚠ C3 无 PSRAM,DMA 只能用内部 RAM(总共约 150KB)。
        // 20 行单缓冲 ≈ 9.6KB;若改成 40 行双缓冲(≈37.5KB)会把 I2S 等外设的
        // DMA 描述符挤到 NO_MEM。刷新略慢但稳。
        .buffer_size   = (uint32_t)BSP_LCD_W * 20,
        .double_buffer = false,
        .hres = BSP_LCD_W, .vres = BSP_LCD_H,
        // 旋转/镜像必须在这里配:esp_lvgl_port 注册显示时会重新下发 MADCTL,
        // 覆盖 bsp_display.c 里 esp_lcd_panel_mirror() 的设置。
        .rotation = { .swap_xy = false, .mirror_x = false, .mirror_y = false },
        // swap_bytes:LVGL 输出小端 RGB565,ST7789 走 SPI 要大端 → 需交换高低字节。
        .flags = { .buff_dma = true, .swap_bytes = true },
    };
    s_disp = lvgl_port_add_disp(&dc);
    if (!s_disp) { ESP_LOGE(TAG, "lvgl_port_add_disp 失败"); return NULL; }
#ifdef BSP_YIELDING_FLUSH_WAIT
    if (lvgl_port_lock(0)) { lv_display_set_flush_wait_cb(s_disp, flush_wait); lvgl_port_unlock(); }
#endif

    ESP_LOGI(TAG, "LVGL 就绪");
    return s_disp;
}

bool bsp_lvgl_lock(int timeout_ms) { return lvgl_port_lock(timeout_ms); }
void bsp_lvgl_unlock(void)         { lvgl_port_unlock(); }

static void first_frame_ready(lv_event_t *event) {
    (void)event;
    if (!s_first_armed && !s_present_armed) return;
    /* The parameter command drains the final SPI DMA after REFR_READY. Boot
       may fall back after redundant DISPON errors; upload/game tickets NEVER
       complete on that fallback because it does not prove presentation. */
    if (esp_lcd_panel_disp_on_off(bsp_display_panel(), true) != ESP_OK) {
        if(s_first_armed && ++s_first_failures>=3){
            ESP_LOGW(TAG,"Boot frame DISPON retry limit; presentation tickets remain pending");
            s_first_armed=false;atomic_store(&s_first_ready,true);
        }
        if(s_first_armed||s_present_armed)lv_obj_invalidate(lv_screen_active());
        return;
    }
    if(s_first_armed){s_first_armed=false;atomic_store(&s_first_ready,true);}
    if(s_present_armed){atomic_store_explicit(&s_present_completed,s_present_pending,memory_order_release);s_present_armed=false;}
}
static void register_refresh(void){
    if(!s_first_registered){lv_display_add_event_cb(s_disp,first_frame_ready,LV_EVENT_REFR_READY,NULL);s_first_registered=true;}
}
void bsp_lvgl_arm_first_frame(void) {
    if (!s_disp) return;
    atomic_store(&s_first_ready, false);
    s_first_armed = true;
    s_first_failures = 0;
    register_refresh();
    lv_obj_invalidate(lv_screen_active());
}
bool bsp_lvgl_first_frame_ready(void) {
    return atomic_load(&s_first_ready);
}
bool bsp_lvgl_suspend(int timeout_ms) {
    if (!s_disp || s_suspended || timeout_ms <= 0 ||
        !lvgl_port_lock(timeout_ms)) return false;
    if (lvgl_port_stop() != ESP_OK) {
        (void)lvgl_port_resume();
        lvgl_port_unlock();
        return false;
    }
    s_suspended = true;
    return true;
}
void bsp_lvgl_resume(void) {
    if (!s_suspended) return;
    (void)lvgl_port_resume();
    s_suspended = false;
    lv_obj_invalidate(lv_screen_active());
    lvgl_port_unlock();
}
static uint32_t present_ticket(bool full_frame){
    if(!s_disp)return 0;
    if(!++s_present_serial)++s_present_serial;
    s_present_pending=s_present_serial;s_present_armed=true;register_refresh();
    if(full_frame)lv_obj_invalidate(lv_screen_active());
    else {
        /* A refresh must really send pixels before REFR_READY. One harmless
           corner pixel proves liveness without forcing a full-screen redraw;
           actor/obstacle dirty rectangles remain LVGL's ordinary work. */
        const lv_area_t heartbeat={.x1=0,.y1=0,.x2=0,.y2=0};
        lv_obj_invalidate_area(lv_screen_active(),&heartbeat);
    }
    return s_present_serial;
}
uint32_t bsp_lvgl_present_ticket(void){return present_ticket(true);}
bool bsp_lvgl_presented(uint32_t ticket){
    uint32_t done=atomic_load_explicit(&s_present_completed,memory_order_acquire);
    return ticket&&done&&(int32_t)(done-ticket)>=0;
}

uint32_t bsp_lvgl_heartbeat_ticket(void){return present_ticket(false);}
