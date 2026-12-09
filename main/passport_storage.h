#pragma once
#include "passport_model.h"
bool p_storage_load(p_model_t *model,uint64_t now);
bool p_storage_save(p_model_t *model,uint64_t now);
bool p_storage_save_maze(p_model_t *model);
