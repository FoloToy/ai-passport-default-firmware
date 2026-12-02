# 小程序真实客户端到生产接收器的主机兼容验证

公开源码可直接构建固件并运行设备端协议测试。单独的微信客户端联调需要 `client/SOURCE.json` 所列固定版本的三个 JS 文件。有上游项目访问权限的开发者可以把这些文件复制到 `client/` 后再配置 CMake，联调会自动加入测试。

本目录运行固定版本小程序的原始 `traeCardBle.js`、`avatarPng.js`、
`deviceCharacters.js`，不改它们的编码、分包、发送、等待或通知处理函数。
固定仓库/commit/逐文件SHA见 `client/SOURCE.json`。

链路：真实JS函数 → 透明wx传输mock → stdin/stdout ATT桥 →
生产 `passport_card_protocol.c` / `passport_card_receiver.c` /
`passport_card_store.c` / `passport_card_images.c` 与八头像资源。
ACK/DONE来自生产接收状态机，进入真实客户端注册的notify回调，驱动其Promise。

替代边界清楚限定为：

- wx的发现/连接/GATT传输回调：主机mock，没有真实微信或BLE射频。
- NOR Flash：RAM数组，严格检查边界和禁止0→1，真实bank/store算法未替换。
- 资料保存：RAM回调，没有冒充NVS持久化测试。
- 图片呈现：显式主机 `PRESENT` 调用，仅验证JPEG要等UI确认后才DONE的契约，
  不声称屏幕面板已显示。
- PNG：直接运行生产纯C解码器。每次测试先重新执行真实客户端
  `encodeAvatarPng` 并逐字节核对fixture，再逐像素核对解码后RGB565。
- JPEG：直接运行生产JPEG包装代码与真实esp_new_jpeg头；底层熵/IDCT用
  host libjpeg-turbo适配，按实际JPEG MCU高吐8/16行条带，不能等同于运行ESP预编译库。
- JPEG输入用可重分发的纯色Pillow基线fixture，未运行微信原生canvas JPEG编码器。

单独运行：

```sh
python3 host_test/mini_program_compat/run.py
```

需要Node、CMake、C编译器、host libjpeg-turbo、IDF cJSON源以及固件声明的
esp_new_jpeg真实头文件。脚本自动发现当前本机依赖，不下载/上传任何小程序内容。
也可独立配置本目录的CMake；依赖路径可用 `COMPAT_CJSON_INCLUDE`、
`COMPAT_CJSON_SOURCE`、`COMPAT_ESP_JPEG_INCLUDE` 覆盖。
主host CMake只需 `add_subdirectory(mini_program_compat)`，注册CTest
`mini_program_compat`，目标 `mini_program_receiver`。

产物在传入build目录的 `results/report.json` 与 `actual-client-att.json`。
`VERIFIED.json` 是一次已通过的独立检查快照，后续运行报告包含最新生产源码SHA。
`fixtures/actual-client-config-att.json` 是真实客户端产生的配置ATT参考字节，
测试不靠回放构造常量来冒充运行真实客户端。

覆盖标准资料、真实客户端RGB PNG头像、TRAE name与全部八张内置头像、TRAE省略模式
配置的JPEG、全屏单图替换、旧图lease、JPEG后再换PNG、恢复JPEG的写失败/半写断电、
解码期间断连换session后丢弃旧结果、照片Flash不可用时资料仍能更新、断包重启保旧。
详细证据见项目 `docs/evidence/mini-program-v0.4.md`。
