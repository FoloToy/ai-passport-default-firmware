#pragma once
#include <stdbool.h>
unsigned p_installer_returned(void); /* 0 never, 4 phone installer, 5 Wi-Fi update */
bool p_update_enter(unsigned theme,const char *version);
bool p_installer_enter(unsigned theme);
