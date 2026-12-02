# 两个扫码入口

「名片相册 → 修改名片」和空的「电子相册」均只在本机屏幕生成这台通行证的绑定二维码。使用 AIdol 活动固件 `cea3aff5f4bd26f9cbd107903e0e9f896ba6c280` 的 `components/core/services/src/binding_url.c` / `main/event_ui.c` 约定：设备官网下载页路径为 `/ai-passport/`，参数为 `s` 与 `k`。工厂资料只读，键值按 UTF-8 字节分别做 URL 转义；不从缩短的 BLE 报文拼装二维码，不记录真实链接、截图或密钥。

无有效出厂资料时，显示官网「打开微信小程序」所用的正式[AI Passport 微信小程序码](https://ai-passport.folotoy.cn/assets/guides/wireless-install/mini-program-code.webp)。原图 1280×1280，SHA-256 为 `dd0a178ce856c86c20286f86a4a158c7e200b20f25b87c6346cf3d117abafb94`。保留来源文件，用 `tools/build_minicode.py` 等比缩到 192×192，四位调色板，保留全部定位图案和白边。该图为微信专用码；公开预览只用这个正式通用码。普通二维码解码测试只用合成设备资料。

「更多玩法 → 玩法视频」则是公共网站教程入口，扫描不会携带设备身份。网页的视频专区另外规划，没有把视频或开发版页面随此次固件上线。
