# SerialTest (Jamin-hub fork)

[![Windows CI(MinGW-w64)](https://github.com/Jamin-hub/SerialTest/actions/workflows/build-windows-mingw.yml/badge.svg)](https://github.com/Jamin-hub/SerialTest/actions/workflows/build-windows-mingw.yml)  [![Windows CI(MSVC)](https://github.com/Jamin-hub/SerialTest/actions/workflows/build-windows-msvc.yml/badge.svg)](https://github.com/Jamin-hub/SerialTest/actions/workflows/build-windows-msvc.yml)  
A versatile Windows-only test tool for serial ports, Bluetooth, TCP/UDP and PEAK PCAN (CAN / CAN FD).  
Repository: https://github.com/Jamin-hub/SerialTest  
Fork from: https://github.com/wh201906/SerialTest     
Version: 0.3.5.4  

[中文介绍](doc/README/README_zh_CN.md)  

## What's changed in this fork
+ Windows-only build (Android, macOS and Linux targets removed).
+ Miuix-style UI with frosted translucent cards, pill controls, rounded popups and full light/dark themes.
+ Custom accent color: pick any color, or extract a vibrant accent from the current desktop wallpaper.
+ Full PEAK PCAN-Basic support (classic CAN and CAN FD) with a PCAN-View style bit timing page.
+ Frame protocol parser (binary frame / CAN / text line / Modbus) binding to control widgets.
+ Unified send/receive data stream with colored `→` sent and `←` received entries.
+ Simplified Chinese and English UI with translated Qt standard dialogs.
+ PCAN-View style CAN receive/transmit frame tables, automatically shown after opening a PCAN device.
+ Protocol results are plotted in real time; added JustFloat (VOFA+) parsing, streaming-safe frame accumulate, field editor with data-type options and new-config templates.
+ Plot data source supports multi-selecting protocol fields with automatic curve names; protocol page re-parses already received data when opened.
+ Protocol page shows live status (received bytes / parsed frames), a Reparse button, and a diagnostic hint with received-data preview when no rule matches.
+ Default config includes a CSV text-line rule (`CsvLine`): `11.1,12.0,13.0\n` is decoded as `ch0`, `ch1`, `ch2`, and extra columns continue as `ch3`, `ch4`, ....
+ Field Settings uses drop-downs / spin boxes for numeric parameters, while name, unit and key are typed directly; the protocol page has a Test Parse dialog to try one frame of text or HEX data.
+ Fixed frame segments (header, tail, length field, checksum) are edited in Field Settings, with 13 common checksum algorithms and an explicit "from byte / to byte" computation range; binary field offsets are relative to byte 0 of the frame.
+ Original Miuix blue primary restored; all derived colors now follow Material tonal logic (contrast-based on-colors, tonal containers, state layers and surface tint).
+ Removed the Plot page "Advanced" toggle and its separator/style row.
+ Material 3 Expressive dynamic color: wallpaper extraction now returns 5 coordinated hues, expanded into primary / secondary / tertiary / neutral tonal roles; tabs, headers, group titles, sliders, progress bars, surfaces and plot curves use the full palette. The Settings page shows a 5-color palette preview.
+ The parsed-results panel has a Rule selector (All Rules or a single protocol); value cells use compact in-place editors.
+ Smoother UI: theme/accent repolish is deferred and cached, HEX/timestamp rebuilds are batched, PCAN open/close is asynchronous, and turning off "Realtime" buffers incoming bytes until "Update" is clicked instead of dropping them.
+ CAN Transmit frames are editable: double-click CAN-ID / Data / Comment cells (compact in-place editor), or right-click to Edit / Send This Frame / Delete. HEX and Timestamp toggles only affect newly received data (old log entries are kept as-is, no freeze).
+ Log colors separate timestamp, arrow and data: data always uses the default text color; arrow and timestamp use distinct muted direction colors (sent = primary, received = tertiary).
+ Control widgets can bind to multiple protocol fields at once via a checkable multi-select dropdown (saved as `bindFields`); received frames update it from any matched field and transmitted frames include all selected fields. The multi-select popup uses the same rounded Miuix card / accent pill style as normal combo boxes.
+ CAN transmit Period and Trigger columns are editable: enter a period in ms to send cyclic frames automatically, or switch Trigger between Manual / Cyclic (0 ms = Manual). Status bar no longer shows PCAN channel / Tx-ID / classic-CAN details.
+ Trigger cell editor now paints an opaque in-cell background (no doubled/overlapping text), and the bottom-right status bar shows the active PCAN mode and bit rate (e.g. "Classic CAN · 500 kbit/s", "CAN FD · 500 kbit/s / 2 Mbit/s") instead of channel/Tx-ID details.
+ CAN Trace view: the Data page now has "Receive / Transmit" and "Trace" tabs; Trace lists every CAN frame chronologically (timestamp, → Tx / ← Rx, CAN-ID, type, length, data). A "Clear CAN Log" button in the top-right corner clears the receive log and Trace history while keeping configured transmit frames.
+ CAN protocol parsing: default config includes a `CanTelemetry` CAN rule (ID 0x123, four uint16 LE words); Field Settings has a "CAN Match" section for CAN ID / mask / frame type; the Protocol page counts incoming CAN frames, shows a diagnostic hint with the latest CAN frame when nothing matches, and replays stored CAN frames when rules change.
+ CAN Transmit table supports right-click Add Frame; combo popups expand directly below the current combo.
+ Loaded protocol configurations are remembered across restarts; the Protocol page rule selectors (parse result filter and encode/send) show the loaded protocol instead of falling back to examples.
+ Removed the file transceiver feature (File tab, async CRC and file send/receive paths).
+ Default fonts: Microsoft YaHei for the interface and Consolas for log/data fields (configurable in Settings); taller pill tabs keep labels fully visible at any font size, and combo popups (including the editable encoding selector) share one rounded Miuix card with full item list and screen-edge clamping.
+ New logo and repository links updated to https://github.com/Jamin-hub/SerialTest.
+ High-rate receive performance: batched `QPlainTextEdit` serial log with 32-byte hex wrapping and capped document/buffer; batched CAN Trace / Receive updates with fixed column widths; bounded Plot parsing. 400 KB serial bursts drop from ~2.4 s to ~0.26 s (HEX from a hang to ~0.25 s), 5,000 CAN frames from ~12.5 s to ~0.1 s.
+ Fixed Data Num only increasing with protocol channels; mouse wheel no longer edits spin boxes / combo boxes (including editable ones); combo popups are opaque rounded cards with a slim scroll bar; data option cards are vertically centred without clipped labels.

## Features
<details>
<summary>Windows</summary>

+ Supports Windows 7 and later (the only supported platform)

</details>

<details>
<summary>Serial port debugger</summary>

+ Show all available serial ports with parameters. No need to check Device Manager or dmesg  
+ Set baud rate, data bits, stop bits, parity scheme, flow control and change them on the fly  
+ Modify DTR/RTS signals, Show CTS, DSR, DCD, RI(RNG)signals  
+ Save the parameters of the last connection
+ Save connection parameters by port name or device ID then reuse them quickly

</details>

<details>
<summary>Bluetooth SPP debugger</summary>

+ Supports commonly used Bluetooth modules(HC-05, HC-06, JDY-34, ...)
+ Supports communication between PC and smartphone
+ Supports client mode and server mode
+ The server can be connected by multiple devices. You can enable/disable the Tx/Rx function of them.
+ Supports multiple local Bluetooth adapters (Experimental)
+ Client: Supports specifying service UUID

</details>

<details>
<summary>Bluetooth LE debugger</summary>

+ Show all services(primary and included services), characteristics and descriptors of connected device
+ Specify different service for Rx/Tx

</details>

<details>
<summary>TCP</summary>

+ Supports IPv4/IPv6
+ Client：Supports spceifying local address and port
+ Client：The remote address can be a IP address or a website
+ Client：Supports storing connection parameters with user specified name then reuse them quickly
+ Server：Supports listening on all NICs or specified NIC
+ Server：The server can be connected by multiple devices. You can enable/disable the Tx/Rx function of them.

</details>

<details>
<summary>UDP</summary>

+ Supports IPv4/IPv6
+ Supports listening on all NICs or specified NIC
+ Supports storing connection parameters with user specified name then reuse them quickly
+ Change remote address and port on the fly

</details>

<details>
<summary>High performance</summary>

+ Fast response：UI update is separated from Data reception. Disable "Realtime" option in "data" tab for higher speed  
+ Fast response：Time-consuming works run in dedicated threads
+ Low memory cost：Received bytes to memory consumption is about 1:1, if the plot and "Realtime" option are disabled.

</details>

<details>
<summary>Data panel</summary>

+ Show data in hexadecimal
+ Show timestamp of received data
+ Show packets split by timeout with timestamp
+ Export raw data or selected text
+ Add suffix behind each sending(\r, \r\n, string, hex data)
+ Repeat
+ Rich encoding support  
(UTF8/16/32, GB2312/GB18030, BIG5, KOI8-R, Shift_JIS, EUC-KR, [......](https://doc.qt.io/qt-5/qtextcodec.html#details) )
+ Unescape user input  
（\r, \n, \t, \0, \123, \xFF, \uABCD, ...）
+ Enable/disable echo
+ Show sended/received data only

</details>

<details>
<summary>Realtime plotter</summary>

+ Human-readable data format
+ Drag or scroll the canvas by mouse
+ Drag or scroll the canvas on touchscreen
+ Showing the latest data or holding on
+ Show up to 99 graphs
+ Multiple X-axis mode
+ Legends with customizable name and color
+ Show/hide graphs
+ Clear the canvas by specified data or "Clear" button
+ [Demos of STM32/Arduino/STC8](demo/README.md)

</details>

<details>
<summary>Control(shortcut) panel</summary>

+ Send spedified data by one click
+ Send a number quickly by slider
+ Send data in hexadecimal
+ Unescaping support
+ Add prefix/suffix
+ Import/Export the whole panel

</details>

<details>
<summary>Handy UI</summary>

+ Show multiple panels with your preferred layout on a single window
+ Show panel as separated windows
+ PC: Stays on top
+ PC: Opacity
+ PC: Start multiple instances with different modes, which are shown on the title bar
+ Check connection parameters and disconnect/reconnect on status bar
+ Customize font
+ Select language
+ Change theme(dark theme)

</details>

<details>
<summary>Portable</summary>

+ The app generates one single config file only
+ Never touchs Windows Registry
+ Use config file in current working directory or system default config directory
+ Export/Import/Clear config
+ Clear history 
+ Set maximum history count

</details>

## Screenshots

| Serial data log | CAN Trace view |
| --- | --- |
| ![Serial data](doc/previews/serialtest_en_data.png) | ![CAN Trace](doc/previews/serialtest_en_can_trace.png) |
| **Protocol parsing** | **Miuix theme, fonts & color** |
| ![Protocol](doc/previews/serialtest_en_protocol.png) | ![Settings](doc/previews/serialtest_en_settings.png) |

## Tutorials[WIP]
[1.Connect](doc/tutorials/connect/connect.md)  
[2.Send&Receive Data](doc/tutorials/data/data.md)  
[3.Plot](doc/tutorials/plot/plot_zh_CN.md)  

## Demos
You can write programs on MCU according to the demos in the [demo/](https://github.com/Jamin-hub/SerialTest/tree/master/demo) folder  
[Demo README](demo/README.md)  

## Download and build on Windows
Pre-built binaries can be downloaded from the [release](https://github.com/Jamin-hub/SerialTest/releases) page.
The program is portable: extract the archive and run `SerialTest.exe`.

Requirements for building: Qt 5.15.x (Widgets, SerialPort, Bluetooth, Network, PrintSupport, Svg) with MinGW-w64 or MSVC.
```bash
git clone https://github.com/Jamin-hub/SerialTest.git --depth=1
cd SerialTest
mkdir build-win && cd build-win
qmake ../src/SerialTest.pro
mingw32-make -j6
```
PCAN support loads `PCANBasic.dll` from the installed PEAK PCAN-Basic driver at runtime.

## Change Log
[Change Log](CHANGELOG.md)

## License
The `src/qcustomplot.h` and `src/qcustomplot.cpp` are licensed under the same licenses as the QCustomPlot project.  
The source code in `src/` is licensed under [GPL 3.0](LICENSE.GPL).  
The source code in `demo/`(excluding dependencies), translations, documents and other parts of this project are licensed under [MIT](LICENSE.MIT).  
