# 对决口令

三、二、一、拔枪四段普通话由本地 Qwen3-TTS-12Hz-1.7B-CustomVoice 的 Vivian 音色生成。对应源文件为 three.wav、two.wav、one.wav、go.wav，均为单声道 16 kHz PCM。countdown-preview.wav 按游戏的间隔排列四段，供试听。

运行 tools/build_duel_audio.py 将四个短片段编码为固件使用的 IMA 音频。固件离线播放，不需要语音模型。
