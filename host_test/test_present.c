#include "bsp_display.h"
#include "esp_lvgl_port.h"
#include <assert.h>
#include <stdio.h>
static lv_display_t display;static void(*refresh)(lv_event_t*);static bool barrier_fails;static unsigned invalidations,minimal_invalidations;
void present_test_log(const char*t,const char*f,...){(void)t;(void)f;}
esp_lcd_panel_handle_t bsp_display_panel(void){return &display;}
esp_lcd_panel_io_handle_t bsp_display_io(void){return &display;}
esp_err_t lvgl_port_init(const lvgl_port_cfg_t*c){(void)c;return ESP_OK;}
lv_display_t*lvgl_port_add_disp(const lvgl_port_display_cfg_t*c){assert(c->buffer_size==4800&&!c->double_buffer);return &display;}
bool lvgl_port_lock(int t){(void)t;return true;}
void lvgl_port_unlock(void){}
esp_err_t lvgl_port_stop(void){return ESP_OK;}
esp_err_t lvgl_port_resume(void){return ESP_OK;}
void lv_display_add_event_cb(lv_display_t*d,void(*cb)(lv_event_t*),int e,void*u){(void)u;assert(d==&display&&e==LV_EVENT_REFR_READY);refresh=cb;}
void*lv_screen_active(void){return &display;}
void lv_obj_invalidate(void*p){assert(p==&display);invalidations++;}
void lv_obj_invalidate_area(void*p,const lv_area_t*a){assert(p==&display&&a->x1==0&&a->y1==0&&a->x2==0&&a->y2==0);minimal_invalidations++;}
esp_err_t esp_lcd_panel_disp_on_off(esp_lcd_panel_handle_t p,bool on){assert(p==&display&&on);return barrier_fails?ESP_FAIL:ESP_OK;}
int main(void){
 assert(bsp_lvgl_init());uint32_t a=bsp_lvgl_present_ticket();assert(a&&!bsp_lvgl_presented(a)&&!bsp_lvgl_presented(0));
 assert(refresh);barrier_fails=true;unsigned before=invalidations;refresh(NULL);assert(!bsp_lvgl_presented(a)&&invalidations>before);
 barrier_fails=false;refresh(NULL);assert(bsp_lvgl_presented(a));
 bsp_lvgl_arm_first_frame();refresh(NULL);assert(bsp_lvgl_first_frame_ready());
 uint32_t b=bsp_lvgl_present_ticket();assert(b!=a&&bsp_lvgl_first_frame_ready()&&!bsp_lvgl_presented(b));
 uint32_t c=bsp_lvgl_present_ticket();refresh(NULL);assert(bsp_lvgl_presented(b)&&bsp_lvgl_presented(c));
 bsp_lvgl_arm_first_frame();uint32_t d=bsp_lvgl_present_ticket();barrier_fails=true;
 for(unsigned i=0;i<4;i++)refresh(NULL);assert(bsp_lvgl_first_frame_ready()&&!bsp_lvgl_presented(d));
 barrier_fails=false;refresh(NULL);assert(bsp_lvgl_presented(d));
 unsigned full_before=invalidations;uint32_t heartbeat=bsp_lvgl_heartbeat_ticket();
 assert(heartbeat&&!bsp_lvgl_presented(heartbeat)&&invalidations==full_before&&minimal_invalidations==1);
 barrier_fails=true;refresh(NULL);assert(!bsp_lvgl_presented(heartbeat));
 barrier_fails=false;refresh(NULL);assert(bsp_lvgl_presented(heartbeat));
 puts("present: real LVGL adapter fresh tickets, boot independence and failed-DMA barrier passed");return 0;
}
