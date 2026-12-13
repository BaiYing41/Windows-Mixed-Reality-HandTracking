# Source Guide

This directory holds every **modifiable source** (~12 MB). The runnable product is the
desktop folder `WMR-HandTracker`; always edit here first.

## 1. Where to change things

| What you want to change | File | Rebuild? |
|---|---|---|
| Thumb amplitude / direction | `driver\src\hand_simulation.cpp` | yes |
| Hardware fallbacks (touchpad/trigger/grip) | `driver\src\controller_device_driver.cpp` | yes |
| HID decode (button bits, offsets) | `driver\src\hid_input.cpp` | yes |
| Long-press menu -> R key | `driver\src\hid_input.cpp` (`TapKeyR`) | yes |
| Takeover / pose forwarding | `driver\src\device_provider.cpp` | yes |
| UDP parsing | `driver\src\udp_input.cpp` | yes |
| Finger curl algorithm | `handtrack\hand_to_udp.py` | no |
| Preview overlay | `handtrack\hand_to_udp.py` | no |
| GUI layout / sliders | `gui\gui.pyw` | no |
| Camera enumeration | `gui\camera_dshow.py` | no |
| Resolution probing | `gui\camprobe.py` | no |

After editing a Python file, copy it into `Desktop\WMR-HandTracker\` at the matching path.

## 2. Parameter reference

### Finger curls (`hand_to_udp.py`)

| Location | Default | Meaning |
|---|---|---|
| `finger_curls` thumb | `max(flex, adduct, near_mid)` | best of three signals |
| `(1.05 - d_pinky) / 0.65` | - | normalised thumb-to-pinky-base distance |
| `(0.95 - d_mid) / 0.55` | - | normalised thumb-to-middle-base distance |
| `> 0.5` / `< 3` | - | occlusion hold threshold and frame count |
| `args.smooth` | 0.4 | exponential smoothing factor |
| `--min-cutoff` / `--beta` | 1.0 / 0.05 | One-Euro filter |

### Thumb driver (`hand_simulation.cpp`)

| Parameter | Default | Meaning |
|---|---|---|
| `g_thumbCfg[0]` base bend | 10 deg | metacarpal swing X |
| `g_thumbCfg[1]` base rotation | 5 deg | metacarpal swing Y (towards the palm) |
| `g_thumbCfg[2]` second joint | 110 deg | proximal swing X |
| `g_thumbCfg[3]` tip joint | 110 deg | distal rotation |

Read at runtime from `C:\ProgramData\wmr-handtrack\thumb.cfg`, refreshed once per second.
The GUI sliders write that file.

### Hardware fallbacks (`controller_device_driver.cpp`)

```cpp
if ( hw.touchpadTouch ) udpCurls[ 0 ] = 1.0f;   // thumb
if ( hw.trigger > 0.5f ) udpCurls[ 1 ] = 1.0f;  // index
if ( hw.grip > 0.5f )    udpCurls[ 2 ] = 1.0f;  // middle
```

### HID decode (`hid_input.cpp`)

| Location | Value | Meaning |
|---|---|---|
| `r[0] == 0x06 / 0x0E` | - | left / right hand |
| `buttons & 0x01` | - | stick click |
| `buttons & 0x04` | - | menu (long-press taps R) |
| `buttons & 0x08` | - | grip |
| `buttons & 0x10` | - | touchpad click |
| `buttons & 0x40` | - | touchpad touch |
| `> 600` | 600 ms | long-press threshold |
| `offset 5` | - | trigger |

### Takeover (`device_provider.cpp`)

| Location | Default | Meaning |
|---|---|---|
| `tick % 30` | 30 frames | how often devices are scanned and opted out |
| serial prefix `"My"` | - | skips our own virtual devices |

## 3. Lessons learned (all burned in during development)

1. **`resources\settings\default.vrsettings` is mandatory.**
   Without it SteamVR logs `attempted to add tracked device with no serial number` and no
   virtual controller appears. The section name is `driver_handskeletonsimulation`, unrelated
   to the display name.

2. **Synthetic key events need a scan code.**
   With only `wVk` filled, VRChat accepts the character into a text field but never fires the
   shortcut (it reads Raw Input). Always set
   `wScan = MapVirtualKeyA(vk, MAPVK_VK_TO_VSC)`.

3. **Never fire `keybd_event` and `PostMessage` together.**
   Both reach the app, so the menu opens and immediately closes. Use one path, and prefer
   `SendInput`.

4. **Sync direction is workspace -> docs.**
   `docs\` is a backup. Copying it back over `src\` overwrote a day of changes once.

5. **The left/right swap is intentional.**
   The camera image is mirrored, so UDP data is read with `1 - handIndex`. Controller pose and
   buttons are *not* swapped.

6. **Executables must not live on drive D:.**
   Measured here: a program on D: gets `0x80070005` when opening the camera; on C: it works.

## 4. Protocol summary

```
509-byte HID report, controller packet starts at offset 1
  [0] 0x06 left / 0x0E right / 0x17 status
  [1] button bits (see table above)
  [2..4] stick, 12 bit: x = b2 + ((b3 & 0x0F) << 8), y = (b3 >> 4) + (b4 << 4)
  [5] trigger 0x00-0xFF

UDP 127.0.0.1:9100
  {"left": {"curl01": [five values 0..1]}, "right": {...}}
```

## 5. Known limitations

1. The HID decode was measured on an Odyssey+; other headset models need a fresh capture
2. The thumb is one value driving three joints, so it cannot express independent joints
3. On non-WMR headsets the driver would wrongly opt out the real controllers; uninstall it
4. Opted-out physical controllers appear in VRChat as trackers
