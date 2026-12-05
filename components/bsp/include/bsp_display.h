// components/bsp/include/bsp_display.h
// ST7789P3 240x320 显示:SPI 面板初始化 + 厂商专属寄存器 + LEDC 背光调光。
#pragma once

#include "esp_err.h"
#include "esp_lcd_types.h"
#include <stdbool.h>
#include <stdint.h>

// 初始化 SPI 总线、面板、厂商寄存器、背光 LEDC。成功后屏幕已上电但内容未定。
esp_err_t bsp_display_init(void);

// 取底层面板句柄。想直接 esp_lcd_panel_draw_bitmap 画,或接 LVGL 以外的 GUI 时用。
// 未初始化返回 NULL。
esp_lcd_panel_handle_t bsp_display_panel(void);

// 取底层 panel io 句柄(LVGL 接入需要)。未初始化返回 NULL。
esp_lcd_panel_io_handle_t bsp_display_io(void);

// 背光亮度 0..100(%)。LEDC PWM,0=全灭。
void bsp_display_backlight(uint8_t percent);

// ---------------------------------------------------------------------------
// 跨重启热交接(主程序 <-> 安装器)。面板有独立供电,重启时保留显存与点亮状态;
// 黑屏来自背光随 LEDC 复位熄灭,以及新程序初始化时的 SWRESET。
// handoff: 在 esp_restart() 前调用,且画面已完整送出、不会再有新的 SPI 刷屏。
//   排空 SPI 后把背光固定为常亮,并锁住背光/CS/SCLK/MOSI/DC 引脚电平(复位不清除)。
// adopt: 在 bsp_display_init() 前调用。仅当背光引脚确实处于锁定状态时生效:
//   释放总线引脚(CS 先置高),背光保持锁定,init 跳过 SWRESET,沿用面板上的旧画面。
//   之后第一次 bsp_display_backlight(>0) 设好占空比后才释放背光锁。
// 交接期间背光为 100%,直到新程序画完第一帧。
// ---------------------------------------------------------------------------
void bsp_display_handoff(void);
bool bsp_display_adopt(void);

// ---------------------------------------------------------------------------
// LVGL 接入(可选层)。必须先 bsp_display_init() 成功后再调。
// 不想用 LVGL 的开发者可忽略本段,直接用 bsp_display_panel() 自己画。
// ---------------------------------------------------------------------------
// 前向声明:LVGL 里 lv_display_t 是 `typedef struct _lv_display_t lv_display_t;`,
// 故此处用 struct 形式即可,避免本头文件强行 include lvgl.h。
struct _lv_display_t;

// 启动 LVGL 与其渲染任务,返回 lv_display_t*。失败返回 NULL。
struct _lv_display_t *bsp_lvgl_init(void);

// LVGL 非线程安全:在【非 LVGL 任务】里操作任何 lv_* 对象前后必须加解锁。
bool bsp_lvgl_lock(int timeout_ms);
void bsp_lvgl_unlock(void);

void bsp_lvgl_arm_first_frame(void);
bool bsp_lvgl_first_frame_ready(void);
/* Request under LVGL lock AFTER binding/updating objects. Independent of the
 * boot/backlight first-frame flag. Ticket0 is invalid. Completion requires a
 * subsequent REFR_READY and successful final SPI-DMA barrier; never infer it
 * from an old boot flag or from storage/decode completion. */
uint32_t bsp_lvgl_present_ticket(void);
/* Under LVGL lock: heartbeat dirties one pixel, preserving normal dirty areas. */
uint32_t bsp_lvgl_heartbeat_ticket(void);
bool bsp_lvgl_presented(uint32_t ticket);
bool bsp_lvgl_suspend(int timeout_ms);
void bsp_lvgl_resume(void);
esp_err_t bsp_display_sleep(void);
esp_err_t bsp_display_wake(void);
void bsp_display_sleep_hold(void);
void bsp_display_sleep_unhold(void);
