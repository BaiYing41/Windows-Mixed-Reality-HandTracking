# Build and Deploy

This folder holds the **sources only**. The runnable product lives in
`C:\Users\machenike\Desktop\WMR-HandTracker\`.

```
wmr-handtrack\
├── driver\
│   ├── src\             15 source files
│   ├── resources\       input profiles, serial settings, icons
│   ├── utils\           driverlog + vrmath (from the OpenVR SDK)
│   ├── bin\             reference DLL (identical to the deployed one)
│   └── build.bat
├── gui\                 gui.pyw / camera_dshow.py / camprobe.py
├── handtrack\           hand_to_udp.py + model
├── tools\               HID investigation tools
├── sdk\                 build inputs: two headers, import lib, VS bootstrapper
└── README / BUILD / SOURCE
```

## 1. Toolchain

| Component | Location |
|---|---|
| MSVC Build Tools | `C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools` |
| OpenVR headers/lib | `D:\dpseek\wmr-handtrack\sdk\openvr-master` |
| `driverlog`, `vrmath` | `D:\dpseek\wmr-handtrack\driver\utils` |

If the compiler was removed, reinstall from the bundled bootstrapper:

```powershell
D:\dpseek\wmr-handtrack\sdk\vs_buildtools.exe --quiet --wait --norestart --add Microsoft.VisualStudio.Workload.VCTools --includeRecommended
```

About 3.4 GB / 15 minutes. Verify with:

```powershell
Test-Path "C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
```

Only **three SDK files** are needed (already in `sdk\openvr-master`, ~500 KB):

```
headers\openvr.h
headers\openvr_driver.h
lib\win64\openvr_api.lib
```

## 2. Build

```powershell
cmd /c '"C:\Program Files (x86)\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul 2>&1 && cd /d D:\dpseek\wmr-handtrack\driver && build.bat'
```

Output: `driver\output\driver_wmr_headtrackers.dll` (~44 KB)

Key settings in `build.bat`:

```
SDK=D:\dpseek\wmr-handtrack\sdk\openvr-master
libraries: openvr_api.lib mfreadwrite.lib mfplat.lib mfuuid.lib ole32.lib user32.lib
```

> `user32.lib` is required - the long-press menu handler calls `SendInput`.

## 3. Deploy

Target layout:

```
D:\program files (x86)\steam\steamapps\common\SteamVR\drivers\wmr_headtrackers\
├── driver.vrdrivermanifest       name must be wmr_headtrackers
├── bin\win64\driver_wmr_headtrackers.dll
└── resources\                    13 files, all required
```

**Three names must match exactly**:

| Item | Value |
|---|---|
| Directory | `wmr_headtrackers` |
| manifest `name` | `wmr_headtrackers` |
| DLL filename | `driver_wmr_headtrackers.dll` |

Any mismatch produces `Primary driver shared library not found`.

**The file people forget**: `resources\settings\default.vrsettings`

```json
"driver_handskeletonsimulation_left_controller":  { "serial_number": "MyLeftControllerABC123" },
"driver_handskeletonsimulation_right_controller": { "serial_number": "MyRightControllerXYZ789" }
```

Without it SteamVR logs `attempted to add tracked device with no serial number` and
**no virtual controller ever appears**. The section name is `driver_handskeletonsimulation`,
unrelated to the display name - it is hard-coded in the source.

Restart SteamVR after deploying.

## 4. Running the tracker

Product way: double-click `WMR Hand Tracker.cmd` (bundled portable Python).

Source way (needs a Python with mediapipe and opencv):

```powershell
python D:\dpseek\wmr-handtrack\handtrack\hand_to_udp.py --preview --camera 0
```

Useful flags:

| Flag | Meaning |
|---|---|
| `--camera N` | Camera index |
| `--capture-width/height` | Capture size; MJPG enabled automatically at >= 1280 |
| `--width` | Inference width 256 / 320 / 416 |
| `--preview` | Show the skeleton overlay |

## 5. Portable runtime (inside the product folder)

`Desktop\WMR-HandTracker\runtime\python\` is a complete Python 3.14 with all
dependencies - nothing to install.

To rebuild it:

1. Copy a Python installation into `runtime\python`
2. Copy a venv's `Lib\site-packages` over `python\Lib\site-packages`
3. Verify with `runtime\python\python.exe -c "import tkinter, cv2, mediapipe"`

**It must stay on drive C:** - measured on this machine, executables on D: get
`0x80070005` when opening the camera.

## 6. Self check

After deploying, `D:\Program Files (x86)\Steam\logs\vrserver.txt` should contain:

```
wmr_headtrackers: fingerattach: init (takeover mode)
wmr_headtrackers: udp: listening on 127.0.0.1:9100
wmr_headtrackers: hid: tunnel opened, report len=509
Driver 'wmr_headtrackers' finished adding tracked device with serial number 'MyLeftControllerABC123'
Driver 'wmr_headtrackers' finished adding tracked device with serial number 'MyRightControllerXYZ789'
wmr_headtrackers: takeover: physical controller 3 opted out (was role 1)
wmr_headtrackers: takeover: physical controller 4 opted out (was role 2)
```

With a hand in front of the camera:

```
wmr_headtrackers: udp: L=0.12 0.85 0.30 0.10  R=0.05 0.05 0.60 0.45
```

Holding the menu button for 0.6 s:

```
wmr_headtrackers: menu long-press -> R key (hand 0)
```
