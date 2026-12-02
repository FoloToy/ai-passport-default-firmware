#pragma once
void present_test_log(const char *tag,const char *fmt,...);
#define ESP_LOGE(...) present_test_log(__VA_ARGS__)
#define ESP_LOGI(...) present_test_log(__VA_ARGS__)
#define ESP_LOGW(...) present_test_log(__VA_ARGS__)
