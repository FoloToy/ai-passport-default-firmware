# 答案提问麦克风统计验证

本次只新增提问期间的本地音量统计；没有设备操作。
真实 ES8311 的声音质量、背景噪声门槛与按钮手感仍需真机验收。

## 接口与采样

`passport_audio.h` 提供：

```c
bool p_audio_mic_start(uint32_t generation);
void p_audio_mic_stop(uint32_t generation);
bool p_audio_mic_snapshot(uint32_t generation, p_audio_mic_t *out);
```

统计包括 generation、available、active、voiced_ms、level、measured_ms。
后两项时间均来自真正成功接受的 PCM 样本：16kHz、单声道16bit，每次320样本，
每块20ms。measured_ms 为成功采样累计时间，不是按住按键的墙钟时间。
level 为逐帧减去平均值后的整数RMS，范围0..32767；peak_level保留本次提问的最大值。能量阈值为平均平方值大于67749，
约等于−42dBFS；这是数字幅度门槛，不是声压值或语义识别。
静音或只有恒定直流偏置时仍可available=true，但不会累计voiced_ms。runtime还要求peak_level约823（−32dBFS）才认可累计时长，避免低底噪取答。

没有新codec任务。现有唯一worker负责格式、音量、读取、写入、关闭与失败重试。
提问期间扬声器音量为0；方向/generation改变关闭并重开流，以清除旧DMA。
提问PCM不做ADPCM、不入对讲队列、不保存或传输；统计后清零工作缓冲。
语音提问达到2秒按住与300ms有效声音的判断仍由独立答案引擎完成。
静默抽取和hold-only入口已移除，不能绕过真实声音检测。

## 生命周期

generation必须非0；拒绝相同/过期请求，比较支持uint32环绕。
过期stop不能结束新提问，过期read不能写入新提问统计。
start只发布请求，available/active在第一块真实成功采样后才为true。
因此主循环不应把刚start后的active=false误认为提问已结束。
主循环应在处理松开前snapshot，把最后统计交给模型，再stop。
正常stop保留该generation的最终统计；新的generation重新从0开始。

提问可替换开机音乐；开机音乐不能反抢提问。闹钟/声音测试、对讲TX/RX和暂停
优先，抢占立即使当前提问 unavailable。被抢占的提问不会自动恢复。
提问最长30秒；失败或耗时≥80ms的read不计为有效样本并终止该generation。
配置/读取失败后，新generation可重试；首次真实成功采样也清除瞬态音频错误。
关闭失败时仍由原worker保留所有权并重试，绝不会让第二个调用者接管codec。

## 主机测试

扩展现有 `host_test/audio_owner_tests.c`，使用带线程、延时、失效注入和硬件调用
互斥断言的真实worker测试。新增场景先在空接口上失败，再实现通过。
另外先复现“新提问已采样但错误状态未恢复”的失败，再补充恢复通知通过。

新增六组：

- RMS/实际累计、扬声器静音、不入TX队列、正常stop后统计冻结、过期start/stop。
- 260幅度不达标、261达标；新generation清零；pause使其unavailable。
- 慢read、read错误、无自动恢复录制、新提问恢复并清除错误。
- 闹钟和对讲抢占，不在声音结束后偷偷恢复提问。
- 30秒生命周期与空snapshot参数。
- 提问替换启动音，启动音不能反抢提问，停止后不恢复老启动音乐。

严格C11 `-Wall -Wextra -Werror -fsanitize=undefined` 构建通过。
现有启动音、铃声、对讲、关闭所有权等32组回归与新增6组共38组检查通过。
它们证明worker逻辑与注入边界，不等于真实麦克风音质验收。

恢复原作回归补充：先复现恒定0x1212 PCM会积累voice的失败，改为去DC后恒定信号level/voiced_ms均为0；AC260/261边界及peak门槛另有测试。未改总音量与其它音频用途。
