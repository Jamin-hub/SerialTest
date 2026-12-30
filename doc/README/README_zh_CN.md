# SerialTest（Jamin-hub 分支）

[![Windows CI(MinGW-w64)](https://github.com/Jamin-hub/SerialTest/actions/workflows/build-windows-mingw.yml/badge.svg)](https://github.com/Jamin-hub/SerialTest/actions/workflows/build-windows-mingw.yml)  [![Windows CI(MSVC)](https://github.com/Jamin-hub/SerialTest/actions/workflows/build-windows-msvc.yml/badge.svg)](https://github.com/Jamin-hub/SerialTest/actions/workflows/build-windows-msvc.yml)  
仅支持 Windows 的多功能调试工具：串口、蓝牙 SPP/BLE、TCP/UDP、PEAK PCAN（CAN / CAN FD）。  
项目地址：https://github.com/Jamin-hub/SerialTest    
原项目: https://github.com/wh201906/SerialTest     
当前版本：0.3.5.3  

[English](../../README.md)  

## 本仓库修改内容
+ 仅保留 Windows 平台，移除 Android、macOS、Linux 相关代码与打包配置。
+ 全新 Miuix 风格界面：半透明磨砂卡片、胶囊按钮/Tab、圆角下拉弹窗，完整支持浅色与深色主题。
+ 主题色自定义：可自由选色，也可从当前桌面壁纸自动提取主色。
+ 完整支持 PEAK PCAN-Basic（经典 CAN 与 CAN FD），提供 PCAN-View 风格的位时序配置界面。
+ 帧协议解析引擎（二进制帧 / CAN / 文本行 / Modbus），可与控制块联动。
+ 收发数据合并显示：发送数据使用主题色与 `→` 箭头，接收数据使用默认颜色与 `←` 箭头。
+ 界面语言统一为简体中文 / English，Qt 标准对话框同步中文化。
+ 打开 PCAN 设备后自动切换到数据页，提供 PCAN-View 风格的 CAN 收发帧表格。
+ 协议解析结果实时联动绘图，新增 JustFloat（VOFA+）流式解析、协议字段编辑器（含数据类型选项）与新建模板。
+ 绘图数据来源支持多选协议字段并自动同步曲线名称；协议页打开时自动重新解析已收到的数据。
+ 协议页实时显示解析状态（已接收字节/已解析帧数）、新增“重新解析”按钮，并在无规则匹配时给出提示与数据预览。
+ 默认协议新增 CSV 文本行解析（`CsvLine`）：串口发送 `11.1,12.0,13.0\n` 会解析为 `ch0`、`ch1`、`ch2`，更多列依次为 `ch3`、`ch4`……。
+ 字段设置的可选参数改为下拉框/数值框并校验字段名，名称、单位、键名直接输入；协议页新增“试解析”，可输入一帧文本或 HEX 数据验证解析。
+ 字段设置新增固定帧段（帧头、帧尾、长度字段、校验位），支持 13 种常用校验算法与“从字节/到字节”的计算范围、校验位置与字节序；二进制帧字段偏移从整帧第 0 字节算起。
+ 主题色恢复为原来的 Miuix 蓝色，并按 Material 色彩逻辑派生角色色（按对比度选 on 色、色调容器、状态层、表面着色）。
+ 移除绘图页“高级”开关及分隔符/样式行；下拉框从当前位置直接展开。
+ CAN 发送表格支持右键添加数据帧。
+ Material 3 Expressive 配色：从壁纸提取 5 种协调色并生成主色/辅助色/强调色/中性色色调角色，Tab、表头、分组标题、滑块/进度条渐变、表面渐变与绘图曲线使用整套配色；设置页显示 5 色预览。
+ 解析结果可按「规则」筛选（全部规则或指定协议）；字段值直接在表格单元格内输入。
+ 流畅性优化：主题/配色重建缓存并延迟执行、HEX 与时间戳切换批量重建日志、PCAN 开关设备改为后台执行；关闭「实时」后数据先缓冲，点「更新」再显示，不会停止接收。
+ CAN 发送帧支持双击编辑 CAN-ID / 数据 / 注释，以及右键编辑数据帧、发送此帧、删除数据帧。
+ 16 进制和时间戳开关只对之后收到的数据生效；日志中时间戳、箭头、数据分别着色（数据默认色，收发箭头分别用主色/强调色，时间戳用低饱和方向色）。
+ 控制块绑定协议字段支持多选（勾选多个字段），接收任一匹配字段更新控件，发送时同时写入所有所选字段；多选弹窗采用与普通下拉一致的圆角卡片与胶囊高亮样式。
+ CAN 发送帧「周期」「触发」可编辑：填毫秒周期即自动周期发送，触发可切换手动/周期（0 ms 为手动）；状态栏不再显示 PCAN 通道、发送 ID、经典 CAN 等说明。
+ 修复触发列下拉编辑框与单元格文字重叠的问题；右下角状态栏显示当前 PCAN 模式与波特率（如“经典 CAN · 500 kbit/s”、“CAN FD · 500 kbit/s / 2 Mbit/s”），不再显示通道/Tx ID。
+ CAN Trace 界面：数据页新增“收发帧 / Trace”标签页，Trace 按时间顺序显示全部收发 CAN 帧（时间、→ 发送 / ← 接收、CAN-ID、类型、长度、数据）；标签页右上角新增「清除 CAN 日志」按钮，可清空接收日志与 Trace 历史，同时保留已配置的发送帧。
+ CAN 协议解析：默认配置新增 `CanTelemetry` CAN 规则（ID 0x123，4 个 uint16 小端字段）；字段设置新增“CAN 匹配”区（CAN ID / 掩码 / 帧类型）；协议页会统计收到的 CAN 帧，未匹配时提示并显示最近一帧原始数据，规则变更时会重放已缓存的 CAN 帧。
+ 已加载的协议配置会跨重启保留，协议页规则下拉（解析结果筛选与编码/发送）直接显示当前加载的协议，不再回退到示例配置。
+ 移除文件收发功能（文件页签、异步 CRC 与文件收发相关代码）。
+ 默认字体：界面使用微软雅黑，日志/数据区使用 Consolas（可在设置页修改）；加高胶囊 Tab 避免任意字号下文字被裁切；所有下拉弹窗（包括可编辑的编码选择框）统一为圆角卡片样式、完整显示列表项并自动适配屏幕边缘。
+ 更换新 Logo，项目链接统一为 https://github.com/Jamin-hub/SerialTest。
+ 大数据量接收优化：日志改用 `QPlainTextEdit` + 批处理、HEX 每行 32 字节折行并限制日志长度/缓存；CAN Trace 与接收表批量刷新并固定列宽；绘图解析分片处理。40 万字节串口数据由约 2.4 秒降至约 0.26 秒（HEX 从卡死降至约 0.25 秒），5000 帧 CAN 由约 12.5 秒降至约 0.1 秒。
+ 修复协议通道模式下「数据项数」只能加不能减；取消所有输入框/下拉框（含可编辑下拉框）的滚轮改值；下拉弹窗改为不透明圆角卡片与细滚动条；数据页选项卡片上下居中、文字不再被裁切。

## 特点

<details>
<summary>Windows 平台</summary>

+ 仅支持 Windows 7 及更高版本（本项目仅保留 Windows 平台）

</details>

<details>
<summary>串口调试</summary>

+ 显示系统所有可用串口及参数，无需打开设备管理器/查看dmesg
+ 可以设置波特率，数据位，停止位，校验方式，流控方式，可在串口打开时实时更改  
+ 可以控制DTR, RTS信号，显示CTS, DSR, DCD, RI(RNG)信号
+ 保存上一次连接的参数
+ 按照端口名或设备ID保存连接时参数，快速重设连接参数

</details>

<details>
<summary>蓝牙SPP调试</summary>

+ 支持常见的串口透传模块(HC-05, HC-06, JDY-34, ...)
+ 支持PC到手机，PC到PC，手机到手机之间的通信
+ 支持客户端(主机)模式/服务端(从机)模式，可主动连接设备或被设备连接
+ 服务端模式可被多个设备连接，可配置每个设备的收发状态，可断开任意设备
+ 支持多个蓝牙适配器（实验性功能）
+ 客户端：支持指定服务UUID

</details>

<details>
<summary>蓝牙BLE调试</summary>

+ 支持显示已连接设备的所有服务（Service），特征值（Characteristic）和描述符（Descriptor），支持嵌套服务
+ 接收和发送可使用不同的服务

</details>

<details>
<summary>TCP</summary>

+ 支持IPv4/IPv6
+ 客户端：支持指定出站IP和端口号
+ 客户端：远端地址可以是IP或者域名
+ 客户端：支持保存连接时参数并取名，快速重设连接参数
+ 服务端：支持在全部网卡或指定网卡上监听
+ 服务端：可被多个设备连接，可配置每个设备的收发状态，可断开任意设备

</details>

<details>
<summary>UDP</summary>

+ 支持IPv4/IPv6
+ 支持在全部网卡或指定网卡上监听
+ 支持保存连接时参数并取名，快速重设连接参数
+ 可在运行时直接改变目标远端地址和端口号

</details>

<details>
<summary>高性能</summary>

+ 快速响应：数据接收与UI更新分离，可通过关闭接收框实时显示进一步提速
+ 快速响应：耗时较长操作在独立线程当中完成，不阻塞UI
+ 低内存占用：关闭实时显示和绘图功能后接收字节数与内存消耗约为1:1

</details>

<details>
<summary>数据收发面板</summary>

+ 支持16进制显示, 切换过程中不改变原始数据(如\0)
+ 支持显示接收数据时间戳
+ 支持根据超时分包显示时间戳
+ 支持导出已选中文本/原始数据
+ 每次发送后可添加任意后缀(\n, \r\n, 文本，Hex数据)
+ 重复发送
+ 多种编码支持  
（UTF8/16/32, GB2312/GB18030, BIG5, KOI8-R, Shift_JIS, EUC-KR, [......](https://doc.qt.io/qt-5/qtextcodec.html#details)）
+ 支持转义字符  
（\r, \n, \t, \0, \123, \xFF, \uABCD, ...）
+ 可记录/忽略已发送数据
+ 可单独显示已发送数据/已接收数据

</details>

<details>
<summary>实时绘图面板</summary>

+ 对文本数据进行绘图，保持人类可读性
+ 可任意拖动画面，用滚轮自由缩放画面
+ 支持触摸屏缩放/拖动手势
+ 可跟随最新数据
+ 可同时绘制最多99条曲线
+ 多种X轴模式
+ 带图例，可改变曲线的名字和颜色
+ 可显示/隐藏曲线
+ 可以在收到指定数据后清空绘图区，也可手动清空
+ [提供STM32/Arduino/STC8例程以及数据转文本函数](../../demo/README.md)

</details>

<details>
<summary>控制（快捷方式）面板</summary>

+ 一键发送指定数据
+ 快速发送数值，用于调整参数
+ 支持发送16进制内容
+ 支持转义字符
+ 支持添加前缀后缀
+ 支持导入/导出

</details>

<details>
<summary>人性化界面</summary>

+ 可在单个窗口上显示多个面板
+ 每个面板可拆分为子窗口
+ PC端支持窗口置顶
+ PC端支持设置窗口不透明度
+ PC端程序可多开，标题栏会显示当前工作模式
+ 可在状态栏查看当前连接参数，并快速断开/重连
+ 支持改变字体
+ 支持改变语言
+ 支持改变主题（含暗色主题）

</details>

<details>
<summary>绿色免安装</summary>

+ 仅产生单个配置文件
+ Windows版本不改变注册表项
+ 配置文件默认位于运行目录下，也可位于系统默认配置文件夹中
+ 支持导入/导出/清空配置文件
+ 支持清空连接历史记录，改变历史记录最大条数，减少空间占用

</details>

## 界面预览

| 串口数据日志 | CAN Trace 视图 |
| --- | --- |
| ![串口数据](../previews/serialtest_zh_data.png) | ![CAN Trace](../previews/serialtest_zh_can_trace.png) |
| **协议解析** | **Miuix 主题、字体与配色** |
| ![协议解析](../previews/serialtest_zh_protocol.png) | ![设置](../previews/serialtest_zh_settings.png) |

## 教程[未完工]
[1.连接设备](../tutorials/connect/connect_zh_CN.md)  
[2.数据收发](../tutorials/data/data_zh_CN.md)  
[3.绘图](../tutorials/plot/plot_zh_CN.md)  

## 示例程序
[demo/](https://github.com/Jamin-hub/SerialTest/tree/master/demo)文件夹下提供了多种MCU的例程，可根据这些例程编写MCU上的程序与SerialTest交互  
[Demo文档](../../demo/README.md)  

## Windows 下载与编译
编译好的程序可在 [release](https://github.com/Jamin-hub/SerialTest/releases) 页面下载。Windows 平台程序免安装，解压后即可使用。

编译依赖：Qt 5.15.x（Widgets、SerialPort、Bluetooth、Network、PrintSupport、Svg）以及 MinGW-w64 或 MSVC。
```bash
git clone https://github.com/Jamin-hub/SerialTest.git --depth=1
cd SerialTest
mkdir build-win && cd build-win
qmake ../src/SerialTest.pro
mingw32-make -j6
```
PCAN 功能在运行时会加载已安装的 PEAK PCAN-Basic 驱动中的 `PCANBasic.dll`。

## 更新日志
[更新日志](../CHANGELOG/CHANGELOG_zh_CN.md)

## 许可证
`src/qcustomplot.h` 与 `src/qcustomplot.cpp` 使用 QCustomPlot 项目对应许可证。  
位于 `src/` 下的源代码使用 [GPL 3.0](../../LICENSE.GPL) 许可证。  
位于 `demo/` 下的源代码（不包含依赖库），本项目的所有翻译、文档以及其它部分均使用 [MIT](../../LICENSE.MIT) 许可证。
