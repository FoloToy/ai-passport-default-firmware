# 省电实现说明（原房间说明）

v0.9 起首页「多人房间」改为「新手教程」，房间、对讲、拔枪对决和摇摇PK 已从固件移除，主程序不再链接 Wi-Fi 与 ESP-NOW。`hr_core`、`hr_identity` 和 `passport_duel` 协议库连同单测 `test_room`、`test_duel` 仍留在仓库，供以后恢复参考，不编入固件。音频引擎 `passport_audio.c` 仍引用这些头文件里的帧格式。

原房间实现参考本地 `hideseek-radio-ble` v0.7.11，参考 core SHA256：`9b0480634e446c98e0361792776547fe716de7bacbb7fcaa72e7c3ac276503ab`。休眠沿用该固件的 20 分钟策略。

## 深睡

2分钟调暗、5分钟熄屏、20分钟闲置深睡。运行计时、铃声、物理持键、名片蓝牙传输和体感手柄会话阻止深睡；NVS保存完成后才准备关闭外设。

先配置GPIO0低电平唤醒，暂停LVGL并保留锁，暂停音频，关闭面板/电量计。耗时关闭期间继续ADC按键扫描；最后检查松手、停止扫描，并检查输入队列/溢出标志，完整按下再松开的输入也会取消本次休眠。GPIO0仍为低时 `esp_deep_sleep_try_to_start` 会拒绝。失败路径解锁/恢复全部已改变外设，延后再次尝试。GPIO外部10k上拉不改变，禁用IDF自动内部拉阻。

冷启动释放显示GPIO hold；唤醒后按键稳定中立30ms才重新处理，消费唤醒按键。当前实现不在运行番茄钟时深睡，无计时器RTC恢复承诺。

## 核对的SDK依据

[ESP-IDF 5.5.3 Sleep modes](https://docs.espressif.com/projects/esp-idf/en/v5.5.3/esp32c3/api-reference/system/sleep_modes.html)：深睡前关闭无线、选择RTC域GPIO唤醒、进入睡眠可能因新唤醒事件被拒绝。

主机验证覆盖外设适配器的失败路径，不能替代真实DMA尾音、堆余量、实际GPIO电平与电流验收。
