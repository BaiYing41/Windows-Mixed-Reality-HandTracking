# WMR Hand Tracking for VRChat

Camera-based finger tracking injected into SteamVR, **while keeping the physical WMR controllers fully usable**.

```
  Camera ──> MediaPipe 21 landmarks ──> five finger curls
                                            │ UDP 9100
                                            ▼
                                  SteamVR driver (this repo)
                                            │
                  ┌─────────────────────────┴─────────────────────────┐
                  ▼                                                   ▼
        virtual controllers (skeleton + buttons)          physical pads (opted out)
                  │
                  ▼
               VRChat
```

## 1. Daily use

1. Start SteamVR
2. Launch `WMR Hand Tracker.cmd`
3. Pick the real camera in the dropdown (the refresh button rescans)
4. Tick *show preview* and press *start tracking*
5. Put your hands in front of the camera

Closing the preview window stops tracking; the hands stay in their last pose.

## 2. Feature list

| Feature | How it works |
|---|---|
| **Five finger curls** | Landmark angles from MediaPipe, One-Euro filtered |
| **Occlusion hold** | A single-frame jump above 0.5 keeps the previous value until 3 consistent frames arrive |
| **Thumb triple signal** | `max(flexion angle, nearness to pinky base, nearness to middle base)` |
| **Thumb tuning** | Four GUI sliders -> `thumb.cfg` -> driver re-reads it once per second |
| **Touchpad fallback** | Thumb touching the pad forces thumb curl = 1.0 |
| **Trigger fallback** | Trigger past 50% forces index curl = 1.0 |
| **Grip fallback** | Grip pressed forces middle curl = 1.0 |
| **Controller buttons** | Decoded from HID and forwarded into the virtual controllers |
| **Controller pose** | Physical pose matrix copied every frame |
| **Long-press menu -> R** | `SendInput` with scan code opens the VRChat radial menu |
| **Camera** | DirectShow enumeration, MSMF capture (1080p@30), MJPG for high res |

## 3. Button mapping

| Physical control | Driver behaviour | In VRChat |
|---|---|---|
| Trigger | `/input/trigger/value` + forces index | Interact / index curl |
| Grip | `/input/grip/value` + `force` + forces middle | Grab / middle curl |
| Thumbstick | `/input/thumbstick` | Move / turn |
| Touchpad click | `/input/a/click` | Left = mic, right = jump |
| Menu (short) | `/input/b/click` | VRChat B (often ignored in hand-tracking mode) |
| **Menu (hold 0.6 s)** | **taps R** | **opens the radial menu** |
| Windows button | untouched, left to Oasis | double-click passthrough |

## 4. Thumb tuning

Four sliders in the GUI, applied live (the driver polls the file once per second):

| Parameter | Default | Effect |
|---|---|---|
| Base bend | 10° | Metacarpal flexion |
| Base rotation | 5° | Metacarpal swing towards the palm or away |
| Second joint | 110° | MCP |
| Tip joint | 110° | IP |

Config file: `C:\ProgramData\wmr-handtrack\thumb.cfg` (plain text `"a b c d"`).

*Reset* restores `10 5 110 110`.

## 5. Protocol (measured, not guessed)

The headset exposes a 509-byte HID report on `VID_045E PID_0659`; **controller packets start at offset 1**:

| Offset | Meaning |
|---|---|
| 0 | `0x06` left, `0x0E` right, `0x17` status message |
| 1 | Button bits: `0x01` stick click, `0x02` Windows, `0x04` menu, `0x08` grip, `0x10` touchpad click, `0x40` touchpad touch |
| 2-4 | Thumbstick, 12 bit packed: `x = b2 + ((b3 & 0x0F) << 8)`, `y = (b3 >> 4) + (b4 << 4)`, centre `0x7FF` |
| 5 | Trigger `0x00`-`0xFF` |

UDP payload (five values per hand):

```json
{"left": {"curl01": [thumb, index, middle, ring, pinky]}, "right": {...}}
```

## 6. Troubleshooting

Log: `D:\Program Files (x86)\Steam\logs\vrserver.txt`

| Symptom | Check |
|---|---|
| No virtual controllers | Look for `finished adding tracked device with serial number 'MyLeftControllerABC123'`. If missing, `resources\settings\default.vrsettings` is probably absent |
| Hands do not move in game | Look for `udp: L=... R=...`. All zeros means the camera sees no hand |
| Buttons dead | Look for `hid: tunnel opened, report len=509`; `tunnel not found` means the headset USB link is down |
| Controllers fight the virtual ones | The log should show `takeover: physical controller N opted out` |
| Left/right reversed | The camera image is mirrored, so the code swaps with `1 - handIndex`. This is expected |
| No cameras found | The executable must not live on drive D: (measured here: camera access returns 0x80070005) |
| Long-press does nothing | Make sure no text field has focus, and that VRChat has a window |

## 7. Known limitations

1. **The controllers must be paired to the headset, not to the PC.** The headset is the
   device that carries the Bluetooth radio; the controller data travels through it
   (VID_045E / PID_0659). If you pair the controllers to the PC over Bluetooth instead,
   their packets no longer appear on the tunnel and **button forwarding stops working**
   (hand tracking via the camera still works). Pair them back to the headset to fix it.
2. **The HID decode was measured on an Odyssey+**. Other WMR headsets (HP Reverb etc.) use a different controller protocol, so buttons may not work
3. **WMR + Oasis only**. On a non-WMR headset the driver would still opt out the real controllers, killing them - uninstall the driver from the GUI in that case
4. Opted-out physical controllers show up in VRChat as **trackers**; disable trackers in the VRChat settings
5. Camera distance matters a lot; the larger the hand in frame, the better
6. The thumb is driven from one value into three joints, so it cannot express independent joint poses

## 8. Credits

- Protocol reference: Monado WMR driver (BSL-1.0)
- Driver skeleton: Valve `handskeletonsimulation` sample
- Landmarks: MediaPipe Tasks HandLandmarker
