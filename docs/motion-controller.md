# 体感手柄

首页左下选择「体感手柄」，再选「潮汐羽球」。电脑 Chrome 或 Edge 打开试玩包里的 `Tideline-Club.html`，点「配对 P1」，选与手柄屏幕一致的 `Passport-XXXX` 并确认系统配对。网页按蓝牙服务识别手柄，旧固件广播的 `Tideline-XXXX` 同样可以配对。先平放手柄，网页显示「已配对 · 体感就绪」即可开始。双人比赛需要第二只 motion 版手柄，在同一球场配对 P2。iPad 可通过试玩包的 Mac 球场启动器接入。[官方试玩包与玩家指南](https://github.com/FoloToy/tideline-club/tree/1f9717a6e2e683e86a041968e39532b4c34e4bcd/playtest)

挥动设备击球。也可短按上、中、下键打左路、右路和中路。小屏显示球场回传的比分、发球方和接球提示，自己的分数排在前面。等待配对时按下键返回。配对后双击下键返回，球场随断开暂停。普通版进入手柄页可看到机型提示并用下键返回。

## 海湾竞速

选择「体感手柄 → 海湾竞速」。在电脑 Chrome 或 Edge 打开车库，点击「连接手柄」并选择设备屏幕上同名的手柄。屏幕朝向自己，三键在底边、USB-C 在上、挂绳孔在右。压低一侧转向，前压加速，回拉刹车。首次可在车库的「练习与调校」体验各个动作。退出时点网页的「断开手柄」，再按设备下键返回。[游戏与手柄参考实现](https://github.com/FoloToy/tideline-bay-run/tree/d2570cc2c518990e68f2c8703a4e9c5ffdce40ff)

## 官方玩法接入

本次对齐 `codex/shenzhen-next` 的 `1f9717a`，试玩包版本为 `1.3.0-court.1`。设备复用默认固件的传感器和蓝牙任务。名片与手柄使用独立蓝牙身份，退出手柄后释放蓝牙。每个时刻只接受当前玩家认领的输入和同一修订的三行屏幕反馈。比分由球场计算。[网页协议](https://github.com/FoloToy/tideline-club/blob/1f9717a6e2e683e86a041968e39532b4c34e4bcd/source/game/pad.js) · [手柄实现](https://github.com/FoloToy/tideline-club/tree/1f9717a6e2e683e86a041968e39532b4c34e4bcd/firmware-source/main)

支持列表在 `main/passport_pad.c`。设备保留网页认领决定会话模式的约定，羽球发送挥拍和击球按键，赛车发送持续的倾角、三个按键的按住状态与采样有效标志。新车库协商双轴姿态，旧版赛车客户端可使用单轴。按下和松开直接上报，静止时持续刷新。两款游戏都能回写三行小屏信息。[赛车协议](https://github.com/FoloToy/tideline-bay-run/blob/d2570cc2c518990e68f2c8703a4e9c5ffdce40ff/firmware/main/pad_protocol.h)

## 复核

先构建主机测试。用下列命令将官方试玩记录输入本固件的 C 动作识别器，再经官方网页的 PadLink 接收并回写比分。脚本参数分别是对应提交的游戏仓库和本工程编译出的测试程序。

```sh
node tools/check_tideline_playtest.cjs /path/to/tideline-club ./build-host/test_pad
node tools/check_bay_run.cjs /path/to/tideline-bay-run ./build-host/test_pad
```

此项验证覆盖协议和记录回放。真实无线配对和挥拍手感的检查步骤见 [设备验收](device-acceptance.md)。
