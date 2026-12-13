# -*- coding: utf-8 -*-
"""hand_to_udp.py - camera -> MediaPipe -> UDP JSON -> SteamVR driver.

Sends five finger curls (thumb, index, middle, ring, pinky) to 127.0.0.1:9100:
    {"left": {"curl01": [t,i,m,r,p]}, "right": {"curl01": [t,i,m,r,p]}}

Usage:
    python hand_to_udp.py               # camera 0, no preview
    python hand_to_udp.py --preview     # with preview window
    python hand_to_udp.py --camera 1    # pick camera
    python hand_to_udp.py --list        # list cameras
"""
import argparse
import json
import math
import os
import socket
import sys
import threading
import time

os.environ.setdefault("MPLCONFIGDIR", os.path.join(os.path.dirname(os.path.abspath(__file__)), ".mplcache"))

import cv2
import numpy as np

import mediapipe as mp
from mediapipe.tasks import python as mp_python
from mediapipe.tasks.python import vision

HERE = os.path.dirname(os.path.abspath(__file__))
MODEL = os.path.join(HERE, "models", "hand_landmarker.task")

# (mcp, pip, tip) for index, middle, ring, pinky
FINGERS = [(5, 6, 8), (9, 10, 12), (13, 14, 16), (17, 18, 20)]

# Landmark connections for the preview overlay: palm plus the thumb and fingers.
HAND_LINKS = [
    (0, 1), (1, 2), (2, 3), (3, 4),                      # thumb
    (0, 5), (5, 6), (6, 7), (7, 8),                      # index
    (5, 9), (9, 10), (10, 11), (11, 12),                 # middle
    (9, 13), (13, 14), (14, 15), (15, 16),               # ring
    (13, 17), (17, 18), (18, 19), (19, 20),              # pinky
    (0, 17),                                             # palm base
]


class OneEuro:
    """One-Euro filter: low jitter when still, low lag when moving fast.

    Based on Casiez, Roussel & Vogel (CHI 2012).
    """

    def __init__(self, min_cutoff=1.0, beta=0.05, d_cutoff=1.0):
        self.min_cutoff = float(min_cutoff)
        self.beta = float(beta)
        self.d_cutoff = float(d_cutoff)
        self.x_prev = None
        self.dx_prev = 0.0
        self.t_prev = None

    @staticmethod
    def _alpha(cutoff, dt):
        tau = 1.0 / (2.0 * math.pi * cutoff)
        return 1.0 / (1.0 + tau / dt)

    def __call__(self, x, t):
        if self.x_prev is None:
            self.x_prev = x
            self.t_prev = t
            return x
        dt = t - self.t_prev
        if dt <= 0.0:
            return self.x_prev
        dx = (x - self.x_prev) / dt
        ad = self._alpha(self.d_cutoff, dt)
        dx_hat = ad * dx + (1.0 - ad) * self.dx_prev
        cutoff = self.min_cutoff + self.beta * abs(dx_hat)
        a = self._alpha(cutoff, dt)
        x_hat = a * x + (1.0 - a) * self.x_prev
        self.x_prev = x_hat
        self.dx_prev = dx_hat
        self.t_prev = t
        return x_hat


def angle_at(a, b, c):
    """Angle at joint b, in degrees. 180 = straight."""
    ba = np.array([a[0] - b[0], a[1] - b[1]])
    bc = np.array([c[0] - b[0], c[1] - b[1]])
    n1, n2 = np.linalg.norm(ba), np.linalg.norm(bc)
    if n1 < 1e-6 or n2 < 1e-6:
        return 180.0
    cos = np.clip(np.dot(ba, bc) / (n1 * n2), -1.0, 1.0)
    return float(np.degrees(np.arccos(cos)))


def finger_curls(lm):
    """21 landmarks -> 5 curls: thumb, index, middle, ring, pinky (0..1)."""
    pts = [(p.x, p.y) for p in lm]
    out = []
    # thumb: angle at MCP(2) formed by CMC(1) and TIP(4)
    # thumb range is smaller than fingers (~130 deg at full fist vs ~90),
    # so divide by 55 instead of 90 to reach 1.0
    ang_t = angle_at(pts[1], pts[2], pts[4])
    # Thumb uses the same linear mapping as the other fingers. The driver
    # distributes this single value over the three thumb joints
    # (25 deg metacarpal / 100 deg proximal / 110 deg distal at full curl).
    flex = float(np.clip((180.0 - ang_t) / 90.0, 0.0, 1.0))
    # Flexion alone misses thumb adduction (reaching across the palm to the
    # pinky base), which barely changes the joint angle. Also measure how
    # close the thumb tip gets to the pinky MCP, normalised by hand length.
    hand_len = max(float(np.hypot(pts[0][0] - pts[9][0], pts[0][1] - pts[9][1])), 1e-6)
    d_pinky = float(np.hypot(pts[4][0] - pts[17][0], pts[4][1] - pts[17][1])) / hand_len
    adduct = float(np.clip((1.05 - d_pinky) / 0.65, 0.0, 1.0))
    # Resting the thumb on the middle finger (typical grip pose) barely
    # shortens the pinky distance, so add a nearness term for it too.
    d_mid = float(np.hypot(pts[4][0] - pts[9][0], pts[4][1] - pts[9][1])) / hand_len
    near_mid = float(np.clip((0.95 - d_mid) / 0.55, 0.0, 1.0))
    out.append(max(flex, adduct, near_mid))
    for mcp, pip, tip in FINGERS:
        ang = angle_at(pts[mcp], pts[pip], pts[tip])
        out.append(float(np.clip((180.0 - ang) / 90.0, 0.0, 1.0)))
    return out


class Camera:
    """Capture thread that keeps only the newest frame."""

    def __init__(self, index, cap_w=640, cap_h=480):
        # Media Foundation gives much higher frame rates than DirectShow on
        # Windows (measured: MSMF 30 fps vs DSHOW 21 fps at 1080p).
        self.cap = cv2.VideoCapture(index, cv2.CAP_MSMF)
        if not self.cap.isOpened():
            self.cap = cv2.VideoCapture(index, cv2.CAP_DSHOW)
        if not self.cap.isOpened():
            self.cap = cv2.VideoCapture(index)
        if not self.cap.isOpened():
            raise RuntimeError("cannot open camera %d" % index)
        self.cap.set(cv2.CAP_PROP_BUFFERSIZE, 1)
        # High resolutions need MJPG, otherwise USB bandwidth caps the frame rate.
        if cap_w >= 1280:
            self.cap.set(cv2.CAP_PROP_FOURCC, cv2.VideoWriter_fourcc(*"MJPG"))
        self.cap.set(cv2.CAP_PROP_FRAME_WIDTH, cap_w)
        self.cap.set(cv2.CAP_PROP_FRAME_HEIGHT, cap_h)
        aw = int(self.cap.get(cv2.CAP_PROP_FRAME_WIDTH))
        ah = int(self.cap.get(cv2.CAP_PROP_FRAME_HEIGHT))
        afps = self.cap.get(cv2.CAP_PROP_FPS)
        print("capture: requested %dx%d -> actual %dx%d @ %.0f fps" % (cap_w, cap_h, aw, ah, afps))
        self._lock = threading.Lock()
        self._frame, self._seq, self._run = None, 0, True
        threading.Thread(target=self._loop, daemon=True).start()

    def _loop(self):
        while self._run:
            ok, f = self.cap.read()
            if ok:
                with self._lock:
                    self._frame, self._seq = f, self._seq + 1
            else:
                time.sleep(0.01)

    def read(self):
        with self._lock:
            return (None, 0) if self._frame is None else (self._frame.copy(), self._seq)

    def stop(self):
        self._run = False
        self.cap.release()


def list_cameras(limit=4):
    found = 0
    for i in range(limit):
        cap = cv2.VideoCapture(i, cv2.CAP_DSHOW)
        if not cap.isOpened():
            cap.release()
            cap = cv2.VideoCapture(i)
        if cap.isOpened():
            ok, f = cap.read()
            if ok and f is not None:
                print("  [%d] %dx%d OK" % (i, f.shape[1], f.shape[0]))
                found += 1
        cap.release()
    print("total %d cameras" % found)
    return found


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--camera", type=int, default=0)
    ap.add_argument("--port", type=int, default=9100)
    ap.add_argument("--host", default="127.0.0.1")
    ap.add_argument("--list", action="store_true")
    ap.add_argument("--preview", action="store_true")
    ap.add_argument("--width", type=int, default=320, help="inference width")
    ap.add_argument("--capture-width", type=int, default=640, help="camera capture width")
    ap.add_argument("--capture-height", type=int, default=480, help="camera capture height")
    ap.add_argument("--smooth", type=float, default=0.4)
    ap.add_argument("--euro", type=int, default=1, help="1 = One-Euro filter, 0 = simple EMA")
    ap.add_argument("--min-cutoff", type=float, default=1.0, help="One-Euro min cutoff (Hz), lower = smoother")
    ap.add_argument("--thumb-open", type=float, default=0.50, help="thumb reading with an open palm (mapped to 0)")
    ap.add_argument("--thumb-closed", type=float, default=1.00, help="thumb reading with a full fist (mapped to 1)")
    ap.add_argument("--beta", type=float, default=0.05, help="One-Euro speed coefficient, higher = less lag")
    args = ap.parse_args()

    try:
        sys.stdout.reconfigure(line_buffering=True)
    except Exception:
        pass

    if args.list:
        return 0 if list_cameras() else 1

    if not os.path.exists(MODEL):
        print("[error] missing model: %s" % MODEL, file=sys.stderr)
        return 2

    base = mp_python.BaseOptions(model_asset_path=MODEL)
    opts = vision.HandLandmarkerOptions(
        base_options=base,
        running_mode=vision.RunningMode.VIDEO,
        num_hands=2,
        min_hand_detection_confidence=0.4,
        min_hand_presence_confidence=0.4,
        min_tracking_confidence=0.4,
    )

    try:
        cam = Camera(args.camera, args.capture_width, args.capture_height)
    except RuntimeError as e:
        print("[error] %s" % e, file=sys.stderr)
        return 2

    sock = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    smooth = {0: [0.0] * 5, 1: [0.0] * 5}
    curl_prev = {0: [0.0] * 5, 1: [0.0] * 5}
    curl_hold = {0: [0] * 5, 1: [0] * 5}
    use_euro = bool(args.euro)
    euro = {0: [OneEuro(args.min_cutoff, args.beta) for _ in range(5)],
            1: [OneEuro(args.min_cutoff, args.beta) for _ in range(5)]}
    last_seen = {0: 0.0, 1: 0.0}
    t0 = time.time()
    frames = 0
    last_seq = -1
    print("camera %d -> udp://%s:%d" % (args.camera, args.host, args.port))
    print("press Q to quit" if args.preview else "Ctrl+C to quit")

    with vision.HandLandmarker.create_from_options(opts) as lander:
        while True:
            frame, seq = cam.read()
            if frame is None:
                time.sleep(0.005)
                continue
            if seq == last_seq:
                time.sleep(0.002)
                continue
            last_seq = seq

            view = cv2.flip(frame, 1)
            h, w = view.shape[:2]
            scale = args.width / float(w)
            small = cv2.resize(view, (args.width, int(h * scale)), interpolation=cv2.INTER_AREA)
            mp_img = mp.Image(image_format=mp.ImageFormat.SRGB,
                              data=cv2.cvtColor(small, cv2.COLOR_BGR2RGB))

            ts = int((time.time() - t0) * 1000)
            res = lander.detect_for_video(mp_img, ts)
            now = time.time()

            for i, lm in enumerate(res.hand_landmarks or []):
                label = "Right"
                if res.handedness and i < len(res.handedness):
                    label = res.handedness[i][0].category_name
                idx = 0 if label == "Left" else 1
                c = finger_curls(lm)
                # Occlusion makes MediaPipe jump a single landmark across the hand.
                # If one finger changes by more than 0.5 in a single frame, keep the
                # previous value until the new one stays consistent for 3 frames.
                for _fi in range(5):
                    if abs(c[_fi] - curl_prev[idx][_fi]) > 0.5 and curl_hold[idx][_fi] < 3:
                        curl_hold[idx][_fi] += 1
                        c[_fi] = curl_prev[idx][_fi]
                    else:
                        curl_hold[idx][_fi] = 0
                    curl_prev[idx][_fi] = c[_fi]
                # calibrate thumb: an open palm is not zero on MediaPipe
                span = max(args.thumb_closed - args.thumb_open, 0.01)
                c[0] = float(np.clip((c[0] - args.thumb_open) / span, 0.0, 1.0))
                if use_euro:
                    flt = euro[idx]
                    if now - last_seen[idx] > 0.4:
                        # hand was lost: restart the filters, stale state would drag
                        flt = [OneEuro(args.min_cutoff, args.beta) for _ in range(5)]
                        euro[idx] = flt
                    smooth[idx] = [f(v, now) for f, v in zip(flt, c)]
                else:
                    a = args.smooth
                    smooth[idx] = [a * o + (1 - a) * n for o, n in zip(smooth[idx], c)]
                last_seen[idx] = now

                if args.preview:
                    hh, ww = view.shape[:2]
                pts = [(int(p.x * ww), int(p.y * hh)) for p in lm]
                # skeleton lines, palm included
                for a_i, b_i in HAND_LINKS:
                    cv2.line(view, pts[a_i], pts[b_i], (60, 200, 60), 2, cv2.LINE_AA)
                # joints
                for k, p in enumerate(pts):
                    if k == 0:
                        cv2.circle(view, p, 6, (0, 255, 255), -1)
                    elif k in (5, 9, 13, 17):
                        cv2.circle(view, p, 4, (255, 200, 0), -1)
                    elif k in (1, 2, 3, 4):
                        col = (255, 0, 255) if smooth[idx][0] > 0.5 else (0, 255, 255)
                        cv2.circle(view, p, 4, col, -1)
                    else:
                        finger = (k - 5) // 4
                        col = (0, 255, 0) if smooth[idx][finger + 1] > 0.5 else (0, 200, 200)
                        cv2.circle(view, p, 3, col, -1)
                    txt = "%s: " % label + " ".join("%.2f" % v for v in smooth[idx])
                    cv2.putText(view, txt, (10, 25 + 25 * i), cv2.FONT_HERSHEY_SIMPLEX,
                                0.55, (0, 255, 255), 2)

                    # thumb landmarks: CMC(1) MCP(2) IP(3) TIP(4)
                    tcol = (255, 0, 255) if smooth[idx][0] > 0.5 else (0, 255, 255)
                    for k in (1, 2, 3, 4):
                        p = lm[k]
                        cv2.circle(view, (int(p.x * ww), int(p.y * hh)), 4, tcol, -1)
                    cv2.putText(view, "thumb %.2f" % smooth[idx][0], (10, 25 + 25 * (i + 1)),
                                cv2.FONT_HERSHEY_SIMPLEX, 0.55, tcol, 2)

            for idx in (0, 1):
                if now - last_seen[idx] > 0.4:
                    smooth[idx] = [0.0] * 5

            pkt = {
                "left": {"curl01": [round(v, 3) for v in smooth[0]]},
                "right": {"curl01": [round(v, 3) for v in smooth[1]]},
            }
            sock.sendto(json.dumps(pkt).encode("utf-8"), (args.host, args.port))

            frames += 1
            if args.preview:
                fps = frames / max(1e-6, time.time() - t0)
                cv2.putText(view, "%.1f fps | hands %d" % (fps, len(res.hand_landmarks or [])),
                            (10, view.shape[0] - 10), cv2.FONT_HERSHEY_SIMPLEX, 0.6, (0, 255, 0), 2)
                cv2.imshow("hand_to_udp (Q to quit)", view)
                if cv2.waitKey(1) & 0xFF in (ord("q"), 27):
                    break
            elif frames % 120 == 0:
                print("  %.1f fps  L=%s R=%s" % (frames / (time.time() - t0),
                                                [round(v, 2) for v in smooth[0]],
                                                [round(v, 2) for v in smooth[1]]))

    cam.stop()
    sock.close()
    cv2.destroyAllWindows()
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main())
    except KeyboardInterrupt:
        print("\nstopped")
