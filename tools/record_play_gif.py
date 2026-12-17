#!/usr/bin/env python3
"""Play PelicanBike in QEMU (WHPX, headless) via QMP and record a gameplay GIF.

The script boots the same OVMF + FAT image used by Run-PelicanQemu.ps1, waits
for PELICANREADY in the serial log, then drives a short keyboard session:
hide help -> speed up to 150% -> pause -> resume -> back to 100% -> reset ->
show help -> hide help -> quit. Frames are captured with QMP screendump (PPM)
at a fixed cadence, with per-frame timestamps recorded in manifest.json.

Outputs (under run_logs/play_<stamp>/):
  frames/f_0000.ppm ...
  manifest.json (frame timestamps, key events, serial log path)
  serial.log
"""
import argparse
import json
import os
import shutil
import socket
import subprocess
import sys
import time
from pathlib import Path

QEMU = r"C:\Program Files\qemu\qemu-system-x86_64.exe"
ROOT = Path(__file__).resolve().parents[1]


class Qmp:
    def __init__(self, port):
        self.sock = None
        self.rf = None
        for _ in range(60):
            try:
                self.sock = socket.create_connection(("127.0.0.1", port), timeout=2)
                break
            except OSError:
                time.sleep(0.25)
        if self.sock is None:
            raise RuntimeError("cannot connect to QMP")
        self.rf = self.sock.makefile("r", encoding="utf-8", newline="\n")
        greeting = json.loads(self.rf.readline())
        if "QMP" not in greeting:
            raise RuntimeError("bad QMP greeting")
        self.call("qmp_capabilities")

    def call(self, cmd, args=None):
        self.sock.sendall(json.dumps({"execute": cmd, "arguments": args or {}}).encode() + b"\n")
        while True:
            line = self.rf.readline()
            if not line:
                raise ConnectionError("QMP closed")
            msg = json.loads(line)
            if msg.get("event"):
                continue
            if msg.get("error"):
                raise RuntimeError(f"QMP {cmd}: {msg['error']}")
            return msg.get("return")

    def key(self, qcode, hold_ms=70):
        self.call("send-key", {"keys": [{"type": "qcode", "data": qcode}], "hold-time": hold_ms})


def wait_ready(serial_path, timeout=40.0):
    t0 = time.time()
    while time.time() - t0 < timeout:
        try:
            txt = Path(serial_path).read_text(encoding="utf-8", errors="replace")
            if "PELICANREADY" in txt:
                return True
        except OSError:
            pass
        time.sleep(0.15)
    return False


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=4581)
    ap.add_argument("--interval", type=float, default=0.085, help="target capture cadence (s)")
    ap.add_argument("--accel", default="whpx")
    ap.add_argument("--out-root", default=str(ROOT / "run_logs"))
    ap.add_argument("--mode", default="", help="optional -m WxH appended to startup.nsh")
    ap.add_argument("--width", type=int, default=1280)
    ap.add_argument("--height", type=int, default=720)
    args = ap.parse_args()

    stamp = time.strftime("%Y%m%d_%H%M%S")
    work = Path(args.out_root) / f"play_{stamp}"
    frames = work / "frames"
    frames.mkdir(parents=True, exist_ok=True)
    serial = work / "serial.log"
    stderr = work / "stderr.log"
    stdout = work / "stdout.log"
    temp_img = Path(os.environ.get("TEMP", str(work))) / f"pelican_play_{stamp}.img"
    shutil.copyfile(ROOT / "qemu_disk.img", temp_img)

    # optional startup.nsh override in a scratch FAT dir is avoided: default mode is 1280x720
    qemu_args = [
        QEMU, "-m", "1024", "-vga", "std", "-net", "none", "-accel", args.accel,
        "-display", "none",
        "-serial", f"file:{serial}",
        "-qmp", f"tcp:127.0.0.1:{args.port},server,nowait",
        "-drive", f"if=pflash,format=raw,readonly=on,file={ROOT / 'firmware' / 'OVMF_CODE.fd'}",
        "-drive", f"format=raw,file={temp_img},cache=directsync",
    ]
    err_f = open(stderr, "wb")
    out_f = open(stdout, "wb")
    proc = subprocess.Popen(qemu_args, stdout=out_f, stderr=err_f)
    qmp = None
    manifest = {"frames": [], "events": [], "interval": args.interval, "work": str(work)}
    try:
        if not wait_ready(serial, 45):
            raise RuntimeError("PELICANREADY not seen in serial log")
        qmp = Qmp(args.port)
        time.sleep(0.25)
        t0 = time.monotonic()

        # (time offset, qcode, label)
        schedule = [
            (0.00, "h", "hide help"),
            (1.90, "equal", "speed +25% -> 125%"),
            (2.05, "equal", "speed +25% -> 150%"),
            (3.55, "spc", "pause"),
            (4.85, "spc", "resume"),
            (4.95, "minus", "speed -25% -> 125%"),
            (5.05, "minus", "speed -25% -> 100%"),
            (5.20, "r", "reset time/speed"),
            (7.10, "h", "show help"),
            (7.95, "h", "hide help"),
        ]
        end_at = 8.35
        idx = 0
        k = 0
        expected_min = args.width * args.height * 3 + 8
        cap_ms = []

        while True:
            now = time.monotonic() - t0
            if now >= end_at:
                break
            # fire due keys
            while k < len(schedule) and schedule[k][0] <= now:
                due, code, label = schedule[k]
                qmp.key(code)
                manifest["events"].append({"t": round(time.monotonic() - t0, 3), "key": code, "label": label})
                k += 1
                now = time.monotonic() - t0
                if now >= end_at:
                    break
            if now >= end_at:
                break

            ts = time.monotonic() - t0
            ppm = frames / f"f_{idx:04d}.ppm"
            tc0 = time.monotonic()
            qmp.call("screendump", {"filename": str(ppm)})
            # QEMU writes PPM asynchronously; wait for the full 24-bit payload
            ok = False
            for _ in range(400):
                try:
                    if ppm.stat().st_size >= expected_min:
                        ok = True
                        break
                except OSError:
                    pass
                time.sleep(0.002)
            if not ok:
                raise RuntimeError(f"screendump incomplete: {ppm}")
            tc1 = time.monotonic()
            cap_ms.append((tc1 - tc0) * 1000.0)
            manifest["frames"].append({"file": ppm.name, "t": round(ts, 3), "cap_ms": round((tc1 - tc0) * 1000.0, 1)})
            idx += 1

            # wait until next cadence slot or next scheduled key, whichever first
            next_frame = ts + args.interval
            next_key = schedule[k][0] + t0 if k < len(schedule) else 1e18
            while True:
                now = time.monotonic() - t0
                wake = min(next_frame, next_key, end_at)
                if now >= wake - 0.004:
                    break
                time.sleep(min(0.01, wake - now))

        manifest["duration"] = round(time.monotonic() - t0, 3)
        manifest["avg_capture_ms"] = round(sum(cap_ms) / max(1, len(cap_ms)), 1)
        # quit cleanly via ESC and wait for serial exit marker
        qmp.key("esc")
        manifest["events"].append({"t": round(time.monotonic() - t0, 3), "key": "esc", "label": "quit"})
        time.sleep(1.2)
        try:
            txt = serial.read_text(encoding="utf-8", errors="replace")
            manifest["serial_exit"] = "PELICAN_EXIT" in txt
            manifest["serial_version"] = [l for l in txt.splitlines() if l.startswith("APP_VERSION=")][-1:]
        except OSError:
            pass
        manifest["frames_captured"] = idx
        (work / "manifest.json").write_text(json.dumps(manifest, indent=2), encoding="utf-8")
        print(f"frames={idx} duration={manifest['duration']}s avg_capture={manifest['avg_capture_ms']}ms")
        print("keys:", ", ".join(f"{e['t']}s:{e['key']}({e['label']})" for e in manifest["events"]))
        print("serial_exit:", manifest.get("serial_exit"), manifest.get("serial_version"))
        print("work:", work)
    finally:
        if qmp is not None:
            try:
                qmp.sock.close()
            except Exception:
                pass
        try:
            proc.kill()
            proc.wait(timeout=5)
        except Exception:
            pass
        err_f.close()
        out_f.close()


if __name__ == "__main__":
    main()
