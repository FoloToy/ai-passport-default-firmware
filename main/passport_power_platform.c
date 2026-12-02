/* JD AIdol v0.7.11 low-power ordering; no mascot or profile writes. */
#include "passport_power.h"
#include "bsp_button.h"
#include "bsp_display.h"
#include "bsp_battery.h"
#include "esp_sleep.h"
#include "esp_log.h"
typedef struct {p_power_stop_fn stop;p_power_resume_fn resume;p_power_stop_fn idle;void *user;} power_context_t;
static bool wake(void *c){(void)c;return esp_deep_sleep_enable_gpio_wakeup(1ULL,ESP_GPIO_WAKEUP_GPIO_LOW)==ESP_OK;}
static bool keys(void *c){(void)c;return bsp_button_prepare_sleep();}
static bool display(void *c){(void)c;return bsp_lvgl_suspend(100);}
static bool stop(void *c){power_context_t *p=c;return p->stop(p->user);}
static bool panel(void *c){(void)c;return bsp_display_sleep()==ESP_OK;}
static bool gauge(void *c){(void)c;return bsp_battery_sleep()==ESP_OK;}
static bool idle(void *c){power_context_t *p=c;return p->idle(p->user);}
static void hold(void *c){(void)c;bsp_display_sleep_hold();}
static void enter(void *c){(void)c;ESP_LOGI("power","20min idle: deep sleep; GPIO0 low wake");(void)esp_deep_sleep_try_to_start();}
static void unhold(void *c){(void)c;bsp_display_sleep_unhold();}
static void panel_wake(void *c){(void)c;if(bsp_display_wake()!=ESP_OK)ESP_LOGW("power","Panel restore failed");}
static void gauge_wake(void *c){(void)c;(void)bsp_battery_wake();}
static void resume(void *c){power_context_t *p=c;p->resume(p->user);}
static void display_resume(void *c){(void)c;bsp_lvgl_resume();}
static void keys_resume(void *c){(void)c;bsp_button_cancel_sleep();}
static void wake_cancel(void *c){(void)c;(void)esp_sleep_disable_wakeup_source(ESP_SLEEP_WAKEUP_GPIO);}
void p_power_sleep(p_power_stop_fn halt,p_power_resume_fn recover,p_power_stop_fn is_idle,void *user){
    if(!halt||!recover||!is_idle)return;
    power_context_t c={halt,recover,is_idle,user};
    const p_sleep_ops_t ops={wake,keys,display,stop,panel,gauge,idle,hold,enter,unhold,panel_wake,gauge_wake,resume,display_resume,keys_resume,wake_cancel};
    p_power_attempt(&ops,&c);
    ESP_LOGW("power","Sleep cancelled; resumed safely");
}
