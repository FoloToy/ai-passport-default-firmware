#pragma once
#include <stdbool.h>
typedef enum { U_JOIN,U_PORTAL,U_BAD_WIFI,U_CHECK,U_CURRENT,U_OFFER,U_WRITE,U_DONE,U_ERROR,U_LAYOUT } update_stage_t;
typedef enum { UA_NONE,UA_RETURN,UA_NETWORK,UA_RECHECK,UA_INSTALL,UA_RESCUE } update_action_t;
typedef struct {
    update_stage_t stage;
    unsigned percent;
    bool can_exit;
    char installed[32],candidate[32],ssid[20],password[9];
} update_screen_t;
unsigned update_actions(const update_screen_t *screen,update_action_t actions[3]);
