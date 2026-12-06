# 来源

永久安装模式与 bootloader 的开机键加上键入口来自 SHLcy 与 FoloToy 的 AI Passport 小程序玩法安装器，使用 MIT 许可证，原文见 LICENSE。集成提交为 127c56bc97b7ea85bf4bfd2b52ce4e2d80a30566。

本项目接入默认菜单和三种主题，加入手机引导、官网二维码、返回操作、下载前校验及设备身份区保护。两个程序各有自己的内存与网络配置。

[上游源码](https://github.com/FoloToy/ai-passport-miniapp-installer/tree/127c56bc97b7ea85bf4bfd2b52ce4e2d80a30566)

## 手机安装入口

默认菜单先显示一页确认：新玩法会完全覆盖现在的全部功能，想换回来需再用 APP/小程序安装「默认固件」。确认后进入安装器。小程序和 App 共用一屏：标题提示会完全覆盖当前玩法，下面是官网发布的 AI Passport 小程序码，并写明「微信扫码，或打开 App」「在「设备」选尾号 XXXX」。两种方式都在「设备」页连接同一尾号，之后沿用当前配网和玩法安装流程。从菜单进入时按下键返回；从开机键入口进入时不显示返回。[官网小程序码](https://ai-passport.folotoy.cn/assets/guides/wireless-install/mini-program-code.webp)

手机连上后，用户可主动显示本机的 App 安装码。该码为 `https://ai-passport.folotoy.cn/tools/web-flasher/#install=<12位小写十六进制设备编号>`，编号取自协议 4 的 SN。手机安装页的可选「扫一扫安装」核对已经连接的设备，联网后进入玩法选择。不同设备的码不会切换连接。普通安装全程可以手动完成。蓝牙协议不变，小程序和 App 无需改动。[Android #1](https://github.com/FoloToy/ai-passport-android/issues/1) · [iOS #6](https://github.com/FoloToy/ai-passport-ios/issues/6)

App 安装码由 Project Nayuki 的 C 语言 QR Code generator v1.8.0 生成，授权见 `components/installer_qr/LICENSE`。[上游固定版本](https://github.com/nayuki/QR-Code-generator/tree/720f62bddb7226106071d4728c292cb1df519ceb)

## 默认固件自更新

「更多玩法 → 固件更新」使用同一份已保存的网络。首次配网参照小智的设备热点流程，设备显示本次热点密码及手机浏览器入口。联网后通过 HTTPS 检查官网社区项目 2270，根据已发布镜像内的应用名和版本号决定是否提供更新。操作者确认后，使用同一下载地址及官网 SHA-256 校验整包，并核对分区表、应用版本和完整性。仅写入默认应用。设备身份、照片、设置及常驻安装器都保留。安装中断时，常驻安装器可重新配网并重试。[小智配网参考](https://github.com/78/esp-wifi-connect)
