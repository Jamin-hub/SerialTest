# Change Log

[中文](doc/CHANGELOG/CHANGELOG_zh_CN.md)  

## V0.3.5.4
+ Refined the Qt Widgets Miuix-inspired light and dark themes with quieter backgrounds, flatter cards and clearer borders.
+ Updated selected navigation tabs, rounded input controls and adjusted main-window spacing. Existing functionality is unchanged.
+ Version bumped to 0.3.5.4.

## V0.3.5.3
+ Settings: removed obsolete General options (record waiting data, merge short-interval timestamps, touch scroll); added **Online Update** at the bottom of the Settings page. It checks the latest GitHub Release, shows the release notes, downloads the Windows x64 ZIP, extracts and applies it with a helper script that waits for SerialTest to exit, overwrites the program folder, preserves `preference.ini` and restarts into the new version.
+ Control panel: each row now ends with a **Protocol** button that opens a protocol-settings dialog (enable binding, rule, fields, direction). Fields default to all fields of the selected rule; each selected field creates its own data control (command input, slider, checkbox or spin box) in the row with consistent sizes and spacing. Values are filled per field and sent together as one protocol frame; the control keeps its own input value when receiving.
+ Bidirectional controls show the complete received values in the `Rx: field=value, ...` label instead of clipping to a narrow width, and no longer write received values into the input controls. The **Unescape** option now also applies to protocol-bound command fields (e.g. `\x31\x32` → `12`).
+ Protocol tab: fixed segments are now listed and editable in the field table — Header, Length, Checksum, Tail and CAN Match (ID / mask / type) — with validation, error hints and rollback on invalid input.
+ Multi-select field combo boxes default to selecting all fields when opened without a selection.
+ Updated Simplified Chinese translations and version 0.3.5.3.

## V0.3.5.2
+ High-rate receive performance: the serial log now uses `QPlainTextEdit` with batched edit blocks and repaint suspension, HEX output wraps at 32 bytes per line, and the log document / buffer are capped (300k chars / 8 MB) so 400 KB bursts no longer freeze the UI (about 9x faster; HEX no longer hangs).
+ CAN UI updates are batched: incoming frames are queued and applied every 30 ms (Trace / Receive tables), Trace and Receive column widths are computed once instead of `ResizeToContents` per frame; status counters are coalesced and CAN bytes are no longer written to the hidden serial text log. 5,000 frames now take ~0.1 s instead of ~12 s.
+ Plot parsing processes bounded slices without per-line `processEvents` / `buffer.remove(0, ...)`, removing the quadratic stall on large data bursts.
+ Fixed Data Num (curve count) only being able to increase when plotting protocol channels: protocol frames no longer overwrite the spinner, Data Num is now a real curve budget, and reducing it keeps the chosen count (protocol channel mappings are cleaned up instead of recreated).
+ Mouse wheel no longer changes any spin box, combo box (including editable ones) or their embedded line edits; wheel scrolling inside an open combo popup still works.
+ Combo popups are now opaque rounded Miuix cards painted directly with a slim scroll bar (no see-through background, no clashing full-width arrow scrollers on long lists); data page option cards are vertically centred and sized so labels are never clipped.
+ Version bumped to 0.3.5.2.

## V0.3.5.1
+ Trace tab label simplified to "Trace"; added "Clear CAN Log" on the CAN data view (clears receive log and Trace, keeps configured transmit frames).
+ Loaded protocol configs persist across restarts; parse-result and encode/send rule selectors show the loaded protocol (single-rule configs select it directly).
+ Removed the file transceiver feature (File tab, FileXceiver, AsyncCRC, related UI/translations/docs).
+ Encoding selector popup and all other combo popups now use the unified rounded Miuix card: correct item heights, full list display, screen-edge clamping and consistent pill highlight (no clipped bottom items or square corners).
+ Fixed CAN "Receive / Transmit" and "Trace" pill tab labels being clipped: tabs use a 32px content height with centered text and wider horizontal padding.
+ Default fonts changed to Microsoft YaHei (UI) and Consolas (log/data); Settings shows and applies both, including the log view.
+ Version bumped to 0.3.5.1; README updated with new screenshots and obsolete previews/file-transfer docs removed.

## Fork changes (Jamin-hub)

+ Windows-only build: removed Android, macOS and Linux support.
+ Miuix-style light/dark UI with frosted cards, pill controls, rounded popups and custom accent color (including picking a color from the desktop wallpaper).
+ Added PEAK PCAN-Basic support (classic CAN and CAN FD) with a PCAN-View style bit timing configuration page.
+ Added frame protocol parser (binary frame / CAN / text line / Modbus) with control-widget binding.
+ Merged send/receive data into one log stream: sent data is shown in the accent color with `→`, received data in the default color with `←`.
+ Unified UI language to Simplified Chinese and English, including Qt standard dialogs.
+ Fixed clipped labels in the PCAN timing page and unified control sizes; replaced the application logo.
+ Added PCAN-View style CAN receive/transmit frame tables and auto-switch to Data page when a PCAN device opens.
+ Linked protocol decoding to plotting with per-field data source selection; added JustFloat (VOFA+) streaming parser, protocol field editor and new config templates.
+ Data page hides serial controls in CAN mode; right-click the CAN Transmit table to add frames; stronger theme contrast.
+ Plot data source supports multi-select with synced graph names; protocol log reparses already received data; combo popups anchor below the editor.
+ Protocol page shows live received/parsed counters, a Reparse button and a mismatch hint with hex/text preview of the latest data.
+ Default config adds CSV text-line rule `CsvLine` with automatic channels (ch0, ch1, ch2, ...).
+ Field Settings uses selection/numeric controls with validation; name, unit and key are plain text inputs. Added Test Parse dialog for text/HEX single-frame testing.
+ Fixed frame segments (header, tail, length field, checksum) are configurable in Field Settings; added 13 common checksum algorithms with an explicit "from byte / to byte" computation range and checksum position/byte order. Binary field offsets now start at byte 0 of the whole frame.
+ Restored the original Miuix blue primary and switched all derived colors to Material tonal roles (on-color by contrast, tonal containers, state layers, surface tint).
+ Removed the Plot page "Advanced" toggle and its splitter/style row (fixed defaults: line frame separator, comma data separator, line style).
+ Material 3 Expressive color: 5 wallpaper hues or harmonious hue rotations generate primary/secondary/tertiary/neutral tonal roles; multi-hue surfaces, container-colored tabs/headers, gradient controls, palette preview in Settings and coordinated curve colors.
+ Parsed results can be filtered by rule (All Rules / single protocol); value cells edit directly inside the table.
+ Responsiveness: cached/deferred theme repolish, batched log rebuild (HEX/timestamp toggles), asynchronous PCAN initialize/uninitialize, and buffered receive data when "Realtime" is off (shown by Update).
+ CAN transmit frames can be edited in place (CAN-ID, Data, Comment) and managed by right-click Edit / Send This Frame / Delete.
+ HEX and Timestamp toggles now apply only to newly received data; existing entries are not rebuilt. Log timestamps, arrows and message bodies use separate colors (data = default text, sent/received arrows = primary/tertiary, timestamps = muted direction tint).
+ Control binding fields support multi-select (checkable dropdown, `bindFields` array); RX picks any matched field and TX writes all selected fields.
+ CAN transmit Period / Trigger mode are editable (Cyclic sends automatically every N ms, Manual stops); status bar PCAN channel / Tx-ID info removed; multi-select popup restyled to match Miuix combo popups.
+ Fixed the Trigger cell editor text overlapping the underlying cell (opaque in-cell background); the bottom-right status bar shows PCAN mode and bit rate (Classic CAN / CAN FD, nominal & data bitrate).
+ Added a CAN Trace tab (all RX/TX frames chronologically with time, direction, ID, type, length, data); added CAN rule support in the default protocol config, CAN ID/mask/frame-type settings in Field Settings, and CAN frame diagnostics/replay on the Protocol page.
+ Trace tab label simplified to "Trace"; added a "Clear CAN Log" button in the CAN view (clears receive log and Trace, keeps transmit frames).
+ Loaded protocol configurations persist across restarts; parse-result and encode/send rule selectors now show the loaded protocol (single-rule configs select it directly instead of "All Rules").
+ Removed the file transceiver feature (File tab, FileXceiver, AsyncCRC and related translations/sources).
+ Updated repository links to https://github.com/Jamin-hub/SerialTest.
+ High-rate receive performance: `QPlainTextEdit` log with batched edits and hex 32-byte wrapping, capped log document/buffer; batched CAN Trace / Receive updates with fixed column widths; bounded Plot parsing without per-line events. 400 KB serial bursts dropped from ~2.4 s to ~0.26 s (HEX from a hang to ~0.25 s), 5,000 CAN frames from ~12.5 s to ~0.1 s.
+ Fixed Data Num only being able to grow with protocol channels; mouse wheel no longer edits spin boxes / combo boxes (editable ones included); combo popups are opaque rounded cards with a slim scroll bar and data option cards are vertically centred without clipped labels.

## V0.3.5
+ Improve BLE compatibility by adding support for WriteNoResponse operation (commit 0e5c82ea6c)
+ Improve serial port compatibility by allowing non-fatal errors when setting DTR/RTS in the connecting process (commit cae854bcdd)
+ Add Windows MSVC support for Bluetooth (commit 9760cccda8)
+ Add support for restoring dock widgets status (commit c88b47e1b0)
+ Add an option for enabling/disabling touch scrolling gesture (commit fda6389c31)
+ Replace "√"(U+221A) with "OK" in the status bar for the visual consistency across all platforms (commit 574360343e)
+ DataTab: Keep selection unchanged when appending received data (commit 86508ff76b)
+ Fix a few bugs

## V0.3.4
+ Android: Use adaptive launcher icon (commit da9f2caaf1)

## V0.3.3
+ Add support for specifying service UUID in Bluetooth client mode (commit 1bd23bf4e0)
+ Add support for showing IPv6 addresses on Android (commit 03a0e7938c)
+ Add option for remembering the data to be sent in DataTab (commit 00eb0e2e36)
+ Add option for clearing both received data and graph at the same time (commit a4779028d2)
+ Improve the permission request process on Android
+ Add point-only mode for plotting (commit daf34607c9)
+ Fix the missing separator when appending hex data with timestamp (commit 00eb0e2e36)

## V0.3.2
+ Fix 2 bugs in the Control Panel  
+ Fix a bug in the timestamp (commit c73e12c30ad)  
+ Add support for changing the theme without restarting the app  
+ Add the ability to merge timestamps with short interval (split packets based on timeout)  
+ Android: Add support for sharing a file to SerialTest then send it (requires Qt 5.15.10 or a higher version)  

## V0.3.1
+ Fix a build error (commit 9e9cdc1837)

## V0.3
(Deprecated, please use V0.3.1 or higher)
+ Support Rx timestamp
+ Support hardware serial port on Android (commit 47de23b11a)

## V0.2.4
+ Show the version number properly (commit 7b235fe40e)

## V0.2.3
+ Fix a crash (commit 40b6394681)
+ Fix a bug in AsyncCRC (commit de1933f5ee)
+ Show serial port VID and PID in Hex and Dec (commit b00aebd7bd)
+ Backward compatible to Qt 5.9
+ Refactor serial port history logic
+ More details when failed to open a serial port (commit b6dbd88b54)
+ Update QCustomPlot version to 2.1.1
+ Fix #22: Ignore close event of floating windows (commit c723e319fe)
+ Sync DTR and RTS from UI to serial port (commit ce576e45ed)

## V0.2.2
+ Add dark theme(from https://github.com/ColinDuquesnoy/QDarkStyleSheet)  
+ Add single orientation pinch gesture on plotter  
+ Add some useful snippets for control panel(in `demo/Control/`)  
+ Support dragging config file to control panel  

## V0.2.1
+ Add command line option to set config file path  
+ Fix some bugs in file transceiver  
+ Add touch screen gesture support for some scrollable widgets  

## V0.2
+ Supports TCP client/server, UDP, Bluetooth SPP client/server and Bluetooth BLE
+ All servers support 1:N connections. Sent to/Receive from/Disconnect any client as you want
+ Multiple NIC support. Specify local IP and port for TCP server, TCP client and UDP
+ Supports recording connection history with user specified alias. Click history item to reuse the arguments
+ File transceiver with fast CRC32 calculator and throttling
+ Import/Export configuration files, search configuration files in multiple directories
+ Support escape characters (\uHHHH, \nnn, \r, \n, \t, ...)
+ Change serial port arguments on the fly
+ Better UI, supports window translucency, selecting language, changing font
+ Better performance
+ Better gesture detection in PlotTab on Android
+ Share a piece of text to SerialTest then send it on Android

## V0.1.3 ~ V0.1.4
+ Fix some bugs  

## V0.1.2
+ Easier to use  
+ Use Json to storage control items in CtrlTab
+ Save splitter position in DataTab
+ Support serialport pinouts
+ Fix some bugs  

## V0.1.1
+ Support non-ascii characters in path
+ Support encodings
+ Save user preferences
+ Better UI
+ Hide/Show some graph in PlotTab
+ Find valid data in frame when Plotting
+ Fix some bugs

## V0.1
The first released version
