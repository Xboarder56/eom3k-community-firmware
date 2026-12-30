#!/usr/bin/env python3
"""A pretend Edge-o-Matic 3000 for developing and testing the web UI (doc/WebUI.md, "Developing").

Like the device, one address serves both: a plain GET / gets the page (rebuilt from web/ui/src on
every request, gzipped, with an ETag) and an upgrade on / gets the v1 WebSocket. There is no /ui.
The page is the development build (build_page.py --dev: ?ws=host:port, from localhost only, points
it at another device or mock); --prod serves the firmware's build instead. A simulated session
makes readings and events. It answers the commands the page uses, with the device's refusals, from the settings
schema dumped from the firmware (fixtures/device.json).

    python3 web/ui/dev/mock_device.py [--port 8080] [--host 127.0.0.1] [--prod] [--no-minify]

Needs the Python package websockets 13 or later (pip install websockets). Test hooks, plain GET,
each answering JSON:

    /_mock/state                     the simulated device
    /_mock/set?mode=auto&sd=0&...    mode, motor, sd, lock, slowcard, race, retake, corrupt, slowlog
                                     (ms per download or upload piece), rtt (ms: every frame to
                                     the page arrives this much later, as over Wi-Fi; commands
                                     still run one at a time), biglog=rows (adds
                                     log-20261205-200000.csv with that many rows; 48000 is 2.1 MB),
                                     manylogs=N (N small recordings, one a day from 2026-01-01),
                                     savefail=1 (the settings cannot be written to the card:
                                     notSaved), noconfigresult=1 (firmware before configSet's
                                     ignored and notSaved),
                                     noload=<code> (pluginInstall does not load the plugin now:
                                     loaded false with that loadError; empty: loads again),
                                     loadms (the load after the last piece takes that long, and
                                     nothing is sent meanwhile, as on the device),
                                     time_valid, synced, fail_next (a code),
                                     nostop=1 (firmware before the "stop" command),
                                     nostateplugins=1 (firmware before getState's plugins and
                                     pluginControlBy), nopluginconfig=1 (firmware before
                                     pluginConfig: no hasSettings, no feature), btfail=1 (with
                                     cfg_bt_on=1: Bluetooth set on but not running, getState
                                     btRunning false), cores=<main>,<plugin>,<httpd> (getState
                                     cores; n for null, "none" for firmware before it),
                                     cpu=<8 percents> (getState cpu; n and "none" as for cores),
                                     plugingap=<ms> (getState pluginGapMaxMs; "none" likewise),
                                     owner=<name> (with mode=plugin: the plugin
                                     that took the motor; default the first one loaded)
                                     button=1 (a press of a device button: ends a stop's hold)
                                     sensorfault=1|0 (the pressure sensor stops giving readings:
                                     the motor stops, held, getState sensorFault and the event;
                                     0: it is back), nosensorfault=1 (firmware before it: no field)
                                     drops=N (N more readings dropped for every client that
                                     has readings on: getState readingsDropped)
                                     knob=1 (a turn of the knob: ends the hold, and in manual
                                     mode moves the motor by delta, default 10)
                                     busy=ms (the device is busy for ms: every command waits,
                                     as behind a slow recordingStart)
                                     rest=counts (the resting pressure, 0-4095; 3194 is 78 %:
                                     getState's inflation follows it with the motor off)
                                     fixture=rounds|manual|cal|nostops|big (a recording with
                                     known content on the card: fixture_csv)
                                     knobcolor=rrggbb (the knob light, as a plugin's set_led_color;
                                     automatic mode sets it again at the next step),
                                     calrest=ms (the rest step of a calibration: default 20000, or
                                     8000 without Limit Scaling; 0: the default),
                                     calfast=1 (the pretend user clenches every second during a
                                     calibration: trains, then too_fast; default every 2.5 s),
                                     calreject=<reason> (the next result is rejected with it:
                                     clipped, small, noisy, uneven, out_of_range), calclench=0
                                     (no clenches at all: no_squeeze after 15 s)
                                     calnomem=1 (the next start fails at once, short of memory),
                                     calopen=1 (Calibrate Limit just opened on the device; 0: closed)
                                     calmotor=ask|run (a run started on the device is at its motor
                                     check), calwarn=<names> (with commas: the warnings of the next
                                     result without Limit Scaling), nocalplain=1 (firmware that runs
                                     it only with Limit Scaling)
                                     failreads=N (the next N of info, streamReadings, getState,
                                     configList and configSchema are answered no_memory),
                                     toperror=<command> (the next such command is answered with a
                                     bare no_memory, without its name), endreadings=1 (the readings
                                     of every client stop, unasked),
                                     fw=<version> (the firmware it reports)
                                     nofirmware=1 (firmware before firmwareUpload),
                                     fwpiece=ms (each piece of a firmware file takes that long),
                                     fwprep=ms (preparing), fwtrial=ms (until a new firmware keeps
                                     itself: default 30000), fwend=<code> (the next update ends with
                                     that result once it is prepared), fwonline=<version> (what the
                                     device's own update finds; empty: nothing newer), fwbad=1 (the
                                     next new firmware does not start: the old one runs), fwback=1
                                     (it starts, but the old one is back before it kept itself)
                                     accresult=<state> (how the next bluetoothConnect or
                                     accessoryConnect ends: no_driver, failed, ...),
                                     accwait=ms (connecting, or searching the port, takes that
                                     long; default 1000)
    /_mock/drop                      close every WebSocket at once (as a Wi-Fi drop)
    /_mock/down?s=5                  drop them and refuse new ones for s seconds
    /_mock/log                       commands received, by name, and the last frames (_t: when
                                     each ran, in ms of the clock /_mock/state reports as now)
"""
import argparse
import asyncio
import base64
import gzip
import json
import math
import os
import random
import re
import sys
import time
import zlib
from urllib.parse import parse_qs, urlsplit

from websockets.asyncio.server import serve
from websockets.datastructures import Headers
from websockets.http11 import Response

HERE = os.path.dirname(os.path.abspath(__file__))
UI = os.path.dirname(HERE)
sys.path.insert(0, UI)
import build_page  # noqa: E402

FIXTURE = os.path.join(HERE, "fixtures", "device.json")
# A password no test may ever find in the page: configList sends it in plain text, as the device does.
WIFI_SECRET = "MOCK-wifi-secret-7f3a"
FEATURES = [
    "readingsHz", "errorCodes", "getWiFiStatus", "getSDStatus", "getState", "streamEvents",
    "recordingState", "mark", "calibration", "configSchema", "readingsFull", "denialReason",
    "pluginInstall", "logGet", "serialCmd", "readingsDropped", "recordingControl", "clientList",
    "pluginRemove", "setTime", "configSave", "timeQuery", "restartReply", "configRestart", "stop",
    "calibrate", "inflation", "knobLight", "statePlugins", "pluginConfig",
    "configResult", "firmwareUpdate", "motorPulse", "logGetBinary",
    "calibrateLimit", "bluetoothScan", "accessoryPort",
]
CSV_HEADER = ("millis,pressure,avg_pressure,arousal,motor_speed,sensitivity_threshold,detect_state,"
              "detect_mode_used,baseline,sustained_ms,peak_count,last_interval_ms,events\n")
MODES = ["MANUAL_CONTROL", "AUTOMAITC_CONTROL", "PLUGIN_CONTROL"]
DETECT = ["IDLE", "SUSTAINED", "RHYTHMIC", "DETECTED"]
MAX_SOCKETS = 4
PLUGIN_MAX = 49152


class Refused(Exception):
    def __init__(self, code, error=None, **extra):
        super().__init__(code)
        self.reply = {"code": code}
        if error:
            self.reply["error"] = error
        self.reply.update(extra)


def synthetic_csv(rows, seed):
    """A recording as the device writes it: the mode in its first row, squeezes (an edge each),
    denials, a few marks, and in a long one an applied calibration, an orgasm and the return to
    manual."""
    rnd = random.Random(seed)
    out = [CSV_HEADER]
    arousal = 0.0
    motor = 20
    limit = 600
    last_p = 1000.0
    sq = None
    t = 0
    for i in range(rows):
        t += 29
        if sq is None and rnd.random() < 0.02:
            sq = (t, rnd.randint(500, 1200), rnd.randint(80, 400))
        p = 1000.0 + rnd.gauss(0, 3)
        if sq:
            k = (t - sq[0]) / sq[1]
            if k >= 1:
                sq = None
            else:
                p += sq[2] * math.sin(math.pi * k)
        arousal = max(0.0, arousal * 0.995 + max(0.0, p - last_p) * 0.8)
        last_p = p
        ev = []
        over = rows > 2000 and i >= rows - 300
        if i == 0:
            ev.append("mode_auto")
        if sq and sq[0] == t:
            ev.append("edge")
        if over:
            motor = 0
            if i == rows - 300:
                ev += ["orgasm", "mode_manual"]
        elif arousal >= limit:
            ev.append("denial")
            motor = 0
            arousal *= 0.9
        elif motor < 180:
            motor += 1
        if i % 2000 == 1000:
            ev.append("mark%d" % (1 + (i // 2000) % 9))
        if i == 400 and rows > 2000:
            ev.append("calibration")
        out.append("%d,%d,%d,%d,%d,%d,%d,%s,%d,%d,%d,%d,%s\n" % (
            t, p, p, arousal, motor, limit, 0, "S", 1000, 0, 0, 0, "|".join(ev)))
    return "".join(out).encode()


def fixture_csv(kind):
    """Recordings with known content, for the chart tests (hook fixture=<kind>, file
    fixture-<kind>.csv). rounds: recording_start=2.1.1-dev.17 in the first row, a short list of settings
    as firmware 2.1.3 writes them (Tide; the limit and the mode change at 2:01), a calibration,
    stops at 1:00, 1:53 and 2:31 (each written as three denial rows), cooldowns of 8 s, the limit
    170 then 175 from 2:01, mark1 at 1:10, orgasm|series at 3:09, manual at 3:15, the end at 3:20:
    rounds of 1:00, 0:45 and 0:30, a final run of 0:36. manual: manual mode only. cal: manual with a
    calibration. nostops: automatic for a minute, no stop. big: about 2.5 MB of the synthetic one."""
    if kind == "big":
        return synthetic_csv(56000, 7)
    out = [CSV_HEADER]
    step = 28
    stops = [60000, 113000, 151000] if kind == "rounds" else []
    end = {"rounds": 200000, "manual": 60000, "cal": 40000, "nostops": 70000}[kind]
    auto_end = {"rounds": 195000, "nostops": 60000}.get(kind)
    t = 0
    arousal = 20.0
    motor = 0
    cool_until = -1
    pending = []
    while t <= end:
        ev = []
        if t == 0:
            ev.append("mode_auto" if auto_end else "mode_manual")
            if kind == "rounds":
                ev.append("recording_start=2.1.1-dev.17")
                ev += ["settings=3", "set:sensitivity_threshold=170", "set:vibration_mode=5"]
        if kind == "rounds" and t == step:
            ev += ["set:motor_max_speed=200", "plugin:sensitivity-per-denial=0.1.0"]
        if kind == "rounds" and 121000 <= t < 121000 + step:
            ev += ["set:sensitivity_threshold=175", "set:vibration_mode=1"]
        limit = 175 if kind == "rounds" and t >= 121000 else 170
        auto = auto_end is not None and t < auto_end
        if kind in ("rounds", "cal") and t == 2016:
            ev.append("calibration")
        if kind == "rounds" and t == 70000:
            ev.append("mark1")
        for s0 in stops:
            if s0 <= t < s0 + 3 * step:
                ev.append("denial")
                cool_until = s0 + 8000
        if kind == "rounds" and t == 189000:
            ev.append("orgasm|series")
        if auto_end is not None and auto_end <= t < auto_end + step:
            ev.append("mode_manual")
        if auto and t >= cool_until:
            start = max([0] + [s0 + 8000 for s0 in stops if s0 + 8000 <= t])
            nxt = min([s0 for s0 in stops if s0 > t] + [189000 if kind == "rounds" else auto_end])
            k = (t - start) / max(1, nxt - start)
            motor = int(20 + 180 * min(1.0, k))
            arousal = 40 + (limit + 8 - 40) * min(1.0, k)
        elif auto:
            motor = 0
            arousal = max(30.0, arousal * 0.995)
        else:
            motor = 60 if kind == "manual" and 20000 <= t < 40000 else 0
            arousal = max(0.0, arousal * 0.998)
        bump = 150 if (t // 1000) % 7 == 3 else 0
        p = 1000 + bump
        out.append("%d,%d,%d,%d,%d,%d,%d,%s,%d,%d,%d,%d,%s\n" % (
            t, p, p, arousal, motor, limit, 0, "S", 1000, 0, 0, 0, "|".join(ev)))
        t += step
    return "".join(out).encode()


class StampedQueue(asyncio.Queue):
    """Notes when each frame was queued, for the rtt hook (writer)."""

    def put_nowait(self, item):
        if isinstance(item, dict):
            item = dict(item, _queued=time.monotonic())
        super().put_nowait(item)


class Client:
    def __init__(self, ws, cid):
        self.ws = ws
        self.id = cid
        self.readings_ms = 0
        self.next_due = 0
        self.system = False
        self.events = False
        self.connected = time.monotonic()
        self.last_cmd = None
        self.dropped = 0
        self.queue = StampedQueue()
        self.pending_readings = 0


class Device:
    def __init__(self):
        with open(FIXTURE, encoding="utf-8") as f:
            fx = json.load(f)
        self.schema_help = [it for p in fx["schemaPagesHelp"] for it in p["items"]]
        self.schema_nohelp = [it for p in fx["schemaPagesNoHelp"] for it in p["items"]]
        self.by_key = {it["key"]: it for it in self.schema_help}
        self.config = dict(fx["configList"])
        self.config.update({"wifi_on": True, "wifi_ssid": "MockNet", "wifi_key": WIFI_SECRET})
        self.logs = {
            "log-boot3-120.csv": synthetic_csv(40, 1),
            "log-20261203-220000.csv": synthetic_csv(500, 2),
            "log-20261204-093000.csv": synthetic_csv(7000, 3),
        }
        self.plugins = [
            {"name": "smart-lock", "displayName": "Smart Lock", "version": "0.2.0", "type": "feature",
             "description": "Locks the device buttons during a session", "hasSettings": True,
             "permissions": ["net:http", "arousal:read", "motor:write", "ui:*"], "warningId": ""},
            {"name": "sensitivity-per-denial", "displayName": "Sensitivity Per Denial", "version": "0.1.0", "type": "feature",
             "description": "Lowers the limit a little after each denial", "hasSettings": True,
             "permissions": ["arousal:read", "arousal:write", "ui:notify"], "warningId": ""},
        ]
        # pluginConfig: the settings as the firmware describes them (from the eom-plugins files).
        self.plugin_settings = {
            "smart-lock": [
                {"key": "enabled", "label": "Enable Smart Lock", "type": "bool", "value": True, "default": False},
                {"key": "host", "label": "Timer Address", "type": "string", "value": "smarttimer.local", "default": "smarttimer.local", "maxLength": 128},
                {"key": "game_goal", "label": "Edge Goal (0=off)", "type": "int", "value": 0, "default": 0, "min": 0, "max": 100},
                {"key": "lock_min", "label": "Lock Time min (0=no)", "type": "int", "value": 30, "default": 30, "min": 0, "max": 240},
                {"key": "orgasm_unlock", "label": "Unlock After Orgasm", "type": "bool", "value": False, "default": False},
                {"key": "show_toasts", "label": "Show Messages", "type": "bool", "value": True, "default": True},
            ],
            "sensitivity-per-denial": [
                {"key": "enabled", "label": "Enable Sensitivity Per Denial", "type": "bool", "value": True, "default": False},
                {"key": "step_pct", "label": "Lower Per Denial %", "type": "int", "value": 5, "default": 5, "min": 1, "max": 25},
                {"key": "max_pct", "label": "Max Total Lower %", "type": "int", "value": 30, "default": 30, "min": 1, "max": 80},
                {"key": "use_device_count", "label": "Use Device Denial Count", "type": "bool", "value": False, "default": False},
            ],
        }
        self.skipped = [{"path": "/plugins/broken/plugin.json", "reason": "crash", "turnedOff": True}]
        self.plugin_files = {}  # installed, loaded at the next restart (the noload hook)
        self.removed = set()
        self.clients = []
        self.next_id = 1
        self.lock = asyncio.Lock()  # the device runs one command at a time, for every client
        self.down_until = 0
        self.log_counts = {}
        self.log_frames = []
        self.hooks = {"sd": True, "pack": True, "slowcard": False, "race": False, "retake": False, "corrupt": 0,
                      "fail_next": None, "synced": False, "slowlog": 0, "nostop": False, "nostateplugins": False, "nopluginconfig": False, "btfail": False, "cores": "1,1,0", "cpu": "12,20,34,41,28,33,4,9", "plugingap": "30", "nosensorfault": False, "rtt": 0, "noload": None, "loadms": 0,
                      "calrest": 0, "calwarn": "", "nocalplain": False, "calfast": False, "calreject": "", "calclench": True, "savefail": False, "noconfigresult": False, "calnomem": False,
                      "failreads": 0, "toperror": "", "nofirmware": False, "fwpiece": 4, "fwprep": 300, "fwtrial": 30000,
                      "fwend": "", "fwonline": "", "fwbad": False, "fwback": False, "accresult": "", "accwait": 1000}
        # Accessories (bluetoothScan, accessoryScan): both searches, the connections, what is connected.
        self.links = {w: {"since": None, "ended": None, "found": [], "connection": None, "due": 0.0} for w in ("bt", "port")}
        self.toys, self.wired = [], []
        self.fwjob = None  # the firmware update under way (firmwareUpload, firmwareOnline)
        self.fwresult = None
        self.partition = "app0"
        self.trial_until = 0.0
        self.fw = "2.1.3+mock"
        self.not_saved = None  # the last save: None, "no_sd" or "save_failed"
        self.busy_until = 0.0
        self.race_write = None  # the race hook: the speed the automatic step under way writes next
        self.quiet_until = 0.0  # no readings or status frames until then (the loadms hook)
        self.time_offset = None  # wall clock - monotonic, once set
        self.boot()

    # ---- state ----
    def boot(self):
        self.t0 = time.monotonic()
        self.boots = getattr(self, "boots", 0) + 1
        self.mode = 0
        self.plugin_owner = None  # the plugin that took the motor (getState pluginControlBy)
        self.motor = 0
        self.motor_f = 0.0
        self.stop_latched = False  # RAM only, as on the device: a restart clears it
        self.sensor_fault = False  # orgasm_control_sensor_fault()
        self.arousal = 0.0
        self.pressure = 1000.0
        self.pavg = 1000.0
        self.baseline = 1000
        self.last_p = 1000.0
        self.trough = 1000
        self.cal = {"phase": "off", "scaleRun": False, "pending": False, "want": None}
        self.knob = 0x0000FF  # knob light (ui/knob_light.c): the manual mode colour after boot
        self.knob_sent = None  # last knob_light event: (colour, ms)
        self.infl_level = None  # inflation check (util/inflation.c): at-rest level, still since
        self.infl_still = 0
        self.infl_resting = False
        self.denials = 0
        self.seq = 0
        self.ctl = "running"
        self.cooldown_until = 0
        self.holdoff_until = 0
        self.ctl_left = 0
        self.detect = 0
        self.sustained_ms = 0
        self.squeeze = None
        self.next_squeeze = 2000
        self.recording = None
        self.saving_until = 0
        self.saving_name = None
        self.lock_state = {"locked": False, "reason": ""}
        self.gap_max = 31
        self.gap_at = 0
        self.upload = None
        self.restarting = False
        self.skipped_rows = 0
        # A restart loads what was installed and drops what was removed.
        for name, data in self.plugin_files.items():
            doc = json.loads(data)
            self.plugins = [p for p in self.plugins if p["name"] != name]
            self.plugins.append({"name": name, "displayName": doc.get("display_name", name),
                                 "version": str(doc.get("version", "")), "type": doc.get("type", "feature"),
                                 "description": doc.get("description", ""),
                                 "permissions": doc.get("permissions", []), "warningId": doc.get("warning_id", "")})
        self.plugin_files = {}
        self.plugins = [p for p in self.plugins if p["name"].lower() not in self.removed]
        self.removed = set()

    def millis(self):
        return int((time.monotonic() - self.t0) * 1000)

    def wall(self):
        return None if self.time_offset is None else time.time() if self.hooks["synced"] else time.monotonic() + self.time_offset

    def session_active(self):
        return self.mode != 0 or self.motor > 0

    def scale_permille(self):
        """As the firmware: cal_clench / cal_ref_clench held to 0.5..2, x1 when off or uncalibrated."""
        c, ref = self.config.get("cal_clench", 0), self.config.get("cal_ref_clench", 0)
        if not self.config.get("cal_enabled") or c <= 0 or ref <= 0:
            return 1000
        return max(500, min(2000, (c * 1000 + ref // 2) // ref))

    def in_force(self):
        """The limit in force (getState threshold): the saved limit times the scale."""
        return (self.config["sensitivity_threshold"] * self.scale_permille() + 500) // 1000

    def threshold(self):
        """The limit in use (readings threshold): in force, plus a plugin's offset (hook)."""
        return max(10, self.in_force() + self.hooks.get("offset", 0))

    # ---- simulation, 35 steps a second ----
    def step(self):
        self.seq += 1
        if self.race_write is not None:
            # The race hook's automatic step finishes now, before this sample's reading, as on the
            # device: readings go out from the main loop after a control-loop tick, and that tick
            # is the one that writes the speed. So no reading ever shows the command's speed first.
            self.motor, self.race_write = self.race_write, None
        now = self.millis()
        cfg = self.config
        intensity = self.motor / 255
        cal = self.cal
        if cal["phase"] in ("rest", "squeeze"):
            # The pretend user keeps still, then clenches firmly every 2.5 s (every second: calfast).
            if cal["phase"] == "rest":
                self.squeeze = None
            elif self.squeeze is None and now >= cal["next_clench"] and self.hooks["calclench"]:
                self.squeeze = (now, 700 if self.hooks["calfast"] else 900, 270 + random.randint(0, 30))
                cal["next_clench"] = now + (1000 if self.hooks["calfast"] else 2500)
        elif self.squeeze is None and now >= self.next_squeeze:
            self.squeeze = (now, random.randint(500, 1300), random.randint(60, 350) * (0.6 + intensity))
            self.next_squeeze = now + random.randint(1500, 5000) / (0.6 + intensity)
        p = self.baseline + random.gauss(0, 3)
        if self.squeeze:
            k = (now - self.squeeze[0]) / self.squeeze[1]
            if k >= 1:
                self.squeeze = None
            else:
                p += self.squeeze[2] * math.sin(math.pi * k)
        self.pressure = p
        self.pavg = self.pavg * 0.8 + p * 0.2
        self.track_inflation(now)
        self.cal_step(now, p)
        rise = p - self.last_p
        self.last_p = p
        self.trough = min(self.trough + 0.2, p)
        self.arousal = max(0.0, self.arousal * (0.9925 if self.mode != 0 or self.motor else 0.99) + max(0.0, rise) * (0.7 + intensity))
        if cfg.get("od_clench_arousal_boost") and self.detect == 1:
            self.arousal += cfg.get("od_clench_arousal_boost_amount", 5)
        if self.mode == 1:
            # The automatic mode's arousal colour (orgasm_control.c): green to red by arousal.
            perc = int(min(255.0, self.arousal / max(1, self.threshold()) * 255))
            self.knob = (perc << 16) | ((255 - perc) << 8)
        self.knob_report(now)
        # detection: a clench is pressure od_sustained_threshold above rest
        above = p - self.baseline > cfg.get("od_sustained_threshold", 200) * 0.5
        if above and self.arousal >= self.threshold() * cfg.get("od_arousal_gate_percent", 70) / 100:
            if self.detect == 0:
                self.detect = 1
                self.emit_event("edge_start", int(self.arousal))
            self.sustained_ms += 29
            if self.sustained_ms > cfg.get("od_sustained_fallback_ms", 5000) and self.detect != 3:
                self.detect = 3
                self.emit_event("orgasm_start", int(self.arousal))
        elif self.detect in (1, 2) or (self.detect == 3 and not above):
            self.detect = 0
            self.sustained_ms = 0
        # automatic mode
        if self.mode == 1:
            if self.ctl == "cooldown":
                self.motor = 0
                self.motor_f = 0
                self.ctl_left = max(0, self.cooldown_until - now)
                if now >= self.cooldown_until:
                    self.ctl = "resuming"
                    self.holdoff_until = now + cfg.get("arousal_holdoff_ms", 1000)
                    self.motor_f = cfg["motor_min_speed"]
            else:
                ramp = max(1, cfg.get("motor_ramp_time_s", 30)) * 35
                self.motor_f = min(cfg["motor_max_speed"], max(self.motor_f, cfg["motor_min_speed"]) + (cfg["motor_max_speed"] - cfg["motor_min_speed"]) / ramp)
                self.motor = int(self.motor_f)
                if self.ctl == "resuming" and now >= self.holdoff_until:
                    self.ctl = "running"
                if self.ctl == "running" and self.arousal >= self.threshold():
                    self.denials += 1
                    self.ctl = "cooldown"
                    self.cooldown_until = now + cfg.get("cooldown_delay_ms", 1000) + random.randint(0, cfg.get("cooldown_random_ms", 1000))
                    self.motor = 0
                    self.motor_f = 0
                    self.emit_event("orgasm_denial", int(self.arousal), reason="limit")
                    self.mark_row("denial")
        elif self.mode == 2:
            self.motor = 100
        if self.recording:
            r = self.recording
            ev = "|".join(r["pending"])
            r["pending"] = []
            if self.sensor_fault:
                ev = "|".join(filter(None, [ev, "sensor_fault"]))
            r["rows"].append("%d,%d,%d,%d,%d,%d,%d,%s,%d,%d,%d,%d,%s\n" % (
                now - r["t0"], self.pressure, self.pavg, self.arousal, self.motor, self.threshold(), self.detect, "S",
                self.baseline, self.sustained_ms, 0, 0, ev))
        return now

    # ---- the pressure calibration (calibration.c, util/calibrate.c in scale mode), simplified:
    # a squeeze is a rise of at least rise_needed over rest; one that starts within 2 s of the
    # last onset is a train (both dropped); three trains, or one at the 15 s timeout, is too_fast.
    CAL_SQUEEZE_MS = 15000
    CAL_GAP_MS = 2000

    def cal_measuring(self):
        return self.cal["phase"] in ("rest", "squeeze", "motorAsk", "motorRun")

    def cal_rest_ms(self):
        return self.hooks["calrest"] or (20000 if self.cal["scaleRun"] else 8000)

    def cal_fail(self, why):
        self.cal["phase"] = "failed"
        self.cal["failure"] = why

    def cal_step(self, now, p):
        c = self.cal
        if c["want"]:
            w = c["want"]
            c["want"] = None
            c["pending"] = False
            plain = w == "startPlain"
            if plain:
                w = "start"
            if w == "applyLimit":
                r = c.get("result")
                if c["phase"] == "result" and not c["scaleRun"] and r["suggested"] == c["asked"] and not self.config.get("cal_enabled"):
                    self.config["sensitivity_threshold"] = r["suggested"]
                    c["phase"] = "off"  # the device leaves the page
                    asyncio.get_running_loop().call_later(0.3, self.saved)
                return
            if w == "start" and self.hooks["calnomem"]:
                # As calibration_begin(): opened, then failed before it was a run with Limit Scaling.
                self.hooks["calnomem"] = False
                c.update(phase="failed", scaleRun=False, failure="no_memory")
                return
            if w == "start":
                c.update(phase="rest", scaleRun=not plain, squeezes=0, stepStart=now, result=None, failure="",
                         sizes=[], peak=0, max=0, rest=[], rise=0, onset=None, last_onset=-10 ** 9,
                         pending_h=None, in_train=False, trains=0, next_clench=0)
                self.squeeze = None  # this reading may still carry an ordinary clench: not rest
                return
            elif w == "abort":
                if self.cal_measuring():
                    self.cal_fail("aborted")
                else:
                    c["phase"] = "off"
            elif w == "apply" and c.get("result") and not c["result"]["reject"] and not c["result"]["applied"]:
                r = c["result"]
                self.config.update(cal_clench=r["squeeze"], cal_rest=r["rest"], cal_noise=r["noise"])
                if not self.config.get("cal_ref_clench"):
                    self.config["cal_ref_clench"] = r["squeeze"]
                r["applied"] = True
                c["phase"] = "off"  # the device leaves the page
                self.mark_row("calibration")
                asyncio.get_running_loop().call_later(0.3, self.saved)
        if not self.cal_measuring():
            return
        if self.mode != 0:
            return self.cal_fail("not_manual")
        if self.motor > 0:
            return self.cal_fail("motor_on")
        if self.lock_state.get("locked"):
            return self.cal_fail("locked")
        if self.sensor_fault and not c["scaleRun"]:
            return self.cal_fail("no_readings")
        if c["phase"] in ("motorAsk", "motorRun"):
            return
        if c["phase"] == "rest":
            c["rest"].append(p)
            if now - c["stepStart"] >= self.cal_rest_ms():
                rest = c["rest"]
                c["restLevel"] = sum(rest) / len(rest)
                c["noise"] = max(1, int(max(rest) - min(rest)))
                c["need"] = max(50 if c["scaleRun"] else 15, 4 * c["noise"])
                c.update(phase="squeeze", stepStart=now, next_clench=now + 1500)
            return
        rise = int(p - c["restLevel"])
        c["rise"] = max(0, rise)
        need = c["need"]
        if not c["scaleRun"]:
            return self.cal_step_plain(now, rise)
        if rise >= need:
            if c["onset"] is None:
                c["onset"] = now
                if c["pending_h"] is not None and now - c["last_onset"] < self.CAL_GAP_MS:
                    # a train: the pending squeeze and this one are both dropped
                    c["pending_h"] = None
                    c["in_train"] = True
                    c["trains"] += 1
                elif now - c["last_onset"] < self.CAL_GAP_MS:
                    c["in_train"] = True
                else:
                    c["in_train"] = False
                c["last_onset"] = now
            c["peak"] = max(c["peak"], rise)
            c["max"] = max(c["max"], p)
        elif c["onset"] is not None:
            if not c["in_train"]:
                c["pending_h"] = c["peak"]
            c["onset"] = None
            c["peak"] = 0
        if c["pending_h"] is not None and c["onset"] is None and now - c["last_onset"] >= self.CAL_GAP_MS:
            c["sizes"].append(int(c["pending_h"]))
            c["pending_h"] = None
            c["squeezes"] = len(c["sizes"])
        if c["trains"] >= 3:
            return self.cal_fail("too_fast")
        if len(c["sizes"]) >= 3:
            s = sorted(c["sizes"])
            ref = self.config.get("cal_ref_clench") or s[1]
            r = {"rest": int(c["restLevel"]), "noise": c["noise"], "squeeze": s[1], "smallest": s[0], "largest": s[2],
                 "maxReading": int(c["max"]), "applied": False, "scalePermille": (s[1] * 1000 + ref // 2) // ref, "reject": ""}
            if self.hooks["calreject"]:
                r["reject"] = self.hooks["calreject"]
                self.hooks["calreject"] = ""
            elif s[2] > 2 * s[0]:
                r["reject"] = "uneven"
            elif not 500 <= r["scalePermille"] <= 2000:
                r["reject"] = "out_of_range"
            c["result"] = r
            c["phase"] = "result"
        elif now - c["stepStart"] >= self.CAL_SQUEEZE_MS:
            self.cal_fail("too_fast" if c["in_train"] else "no_squeeze")

    def cal_step_plain(self, now, rise):
        """Without Limit Scaling: a rise that comes down again is a squeeze, however close."""
        c = self.cal
        if rise >= c["need"]:
            c["peak"] = max(c["peak"], rise)
        elif c["peak"] and rise <= c["need"] // 2:
            c["sizes"].append(c["peak"])
            c.update(peak=0, squeezes=len(c["sizes"]), stepStart=now)
        if len(c["sizes"]) >= 3:
            mid = sorted(c["sizes"])[1]
            pct = max(25, min(300, self.config.get("calibrate_limit_percent", 100)))
            c["result"] = {"rest": int(c["restLevel"]), "noise": c["noise"], "squeeze": mid, "smallest": 0, "largest": 0,
                           "maxReading": 0, "suggested": max(10, min(2048, mid * pct // 100)),
                           "warnings": [w for w in self.hooks["calwarn"].split(",") if w], "applied": False}
            self.hooks["calwarn"] = ""
            c["phase"] = "result"
        elif now - c["stepStart"] >= self.CAL_SQUEEZE_MS:
            self.cal_fail("not_released" if c["peak"] else "no_squeeze")

    def cal_status(self):
        c = self.cal
        out = {"phase": c["phase"], "scaleRun": c["scaleRun"], "pending": c["pending"]}
        now = self.millis()
        if c["phase"] in ("rest", "squeeze"):
            out["squeezes"] = c["squeezes"]
            out["remainingMs"] = max(0, (self.cal_rest_ms() if c["phase"] == "rest" else self.CAL_SQUEEZE_MS) - (now - c["stepStart"]))
        if c["phase"] == "squeeze":
            out["rise"] = c["rise"]
            out["riseNeeded"] = c["need"]
            if not c["scaleRun"]:
                pass  # the device says one thing throughout
            elif c["onset"] is not None:
                out["prompt"] = "hold"
            elif c["in_train"] and now - c["last_onset"] < 2 * self.CAL_GAP_MS:
                out["prompt"] = "tooFast"
            elif now - c["last_onset"] < self.CAL_GAP_MS:
                out["prompt"] = "relax"
            else:
                out["prompt"] = "clench"
        if c["phase"] == "failed":
            out["failure"] = c["failure"]
        if c["phase"] == "result":
            out["result"] = dict(c["result"])
            if not c["scaleRun"]:
                out["result"]["limit"] = self.config["sensitivity_threshold"]
        out.update(enabled=bool(self.config.get("cal_enabled")), scalePermille=self.scale_permille())
        return out

    def cmd_calibrate(self, arg, c):
        action = arg.get("action") if isinstance(arg, dict) else None
        cal = self.cal
        cfg = self.config
        if action == "status":
            return self.cal_status()
        # As the firmware: "plain" with start, "limit" with apply, mean the run without Limit Scaling.
        limit = arg.get("limit") if action == "apply" else None
        plain = not self.hooks["nocalplain"] and (limit is not None or (action == "start" and arg.get("plain") is True))
        if plain and cfg.get("cal_enabled"):
            raise Refused("cal_enabled", "Limit Scaling (cal_enabled) is on")
        if action == "start":
            if not plain and not cfg.get("cal_enabled"):
                raise Refused("cal_disabled", "Limit Scaling (cal_enabled) is off")
            if self.mode != 0:
                raise Refused("not_manual", "Switch to manual mode first")
            if self.motor > 0:
                raise Refused("motor_on", "Turn the motor off first")
            if self.lock_state.get("locked"):
                raise Refused("locked", "The controls are locked")
            if self.upload is not None:
                raise Refused("installing", "A plugin is being installed")
            if self.cal_measuring() or cal["want"]:
                raise Refused("busy", "A calibration is running")
            if plain and self.sensor_fault:
                raise Refused("no_readings", "The pressure sensor gives no readings")
        elif action == "apply" and plain:
            if self.lock_state.get("locked"):
                raise Refused("locked", "The controls are locked")
            r = cal.get("result")
            if cal["phase"] != "result" or cal["scaleRun"] or r["suggested"] != limit:
                raise Refused("no_result", "No such result to apply")
        elif action == "apply":
            if not cfg.get("cal_enabled"):
                raise Refused("cal_disabled", "Limit Scaling (cal_enabled) is off")
            r = cal.get("result")
            if cal["phase"] != "result" or not cal["scaleRun"] or not r or r["reject"] or r["applied"]:
                raise Refused("no_result", "No result to apply")
        elif action == "setReference":
            if not cfg.get("cal_enabled"):
                raise Refused("cal_disabled", "Limit Scaling (cal_enabled) is off")
            if not cfg.get("cal_clench"):
                raise Refused("no_calibration", "No calibration stored")
            cfg["cal_ref_clench"] = cfg["cal_clench"]
            asyncio.get_running_loop().call_later(0.3, self.saved)
            return self.cal_status()
        elif action != "abort":
            raise Refused("invalid_argument", "Unknown action", errno=1)
        if cal["want"]:
            raise Refused("busy", "An earlier request has not been taken yet")
        before = self.cal_status()
        cal["want"] = {"start": "startPlain", "apply": "applyLimit"}[action] if plain else action
        cal["asked"] = limit
        cal["pending"] = True
        before["pending"] = True
        return before

    def track_inflation(self, now):
        # As util/inflation.c: motor off for 1 s, then a 2 s smoothing; a new rest starts afresh.
        if self.motor > 0:
            self.infl_resting = False
            self.infl_still = now
        elif now - self.infl_still >= 1000:
            if not self.infl_resting or self.infl_level is None:
                self.infl_level = self.pavg
            else:
                self.infl_level += (1 - math.exp(-29 / 2000)) * (self.pavg - self.infl_level)
            self.infl_resting = True
        else:
            self.infl_resting = False

    def inflation(self):
        pct = None if self.infl_level is None else min(100, max(0, int((max(0, self.infl_level) * 100 + 2047) // 4095)))
        target = self.config.get("inflation_target_percent", 0)
        if not target:
            status = "off"
        elif not self.infl_resting or pct is None:
            status = "motor"
        else:
            status = "low" if pct < target - 2 else "high" if pct > target + 2 else "ok"
        return {"percent": pct, "target": target, "status": status}

    def reading(self, now):
        return {"readings": {
            "pressure": int(self.pressure), "pavg": int(self.pavg), "motor": self.motor, "arousal": int(self.arousal),
            "denials": self.denials, "millis": now + 1, "runMode": MODES[self.mode], "detectState": DETECT[self.detect],
            "detectBaseline": self.baseline, "detectPeakCount": 0, "detectSustainedMs": self.sustained_ms,
            "detectLastIntervalMs": 0, "threshold": self.threshold(), "detectMode": "S", "seq": self.seq,
            "sampleMs": now, "ctl": self.ctl, "ctlLeftMs": self.ctl_left if self.mode == 1 and self.ctl == "cooldown" else 0,
            "trough": int(self.trough), **({} if self.hooks["nostop"] else {"stopLatched": self.stop_latched})}}

    def mark_row(self, name):
        if self.recording:
            self.recording["pending"].append(name)

    def user_stop(self, source):
        # As the firmware: a stop that ended a running session (EVT_USER_STOP), after it acted.
        self.emit_event("user_stop", 0, source=source)
        self.mark_row("user_stop")

    def set_sensor_fault(self, on):
        # As _sensor_fault_step: the stop, held, not reported as user_stop; one event each way.
        if on == self.sensor_fault:
            return
        self.sensor_fault = on
        if on:
            self.stop_latched = True
            self.set_mode(0)
            self.motor = 0
            self.motor_f = 0.0
        self.emit_event("sensor_fault", int(on))

    def emit_event(self, name, value, **extra):
        ev = {"name": name, "value": value, "millis": self.millis()}
        ev.update(extra)
        for c in self.clients:
            if c.events:
                c.queue.put_nowait({"event": ev})

    def broadcast_system(self, msg):
        for c in self.clients:
            if c.system:
                c.queue.put_nowait(msg)

    # ---- commands ----
    async def handle(self, client, text):
        if len(text) > 4096:
            client.queue.put_nowait({"error": "Frame too large", "code": "frame_too_large"})
            client.queue.put_nowait(None)
            return
        try:
            msg = json.loads(text)
        except ValueError:
            client.queue.put_nowait({"error": "Parse error", "code": "parse_error"})
            return
        if not isinstance(msg, dict):
            client.queue.put_nowait({"error": "Parse error", "code": "parse_error"})
            return
        client.last_cmd = time.monotonic()
        wait = self.busy_until - time.monotonic()
        if wait > 0:
            await asyncio.sleep(wait)
        out = {}
        async with self.lock:
            self.log_frames.append(dict(msg, _t=int(time.monotonic() * 1000)))
            del self.log_frames[:-80]
            for cmd, arg in msg.items():
                self.log_counts[cmd] = self.log_counts.get(cmd, 0) + 1
                nonce = arg.get("nonce") if isinstance(arg, dict) else None
                fn = getattr(self, "cmd_" + cmd, None)
                try:
                    if self.hooks["failreads"] and cmd in ("info", "streamReadings", "getState", "configList", "configSchema"):
                        self.hooks["failreads"] -= 1
                        raise Refused("no_memory", "Out of memory")
                    if self.hooks["toperror"] and cmd == self.hooks["toperror"]:
                        self.hooks["toperror"] = ""
                        client.queue.put_nowait({"error": "Out of memory", "code": "no_memory"})
                        return
                    if self.hooks["fail_next"] and cmd not in ("getState", "streamReadings", "streamEvents", "info"):
                        code = self.hooks["fail_next"]
                        self.hooks["fail_next"] = None
                        # What every command can be refused with as busy: a firmware update.
                        raise Refused(code, "Firmware update in progress" if code == "busy" else None)
                    if fn is None or (self.hooks["nofirmware"] and cmd.startswith("firmware")):
                        raise Refused("unknown_command", "NOT IMPLEMENTED")
                    if self.fwjob and cmd != "stop" and not cmd.startswith("firmware"):
                        raise Refused("busy", "Firmware update in progress")
                    reply = await fn(arg, client) if asyncio.iscoroutinefunction(fn) else fn(arg, client)
                except Refused as e:
                    reply = dict(e.reply)
                if reply is None:
                    reply = {}
                if nonce is not None:
                    reply["nonce"] = nonce
                if reply:
                    out[cmd] = reply
        if out:
            client.queue.put_nowait(out)

    def cmd_info(self, arg, c):
        return {"device": "Edge-o-Matic 3000", "serial": "MOCK0001", "hwVersion": "2.4.1",
                "fwVersion": self.fw, "apiLevel": 1,
                "features": [f for f in FEATURES if not (f == "stop" and self.hooks["nostop"])
                             and not (f == "statePlugins" and self.hooks["nostateplugins"])
                             and not (f == "calibrateLimit" and self.hooks["nocalplain"])
                             and not (f == "configResult" and self.hooks["noconfigresult"])
                             and not (f == "pluginConfig" and self.hooks["nopluginconfig"])
                             and not (f == "firmwareUpdate" and self.hooks["nofirmware"])], "readingsMaxHz": 50,
                "maxFrame": 4096, "maxDepth": 8}

    def cmd_getState(self, arg, c):
        s = {
            "runMode": MODES[self.mode], "mode": self.mode, "motor": self.motor, "motorMax": self.config["motor_max_speed"],
            "arousal": int(self.arousal), "threshold": self.in_force(), "pressure": int(self.pressure),
            "denials": self.denials, "pluginControl": self.mode == 2, "recording": self.recording is not None,
            "recordingDropped": 0, "recordingWriterStackMin": 3480 if self.boots > 1 or self.logs else 0,
            "sdCard": self.hooks["sd"],
            "recordingName": self.recording["name"] if self.recording else (self.saving_name if time.monotonic() < self.saving_until else None),
            "recordingElapsedMs": self.millis() - self.recording["t0"] if self.recording else None,
            "timeValid": self.time_offset is not None, "timeSynced": self.hooks["synced"],
            "lock": dict(self.lock_state),
            "detection": {"armed": bool(self.config.get("od_detection_armed", True)), "state": DETECT[self.detect]},
            "calScale": {"enabled": bool(self.config.get("cal_enabled", False)), "scalePermille": self.scale_permille(),
                         "clench": self.config.get("cal_clench", 0), "ref": self.config.get("cal_ref_clench", 0),
                         "rest": self.config.get("cal_rest", 0), "noise": self.config.get("cal_noise", 0)},
            "inflation": self.inflation(),
            "knobLight": "#%06x" % (self.knob if self.config.get("led_brightness", 1) else 0),
            "wifiOn": True, "btOn": bool(self.config.get("bt_on", False)),
            "btRunning": bool(self.config.get("bt_on", False)) and not self.hooks["btfail"], "freeHeap": 61234, "minFreeHeap": 38211, "largestFreeBlock": 30708,
            "wifiRssi": -58, "resetReason": "sw" if self.boots > 1 else "poweron", "controlGapMaxMs": self.gap_max,
            "controlGapMaxAt": self.gap_at, "stacks": {"main": 1840, "plugin": None, "httpd": 1210},
            **({} if self.hooks["plugingap"] == "none" else {
                "pluginGapMaxMs": int(self.hooks["plugingap"]), "pluginGapMaxAt": 4200 if int(self.hooks["plugingap"]) else 0}),
            **({} if self.hooks["cores"] == "none" else {"cores": dict(zip(
                ("main", "plugin", "httpd"), (None if x == "n" else int(x) for x in self.hooks["cores"].split(","))))}),
            # percents: core0,core0Max,core1,core1Max,main,mainMax,plugin,pluginMax
            **({} if self.hooks["cpu"] == "none" else {"cpu": None if self.hooks["cpu"] == "n" else dict(zip(
                ("core0", "core0Max", "core1", "core1Max", "main", "mainMax", "plugin", "pluginMax"),
                (int(x) for x in self.hooks["cpu"].split(","))))}),
            "readingsDropped": c.dropped, "readingsSkipped": self.skipped_rows,
            "clients": len(self.clients), "readingsSubscribers": sum(1 for x in self.clients if x.readings_ms),
            "fwVersion": self.fw, "millis": self.millis(),
            **({} if self.hooks["nostateplugins"] else {
                # The names of the plugins loaded, and which of them took the motor (statePlugins).
                "plugins": [p["name"] for p in self.plugins][:16],
                "pluginControlBy": self.plugin_owner if self.mode == 2 else None}),
        }
        if not self.hooks["nosensorfault"]:
            s["sensorFault"] = self.sensor_fault
        if not self.hooks["nostop"]:
            s["stopLatched"] = self.stop_latched
        if isinstance(arg, dict) and arg.get("resetControlGap") is True:
            self.gap_max = 0
            self.gap_at = 0
            if self.hooks["plugingap"] != "none":
                self.hooks["plugingap"] = "0"
        return s

    def cmd_configList(self, arg, c):
        out = dict(self.config)
        out["_filename"] = "/config.json"
        out["$version"] = 1
        return out

    def schema_items(self, help_):
        items = [dict(it) for it in (self.schema_help if help_ else self.schema_nohelp)]
        for it in items:
            if it["key"] == "motor_min_speed":
                it["max"] = self.config["motor_max_speed"]
            if it["key"] == "od_rhythmic_interval_max_ms":
                it["min"] = self.config["od_rhythmic_interval_min_ms"]
        return items

    def cmd_configSchema(self, arg, c):
        arg = arg if isinstance(arg, dict) else {}
        help_ = arg.get("help", True)
        if not isinstance(help_, bool):
            raise Refused("invalid_argument", errno=1)
        items = self.schema_items(help_)
        if "key" in arg:
            hit = [it for it in items if it["key"].lower() == str(arg["key"]).lower()]
            if not hit:
                raise Refused("not_found", errno=255)
            return {"total": len(items), "offset": items.index(hit[0]), "count": 1, "items": hit}
        offset = arg.get("offset", 0)
        if not isinstance(offset, int) or offset < 0 or offset > len(items):
            raise Refused("invalid_argument", errno=1)
        page, size = [], 0
        for it in items[offset:]:
            n = len(json.dumps(it))
            if page and size + n > 2900:
                break
            page.append(it)
            size += n
        out = {"total": len(items), "offset": offset, "count": len(page), "items": page}
        if offset + len(page) < len(items):
            out["next"] = offset + len(page)
        return out

    def takes(self, key, v):
        """As config_schema_takes: the right type, and one the setting's field can hold."""
        it = self.by_key.get(key)
        if it is None:
            return key in self.config  # one of the settings configSchema leaves out
        t = it["type"]
        if t == "bool":
            return isinstance(v, (bool, int, float))
        if t in ("int", "enum"):
            if isinstance(v, bool) or not isinstance(v, (int, float)):
                return False
            byte = it.get("max") is not None and it["max"] <= 255 and it.get("min", 0) >= 0
            return 0 <= v <= 255 if byte else -2**31 <= v < 2**31
        return isinstance(v, str) and len(v.encode()) <= it.get("maxLen", 255)

    def coerce(self, key, v):
        it = self.by_key.get(key)
        if it is None:
            return v
        t = it["type"]
        if t == "bool":
            return bool(v)
        if t in ("int", "enum"):
            v = int(v)
            lo = it.get("min")
            hi = it.get("max")
            if key == "motor_min_speed":
                hi = self.config["motor_max_speed"]
            if lo is not None and v < lo:
                v = lo
            if hi is not None and v > hi:
                v = hi
            if it.get("minNonZero") and 0 < v < it["minNonZero"]:
                v = it["minNonZero"]
        return v

    def cmd_configSet(self, arg, c):
        if not isinstance(arg, dict):
            raise Refused("invalid_argument", errno=1)
        vals = {k: v for k, v in arg.items() if k != "nonce"}
        if "remote_console_enabled" in vals and vals["remote_console_enabled"] != self.config["remote_console_enabled"]:
            raise Refused("local_only", "remote_console_enabled can only be changed on the device")
        if "time_zone" in vals and not re.match(r"^([A-Za-z]{3,10}|<[-+0-9A-Za-z]{3,10}>)[-+]?\d", str(vals["time_zone"])):
            raise Refused("invalid_argument", "time_zone is not a POSIX TZ string", errno=1)
        new = {}
        ignored = []
        for k, v in vals.items():
            # The mock's card has no certificate: use_ssl cannot be turned on.
            foreign = k.lower() == "remote_update_url" and self.fw_foreign(c)
            if foreign and v == self.config["remote_update_url"]:
                continue
            if self.takes(k, v) and not (k == "use_ssl" and v) and not foreign:
                new[k] = self.coerce(k, v)
            elif not k.startswith(("_", "$")) and k != "notSaved":
                ignored.append(k)
        after = dict(self.config, **new)
        if after["wifi_on"] and after["bt_on"] and not after["force_bt_coex"]:
            new["bt_on"] = False  # config_defs.c, _validate_config
        changed = [k for k, v in new.items() if self.config.get(k) != v]
        restart = [k for k in changed if self.by_key[k].get("restart")]
        self.config.update(new)
        asyncio.get_running_loop().call_later(0.3, self.saved)
        out = {}
        if restart:
            out = {"restartNeeded": True, "restartKeys": restart}
        if not self.hooks["noconfigresult"]:
            if ignored:
                out["ignored"] = ignored
                if "remote_update_url" in ignored and self.fw_foreign(c):
                    out.update(ignoredReasons={"remote_update_url": "not_own_page"}, address=self.fw_address() + "/")
            if not self.hooks["sd"] or self.not_saved:
                out["notSaved"] = self.not_saved if self.hooks["sd"] else "no_sd"
        return out

    def saved(self):
        self.not_saved = "no_sd" if not self.hooks["sd"] else "save_failed" if self.hooks["savefail"] else None
        why = {"notSaved": self.not_saved} if self.not_saved and not self.hooks["noconfigresult"] else {}
        self.broadcast_system({"configList": dict(self.config, **why)})
        self.emit_event("config_changed", 0, **why)

    def cmd_configSave(self, arg, c):
        if not self.hooks["sd"]:
            raise Refused("no_sd")
        if self.hooks["savefail"]:
            raise Refused("save_failed", "Could not write the settings file (ESP_FAIL)")
        self.not_saved = None
        return {"saved": True, "path": "/config.json"}

    def knob_report(self, now):
        """The knob_light event: on a change, at most every 200 ms, the latest always follows."""
        if self.knob_sent and (self.knob_sent[0] == self.knob or now - self.knob_sent[1] < 200):
            return
        self.knob_sent = (self.knob, now)
        self.emit_event("knob_light", self.knob, knobLight="#%06x" % self.knob)

    def set_mode(self, m, owner=None):
        # owner: the plugin that asked for the motor (request_motor_control); None when plugin
        # control was set any other way, and in every other mode.
        self.plugin_owner = owner if m == 2 else None
        if m != self.mode:
            self.mode = m
            # The mode colour: (mode + 1) as red, green, blue bits.
            self.knob = (0xFF0000 if (m + 1) & 4 else 0) | (0xFF00 if (m + 1) & 2 else 0) | (0xFF if (m + 1) & 1 else 0)
            if m == 1:
                self.ctl = "running"
                self.motor_f = self.config["motor_min_speed"]
            self.emit_event("mode_set", m, runMode=MODES[m])
            self.mark_row(["mode_manual", "mode_auto", "mode_plugin"][m])

    # ---- accessories: as src/system/accessory_link.c ----
    NEARBY = {"bt": [("LVS-Hush", "c0:11:22:33:44:5e"), ("47L121000", "c0:11:22:33:44:5f"), ("LVS-Domi", "c0:11:22:33:44:60")],
              "port": [("Mercury 1000", "50"), ("<Unknown 0x3C - 0>", "3c")]}
    SEARCH_S = 30

    def link_step(self):
        """Brings searches and connections up to now."""
        now, wait = time.monotonic(), self.hooks["accwait"] / 1000
        for which, k in self.links.items():
            if k["since"] is not None:
                shown = int((now - k["since"]) / 0.4) if which == "bt" else 2 * (now - k["since"] >= wait)
                k["found"] = self.NEARBY[which][:shown]
                over = now - k["since"] >= (self.SEARCH_S if which == "bt" else wait)
                why = "done" if over else "session_active" if self.session_active() and which == "bt" else None
                if which == "bt" and not self.bt_running():
                    why = "bluetooth_off"
                if why:
                    k["since"], k["ended"] = None, why
            con = k["connection"]
            if con and con["state"] == "connecting" and now >= k["due"]:
                con["state"], self.hooks["accresult"] = self.hooks["accresult"] or "connected", ""
                if con["state"] == "connected":
                    self.link_connected(which, con)

    def link_connected(self, which, con):
        dev = {"name": con["name"], "address": con["address"]}
        if which == "bt":
            self.toys.append(dict(dev, plugin="lovense-driver"))
            self.emit_event("device_connect", 0, device=con["name"], plugin="lovense-driver")
        elif not any(w["address"] == con["address"] for w in self.wired):
            self.wired.append(dict(dev, answers=True))

    def bt_running(self):
        return bool(self.config.get("bt_on")) and not self.hooks["btfail"]

    def link_waits(self):
        """The main task is held up: nothing starts, and what needs it is refused."""
        self.link_step()
        return self.links["port"]["since"] is not None or any(
            k["connection"] and k["connection"]["state"] == "connecting" for k in self.links.values())

    def link_guard(self):
        if self.link_waits():
            raise Refused("busy", "The device is connecting or searching for an accessory: try again shortly")

    def link_refused(self, which):
        if self.lock_state["locked"]:
            raise Refused("locked", "The controls are locked")
        if self.session_active():
            raise Refused("session_active", "Not while automatic or plugin mode is running or the motor is on")
        if which == "bt" and not self.bt_running():
            raise Refused("bluetooth_off", "Bluetooth is off")
        if self.link_waits() or self.upload:
            raise Refused("busy", "The device is busy with an accessory, a plugin or a calibration")

    def link_scan(self, which, arg):
        action = arg.get("action") if isinstance(arg, dict) else None
        if action not in (("start", "stop", "status") if which == "bt" else ("start", "status")):
            raise Refused("invalid_argument", "action must be start, stop or status")
        self.link_step()
        k = self.links[which]
        if action == "start" and k["since"] is None:
            self.link_refused(which)
            k.update(since=time.monotonic(), ended=None, found=[])
        elif action == "stop" and k["since"] is not None:
            k.update(since=None, ended="stopped")
        return {"scanning": k["since"] is not None, "ended": k["ended"],
                "devices": [{"name": n, "address": a} for n, a in k["found"]],
                "connection": dict(k["connection"]) if k["connection"] else None}

    def link_connect(self, which, arg):
        address = arg.get("address") if isinstance(arg, dict) else None
        if not isinstance(address, str):
            raise Refused("invalid_argument", "address must be a text")
        self.link_refused(which)
        k = self.links[which]
        name = next((n for n, a in k["found"] if a == address.lower()), None)
        if name is None:
            raise Refused("not_found", "The last search did not find this address")
        if which == "bt" and k["since"] is not None:
            k.update(since=None, ended="connecting")
        k["connection"] = {"name": name, "address": address.lower(), "state": "connecting"}
        k["due"] = time.monotonic() + self.hooks["accwait"] / 1000
        if which == "bt" and any(t["address"] == address.lower() for t in self.toys):
            self.hooks["accresult"] = "already_connected"
        return {"connecting": True}

    def cmd_bluetoothScan(self, arg, c):
        return self.link_scan("bt", arg)

    def cmd_bluetoothConnect(self, arg, c):
        return self.link_connect("bt", arg)

    def cmd_bluetoothDisconnect(self, arg, c):
        address = arg.get("address") if isinstance(arg, dict) else None
        if not isinstance(address, str):
            raise Refused("invalid_argument", "address must be a text")
        self.link_step()
        toy = next((t for t in self.toys if t["address"] == address.lower()), None)
        if toy is None:
            raise Refused("not_found", "No connected device has this address")
        self.toys.remove(toy)
        self.emit_event("device_disconnect", 0, device=toy["name"], plugin=toy["plugin"])
        return {"disconnecting": True}

    def cmd_accessoryScan(self, arg, c):
        return self.link_scan("port", arg)

    def cmd_accessoryConnect(self, arg, c):
        return self.link_connect("port", arg)

    def cmd_accessoryList(self, arg, c):
        self.link_step()
        return {"devices": [dict(w) for w in self.wired]}

    def cmd_setMode(self, arg, c):
        names = {"manual": 0, "automatic": 1, "manual_control": 0, "automaitc_control": 1, "plugin_control": 2}
        if not isinstance(arg, str) or arg.lower() not in names:
            raise Refused("invalid_argument", errno=1)
        if names[arg.lower()] != 0:
            self.link_guard()
            self.stop_latched = False  # automatic or plugin control ends a stop's hold
        self.set_mode(names[arg.lower()])
        return {"mode": MODES[self.mode]}

    def cmd_setMotor(self, arg, c):
        if not isinstance(arg, (int, float)) or isinstance(arg, bool):
            raise Refused("invalid_argument", errno=1)
        speed = max(0, min(255, int(arg)))
        if speed > 0:
            self.link_guard()
            self.stop_latched = False  # a speed ends a stop's hold; 0 keeps it
        out = {}
        was = self.mode
        before = self.motor
        if self.mode != 0:
            self.set_mode(0)
            out["mode"] = MODES[0]
            if speed == 0:
                self.user_stop("remote")
        self.motor = speed
        loop = asyncio.get_running_loop()
        if was == 1 and self.hooks["race"]:
            # An automatic step already under way writes its speed just after the command, at the
            # next sample (step); manual mode then keeps it (doc/WebUI.md, "STOP"; the same for a
            # speed, as the Orgasm button sends).
            self.race_write = max(before, 60)
        if was == 2 and self.hooks["retake"]:
            loop.call_later(0.3, self.plugin_retake)
        out["speed"] = speed
        return out

    def first_plugin(self):
        return self.plugins[0]["name"] if self.plugins else None

    def plugin_retake(self):
        # A plugin asks for the motor again. The device refuses it while a stop holds.
        if self.stop_latched:
            return
        self.set_mode(2, self.first_plugin())
        self.motor = 100

    def cmd_stop(self, arg, c):
        # As the firmware: manual, motor 0, held. The control loop applies it again, so neither an
        # automatic step under way (race) nor a plugin (retake) can start the motor afterwards.
        if self.hooks["nostop"]:
            raise Refused("unknown_command", "NOT IMPLEMENTED")
        was = self.mode
        running = self.mode != 0 or self.motor > 0
        self.stop_latched = True
        self.race_write = None  # the control loop applies the stop again over that step
        if self.mode != 0:
            self.set_mode(0)
        self.motor = 0
        self.motor_f = 0.0
        if running:
            self.user_stop("remote")
        if was == 2 and self.hooks["retake"]:
            asyncio.get_running_loop().call_later(0.3, self.plugin_retake)
        return {"mode": MODES[self.mode], "motor": self.motor, "stopLatched": self.stop_latched,
                "millis": self.millis()}

    def cmd_streamReadings(self, arg, c):
        if arg is False:
            c.readings_ms = 0
            return None
        hz = 15
        out = {}
        if isinstance(arg, dict) and "hz" in arg:
            if not isinstance(arg["hz"], (int, float)):
                raise Refused("invalid_argument", errno=1)
            hz = max(1, min(50, arg["hz"]))
            out["hz"] = hz
        c.readings_ms = int(1000 / hz + 0.5)
        c.system = True
        return out

    def cmd_streamEvents(self, arg, c):
        c.events = arg is not False
        return None

    def cmd_resetDenials(self, arg, c):
        self.denials = 0
        return {"denials": 0}

    def cmd_setLock(self, arg, c):
        if not isinstance(arg, dict) or not isinstance(arg.get("locked"), bool):
            raise Refused("invalid_argument", errno=1)
        self.lock_state = {"locked": arg["locked"], "reason": arg.get("reason", "Remote lock") if arg["locked"] else ""}
        self.emit_event("lock_changed", int(arg["locked"]), **self.lock_state)
        return dict(self.lock_state)

    def cmd_mark(self, arg, c):
        mid = 1
        if isinstance(arg, dict):
            mid = arg.get("id", 1)
        elif isinstance(arg, int) and not isinstance(arg, bool):
            mid = arg
        if not isinstance(mid, int) or not 1 <= mid <= 9:
            raise Refused("invalid_argument", errno=1)
        rec = self.recording is not None
        self.mark_row("mark%d" % mid)
        self.emit_event("mark", mid, recording=rec)
        return {"id": mid, "recording": rec}

    async def cmd_recordingStart(self, arg, c):
        self.link_guard()
        if not self.hooks["sd"]:
            raise Refused("no_sd")
        if time.monotonic() < self.saving_until:
            raise Refused("saving")
        if self.recording:
            return {"recording": True, "name": self.recording["name"]}
        await asyncio.sleep(1.0 if self.hooks["slowcard"] else 0.25)
        w = self.wall()
        name = time.strftime("log-%Y%m%d-%H%M%S.csv", time.localtime(w)) if w else "log-boot%d-%d.csv" % (self.boots, self.millis() // 1000)
        self.recording = {"name": name, "t0": self.millis(), "rows": [CSV_HEADER], "pending": []}
        if self.hooks["slowcard"]:
            return {"recording": True, "starting": True}
        return {"recording": True, "name": name}

    async def cmd_recordingStop(self, arg, c):
        self.link_guard()
        if not self.recording:
            return {"recording": False}
        r = self.recording
        self.recording = None
        self.logs[r["name"]] = "".join(r["rows"]).encode()
        self.saving_name = r["name"]
        if self.hooks["slowcard"]:
            self.saving_until = time.monotonic() + 3
            await asyncio.sleep(1.0)
            return {"recording": False, "name": r["name"], "saving": True}
        await asyncio.sleep(0.2)
        return {"recording": False, "name": r["name"], "dropped": 0, "writerStackFree": 3480}

    def open_name(self):
        if self.recording:
            return self.recording["name"]
        if time.monotonic() < self.saving_until:
            return self.saving_name
        return None

    def cmd_logList(self, arg, c):
        if not self.hooks["sd"]:
            raise Refused("no_sd")
        offset = arg.get("offset", 0) if isinstance(arg, dict) else 0
        if not isinstance(offset, int) or offset < 0:
            raise Refused("invalid_argument", errno=1)
        names = sorted(self.logs, key=lambda n: zlib.crc32(n.encode()))  # the card's order: any
        if self.recording:
            names.append(self.recording["name"])
        page = names[offset:offset + 60]
        logs = []
        for n in page:
            e = {"name": n, "size": len(self.logs.get(n, b"")) if n in self.logs else sum(len(x) for x in self.recording["rows"])}
            if n == self.open_name():
                e["recording"] = True
            logs.append(e)
        out = {"offset": offset, "count": len(logs), "logs": logs}
        if offset + len(page) < len(names):
            out["next"] = offset + len(page)
        return out

    async def cmd_logGet(self, arg, c):
        if not isinstance(arg, dict):
            raise Refused("invalid_argument", errno=1)
        if not self.hooks["sd"]:
            raise Refused("no_sd")
        if self.session_active():
            raise Refused("session_active")
        if self.open_name():
            raise Refused("recording_active")
        name = arg.get("name")
        if not isinstance(name, str) or not re.match(r"^[A-Za-z0-9._-]+\.csv$", name):
            raise Refused("invalid_argument", errno=1)
        if name not in self.logs:
            raise Refused("not_found", errno=255)
        if self.hooks["slowlog"]:
            await asyncio.sleep(self.hooks["slowlog"] / 1000)
        data = self.logs[name]
        offset = arg.get("offset", 0)
        binary = arg.get("binary") is True
        most = 4096 if binary else 2048
        length = arg.get("length", most)
        if not isinstance(offset, int) or offset < 0 or not isinstance(length, int) or not 1 <= length <= most:
            raise Refused("invalid_argument", errno=1, chunk=most)
        if offset > len(data):
            raise Refused("bad_offset", size=len(data))
        piece = data[offset:offset + length]
        crc = zlib.crc32(piece)
        def on_the_way(sent):
            """The corrupt hook: a byte in the middle damaged."""
            if self.hooks["corrupt"] <= 0 or not sent:
                return sent
            self.hooks["corrupt"] -= 1
            at = len(sent) // 2
            return sent[:at] + bytes([sent[at] ^ 0x55]) + sent[at + 1:]

        nxt = offset + len(piece)
        reply = {"name": name, "size": len(data), "offset": offset, "length": len(piece), "crc32": crc,
                 "next": nxt, "eof": nxt >= len(data)}
        if binary:
            # writer() sends the bytes in a frame of their own, before the reply.
            if arg.get("deflate") is True and self.hooks["pack"]:
                pack = zlib.compressobj(1, zlib.DEFLATED, -15, 8, zlib.Z_FIXED)
                return dict(reply, binary=True, deflate=True, _bytes=on_the_way(pack.compress(piece) + pack.flush()))
            return dict(reply, binary=True, _bytes=on_the_way(piece))
        return dict(reply, data=base64.b64encode(on_the_way(piece)).decode())

    def cmd_pluginList(self, arg, c):
        plugins = self.plugins
        if self.hooks["nopluginconfig"]:
            plugins = [{k: v for k, v in p.items() if k != "hasSettings"} for p in plugins]
        if not (isinstance(arg, dict) and arg.get("details") is True):
            plugins = [{k: v for k, v in p.items() if k not in ("permissions", "warningId")} for p in plugins]
        else:
            plugins = [dict(p, removed=True) if p["name"].lower() in self.removed else p for p in plugins]
        return {"plugins": plugins, "skipped": self.skipped}

    def plugin_settings_of(self, arg):
        if self.hooks["nopluginconfig"]:
            raise Refused("unknown_command")
        name = arg.get("name") if isinstance(arg, dict) else None
        if not isinstance(name, str) or not 1 <= len(name.encode()) <= 32:
            raise Refused("invalid_argument", "name must be a plugin's name")
        if name not in self.plugin_settings:
            raise Refused("not_found", "No plugin of this name is loaded", name=name)
        self.link_guard()
        return name, self.plugin_settings[name]

    def cmd_pluginConfig(self, arg, c):
        name, settings = self.plugin_settings_of(arg)
        disp = next((p["displayName"] for p in self.plugins if p["name"] == name), name)
        return {"name": name, "displayName": disp, "settings": [dict(s) for s in settings]}

    def cmd_pluginConfigSet(self, arg, c):
        """As the firmware: every value checked first (all or nothing), exact keys, the lock lets
        only enabled true -> false through, a repeated value is no change."""
        name, settings = self.plugin_settings_of(arg)
        values = arg.get("values")
        if not isinstance(values, dict) or not values:
            raise Refused("invalid_argument", "values must be an object of settings")
        by_key = {s["key"]: s for s in settings}
        locked = self.lock_state.get("locked")
        changes = {}
        for k, v in values.items():
            s = by_key.get(k)
            if s is None:
                raise Refused("unknown_key", "The plugin has no setting " + k, name=name, key=k)
            t = s["type"]
            if t == "bool" and not isinstance(v, bool):
                raise Refused("wrong_type", k + ": wrong type", name=name, key=k)
            if t == "int":
                if isinstance(v, bool) or not isinstance(v, (int, float)) or v != int(v):
                    raise Refused("wrong_type", k + ": wrong type", name=name, key=k)
                lo = min(x for x in (s.get("min", -2**31), s["default"], s["value"]))
                hi = max(x for x in (s.get("max", 2**31 - 1), s["default"], s["value"]))
                if not lo <= v <= hi:
                    raise Refused("out_of_range", "%s must be from %d to %d" % (k, lo, hi), name=name, key=k, min=lo, max=hi)
                v = int(v)
            if t == "string":
                if not isinstance(v, str):
                    raise Refused("wrong_type", k + ": wrong type", name=name, key=k)
                if len(v.encode()) > 128:
                    raise Refused("too_long", k + ": at most 128 bytes", name=name, key=k)
            changed = v != s["value"]
            if locked and changed and not (k == "enabled" and t == "bool" and v is False):
                raise Refused("locked", "The controls are locked: only turning the plugin off (enabled false) is allowed", name=name, key=k)
            if changed:
                changes[k] = v
        if changes and not self.hooks["sd"]:
            raise Refused("no_sd", "No SD card", name=name)
        for k, v in changes.items():
            by_key[k]["value"] = v
        return {"name": name, "changed": len(changes)}

    def plugin_guard(self):
        if not self.hooks["sd"]:
            raise Refused("no_sd")
        if self.session_active():
            raise Refused("session_active")
        self.link_guard()

    async def cmd_pluginInstall(self, arg, c):
        if not isinstance(arg, dict) or not isinstance(arg.get("name"), str) or not re.match(r"^[A-Za-z0-9_-]{1,32}$", arg["name"]):
            raise Refused("invalid_argument", errno=1)
        name = arg["name"]
        if arg.get("abort") is True:
            had = self.upload is not None and self.upload["name"] == name
            if had:
                self.upload = None
            return {"aborted": had}
        self.plugin_guard()
        if "size" in arg:
            size = arg["size"]
            if not isinstance(size, int) or size <= 0:
                raise Refused("invalid_argument", errno=1)
            if size > PLUGIN_MAX:
                raise Refused("too_large", maxSize=PLUGIN_MAX)
            self.upload = {"name": name, "size": size, "crc": arg.get("crc32"), "data": bytearray()}
            replaces = any(p["name"] == name for p in self.plugins) or name in self.plugin_files
            return {"chunk": 2048, "next": 0, "replaces": replaces}
        up = self.upload
        if not up or up["name"] != name:
            raise Refused("no_upload")
        if self.hooks["slowlog"]:
            await asyncio.sleep(self.hooks["slowlog"] / 1000)
        if arg.get("offset") != len(up["data"]):
            raise Refused("bad_offset", next=len(up["data"]))
        try:
            piece = base64.b64decode(arg.get("data", ""), validate=True)
        except Exception:
            raise Refused("invalid_argument", errno=1)
        if len(piece) > 2048 or len(up["data"]) + len(piece) > up["size"]:
            raise Refused("invalid_argument", errno=1)
        up["data"] += piece
        if len(up["data"]) < up["size"]:
            return {"next": len(up["data"])}
        self.upload = None
        data = bytes(up["data"])
        if up["crc"] is not None and zlib.crc32(data) != up["crc"]:
            raise Refused("crc_mismatch")
        try:
            doc = json.loads(data)
            assert isinstance(doc, dict)
        except Exception:
            raise Refused("invalid_json")
        if doc.get("name") != name:
            raise Refused("name_mismatch", pluginName=doc.get("name"))
        replaced = any(p["name"] == name for p in self.plugins) or name in self.plugin_files
        self.removed.discard(name.lower())
        # Loaded at once (2.1.1-dev.17), unless the noload hook names why not: then at the restart.
        # The loadms hook: the load takes that long, and as on the device (its web server waits)
        # nothing at all is sent meanwhile.
        if self.hooks["loadms"]:
            self.quiet_until = time.monotonic() + self.hooks["loadms"] / 1000
            await asyncio.sleep(self.hooks["loadms"] / 1000)
        why = self.hooks["noload"]
        out = {"next": len(data), "version": str(doc.get("version", "")), "path": "/plugins/%s/plugin.json" % name,
               "replaced": replaced, "restartNeeded": bool(why), "installed": True, "loaded": not why}
        if why:
            self.plugin_files[name] = data
            out["loadError"] = why
            if why == "low_memory":
                # As the device for a part a quarter of the file (util/plugin_live.h).
                out.update(freeHeap=46120, heapNeeded=12288 + len(data) + 3 * (len(data) // 4) + 2048)
        else:
            unloaded = any(p["name"] == name for p in self.plugins)
            self.plugins = [p for p in self.plugins if p["name"] != name]
            self.plugins.append({"name": name, "displayName": doc.get("display_name", name),
                                 "version": str(doc.get("version", "")), "type": doc.get("type", "feature"),
                                 "description": doc.get("description", ""),
                                 "permissions": doc.get("permissions", []), "warningId": doc.get("warning_id", "")})
            self.plugin_files.pop(name, None)
            out["unloaded"] = unloaded
        self.emit_event("plugin_installed", len(data), plugin=name, version=str(doc.get("version", "")), loaded=not why)
        return out

    def cmd_pluginRemove(self, arg, c):
        if not isinstance(arg, dict) or not isinstance(arg.get("name"), str) or not re.match(r"^[A-Za-z0-9_-]{1,32}$", arg["name"]):
            raise Refused("invalid_argument", errno=1)
        self.plugin_guard()
        name = arg["name"].lower()
        loaded = [p for p in self.plugins if p["name"].lower() == name]
        if not loaded and name not in {k.lower() for k in self.plugin_files} and name not in self.removed:
            raise Refused("not_found", removed=False)
        self.removed.add(name)
        self.plugin_files = {k: v for k, v in self.plugin_files.items() if k.lower() != name}
        return {"name": arg["name"], "paths": ["/plugins/%s/plugin.off" % name], "removed": True, "restartNeeded": bool(loaded)}

    def cmd_clientList(self, arg, c):
        now = time.monotonic()
        out = []
        for x in self.clients:
            e = {"id": x.id, "ip": "127.0.0.1", "port": 50000 + x.id, "connectedMs": int((now - x.connected) * 1000),
                 "readingsHz": round(1000 / x.readings_ms, 1) if x.readings_ms else 0, "events": x.events,
                 "readingsDropped": x.dropped}
            if x is c:
                e["you"] = True
            if x.last_cmd is not None:
                e["lastCommandAgoMs"] = int((now - x.last_cmd) * 1000)
            out.append(e)
        return {"clients": out}

    def cmd_getWiFiStatus(self, arg, c):
        return {"ssid": self.config["wifi_ssid"], "ip": "127.0.0.1", "rssi": -58, "connected": True}

    def cmd_getSDStatus(self, arg, c):
        n = 7948206080 if self.hooks["sd"] else 0
        return {"size": n // 1000000, "sizeBytes": n, "type": ""}

    def cmd_time(self, arg, c):
        w = self.wall()
        t = int(w) if w else int(time.monotonic() - self.t0)
        local = time.strftime("%Y-%m-%dT%H:%M:%S+00:00", time.gmtime(t))
        return {"time": t, "timeValid": w is not None, "synced": self.hooks["synced"], "timeZone": self.config["time_zone"], "local": local}

    def cmd_setTime(self, arg, c):
        if isinstance(arg, (int, float)) and not isinstance(arg, bool):
            arg = {"time": arg}
        if not isinstance(arg, dict) or ("time" not in arg and "timeZone" not in arg):
            raise Refused("invalid_argument", errno=1)
        t = arg.get("time")
        if t is not None and (not isinstance(t, int) or not 1735689600 <= t <= 2147483647):
            raise Refused("invalid_argument", errno=1)
        set_ = False
        if t is not None and not self.hooks["synced"]:
            self.time_offset = t - time.monotonic()
            set_ = True
        if "timeZone" in arg:
            if not re.match(r"^([A-Za-z]{3,10}|<[-+0-9A-Za-z]{3,10}>)[-+]?\d", str(arg["timeZone"])) or len(arg["timeZone"]) > 63:
                raise Refused("invalid_argument", errno=1)
            self.config["time_zone"] = arg["timeZone"]
        out = self.cmd_time({}, c)
        del out["local"]
        out["timeSet"] = set_
        return out

    def cmd_restart(self, arg, c):
        if self.session_active():
            raise Refused("session_active")
        rec = self.recording is not None
        if not self.restarting:
            self.restarting = True
            asyncio.get_running_loop().call_later(0.5, lambda: asyncio.ensure_future(self.do_restart()))
        return {"restarting": True, "recording": rec}

    async def do_restart(self):
        if self.recording:
            await self.cmd_recordingStop({}, None)
        self.down_until = time.monotonic() + 4
        self.drop_all()
        await asyncio.sleep(4)
        self.boot()

    # ---- firmware updates (src/api/firmware.c, src/util/firmware_job.c) ----
    # As web_origin_check(), roughly: the Origin is the Host, the first X-Forwarded-Host or the device's address.
    def fw_address(self):
        return "http://127.0.0.1:%d" % ARGS.port

    def fw_foreign(self, c):
        head = c.ws.request.headers
        origin = head.get("Origin")
        return origin is not None and origin.split("://")[-1].lower() not in (
            head.get("Host", "").lower(), head.get("X-Forwarded-Host", "").split(",")[0].strip().lower(),
            self.fw_address().split("://")[1])

    def fw_own_page(self, c):
        if self.fw_foreign(c):
            raise Refused("not_own_page", "Firmware updates are taken from the device's own page only", address=self.fw_address() + "/")

    def fw_refused(self):
        if self.fwjob:
            raise Refused("updating", "Another firmware update is running")
        if self.lock_state["locked"]:
            raise Refused("locked", "The controls are locked")
        if self.session_active():
            raise Refused("session_active")
        if self.recording:
            raise Refused("recording_active")
        if self.upload:
            raise Refused("busy", "A plugin is being installed")
        self.link_guard()
        if time.monotonic() < self.trial_until:
            raise Refused("not_confirmed")

    def fw_check(self, arg):
        """As firmware_image_check, on the first bytes and the segments' lengths."""
        try:
            size, segments = arg["size"], arg["segments"]
            head = base64.b64decode(arg["head"], validate=True)
            assert isinstance(size, int) and all(isinstance(n, int) for n in segments)
        except Exception:
            raise Refused("invalid_argument", "Give size, head and segments")
        if len(head) < 288 or head[0] != 0xE9 or not 0 < head[1] <= 16:
            raise Refused("not_firmware")
        if head[12] | head[13] << 8:
            raise Refused("wrong_chip")
        if head[32:36] != b"\x32\x54\xcd\xab" or head[80:112].split(b"\0")[0] != b"edge-o-matic-3000":
            raise Refused("wrong_firmware")
        if size > 0x1E0000:
            raise Refused("too_large", maxSize=0x1E0000)
        end = 24 + sum(8 + n for n in segments)
        if len(segments) != head[1] or (end + 16 & ~15) + 32 != size:
            raise Refused("wrong_size")
        return head[48:80].split(b"\0")[0].decode()

    def fw_abort(self, client):
        job = self.fwjob
        if not job or (job["upload"] and job["client"] is not client) or job["state"] not in ("preparing", "receiving", "downloading"):
            return {"aborted": False}
        self.fw_end("cancelled")
        return {"aborted": True}

    def fw_end(self, why):
        self.fwjob = None
        self.fwresult = why

    def fw_start(self, job):
        self.fwjob, self.fwresult = job, None
        job.update(state="preparing", done=0)
        asyncio.ensure_future(self.fw_run(job))

    async def fw_run(self, job):
        """The main task's part: prepares, downloads, checks, restarts."""
        await asyncio.sleep(self.hooks["fwprep"] / 1000)
        if self.fwjob is not job:
            return
        if self.hooks["fwend"]:
            why, self.hooks["fwend"] = self.hooks["fwend"], ""
            return self.fw_end(why)
        if job["upload"]:
            job["state"] = "receiving"
            while job["done"] < job["size"]:
                await asyncio.sleep(0.05)
                if self.fwjob is not job:
                    return
                if job["client"] not in self.clients:
                    return self.fw_end("disconnected")
        else:
            if not self.hooks["fwonline"]:
                return self.fw_end("no_update")
            job.update(state="downloading", version=self.hooks["fwonline"], size=1622208)
            while job["done"] < job["size"]:
                await asyncio.sleep(0.1)
                if self.fwjob is not job:
                    return
                job["done"] = min(job["size"], job["done"] + 60000)
        job["state"] = "verifying"
        await asyncio.sleep(0.8)
        if job["upload"] and bytes(job["data"][-1:]) == b"!":  # a test's damaged file
            return self.fw_end("verify_failed")
        job["state"] = "restarting"
        await asyncio.sleep(1.5)
        self.down_until = time.monotonic() + 2
        self.drop_all()
        await asyncio.sleep(2)
        self.fwjob = None
        self.boot()
        if self.hooks["fwbad"]:
            self.hooks["fwbad"] = False
            return
        old = self.fw, self.partition
        self.fw = job["version"]
        self.partition = "app1" if self.partition == "app0" else "app0"
        self.trial_until = time.monotonic() + self.hooks["fwtrial"] / 1000
        if self.hooks["fwback"]:
            self.hooks["fwback"] = False
            await asyncio.sleep(3)
            self.down_until = time.monotonic() + 1
            self.drop_all()
            await asyncio.sleep(1)
            self.boot()
            self.fw, self.partition = old
            self.trial_until = 0

    def cmd_firmwareInfo(self, arg, c):
        job = self.fwjob
        out = {"version": self.fw, "partition": self.partition, "confirmed": time.monotonic() >= self.trial_until,
               "allowed": not self.fw_foreign(c), "address": self.fw_address() + "/",
               "state": job["state"] if job else "idle"}
        if job:
            out.update(upload=job["upload"], done=job["done"], size=job["size"])
        if self.fwresult:
            out["result"] = self.fwresult
        return out

    def cmd_firmwareOnline(self, arg, c):
        self.fw_own_page(c)
        if arg.get("abort") is True:
            return self.fw_abort(c)
        if not self.config["remote_update_url"]:
            raise Refused("no_feed")
        self.fw_refused()
        self.fw_start({"upload": False, "client": c, "size": 0})
        return {"state": "preparing"}

    def cmd_firmwareUpload(self, arg, c):
        self.fw_own_page(c)
        if arg.get("abort") is True:
            return self.fw_abort(c)
        version = self.fw_check(arg)
        self.fw_refused()
        key = [int(x) for x in re.findall(r"\d+", version)[:3]]
        mine = [int(x) for x in re.findall(r"\d+", self.fw)[:3]]
        out = {"version": version, "compare": "older" if key < mine else "newer" if key > mine else "same"}
        if arg.get("check") is not True:
            self.fw_start({"upload": True, "client": c, "size": arg["size"], "version": version, "data": bytearray()})
            out.update(state="preparing", chunk=4092)
        return out

    async def fw_piece(self, client, frame):
        async with self.lock:
            await asyncio.sleep(self.hooks["fwpiece"] / 1000)
            job = self.fwjob
            if not job or job["state"] != "receiving" or job["client"] is not client:
                r = {"next": job["done"] if job else 0, "error": "Piece not written", "code": "no_upload"}
            elif int.from_bytes(frame[:4], "little") != job["done"]:
                r = {"next": job["done"], "error": "Piece not written", "code": "bad_offset"}
            elif not 4 < len(frame) <= 4096 or job["done"] + len(frame) - 4 > job["size"]:
                r = {"next": job["done"], "error": "Piece not written", "code": "invalid_argument"}
            else:
                job["data"] += frame[4:]
                job["done"] = len(job["data"])
                self.last_file = zlib.crc32(job["data"])
                self.pieces = getattr(self, "pieces", 0) + 1
                r = {"next": job["done"]}
        client.queue.put_nowait({"firmwareUpload": r})

    def cmd_getDevices(self, arg, c):
        self.link_step()
        return {"devices": [dict(t) for t in self.toys]}

    def cmd_serialCmd(self, arg, c):
        # The page must never send this; /_mock/log shows if it did.
        raise Refused("local_only", "Remote console is off")

    # ---- sockets ----
    def drop_all(self):
        for c in list(self.clients):
            c.ws.transport.abort()


DEV = None


def page_response(request):
    _, gz = build_page.build(minify=not ARGS.no_minify, dev=not ARGS.prod)
    etag = '"mock-%08x"' % zlib.crc32(gz)
    inm = request.headers.get("If-None-Match", "")
    hdr = Headers()
    hdr["Cache-Control"] = "no-cache"
    hdr["ETag"] = etag
    hdr["Connection"] = "close"
    if etag in [x.strip() for x in inm.split(",")]:
        return Response(304, "Not Modified", hdr)
    hdr["Content-Type"] = "text/html; charset=utf-8"
    hdr["Content-Encoding"] = "gzip"
    hdr["Content-Length"] = str(len(gz))
    return Response(200, "OK", hdr, gz)


def json_response(obj, status=200):
    body = json.dumps(obj, indent=1).encode()
    hdr = Headers()
    hdr["Content-Type"] = "application/json"
    hdr["Content-Length"] = str(len(body))
    hdr["Connection"] = "close"
    hdr["Cache-Control"] = "no-store"
    return Response(status, "OK", hdr, body)


def mock_hook(path, q):
    d = DEV
    one = {k: v[0] for k, v in q.items()}
    if path == "/_mock/state":
        return {"now": int(time.monotonic() * 1000), "mode": MODES[d.mode], "motor": d.motor, "denials": d.denials, "stopLatched": d.stop_latched, "arousal": d.arousal, "clients": len(d.clients),
                "hooks": d.hooks, "lock": d.lock_state, "recording": d.recording and d.recording["name"],
                "plugins": [p["name"] for p in d.plugins], "pluginFiles": list(d.plugin_files),
                "removed": sorted(d.removed), "fw": d.fw, "partition": d.partition, "fwresult": d.fwresult, "fwstate": d.fwjob and d.fwjob["state"],
                "fwfile": getattr(d, "last_file", None), "fwpieces": getattr(d, "pieces", 0), "logs": {k: {"size": len(v), "crc32": "%08x" % zlib.crc32(v)} for k, v in d.logs.items()},
                "config": {k: v for k, v in d.config.items() if k != "wifi_key"}}
    if path == "/_mock/set":
        for k, v in one.items():
            if v == "" and k not in ("noload", "cfg_remote_update_url"):
                continue  # as before blank values were kept: only for these does one mean something
            if k == "mode":
                m = {"manual": 0, "auto": 1, "plugin": 2}[v]
                d.set_mode(m, one.get("owner") or d.first_plugin() if m == 2 else None)
            elif k == "motor":
                d.motor = int(v)
                d.motor_f = float(v)
            elif k == "arousal":
                d.arousal = float(v)
            elif k == "lock":
                d.lock_state = {"locked": v == "1", "reason": one.get("reason", "Session running") if v == "1" else ""}
                d.emit_event("lock_changed", int(v == "1"), **d.lock_state)
            elif k in ("sd", "slowcard", "race", "retake", "synced", "pack", "nostop", "nostateplugins", "nopluginconfig", "btfail", "nosensorfault", "savefail", "noconfigresult", "calnomem", "nocalplain",
                       "nofirmware", "fwbad", "fwback"):
                d.hooks[k] = v == "1"
            elif k in ("button", "knob"):
                if not d.lock_state.get("locked"):
                    d.stop_latched = False
                    if k == "knob" and d.mode == 0:
                        d.motor = max(0, min(255, d.motor + int(one.get("delta", "10"))))
                        d.motor_f = float(d.motor)
            elif k == "sensorfault":
                d.set_sensor_fault(v == "1")
            elif k == "busy":
                d.busy_until = time.monotonic() + int(v) / 1000
            elif k in ("calfast", "calclench"):
                d.hooks[k] = v == "1"
            elif k == "fixture":
                d.logs["fixture-%s.csv" % v] = fixture_csv(v)
            elif k == "knobcolor":
                d.knob = int(v.lstrip("#"), 16) & 0xFFFFFF  # a plugin's set_led_color
            elif k == "fw":
                d.fw = v
            elif k == "calopen":
                d.cal.update(phase="ready" if v == "1" else "off", scaleRun=False)
            elif k == "calmotor":
                d.cal.update(phase="motorAsk" if v == "ask" else "motorRun", scaleRun=False)
            elif k in ("calreject", "calwarn", "toperror", "fwend", "fwonline", "cores", "cpu", "plugingap", "accresult"):
                d.hooks[k] = v
            elif k == "endreadings":
                for c in d.clients:
                    c.readings_ms = 0
            elif k in ("corrupt", "slowlog", "offset", "rtt", "loadms", "calrest", "failreads", "fwpiece", "fwprep", "fwtrial", "accwait"):
                d.hooks[k] = int(v)
            elif k == "manylogs":
                # So many small recordings, one a day, in no particular order on the card.
                for i in range(int(v)):
                    d.logs[time.strftime("log-%Y%m%d-120000.csv", time.gmtime(1767225600 + 86400 * i))] = CSV_HEADER.encode()
            elif k == "biglog":
                d.logs["log-20261205-200000.csv"] = synthetic_csv(int(v), 4)
            elif k == "denials":
                d.denials = int(v)
            elif k == "rest":
                d.baseline = int(v)
                d.pavg = d.last_p = float(v)
                d.trough = int(v)
            elif k.startswith("cfg_") and k[4:] in d.config:
                # A setting changed on the device itself (a menu), as "cfg_cal_enabled=1".
                old = d.config[k[4:]]
                d.config[k[4:]] = (v == "1") if isinstance(old, bool) else int(v) if isinstance(old, int) else v
            elif k == "fail_next":
                d.hooks["fail_next"] = v
            elif k == "noload":
                d.hooks["noload"] = v or None
            elif k == "time_valid":
                d.time_offset = (time.time() - time.monotonic()) if v == "1" else None
            elif k == "drops":
                for c in d.clients:
                    if c.readings_ms:
                        c.dropped += int(v)
            elif k in ("reason", "delta", "owner"):
                pass
            else:
                return {"error": "unknown hook " + k}
        return {"ok": True}
    if path == "/_mock/drop":
        n = len(d.clients)
        d.drop_all()
        return {"dropped": n}
    if path == "/_mock/down":
        s = float(one.get("s", "5"))
        d.down_until = time.monotonic() + s
        n = len(d.clients)
        d.drop_all()
        return {"dropped": n, "downFor": s}
    if path == "/_mock/log":
        return {"counts": d.log_counts, "last": d.log_frames[-30:]}
    if path == "/_mock/reset_log":
        d.log_counts = {}
        d.log_frames = []
        return {"ok": True}
    return None


def process_request(connection, request):
    url = urlsplit(request.path)
    upgrade = "websocket" in request.headers.get("Upgrade", "").lower()
    if url.path.startswith("/_mock/"):
        out = mock_hook(url.path, parse_qs(url.query, keep_blank_values=True))
        return json_response(out) if out is not None else json_response({"error": "no such hook"}, 404)
    if time.monotonic() < DEV.down_until:
        return json_response({"error": "device restarting"}, 503)
    if url.path == "/":
        return None if upgrade else page_response(request)
    return json_response({"error": "not found"}, 404)


async def writer(c):
    while True:
        msg = await c.queue.get()
        # The rtt hook: each frame arrives rtt ms after it was queued (not after the one before),
        # as on a network: frames in flight overlap, the order stays.
        rtt = DEV.hooks["rtt"]
        if rtt and isinstance(msg, dict) and "_queued" in msg:
            await asyncio.sleep(max(0, msg.pop("_queued") + rtt / 1000 - time.monotonic()))
        elif isinstance(msg, dict):
            msg.pop("_queued", None)
        if msg is None:
            await c.ws.close()
            return
        if "readings" in msg:
            c.pending_readings -= 1
        try:
            if isinstance(msg.get("logGet"), dict) and "_bytes" in msg["logGet"]:
                await c.ws.send(msg["logGet"].pop("_bytes"))
            await c.ws.send(json.dumps(msg, separators=(",", ":")))
        except Exception:
            return


async def handler(ws):
    d = DEV
    # esp_http_server purges the least recently used socket when all four are taken.
    if len(d.clients) >= MAX_SOCKETS:
        lru = min(d.clients, key=lambda x: x.last_cmd or x.connected)
        lru.ws.transport.abort()
    c = Client(ws, d.next_id)
    d.next_id += 1
    d.clients.append(c)
    task = asyncio.ensure_future(writer(c))
    try:
        async for text in ws:
            if isinstance(text, bytes):
                await d.fw_piece(c, text)
                continue
            await d.handle(c, text)
    except Exception:
        pass
    finally:
        if c in d.clients:
            d.clients.remove(c)
        task.cancel()


async def sim():
    d = DEV
    period = 1 / 35
    nxt = time.monotonic()
    while True:
        nxt += period
        await asyncio.sleep(max(0, nxt - time.monotonic()))
        if time.monotonic() < max(d.down_until, d.quiet_until):
            continue
        now = d.step()
        frame = None
        for c in d.clients:
            if not c.readings_ms or now < c.next_due:
                continue
            c.next_due = now + c.readings_ms - 5
            if c.pending_readings > 5:
                c.dropped += 1
                continue
            if frame is None:
                frame = d.reading(now)
            c.pending_readings += 1
            c.queue.put_nowait(frame)
        if int(now / 10000) != int((now - 29) / 10000):
            d.broadcast_system({"wifiStatus": {"ssid": d.config["wifi_ssid"], "ip": "127.0.0.1", "rssi": -58, "connected": True}})


async def main():
    global DEV
    DEV = Device()
    async with serve(handler, ARGS.host, ARGS.port, process_request=process_request, compression=None,
                     ping_interval=None, max_size=65536):
        print("mock device: http://%s:%d/  (page and WebSocket; %s build)"
              % (ARGS.host, ARGS.port, "production" if ARGS.prod else "development"), flush=True)
        await sim()


if __name__ == "__main__":
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--host", default="127.0.0.1")
    ap.add_argument("--port", type=int, default=8080)
    ap.add_argument("--no-minify", action="store_true", help="serve the page unminified")
    ap.add_argument("--prod", action="store_true", help="serve the firmware's (production) build of the page")
    ARGS = ap.parse_args()
    try:
        asyncio.run(main())
    except KeyboardInterrupt:
        pass
