# WMR Hand Tracking for VRChat (Odyssey+ / camera based)

Camera-based finger tracking injected into SteamVR, **while keeping the physical controllers fully usable**.

```
 Webcam ──> MediaPipe (21 landmarks, 5 fingers)
                │  UDP JSON on 127.0.0.1:9100
                ▼
        SteamVR driver (this repo)
                │  skeletal input + forwarded buttons
                ▼
             VRChat
```

The physical WMR controllers keep working because:

* their buttons/stick/trigger are decoded from the HMD's USB HID tunnel
* their pose is copied into our virtual devices every frame
* their hand role is set to `OptOut` so VRChat binds to our devices

## Daily use

1. Start SteamVR (the driver loads automatically)
2. Start VRChat
3. Double-click `run-hand.cmd`
4. Raise your hands into the camera view

Stop by closing the preview window (or Q). Stopping it leaves the hands in the last pose.

## What works

| Feature | Status |
|---|---|
| 5 finger curls (thumb included) | yes |
| Left/right split | yes |
| Trigger / grip / thumbstick | yes (forwarded from physical controllers) |
| Menu button | mapped to B |
| Touchpad click | mapped to A (left = mic, right = jump, same as native WMR) |
| Controller pose | mirrored from physical controllers, every frame |
| Controller + hand tracking together | yes |

## Layout

```
C:\Users\machenike\htrack\
  hand_to_udp.py          camera -> MediaPipe -> UDP 9100
  run-hand.cmd            launcher (camera 0, preview)
  run-hand-cam1.cmd       launcher for the other camera
  models\hand_landmarker.task
  venv\                   Python env (mediapipe 1.3.0, opencv 4.12)

  driver\                 SteamVR driver source (MSVC)
    src\
      device_provider.cpp       creates 2 virtual controllers, opts out physical ones,
                                forwards poses every frame
      controller_device_driver.cpp  input components + skeleton + pose
      hid_input.cpp             reads 045E:0659 HID tunnel, decodes controller packets
      udp_input.cpp             receives finger curls
      takeover_pose.cpp         shared pose storage
    handskeletonsimulation\resources\input\finger_profile.json
    build.bat               cl /LD ... -> output\driver_handskeletonsimulation.dll

  hidprobe\               investigation tools (HID scan/record/analyze)
  sktest\                 standalone skeletal-input test app
```

Deployed driver:

```
D:\program files (x86)\steam\steamapps\common\SteamVR\drivers\handskeletonsimulation\
```

## Protocol notes (verified by capture)

The HMD exposes a 509-byte HID report on `VID_045E PID_0659`.
Controller packets start at **offset 1**:

| offset | meaning |
|---|---|
| 0 | 0x06 = left controller, 0x0E = right controller, 0x17 = status message |
| 1 | button bits: 0x01 stick click, 0x04 menu, 0x08 grip, 0x10 trackpad click, 0x40 trackpad touch |
| 2-4 | thumbstick, 12-bit packed: `x = b2 + ((b3 & 0x0F) << 8)`, `y = (b3 >> 4) + (b4 << 4)`, centre 0x7FF |
| 5 | trigger, 0x00-0xFF |

UDP payload:

```json
{"left": {"curl01": [thumb, index, middle, ring, pinky]},
 "right": {"curl01": [thumb, index, middle, ring, pinky]}}
```

## Troubleshooting

**No fingers move**
Check the driver log at `D:\Program Files (x86)\Steam\logs\vrserver.txt` for
`udp: L=... R=...`. All zeros means MediaPipe sees no hand (raise hands into view).

**Buttons stop working**
Look for `hid: tunnel opened, report len=509`. If it says `tunnel not found`,
the headset USB link is down - replug into a different USB 3.0 port.

**Controllers fight with the virtual hands**
Check for `takeover: physical controller N opted out` in the log.

**Left/right finger data swapped**
The camera image is mirrored, so `UdpInput_GetCurls(1 - handIndex, ...)` is intentional.

**Hands are gigantic / inside your face**
That is the avatar, not the driver.

## Rebuild

```
"C:\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
cd /d C:\Users\machenike\htrack\driver
build.bat
```

then copy `output\driver_handskeletonsimulation.dll` into the deployed `bin\win64`.

## Credits

* Protocol reference: Monado WMR driver (BSL-1.0)
* SteamVR driver skeleton: Valve `handskeletonsimulation` sample
* Hand landmarks: MediaPipe Tasks
