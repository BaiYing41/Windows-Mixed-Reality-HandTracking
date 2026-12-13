# Build & Deploy

This folder is a clean copy of a working setup. It does **not** include Python itself
or the virtual environment - see "Prerequisites" below.

```
wmr-handtrack\
  README.md            project overview, protocol notes, troubleshooting
  handtrack\           camera -> MediaPipe -> UDP
    hand_to_udp.py
    run-hand.cmd
    run-hand-cam1.cmd
    models\hand_landmarker.task
  steamvr-driver\      SteamVR driver (C++, MSVC)
    src\               driver sources
    resources\input\   finger_profile.json (input profile used by the driver)
    bin\               prebuilt driver_handskeletonsimulation.dll
    build.bat
  tools\               HID investigation helpers (optional)
    hidscan.cpp        list all HID devices and report changing bytes
    hidrecord.cpp      record one interface to a .bin
    hidrecord_all.cpp  record all interfaces at once
    sktest.cpp         standalone skeletal input probe
```

## Prerequisites

* Visual Studio Build Tools with the C++ workload (`C:\BuildTools`)
* OpenVR SDK headers + `openvr_api.lib` (the build script expects them at
  `C:\Users\machenike\htrack\_dl\openvr-sdk\openvr-master` - edit `build.bat` if yours differs)
* Python 3 with `mediapipe` and `opencv-python` installed
  (a working venv exists at `C:\Users\machenike\htrack\venv`)

## Build the driver

```
"C:\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
cd /d D:\dpseek\wmr-handtrack\steamvr-driver
build.bat
```

Output: `output\driver_handskeletonsimulation.dll`

## Deploy

Copy into SteamVR:

```
D:\program files (x86)\steam\steamapps\common\SteamVR\drivers\handskeletonsimulation\
  bin\win64\driver_handskeletonsimulation.dll
  resources\input\finger_profile.json
  resources\input\mycontroller_profile.json
  driver.vrdrivermanifest
```

Then restart SteamVR.

## Run the hand tracking

```
cd /d D:\dpseek\wmr-handtrack\handtrack
python hand_to_udp.py --preview
```

or edit `run-hand.cmd` so the Python path matches your environment.

## Quick check

With SteamVR running, the driver log at
`D:\Program Files (x86)\Steam\logs\vrserver.txt` should contain:

```
fingerattach: init (takeover mode)
udp: listening on 127.0.0.1:9100
hid: tunnel opened, report len=509
takeover: physical controller N opted out (was role 1)
```

and then repeating `udp: L=... R=...` lines once the Python script is running.

## Portable runtime

`C:\wmr-handtrack\runtime\python\python.exe` is a self-contained Python 3.14 with
mediapipe / opencv / numpy already installed (~1.3 GB). No venv, no system Python needed.

Launchers in `handtrack\` point at it.

**It must stay on drive C:** - on this machine any executable located on `D:` is denied
camera access (0x80070005), which makes MediaPipe see nothing.

To rebuild the runtime elsewhere: copy a Python installation, then copy the contents of
a venv's `Lib\site-packages` over `python\Lib\site-packages`.
