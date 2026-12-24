#!/usr/bin/env python3
"""Check the device's QR encoder (src/util/qr_small.c) on a computer.

For each text: the code the C encoder makes is compared, module by module, with the one a second
encoder (the Python package qrcode) makes for the same mask, and then read back by a decoder
(zxing-cpp) from a picture drawn as the device draws it: 2 pixels a module, dark on a light box.
Also: every length from 1 to 42 bytes gives the smallest version, and 43 bytes give none.

    uv run --no-project --with qrcode --with zxing-cpp --with pillow python tools/wifi-setup/qr_check.py
"""
import os
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.join(HERE, "..", "..")

TEXTS = [
    "WIFI:T:WPA;S:EOM-7K4Q;P:kmqw-hxtf-cnpa;;",
    "WIFI:T:WPA;S:EOM-ZZZZ;P:zzzz-zzzz-zzzz;;",
    "WIFI:T:WPA;S:EOM-2A3B;P:abcd-efgh-jkmn;;",
    "http://192.168.71.1",
    "http://192.168.1.20",
    "http://192.168.100.200",
    "http://10.0.0.7",
    "a",
]


def build(tmp):
    exe = os.path.join(tmp, "qr_dump")
    subprocess.run(
        ["cc", "-std=c11", "-Wall", "-Wextra", "-Werror", "-I", os.path.join(ROOT, "include"),
         os.path.join(HERE, "qr_dump.c"), os.path.join(ROOT, "src", "util", "qr_small.c"), "-o", exe],
        check=True,
    )
    return exe


def ours(exe, text):
    out = subprocess.run([exe, text], check=True, capture_output=True, text=True).stdout.split()
    if out[0] == "none":
        return None, None
    return int(out[0]), [[int(c) for c in row] for row in out[1:]]


def main():
    import qrcode
    import zxingcpp
    from qrcode.constants import ERROR_CORRECT_M
    from PIL import Image

    bad = 0
    with tempfile.TemporaryDirectory() as tmp:
        exe = build(tmp)
        for text in TEXTS:
            mask, m = ours(exe, text)
            if m is None:
                print("FAIL no code for %r" % text)
                bad += 1
                continue
            version = (len(m) - 17) // 4
            ref = qrcode.QRCode(version=version, error_correction=ERROR_CORRECT_M, border=0, mask_pattern=mask)
            ref.add_data(text.encode(), optimize=0)
            ref.make(fit=False)
            ref_m = [[1 if c else 0 for c in row] for row in ref.modules]
            same = ref_m == m
            # As on the screen: a light box of 64, the code at 2 pixels a module in its middle.
            size = len(m)
            box = 64
            margin = (box - 2 * size) // 2
            img = Image.new("L", (box, box), 255)
            for y in range(size):
                for x in range(size):
                    if m[y][x]:
                        for dy in range(2):
                            for dx in range(2):
                                img.putpixel((margin + 2 * x + dx, margin + 2 * y + dy), 0)
            # The decoder gets it larger, on a dark screen around it, as a camera sees the device.
            scene = Image.new("L", (box * 4 + 80, box * 4 + 80), 0)
            scene.paste(img.resize((box * 4, box * 4), Image.NEAREST), (40, 40))
            read = zxingcpp.read_barcodes(scene)
            got = read[0].text if read else None
            ok = same and got == text
            print("%s version %d mask %d, same as the second encoder: %s, read back: %s  %r" % (
                "ok  " if ok else "FAIL", version, mask, same, got == text, text))
            bad += 0 if ok else 1
        for n in range(1, 44):
            mask, m = ours(exe, "x" * n)
            want = 21 if n <= 14 else 25 if n <= 26 else 29 if n <= 42 else None
            have = len(m) if m else None
            if want != have:
                print("FAIL %d bytes: %s modules, expected %s" % (n, have, want))
                bad += 1
        print("lengths 1 to 43: sizes as expected" if bad == 0 else "")
    print("%d problem(s)" % bad)
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
