# 源码备份

这里保存了整套工具的全部**可修改源码**，体积约 7.7 MB（不含 Python 运行时）。
桌面的运行包只有编译好的成品，改东西请以本目录为准。

```
wmr-handtrack\
├── README.md              项目说明：架构、按键映射、HID 协议、排查
├── BUILD.md               编译与部署步骤
├── gui\gui.pyw            图形界面（tkinter，中文）
├── handtrack\
│   ├── hand_to_udp.py     摄像头 -> MediaPipe -> UDP 9100
│   ├── run-hand.cmd       命令行启动（摄像头 0）
│   ├── run-hand-cam1.cmd  命令行启动（摄像头 1）
│   └── models\            手部模型（7.5 MB）
├── driver\
│   ├── src\               驱动全部源码（15 个文件）
│   ├── resources\input\   输入配置（finger_profile.json 等）
│   └── build.bat          MSVC 编译脚本
└── tools\                 HID 逆向与骨骼测试工具（源码）
```

## 修改流程

**改手追脚本或 GUI**：直接编辑 `handtrack\hand_to_udp.py` / `gui\gui.pyw`，
复制到桌面运行包的对应位置即可，无需编译。

**改驱动**：

```
"C:\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
cd /d D:\dpseek\wmr-handtrack\driver
build.bat
```

产物 `output\driver_handskeletonsimulation.dll` 需要改名为
`driver_wmr_headtrackers.dll`，然后放到：

```
<SteamVR>\drivers\wmr_headtrackers\bin\win64\
```

**注意**：驱动目录名、manifest 的 `name`、DLL 文件名三者必须一致
（`wmr_headtrackers` / `wmr_headtrackers` / `driver_wmr_headtrackers.dll`），
否则 SteamVR 会报 `Primary driver shared library not found`。

## 关键参数速查

| 位置 | 参数 | 作用 |
|---|---|---|
| `hand_to_udp.py` | `--camera N` | 摄像头索引 |
| | `--capture-width/height` | 采集分辨率 |
| | `--width` | 推理宽度（256/320/416） |
| | `--smooth` | 平滑系数，默认 0.4 |
| `hid_input.cpp` | `0x06` / `0x0E` | 左手 / 右手的报告首字节 |
| | `400` | 菜单长按判定毫秒（当前已禁用） |
| `device_provider.cpp` | `tick % 30` | 扫描手柄与 OptOut 的间隔 |
| `udp_input.cpp` | `900` | 数据过期毫秒 |

## 部署驱动时最容易漏的配置

**`resources\settings\default.vrsettings`** 里是序列号：

```json
"driver_handskeletonsimulation_left_controller":  { "serial_number": "MyLeftControllerABC123" },
"driver_handskeletonsimulation_right_controller": { "serial_number": "MyRightControllerXYZ789" }
```

缺了它 SteamVR 会报 `attempted to add tracked device with no serial number`，
虚拟手柄完全不出现。注意配置节名是 `driver_handskeletonsimulation`，
和驱动显示名 `wmr_headtrackers` 无关（源码里是写死的字符串）。

判断方法：看 `vrserver.txt` 里有没有
`finished adding tracked device with serial number 'MyLeftController...'`。

## 已知限制

1. 可执行文件放 D 盘时无法访问摄像头（本机现象，0x80070005）
2. 手柄 HID 解码针对玄龙 MR+（Odyssey+）实测，换头显可能要改偏移
3. 菜单键在 VRChat 手追模式下不响应（VRChat 设计，改用看手腕）
4. 两个真实手柄被 OptOut 后会以 tracker 形式出现在 VRChat 里
