# 原生思源黑体字库

字体来源为 Source Han Sans SC Medium v2.005（思源黑体，与 Android 默认 Noto Sans CJK 同源）；保留原始 OTF 与 `SourceHanSansSC-v2.005-OFL.txt`。
衍生字体名称 Passport Sans，继续遵守 OFL 1.1，不使用原字体保留名称冒充原版。

当前生产规划：

- `p_font_20`：真实UI、业务文字与384条答案，原生20px/4bpp。
- `p_font_24`：真实标题与固定内容，原生24px/4bpp。
- `p_font_answers_32`：仅384条原创短答案的525个实际字形，原生32px/4bpp；探测二进制165136字节。
- `p_font_card_20`：同一文楷原生20px/2bpp动态补充字库，覆盖完整GB2312中主字库未含的字。
- `p_font_16`：仅真实UI辅助页脚/徽标的小子集，4bpp，不再带词典释义。
- 40px只用于书本问号，64px用于计时数字。14px已退出生产，旧发版不改动。

v0.6.1 将24px字库限定为真实标题和固定文本；答案继续使用32px，
20px主字库通过 `body20-compat.txt` 保持此前4bpp字符覆盖，动态名片补充字库不缩减。
字号、抗锯齿位深与名片可显示字符均不因空间优化降低。

20px主字体通过LVGL `.fallback` 指向动态补充字库。GB2312共7445字符，含6763汉字，
支持常用姓名与签名，而不是只为几个默认姓名编字库。主字库已有的字符仍使用4bpp。
2bpp补充库保留更大的应用/相册预算；单独转换探测完整GB2312时，4bpp为1159104字节，
2bpp为638100字节。最终链接体积仍以实际IDF构建为准。

未覆盖的罕见字符不缩小字体，不丢弃原始名片数据；UI可显示原生20px可读占位符 `□`。
本版不声称覆盖全Unicode或全部罕见姓名。全BMP汉字20px/4bpp探测约4597532字节，
不适合作为当前3MiB应用内字库，因此没有加入。

重生成（需要项目venv的fontTools与已锁定的lv_font_conv）：

```sh
.venv/bin/python tools/generate_fonts.py
python3 tools/generate_fonts.py --plan-only
python3 -m unittest discover -s tools/tests -p test_fonts.py -v
```

脚本自动扫描main里的实际C/H字符串和384答案，纳入新名片/资料默认值；
每次对源字体cmap核对，实际需要的字形缺失时失败。
`coverage.json` 记录逐字体码点、bpp、原生字号、源文件哈希和生成字体哈希。
界面修改完成后应再次运行，布局与业务文本字号由UI验收验证。

已用真正的LVGL字体查询接口逐一检查7445个GB2312码点，经主字体/补充字体均可找到；
生成C在严格警告下编译通过。测试不是只检查固定示例姓名。

小程序实际允许字符还含常见人名扩展字；取自 deviceCharacters.js（SHA-256 55476aa6495617a349f85a0b9ccffd47626110d740af3a031f1a8d0a96dc11d5）。mini-program-accepted.txt 固定 6997 个可输入字符，与 GB2312 合并后生成 20px 后备字库。
