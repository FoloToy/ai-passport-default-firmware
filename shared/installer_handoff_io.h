#pragma once
#include "installer_handoff.h"
bool passport_read_request(passport_boot_request_t *request);
bool passport_write_update(unsigned theme,const char *version);
bool passport_clear_request(void);
bool passport_write_request(uint32_t tag,unsigned theme);
