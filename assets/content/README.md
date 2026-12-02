# 当前离线内容

生产固件只包含384条原创答案，最长8个Unicode字符；生成器上限8。
答案文件为 `answers.json`，按项目MIT许可证交付。未复制参考固件的24条文本或
已出版《答案之书》；参考行为、来源与原创说明见 `ANSWER_BOOK_REFERENCE.md`。

本次按产品要求，以名片与相册替换背单词，已经从生产源中移除CET4词表、释义、
频率排序与词典索引。旧版交付包没有删除。当前内容清单保留 `word_count: 0` 和
`catalog_id: 0x00000000` 仅供交付信息与旧存档迁移，不在C里保留空词库或旧词库符号。

重新生成：

```sh
python3 tools/build_content.py
python3 -m unittest discover -s tools/tests -p test_content.py -v
```

生成只读取本地答案，无网络、下载、词典缓存或额外TTS依赖。

当前v0.5只允许真实声音达标后取答：逐帧去DC，约−42dBFS累计300ms，另需约−32dBFS峰值。没有默念取答或无声hold-only入口。答案使用独立原生32px文楷4bpp子集，较长短句均衡分行。
