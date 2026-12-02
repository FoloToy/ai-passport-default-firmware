# v0.4 小程序兼容性独立端到端验证

2026-11-08，**主机验证通过**。没有真微信、BLE射频、ESP芯片或设备刷写。
实际运行了原小程序发送/编码代码和本工程生产协议、接收状态机、原子图库存储、
PNG解码器及JPEG包装代码；不是只把手写常量交给一个假的接收器。

## 发送端来源

固定参考仓库：<https://github.com/FoloToy/folo-ai-passport-miniprogram>

本机已检出并保持未改动的commit：
`a40f8ec4e4a12ffc08eccaf75c9f5a1c2d4d1f0a`。
这里只固定这份实际客户端参考，不把它描述成未经核实的远端最新版。

| 原始文件 | SHA256 |
| --- | --- |
| `utils/traeCardBle.js` | `77ed1c50aacf314ae4197adae3eccfb8dab053eee8f1f0929e1823061e71c294` |
| `utils/avatarPng.js` | `f076b0f42e076f17d79d5cf7bd4e328fb8680c62145e8560be4041e651387171` |
| `utils/deviceCharacters.js` | `55476aa6495617a349f85a0b9ccffd47626110d740af3a031f1a8d0a96dc11d5` |
| `pages/studio/studio.js`（只读核对实际调用流程） | `28a50a54dfd4147314267a7633e315a91125431eec2ed06cb51b0fa087687eeb` |

前三个文件以逐字节相同的测试参考副本放在
`host_test/mini_program_compat/client/`，每次运行核对SHA。
实际调用 `connectDevice`、`sendConfig`、`sendAvatar`、`sendTraeAvatar`、
`sendFullscreenImage`；客户端原有的UTF-8编码、MTU分包、notify解析、
ACK等待/DONE完成与错误Promise路径均运行。

`encodeAvatarPng` 每次直接对确定的RGBA测试像素运行，并与已记录的RGB PNG逐字节核对。
第一张客户端输出为 **45,152字节**，SHA256：
`3d6467594c1113824a3387c7b6396f11bc86ed9dbcf299d132901894793c72bd`。
它是原函数的输出，不是另一个PNG库生成后假称兼容。
RGBA输入含半透明点，走原客户端默认白底合成RGB路径；所有解码后的29,952字节
RGB565逐字节与独立计算的预期像素相等。第二张不同头像也经过同样验证。

## 生产接收端与替代边界

真正编译运行本工程的：

- `passport_card_protocol.c`：真实分帧、JSON字段和JPEG格式探测。
- `passport_card_receiver.c`：真实会话、流开始/数据/结束、通知与呈现确认。
- `passport_card_store.c`：真实双bank、CRC、commit、旧图lease和故障回退。
- `passport_card_images.c`：真实PNG解码与JPEG块解码包装。
- `passport_card_avatars.c`：真实八张内置I8资源，尺寸96×156，八个CRC均不同。

具体已测源码SHA记录在 `host_test/mini_program_compat/VERIFIED.json`；
每次运行的 `results/report.json` 也记录本次源码SHA。
独立运行脚本检查构建前后生产源未变化，避免边改代码边把旧二进制记为新版本。

主机桥只替代wx传输、Flash和显示边界。RAM Flash严格禁止0→1写，擦除/写入
不接触真实硬件；profile保存为RAM回调，不声称验证真实NVS。
JPEG包装使用真实 `esp_new_jpeg1.0.2` API头，底层host适配器用实际libjpeg-turbo
解码并按JPEG MCU高吐8/16行RGB565条带；它没有运行ESP预编译JPEG二进制。
JPEG源fixture为Pillow生成的240×320基线纯色图，未模拟成真实微信canvas编码。
主机 `PRESENT` 明确代替UI呈现回调，只验证DONE时机，不证明真实面板显示。

## 已通过的实际往返场景

| 场景 | 实际验证结果 |
| --- | --- |
| 标准 nickname/title/intro | 原客户端UTF-8分包，生产端存入三个正确中文字段，客户端收到DONE |
| 标准自选PNG头像 | 原`encodeAvatarPng`输出经原`sendAvatar`下发，生产PNG解码逐像素正确 |
| TRAE name＋八图库选择 | 原`sendConfig({name})`与`sendTraeAvatar`，八张实际资源均可取得且不同 |
| TRAE全屏JPEG省略模式配置 | 原`legacyTrae:true`路径直接发图片；生产端按实际PNG/JPEG头识别，不被旧avatar模式误导 |
| JPEG单图替换 | 红图→蓝图实际解码提交；只有当前一张照片，旧lease在释放前保持原像素 |
| JPEG ACK/DONE | 只有ACK时原客户端Promise仍未完成；显式生产`card_rx_presented`后才收到DONE |
| 已有JPEG后再换标准PNG | 严格NOR下成功，JPEG像素CRC保留，新的PNG头像逐像素正确 |
| 恢复JPEG时写失败 | 真实commit写回调失败，客户端收到`0x16 CARD_STORAGE`；旧active照片/头像不变 |
| 恢复JPEG时半写断电 | 写入半块后直接跳出调用栈，不走receiver cleanup；重新初始化store后仍保旧active |
| 解码期间断连再连接 | 分别对头像/照片延后真实解码回调；换session后旧结果不commit，不向新连接发DONE |
| 已提交后断连 | 新代照片保留 |
| 照片Flash不可用 | 真实图片BEGIN返回存储错误，标准资料仍可正确更新 |
| ATT断包＋重启 | 第11次写入前注入断连，原客户端拒绝传输；重启后旧完整蓝图及头像代次/CRC不变 |

最新独立运行共 **3,407次真实客户端ATT写入**，执行生产PNG解码 **5次**、
生产JPEG包装解码 **4次**；包括应丢弃的旧session结果和故障场景。
测试分别使用23与247的模拟MTU，实际分包由客户端决定。
八图库检查还实际加载资源，不止核对配置字符串。

## 重跑与范围

```sh
python3 host_test/mini_program_compat/run.py
```

独立CMake/CTest **1/1通过**，严格C11警告即错误并启用UBSan。
CMake子目录可由主host工程直接挂载；具体依赖和输出见同目录README。
输出的 `report.json` 包含逐条通知、源码/fixture SHA及明确的主机替代声明；
`actual-client-att.json` 记录所有实际写入字节。

这证明固定版本客户端与当前生产协议/存储/图片包装在上述主机路径的兼容性，
不证明微信系统权限、真实GATT调度、ESP JPEG库结果、设备RAM峰值、射频稳定性、
真实NVS断电行为或屏幕面板验收。没有上传、发布或修改小程序。
