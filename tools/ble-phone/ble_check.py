#!/usr/bin/env python3
"""
Bench check of an Edge-o-Matic 3000's Phone Link (Bluetooth LE, doc/BLE.md protocol 1.0) from a
computer, without a phone: the same service, frames and readings the Bluetooth page uses.

    python3 ble_check.py --selftest           # the codec against test/ble_vectors, no Bluetooth
    python3 ble_check.py --scan               # devices advertising Phone Link
    python3 ble_check.py                      # connect, read Info, Live, a few commands
    python3 ble_check.py --address ADDR --seconds 20
    python3 ble_check.py --stop               # also write the Stop characteristic at the end
    python3 ble_check.py --lease --stop       # the lease: runs the motor slowly, then goes quiet

What it does by default changes nothing on the device: it reads Info (link state, MTU, lease),
subscribes to TX and Live, sends info, getState and streamEvents as framed messages, checks that
logGet is answered not_over_ble, sends a keepalive every second and counts the Live readings.

--stop writes the Stop characteristic once at the end and checks that the next Live reading shows
the stop. --lease (needs --stop) sets the motor to --speed (default 20 of 255) over Bluetooth,
keeps it with keepalives for a few seconds, then sends nothing: the device must stop the motor
between the lease time and the lease time + 0.25 s after the last write, with Live flag 6 (stopped
by the link). If it does not, the tool writes Stop. Do it with the toy off the body.

The computer must be paired with the device first, as a phone: on the device Networking > Bluetooth
Remote > Pair a Device, then run this tool (the system's pairing dialog appears on the first read;
click the knob on the device when it asks). The device holds two phones at most. Requires
`pip install bleak` (not for --selftest).
"""

import argparse
import asyncio
import json
import math
import os
import sys
import time

SERVICE = "e9f90001-8f0e-417a-b652-5e3dd62d6f63"
INFO = "e9f90002-8f0e-417a-b652-5e3dd62d6f63"
RX = "e9f90003-8f0e-417a-b652-5e3dd62d6f63"
TX = "e9f90004-8f0e-417a-b652-5e3dd62d6f63"
STOP = "e9f90005-8f0e-417a-b652-5e3dd62d6f63"
LIVE = "e9f90006-8f0e-417a-b652-5e3dd62d6f63"
UUIDS = {"service": SERVICE, "info": INFO, "rx": RX, "tx": TX, "stop": STOP, "live": LIVE}
MAX_IN, MAX_OUT = 2048, 4096
FRAME_TIMEOUT_MS = 5000
VECTORS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "..", "test", "ble_vectors", "vectors.json")

FLAGS = ["stopLatched", "phoneDrives", "recording", "locked", "rhythmic", "broadcastDropped", "linkStop", "sensorFault"]
RUN = ["manual", "automatic", "plugin"]
CTL = ["running", "cooldown", "resuming"]
LINK_STATE = {0: "allowed", 1: "waiting for the knob", 2: "not allowed"}


# ---- the wire format (written from doc/BLE.md; checked by --selftest) ----

def frame_size(mtu, direction):
    """F: the largest frame for an ATT MTU, phone to device ("in") or device to phone ("out")."""
    return min(mtu - 3, 512 if direction == "in" else 244)


def encode(data, size, counter):
    """One message as frames of at most size bytes from counter (0-63): (frames, next counter)."""
    frames = []
    pos = 0
    first = True
    while first or pos < len(data):
        head = 3 if first else 1
        chunk = data[pos:pos + size - head]
        pos += len(chunk)
        b0 = (0x80 if first else 0) | (0x40 if pos >= len(data) else 0) | (counter & 63)
        frames.append(bytes([b0, len(data) & 255, len(data) >> 8]) + chunk if first else bytes([b0]) + chunk)
        counter = (counter + 1) & 63
        first = False
    return frames, counter


class Decoder:
    """The receiver of section 6.1. write() and tick() return ("message", text), ("error", code)
    or ("keepalive",) items."""

    def __init__(self, limit):
        self.limit = limit
        self.cur = None  # [length, bytearray, next counter, time of the last frame]

    def _drop(self, out):
        self.cur = None
        out.append(("error", "ble_frame_error"))

    def tick(self, now_ms, out=None):
        out = [] if out is None else out
        if self.cur and now_ms - self.cur[3] >= FRAME_TIMEOUT_MS:
            self._drop(out)
        return out

    def write(self, b, now_ms):
        out = self.tick(now_ms)
        if len(b) == 0:
            return out
        if len(b) == 1:
            out.append(("keepalive",))
            return out
        c = b[0] & 63
        if b[0] & 0x80:
            if self.cur:
                self._drop(out)
            length = b[1] | (b[2] << 8) if len(b) >= 4 else 0
            if length == 0:
                out.append(("error", "ble_frame_error"))
            elif length > self.limit:
                out.append(("error", "frame_too_large"))
            elif len(b) - 3 > length:
                out.append(("error", "ble_frame_error"))
            elif b[0] & 0x40:
                out.append(("message", bytes(b[3:]).decode("utf-8")) if len(b) - 3 == length else ("error", "ble_frame_error"))
            else:
                self.cur = [length, bytearray(b[3:]), (c + 1) & 63, now_ms]
            return out
        if not self.cur:
            return out
        length, buf, nxt, _ = self.cur
        if c != nxt or len(buf) + len(b) - 1 > length:
            self._drop(out)
            return out
        buf.extend(b[1:])
        self.cur[2] = (c + 1) & 63
        self.cur[3] = now_ms
        if b[0] & 0x40:
            self.cur = None
            out.append(("message", bytes(buf).decode("utf-8")) if len(buf) == length else ("error", "ble_frame_error"))
        return out


def parse_info(b):
    if len(b) < 13:
        return None
    return {"major": b[0], "minor": b[1], "mtu": b[2] | b[3] << 8, "maxIn": b[4] | b[5] << 8, "maxOut": b[6] | b[7] << 8,
            "liveFormats": b[8], "leaseMs": b[9] * 100, "liveMaxHz": b[10], "caps": b[11], "linkState": b[12]}


def parse_live(b):
    if len(b) < 20 or b[0] != 1:
        return None
    u16 = lambda i: b[i] | b[i + 1] << 8
    if (b[15] & 3) > 2 or ((b[15] >> 2) & 3) > 2:
        return None
    return {"seq": u16(2), "sampleMs": int.from_bytes(b[4:8], "little"), "pressure": u16(8), "arousal": u16(10),
            "threshold": u16(12), "motor": b[14], "runMode": RUN[b[15] & 3], "ctl": CTL[(b[15] >> 2) & 3],
            "denials": u16(16), "ctlLeftMs": u16(18) * 100, "flags": {n: True for i, n in enumerate(FLAGS) if b[1] >> i & 1}}


def live_write(hz):
    return bytes([max(1, min(255, int(hz))), 1])


# ---- --selftest ----

def selftest(path):
    with open(path, encoding="utf-8") as f:
        v = json.load(f)
    fails = []
    n = 0

    def check(name, ok, detail=""):
        nonlocal n
        n += 1
        if not ok:
            fails.append("%s %s" % (name, detail))

    check("uuids", v["uuids"] == UUIDS)
    lim = v["limits"]
    check("limits", (lim["maxMessageIn"], lim["maxMessageOut"], lim["frameTimeoutMs"]) == (MAX_IN, MAX_OUT, FRAME_TIMEOUT_MS)
          and frame_size(1000, "in") == lim["maxFrameIn"] and frame_size(1000, "out") == lim["maxFrameOut"])
    for e in v["framing"]["encode"]:
        data = e["message"].encode("utf-8")
        frames, nxt = encode(data, frame_size(e["mtu"], e["direction"]), e["counterStart"])
        check("encode " + e["name"], [f.hex() for f in frames] == e["frames"] and nxt == e["counterNext"])
        d = Decoder(MAX_IN if e["direction"] == "in" else MAX_OUT)
        out = [o for f in frames for o in d.write(f, 0)]
        check("round trip " + e["name"], out == [("message", e["message"])], out)
    for d in v["framing"]["decode"]:
        dec = Decoder(d["maxMessage"])
        now = 0
        for i, s in enumerate(d["steps"]):
            if "waitMs" in s:
                now += s["waitMs"]
                got = dec.tick(now)
            else:
                got = dec.write(bytes.fromhex(s["write"]), now)
            want = [("message", o["message"]) if "message" in o else ("error", o["error"]) if "error" in o else ("keepalive",) for o in s["out"]]
            check("decode %s step %d" % (d["name"], i), got == want, got)
    check("keepalive", Decoder(MAX_IN).write(bytes.fromhex(v["keepalive"]["write"]), 0) == [("keepalive",)])
    for e in v["errors"]:
        check("error " + e["code"], json.loads(e["json"]).get("code") == e["code"])
    for i in v["info"]:
        p = parse_info(bytes.fromhex(i["hex"]))
        f = i["fields"]
        check("info " + i["name"], p and p["major"] == 1 and (p["mtu"], p["leaseMs"], p["linkState"]) == (f["mtu"], f["leaseMs"], f["linkState"])
              and (p["maxIn"], p["maxOut"], p["liveMaxHz"]) == (MAX_IN, MAX_OUT, 20), p)
    for l in v["live"]:
        p = parse_live(bytes.fromhex(l["hex"]))
        r = dict(l["reading"])
        r["seq"] &= 0xffff
        r["sampleMs"] %= 1 << 32
        for k in ("pressure", "arousal", "threshold", "denials"):
            r[k] = min(65535, r[k])
        r["ctlLeftMs"] = min(65535, math.ceil(r["ctlLeftMs"] / 100)) * 100
        r["flags"] = {k: True for k, x in r["flags"].items() if x}
        check("live " + l["name"], p == r, (p, r))
    for w in v["liveWrite"]:
        if "result" in w and w["write"] == "%02x" % w["result"]["rateHz"]:
            check("liveWrite " + w["write"], live_write(w["result"]["rateHz"])[:1].hex() == w["write"])
    for c in v["commands"]:
        req, rep = json.loads(c["request"]), json.loads(c["reply"])
        cmd = next(iter(req))
        ok = cmd in rep and (rep[cmd].get("nonce") == (req[cmd] or {}).get("nonce"))
        check("command " + c["name"], ok)
    for f in fails:
        print("FAIL", f)
    print("selftest: %d/%d passed" % (n - len(fails), n))
    return 0 if not fails else 1


# ---- on a device ----

class Link:
    def __init__(self, client, info):
        self.client = client
        self.info = info
        self.size = frame_size(info["mtu"], "in")
        self.counter = 0
        self.dec = Decoder(info["maxOut"])
        self.nonce = 0
        self.waiting = {}
        self.events = []
        self.errors = []
        self.lives = []
        self.lock = asyncio.Lock()
        self.last_write = time.monotonic()
        self.quiet = False

    def now_ms(self):
        return time.monotonic() * 1000

    def on_tx(self, _, data):
        for o in self.dec.write(bytes(data), self.now_ms()):
            if o[0] == "message":
                self.on_message(o[1])
            elif o[0] == "error":
                self.errors.append(o[1])

    def on_message(self, text):
        msg = json.loads(text)
        if "event" in msg:
            self.events.append(msg["event"])
        if "code" in msg and "error" in msg:
            self.errors.append(msg["code"])
        for k, v in msg.items():
            if isinstance(v, dict) and (k, v.get("nonce")) in self.waiting:
                self.waiting.pop((k, v.get("nonce"))).set_result(v)

    def on_live(self, _, data):
        p = parse_live(bytes(data))
        if p:
            p["at"] = time.monotonic()
            self.lives.append(p)

    async def write(self, uuid, data, response=True):
        async with self.lock:
            await self.client.write_gatt_char(uuid, data, response=response)
            self.last_write = time.monotonic()

    async def request(self, cmd, arg=None, timeout=10.0):
        self.nonce += 1
        arg = dict(arg or {}, nonce=self.nonce)
        fut = asyncio.get_running_loop().create_future()
        self.waiting[(cmd, self.nonce)] = fut
        frames, self.counter = encode(json.dumps({cmd: arg}, separators=(",", ":")).encode(), self.size, self.counter)
        for f in frames:
            await self.write(RX, f, True)
        return await asyncio.wait_for(fut, timeout)

    async def keepalive(self):
        while True:
            await asyncio.sleep(1.0)
            if not self.quiet and time.monotonic() - self.last_write >= 0.9:
                await self.write(RX, b"\x00", False)


async def scan(seconds):
    from bleak import BleakScanner
    found = await BleakScanner.discover(timeout=seconds, service_uuids=[SERVICE], return_adv=True)
    for dev, adv in found.values():
        print("%s  %-24s RSSI %s" % (dev.address, adv.local_name or dev.name or "?", adv.rssi))
    if not found:
        print("No device advertising Bluetooth Remote. On the device: Networking > Bluetooth Remote (on).")
    return 0 if found else 1


async def run(args):
    from bleak import BleakClient, BleakScanner
    ok = True

    def say(good, text):
        nonlocal ok
        ok = ok and good
        print(("ok   " if good else "FAIL ") + text)

    if args.address:
        target = args.address
    else:
        dev = await BleakScanner.find_device_by_filter(lambda d, a: SERVICE in [u.lower() for u in a.service_uuids], timeout=10.0)
        if not dev:
            print("No device advertising Bluetooth Remote found.")
            return 1
        target = dev
    async with BleakClient(target, timeout=20.0) as client:
        print("connected; ATT MTU seen by this computer:", client.mtu_size)
        info = None
        t0 = time.monotonic()
        while time.monotonic() - t0 < 60:
            try:
                info = parse_info(bytes(await client.read_gatt_char(INFO)))
            except Exception as e:  # not encrypted yet: the system pairs
                print("Info not readable yet (%s); retrying" % e)
                await asyncio.sleep(1)
                continue
            if info and info["linkState"] == 1:
                print("Click the knob on the device to allow this computer...")
                await asyncio.sleep(1)
                continue
            break
        if not info:
            print("Info could not be read: pair first (Networking > Bluetooth Remote > Pair a Device).")
            return 1
        print("Info:", json.dumps(info))
        say(info["major"] == 1, "protocol major 1 (minor %d)" % info["minor"])
        if info["linkState"] != 0:
            print("Link state %d (%s): not allowed. Forget the device in this computer's Bluetooth settings and pair again." % (info["linkState"], LINK_STATE.get(info["linkState"], "?")))
            return 1
        link = Link(client, info)
        await client.start_notify(TX, link.on_tx)
        await client.start_notify(LIVE, link.on_live)
        await link.write(LIVE, live_write(args.hz), True)
        ka = asyncio.create_task(link.keepalive())
        try:
            i = await link.request("info", {})
            say(i.get("transport") == "ble" and i.get("maxFrame") == MAX_IN and "phoneLink" in i.get("features", []),
                "info over Bluetooth: transport %s, maxFrame %s, fw %s" % (i.get("transport"), i.get("maxFrame"), i.get("fwVersion")))
            s = await link.request("getState", {})
            say(isinstance(s.get("phoneLink"), dict), "getState phoneLink: %s" % json.dumps(s.get("phoneLink")))
            await link.request("streamEvents", {})
            r = await link.request("logGet", {"name": "x.csv", "offset": 0})
            say(r.get("code") == "not_over_ble", "logGet answered not_over_ble")
            n0 = len(link.lives)
            await asyncio.sleep(args.seconds)
            got = link.lives[n0:]
            rate = len(got) / args.seconds
            gaps = sum(1 for a, b in zip(got, got[1:]) if (b["seq"] - a["seq"]) & 0xffff > 1)
            say(rate >= args.hz * 0.7, "Live: %.1f readings a second (asked %d), %d gaps in seq" % (rate, args.hz, gaps))
            if got:
                print("last Live:", json.dumps({k: v for k, v in got[-1].items() if k != "at"}))
            say(client.is_connected, "link held for %d s with keepalives" % args.seconds)
            if args.lease:
                lease = info["leaseMs"] / 1000
                print("lease test: motor to %d for 3 s with keepalives, then nothing" % args.speed)
                await send_bare(link, "setMotor", args.speed)
                await asyncio.sleep(3)
                drives = link.lives and link.lives[-1]["flags"].get("phoneDrives")
                say(bool(drives), "Live says the phone drives")
                link.quiet = True
                quiet_from = link.last_write
                t = time.monotonic()
                stopped = None
                while time.monotonic() - t < lease + 3:
                    await asyncio.sleep(0.05)
                    last = link.lives[-1] if link.lives else None
                    if last and last["flags"].get("stopLatched") and last["at"] > quiet_from:
                        stopped = last
                        break
                link.quiet = False
                if stopped:
                    after = stopped["at"] - quiet_from
                    say(lease - 0.1 <= after <= lease + 0.45, "stopped %.2f s after the last write (lease %.1f s)" % (after, lease))
                    say(bool(stopped["flags"].get("linkStop")), "Live flag 6: stopped by the link")
                else:
                    say(False, "not stopped by the lease: writing Stop")
                    await link.write(STOP, b"\x01", True)
            if args.stop:
                n1 = len(link.lives)
                await link.write(STOP, b"\x01", True)
                await asyncio.sleep(0.5)
                after = link.lives[n1:]
                say(any(x["flags"].get("stopLatched") for x in after), "Stop characteristic: the next Live shows the stop")
            say(not link.errors, "no error replies or broken frames (%s)" % ",".join(link.errors))
        finally:
            ka.cancel()
    return 0 if ok else 1


async def send_bare(link, cmd, value):
    """A command whose argument is not an object (setMotor 20): matched by its name."""
    fut = asyncio.get_running_loop().create_future()
    link.waiting[(cmd, None)] = fut
    frames, link.counter = encode(json.dumps({cmd: value}).encode(), link.size, link.counter)
    for f in frames:
        await link.write(RX, f, True)
    try:
        return await asyncio.wait_for(fut, 5)
    except asyncio.TimeoutError:
        return None


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.strip().splitlines()[0])
    ap.add_argument("--selftest", action="store_true", help="check the codec against the vectors; no Bluetooth")
    ap.add_argument("--vectors", default=VECTORS, help="vectors.json for --selftest")
    ap.add_argument("--scan", action="store_true", help="list devices advertising Phone Link")
    ap.add_argument("--address", help="the device's address (as --scan prints it); default: the first found")
    ap.add_argument("--seconds", type=float, default=5, help="how long to count Live readings (default 5)")
    ap.add_argument("--hz", type=int, default=10, help="Live rate to ask for (1-20, default 10)")
    ap.add_argument("--stop", action="store_true", help="write the Stop characteristic at the end")
    ap.add_argument("--lease", action="store_true", help="test the lease: runs the motor at --speed (needs --stop)")
    ap.add_argument("--speed", type=int, default=20, help="motor speed for --lease (1-255, default 20)")
    args = ap.parse_args(argv)
    if args.selftest:
        return selftest(args.vectors)
    if args.lease and not args.stop:
        ap.error("--lease runs the motor: give --stop too, so that the tool may stop it if the device does not")
    if not 1 <= args.speed <= 255 or not 1 <= args.hz <= 20:
        ap.error("--speed 1-255, --hz 1-20")
    try:
        import bleak  # noqa: F401
    except ImportError:
        print("This needs bleak: pip install bleak", file=sys.stderr)
        return 2
    if args.scan:
        return asyncio.run(scan(max(args.seconds, 5)))
    return asyncio.run(run(args))


if __name__ == "__main__":
    sys.exit(main())
