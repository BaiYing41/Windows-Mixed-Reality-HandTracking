# -*- coding: utf-8 -*-
"""WMR 手追启动器（tkinter，无第三方依赖）"""
import json
import os
import shutil
import subprocess
import sys
import tkinter as tk
from tkinter import filedialog, messagebox, ttk

APP_TITLE = "WMR 手追启动器"
DRIVER_NAME = "wmr_headtrackers"
DRIVER_DLL = "driver_wmr_headtrackers.dll"
HERE = os.path.dirname(os.path.abspath(__file__))

IW_VALUES = {
    "低（256，更流畅）": "256",
    "中（320，推荐）": "320",
    "高（416，更精确）": "416",
}


def find_steamvr():
    candidates = []
    try:
        import winreg
        for hive, key in ((winreg.HKEY_CURRENT_USER, r"Software\Valve\Steam"),
                          (winreg.HKEY_LOCAL_MACHINE, r"SOFTWARE\WOW6432Node\Valve\Steam")):
            try:
                with winreg.OpenKey(hive, key) as k:
                    candidates.append(winreg.QueryValueEx(k, "SteamPath")[0])
            except OSError:
                pass
    except Exception:
        pass

    for base in list(candidates):
        vdf = os.path.join(base, "steamapps", "libraryfolders.vdf")
        if os.path.exists(vdf):
            try:
                with open(vdf, "r", encoding="utf-8", errors="ignore") as f:
                    for line in f:
                        line = line.strip()
                        if '"path"' in line:
                            candidates.append(line.split('"')[3].replace("\\\\", "\\"))
            except Exception:
                pass

    candidates += [r"C:\Program Files (x86)\Steam", r"D:\program files (x86)\steam",
                   r"C:\Program Files\Steam", r"E:\Steam", r"F:\Steam"]

    seen = set()
    for c in candidates:
        if not c or c in seen:
            continue
        seen.add(c)
        vr = os.path.join(c, "steamapps", "common", "SteamVR")
        if os.path.isdir(vr):
            return os.path.abspath(vr)
    return None


def find_python():
    for p in (os.path.join(HERE, "runtime", "python", "python.exe"),
              os.path.join(HERE, "..", "runtime", "python", "python.exe"),
              r"C:\Users\machenike\htrack\venv\Scripts\python.exe"):
        if os.path.exists(p):
            return os.path.abspath(p)
    return sys.executable


def hand_script():
    for p in (os.path.join(HERE, "handtrack", "hand_to_udp.py"),
              os.path.join(HERE, "hand_to_udp.py")):
        if os.path.exists(p):
            return os.path.abspath(p)
    return None


class App:
    def __init__(self, root):
        self.root = root
        self.proc = None
        self.steamvr = find_steamvr()
        self.python = find_python()
        self.script = hand_script()

        root.title(APP_TITLE)
        root.geometry("900x660")
        root.resizable(True, True)

        frm = ttk.Frame(root, padding=12)
        frm.pack(fill="both", expand=True)

        ttk.Label(frm, text="SteamVR 目录：").grid(row=0, column=0, sticky="w")
        self.lbl_vr = ttk.Label(frm, text=self.steamvr or "未找到",
                                foreground="green" if self.steamvr else "red")
        self.lbl_vr.grid(row=0, column=1, columnspan=2, sticky="w", padx=6)
        ttk.Button(frm, text="手动选择", width=10, command=self.browse_steamvr).grid(row=0, column=3)

        ttk.Label(frm, text="驱动状态：").grid(row=1, column=0, sticky="w", pady=(8, 0))
        self.lbl_drv = ttk.Label(frm, text="")
        self.lbl_drv.grid(row=1, column=1, columnspan=2, sticky="w", padx=6, pady=(8, 0))

        box = ttk.LabelFrame(frm, text="驱动管理", padding=8)
        box.grid(row=2, column=0, columnspan=4, sticky="ew", pady=(12, 4))
        ttk.Button(box, text="安装 / 更新驱动", width=16, command=self.install_driver).pack(side="left")
        ttk.Button(box, text="卸载驱动", width=12, command=self.remove_driver).pack(side="left", padx=6)
        ttk.Button(box, text="重启 SteamVR", width=14, command=self.restart_steamvr).pack(side="left")

        box2 = ttk.LabelFrame(frm, text="手追控制", padding=8)
        box2.grid(row=3, column=0, columnspan=4, sticky="ew", pady=4)

        ttk.Label(box2, text="摄像头：").pack(side="left")
        self.var_cam = tk.StringVar()
        self.cb_cam = ttk.Combobox(box2, textvariable=self.var_cam, width=13, state="readonly")
        self.cb_cam.pack(side="left", padx=4)
        ttk.Button(box2, text="刷新", width=6, command=self.scan_cameras).pack(side="left")

        ttk.Label(box2, text="分辨率：").pack(side="left", padx=(10, 0))
        self.var_res = tk.StringVar(value="640x480")
        self.cb_res = ttk.Combobox(box2, textvariable=self.var_res, width=16, state="readonly",
                                   values=["640x480", "800x600", "1280x720", "1920x1080"])
        self.cb_res.pack(side="left", padx=2)
        ttk.Button(box2, text="自动检测", width=8, command=self.auto_detect).pack(side="left", padx=2)

        ttk.Label(box2, text="识别精度：").pack(side="left", padx=(8, 0))
        self.var_iw = tk.StringVar(value="中（320，推荐）")
        ttk.Combobox(box2, textvariable=self.var_iw, width=15, state="readonly",
                     values=list(IW_VALUES.keys())).pack(side="left", padx=2)

        self.var_preview = tk.BooleanVar(value=True)
        ttk.Checkbutton(box2, text="显示画面", variable=self.var_preview).pack(side="left", padx=(8, 0))
        self.btn_start = ttk.Button(box2, text="开始追踪", width=12, command=self.toggle_tracking)
        self.btn_start.pack(side="left", padx=8)

        thumb = ttk.LabelFrame(frm, text="拇指调节（需要驱动已安装）", padding=8)
        thumb.grid(row=4, column=0, columnspan=4, sticky="ew", pady=4)
        self.thumb_vars = []
        specs = [("根部弯曲", 0, 80, 10),
                 ("根部旋转", -90, 90, 5),
                 ("第二节弯曲", 0, 180, 110),
                 ("指尖弯曲", 0, 180, 110)]
        for ci, (name, lo, hi, default) in enumerate(specs):
            ttk.Label(thumb, text=name, width=10).grid(row=ci // 2, column=(ci % 2) * 3, sticky="w", pady=2)
            var = tk.DoubleVar(value=default)
            self.thumb_vars.append(var)
            ttk.Scale(thumb, from_=lo, to=hi, variable=var, length=130,
                      command=lambda _v: self.apply_thumb()).grid(row=ci // 2, column=(ci % 2) * 3 + 1, padx=4)
            ttk.Label(thumb, textvariable=var, width=6).grid(row=ci // 2, column=(ci % 2) * 3 + 2, sticky="w")
        ttk.Button(thumb, text="应用", width=8, command=self.apply_thumb).grid(row=0, column=6, rowspan=2, padx=8)
        ttk.Button(thumb, text="重置默认", width=10, command=self.reset_thumb).grid(row=0, column=7, rowspan=2)
        self.load_thumb_cfg()
        self.log = tk.Text(frm, height=12, wrap="word")
        self.log.grid(row=5, column=0, columnspan=4, sticky="ew", pady=(10, 0))

        self.refresh()
        self.root.protocol("WM_DELETE_WINDOW", self.on_close)

    def say(self, msg):
        self.log.insert("end", msg + "\n")
        self.log.see("end")

    def driver_dir(self):
        return os.path.join(self.steamvr, "drivers", DRIVER_NAME) if self.steamvr else None

    def refresh(self):
        if not self.steamvr:
            self.lbl_drv.config(text="未找到 SteamVR", foreground="red")
            return
        d = self.driver_dir()
        dll = os.path.join(d, "bin", "win64", DRIVER_DLL) if d else None
        if dll and os.path.exists(dll):
            self.lbl_drv.config(text="已安装", foreground="green")
        else:
            self.lbl_drv.config(text="未安装", foreground="red")

    def browse_steamvr(self):
        p = filedialog.askdirectory(title="请选择 SteamVR 文件夹")
        if p:
            self.steamvr = os.path.abspath(p)
            self.lbl_vr.config(text=self.steamvr, foreground="green")
            self.refresh()

    def scan_cameras(self):
        # Fast path: DirectShow enumeration, no device is opened.
        try:
            from camera_dshow import list_cameras
            labels = ["%d: %s" % (i, n) for i, n in list_cameras()]
            if labels:
                self.cb_cam["values"] = labels
                if not self.var_cam.get():
                    self.var_cam.set(labels[0])
                self.say("检测到 %d 个摄像头：%s" % (len(labels), "，".join(labels)))
                return
        except Exception as e:
            self.say("DirectShow 枚举失败，改用兼容模式（%s）" % e)
        code = (
            "import cv2\n"
            "out=[]\n"
            "for i in range(4):\n"
            "    c=cv2.VideoCapture(i,cv2.CAP_DSHOW)\n"
            "    if not c.isOpened():\n"
            "        c.release(); c=cv2.VideoCapture(i)\n"
            "    if c.isOpened():\n"
            "        ok,f=c.read()\n"
            "        if ok and f is not None:\n"
            "            out.append('%d: %dx%d'%(i,f.shape[1],f.shape[0]))\n"
            "    c.release()\n"
            "print('|'.join(out))\n"
        )
        try:
            r = subprocess.run([self.python, "-c", code], capture_output=True, text=True, timeout=40)
            raw = (r.stdout or "").strip()
            labels = [s for s in raw.split("|") if ":" in s]
            self.cb_cam["values"] = labels
            if labels and not self.var_cam.get():
                self.var_cam.set(labels[0])
            if labels:
                self.say("检测到 %d 个摄像头：%s" % (len(labels), "，".join(labels)))
            else:
                self.say("没有检测到摄像头（若程序在 D 盘，请移到 C 盘再试）")
        except Exception as e:
            self.say("摄像头检测失败：%s" % e)

    def selected_camera(self):
        v = self.var_cam.get()
        return v.split(":")[0].strip() if v else "0"

    def auto_detect(self):
        """Measure which modes the selected camera really delivers and pick one."""
        try:
            import camprobe
        except Exception as e:
            self.say("探测模块不可用：%s" % e)
            return
        idx = int(self.selected_camera())
        self.say("正在检测摄像头 %d 支持的分辨率（约 5 秒）…" % idx)
        self.root.update_idletasks()
        try:
            results = camprobe.probe_camera(idx)
        except Exception as e:
            self.say("检测失败：%s" % e)
            return
        if not results:
            self.say("该摄像头没有返回任何可用分辨率（可能被其他程序占用）")
            return
        labels = ["%dx%d (%dfps)" % (w, h, round(fps)) for w, h, fps in results]
        self.cb_res["values"] = labels
        best = camprobe.best_mode(results)
        if best:
            self.var_res.set("%dx%d (%dfps)" % (best[0], best[1], round(best[2])))
            self.say("支持：" + "，".join(labels))
            self.say("已选择 %dx%d（实测 %.0f fps）" % (best[0], best[1], best[2]))

    def thumb_cfg_path(self):
        return r"C:\ProgramData\wmr-handtrack\thumb.cfg"

    def load_thumb_cfg(self):
        try:
            with open(self.thumb_cfg_path(), "r", encoding="ascii") as fh:
                vals = [float(x) for x in fh.read().split()[:4]]
            if len(vals) == 4:
                for var, v in zip(self.thumb_vars, vals):
                    var.set(v)
        except Exception:
            pass

    def apply_thumb(self):
        try:
            os.makedirs(os.path.dirname(self.thumb_cfg_path()), exist_ok=True)
            vals = [round(v.get(), 1) for v in self.thumb_vars]
            with open(self.thumb_cfg_path(), "w", encoding="ascii") as fh:
                fh.write("%.1f %.1f %.1f %.1f" % tuple(vals))
            self.say("拇指参数已保存：%s（驱动 1 秒内生效）" % " ".join(str(v) for v in vals))
        except Exception as e:
            self.say("保存拇指参数失败：%s" % e)

    def reset_thumb(self):
        defaults = [10.0, 5.0, 110.0, 110.0]
        for var, v in zip(self.thumb_vars, defaults):
            var.set(v)
        self.apply_thumb()
        self.say("拇指参数已重置为默认值：10 / 5 / 110 / 110")

    def install_driver(self):
        if not self.steamvr:
            messagebox.showerror(APP_TITLE, "没有找到 SteamVR 目录。")
            return
        src = os.path.join(HERE, "driver")
        if not os.path.isdir(src):
            messagebox.showerror(APP_TITLE, "程序旁边的 driver 文件夹不存在。")
            return
        dst = self.driver_dir()
        try:
            os.makedirs(os.path.join(dst, "bin", "win64"), exist_ok=True)
            manifest = {"alwaysActivate": True, "name": DRIVER_NAME,
                        "directory": "", "resourceOnly": False, "hmd_presence": []}
            with open(os.path.join(dst, "driver.vrdrivermanifest"), "w", encoding="utf-8") as f:
                json.dump(manifest, f, indent=2)
            shutil.copy2(os.path.join(src, DRIVER_DLL), os.path.join(dst, "bin", "win64", DRIVER_DLL))
            for sub in ("resources", "bin"):
                s = os.path.join(src, sub)
                if os.path.isdir(s):
                    shutil.copytree(s, os.path.join(dst, sub), dirs_exist_ok=True)
            self.say("驱动已安装 -> %s" % dst)
            self.say("请点「重启 SteamVR」使其生效。")
            self.refresh()
        except Exception as e:
            self.say("安装失败：%s" % e)

    def remove_driver(self):
        d = self.driver_dir()
        if not d or not os.path.isdir(d):
            self.say("没有找到已安装的驱动目录，无需卸载。")
            return
        # Safety 1: the folder must actually be our driver.
        dll = os.path.join(d, "bin", "win64", DRIVER_DLL)
        if not os.path.exists(dll):
            self.say("该目录里没有 %s，判定不是本驱动，已取消卸载。" % DRIVER_DLL)
            self.say("目录：%s" % d)
            return
        # Safety 2: explicit confirmation with the exact path shown.
        if not messagebox.askyesno(APP_TITLE, "确定要删除下面的驱动目录吗？\n\n%s\n\n只会删除这一个文件夹，其他驱动不受影响。" % d):
            self.say("已取消卸载。")
            return
        try:
            shutil.rmtree(d)
            self.say("驱动已卸载：%s" % d)
            self.say("请重启 SteamVR 使其生效。")
            self.refresh()
        except Exception as e:
            self.say("卸载失败：%s" % e)

    def restart_steamvr(self):
        if not self.steamvr:
            return
        for exe in ("vrserver.exe", "vrmonitor.exe", "vrdashboard.exe", "vrcompositor.exe", "vrwebhelper.exe"):
            subprocess.run(["taskkill", "/F", "/IM", exe], capture_output=True)
        path = os.path.join(self.steamvr, "bin", "win64", "vrstartup.exe")
        if os.path.exists(path):
            subprocess.Popen([path], cwd=os.path.dirname(path))
            self.say("SteamVR 正在重启…")

    def toggle_tracking(self):
        if self.proc and self.proc.poll() is None:
            self.proc.terminate()
            self.proc = None
            self.btn_start.config(text="开始追踪")
            self.say("已停止手追。")
            return
        if not self.script or not os.path.exists(self.script):
            messagebox.showerror(APP_TITLE, "找不到 hand_to_udp.py。")
            return
        res = self.var_res.get().split(" ")[0].split("x")
        iw = IW_VALUES.get(self.var_iw.get(), "320")
        cmd = [self.python, self.script,
               "--camera", self.selected_camera(),
               "--capture-width", res[0],
               "--capture-height", res[1],
               "--width", iw]
        if self.var_preview.get():
            cmd.append("--preview")
        try:
            self.proc = subprocess.Popen(cmd, cwd=os.path.dirname(self.script))
            self.btn_start.config(text="停止追踪")
            self.say("已开始手追：摄像头 %s，分辨率 %s，识别精度 %s，预览%s" % (
                self.selected_camera(), self.var_res.get(), self.var_iw.get(),
                "开" if self.var_preview.get() else "关"))
        except Exception as e:
            self.say("启动失败：%s" % e)

    def on_close(self):
        if self.proc and self.proc.poll() is None:
            self.proc.terminate()
        self.root.destroy()


def main():
    root = tk.Tk()
    App(root)
    root.mainloop()


if __name__ == "__main__":
    main()
