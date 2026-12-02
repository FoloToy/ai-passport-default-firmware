#pragma once
void imu_test_log(const char *,const char *,...);
#define ESP_LOGW(...) imu_test_log(__VA_ARGS__)
#define ESP_LOGE(...) imu_test_log(__VA_ARGS__)
#define ESP_LOGI(...) imu_test_log(__VA_ARGS__)
