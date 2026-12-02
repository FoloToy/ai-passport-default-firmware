#pragma once
/* Keep arguments type checked/used, without flooding expected failure tests. */
void audio_test_log(const char *tag, const char *format, ...);
#define ESP_LOGE(...) audio_test_log(__VA_ARGS__)
#define ESP_LOGI(...) audio_test_log(__VA_ARGS__)
