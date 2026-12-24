#!/usr/bin/env python3
"""Write the clickable preview of WiFi Setup: one HTML file, no network access.

A phone beside the device's screen, both moving together; an iPhone or an Android phone to choose
from. What is real in it and what is pretend:

  the setup page       real: web/setup/index.html as the firmware serves it (page.py --print)
  the device behind it pretend: a model in preview/shell.html of the rules and the answers. The
                       tests use the firmware's own code instead (web/setup/test.js).
  the device's screens real pictures: drawn by the firmware's own screen code, with its rules behind
                       it, on a computer (tools/ui-render with UIRENDER_WIFI_FRAMES=DIR), one frame
                       per state; which frame shows is decided by shell.html. A network name no
                       frame was drawn for is put on with the screen font's glyphs.
  the control page     real: the page's demo build (web/ui/build_page.py --demo), its pretend device
  the phone's camera, Wi-Fi settings, questions, sign-in window and browser: drawn by shell.html,
                       and marked "drawn"

    python3 tools/wifi-setup/preview.py --frames DIR --out FILE

DIR: where ui-render wrote the frames (see tools/ui-render/README.md). Every name, password and
address in the preview is made up.
"""
import argparse
import base64
import json
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, "..", ".."))
UI = os.path.join(ROOT, "web", "ui")
W, H = 128, 64
NEEDED = ("main", "main-wifi", "main-bt", "main-wifi-bt", "offer", "menu-main", "menu-networking",
          "menu-networking-saved", "status-away", "no-session", "no-card", "no-memory",
          "starting", "starting-bt", "join-qr", "join-text", "page-qr", "page-text", "choose", "choose-saved",
          "joining-0", "failed-0-wrong_password", "gone-qr-wrong_password", "gone-text-wrong_password",
          "joined-5", "done-qr", "done-text-5", "end-done", "end-done-bt", "end-done-btmem", "end-ended",
          "end-nobody", "end-motor", "end-error", "font")


def read(path):
    with open(path, encoding="utf-8") as f:
        return f.read()


def frame(path):
    """A PBM (P1) of the screen as base64: 16 bytes a row, the left pixel in the high bit."""
    t = read(path).split()
    if t[0] != "P1" or (int(t[1]), int(t[2])) != (W, H):
        sys.exit("preview: %s is not a %d x %d PBM" % (path, W, H))
    bits = "".join(t[3:])
    if len(bits) != W * H:
        sys.exit("preview: %s is cut short" % path)
    return base64.b64encode(bytes(int(bits[i:i + 8], 2) for i in range(0, W * H, 8))).decode()


def js(value):
    """A value for a <script>: nothing in it can end the script or open a comment."""
    return json.dumps(value).replace("</", "<\\/").replace("<!--", "<\\u0021--")


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--frames", required=True, help="the frames from ui-render (UIRENDER_WIFI_FRAMES)")
    ap.add_argument("--out", required=True)
    args = ap.parse_args()

    frames = {}
    for name in sorted(os.listdir(args.frames)):
        if name.endswith(".pbm"):
            frames[name[:-4]] = frame(os.path.join(args.frames, name))
    for need in NEEDED:
        if need not in frames:
            sys.exit("preview: no frame %s in %s" % (need, args.frames))

    setup = subprocess.run([sys.executable, os.path.join(HERE, "page.py"), "--print"], check=True, capture_output=True).stdout.decode("utf-8")
    if setup.count("<script>") != 1:
        sys.exit("preview: the setup page has not exactly one <script>")
    with tempfile.TemporaryDirectory() as d:
        out = os.path.join(d, "page.html")
        subprocess.run([sys.executable, os.path.join(UI, "build_page.py"), "--quiet", "--demo", "--out", out], check=True)
        control = read(out)

    shell = read(os.path.join(HERE, "preview", "shell.html"))
    for mark, value in (("__FRAMES__", frames), ("__SETUP_PAGE__", setup), ("__CONTROL_PAGE__", control)):
        if shell.count(mark) != 1:
            sys.exit("preview: shell.html has not exactly one %s" % mark)
        shell = shell.replace(mark, js(value))
    with open(args.out, "w", encoding="utf-8") as f:
        f.write(shell)
    print("preview: %s, %d bytes, %d device frames" % (args.out, len(shell.encode()), len(frames)))


if __name__ == "__main__":
    main()
