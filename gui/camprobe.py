# -*- coding: utf-8 -*-
"""Probe which capture modes a camera really supports.

Windows' own Camera app uses Media Foundation, while OpenCV's default on
Windows is DirectShow. The same camera can deliver 30 fps in one and 5 fps
in the other, so every candidate mode is tried with several backends and
formats and we keep the fastest combination.

ASCII only on purpose: this module is edited by tools that mangle non-ASCII.
"""
import time

import cv2

CANDIDATES = [(640, 480), (800, 600), (1280, 720), (1920, 1080)]
BACKENDS = [("MSMF", cv2.CAP_MSMF), ("DSHOW", cv2.CAP_DSHOW)]
MEASURE_SECS = 1.2
WARMUP_FRAMES = 3


def _measure(index, w, h, backend_name, backend, mjpg):
    cap = cv2.VideoCapture(index, backend)
    if not cap.isOpened():
        cap.release()
        return None
    try:
        if mjpg:
            cap.set(cv2.CAP_PROP_FOURCC, cv2.VideoWriter_fourcc(*"MJPG"))
        cap.set(cv2.CAP_PROP_FRAME_WIDTH, w)
        cap.set(cv2.CAP_PROP_FRAME_HEIGHT, h)
        cap.set(cv2.CAP_PROP_BUFFERSIZE, 1)

        ok, frame = cap.read()
        if not ok or frame is None:
            return None
        # reject upscaled modes: the requested size must be delivered natively
        if frame.shape[1] != w or frame.shape[0] != h:
            return None

        for _ in range(WARMUP_FRAMES):
            cap.read()

        t0 = time.time()
        frames = 0
        while time.time() - t0 < MEASURE_SECS:
            ok, f = cap.read()
            if not ok or f is None:
                break
            frames += 1
        elapsed = max(time.time() - t0, 1e-6)
        return frames / elapsed
    finally:
        cap.release()


def probe_camera(index, verbose=False):
    """Return [(w, h, best_fps, how), ...] for modes the camera really delivers."""
    results = []
    for w, h in CANDIDATES:
        best = None
        for backend_name, backend in BACKENDS:
            for mjpg in (True, False):
                try:
                    fps = _measure(index, w, h, backend_name, backend, mjpg)
                except Exception:
                    fps = None
                if not fps:
                    continue
                how = "%s%s" % (backend_name, "+MJPG" if mjpg else "")
                if verbose:
                    print("  %dx%d %s -> %.1f fps" % (w, h, how, fps))
                if best is None or fps > best[0]:
                    best = (fps, how)
        if best:
            results.append((w, h, best[0], best[1]))
    return results


def best_mode(results, min_fps=15.0):
    """Pick the highest resolution that still reaches min_fps."""
    usable = [r for r in results if r[2] >= min_fps]
    if usable:
        return max(usable, key=lambda r: (r[0] * r[1], r[2]))
    if results:
        return max(results, key=lambda r: r[2])
    return None


if __name__ == "__main__":
    import sys
    idx = int(sys.argv[1]) if len(sys.argv) > 1 else 0
    res = probe_camera(idx, verbose=True)
    print("---")
    for w, h, fps, how in res:
        print("%dx%d  %.1f fps  (%s)" % (w, h, fps, how))
    b = best_mode(res)
    print("best:", "%dx%d %.0ffps" % (b[0], b[1], b[2]) if b else "none")
