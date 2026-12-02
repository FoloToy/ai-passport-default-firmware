#pragma once
void storage_test_log(const char *tag,const char *format,...);
#define ESP_LOGW(...) storage_test_log(__VA_ARGS__)
