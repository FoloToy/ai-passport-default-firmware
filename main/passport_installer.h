#pragma once
#include <stdbool.h>
unsigned p_installer_returned(void); /* "More" row to land on: 0 never, 2 phone installer, 3 Wi-Fi update */
bool p_update_enter(unsigned theme,const char *version);
bool p_installer_enter(unsigned theme);
