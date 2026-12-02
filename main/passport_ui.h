#pragma once
#include "passport_model.h"
#include <stdbool.h>
void p_ui_init(void);
void p_ui_render(const p_model_t *model, int battery, uint64_t now, bool force);
bool p_ui_audit(void);
bool p_ui_content_glyphs(void);

uint32_t p_ui_photo_generation(void);
bool p_ui_profile_glyphs(const char *value);
