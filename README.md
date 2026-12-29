# EOM3000 Community Firmware

Unofficial community firmware for the Maus-Tec Edge-o-Matic 3000 (EOM3000) automated edging
device. Not affiliated with or endorsed by Maus-Tec. This repository was called
`Xboarder56/edge-o-matic-3000` until 2026-12-06; old GitHub links redirect here.

This is community firmware, not an official Maus-Tec release: report problems here, not to
Maus-Tec support.

**Why this fork exists.** Maus-Tec's firmware no longer accepts contributions, and its plugin
runtime was deleted from the project, which left the firmware impossible to build. This fork keeps
it buildable, fixes its bugs and keeps adding to it. **Status:** maintained. The latest release is
2.1.2; 2.1.3, which moves the firmware to ESP-IDF 6.1.1, is in preparation.

## Getting started

* **Install:** download the latest [release](https://github.com/Xboarder56/eom3k-community-firmware/releases)
  and follow its "Installing" notes (Update menu, SD card or USB).
* **Control page:** this firmware serves its own page. Open `http://<device address>/` on a phone
  or computer on the same network ([doc/WebUI.md](doc/WebUI.md)).
* **Using the device:** [doc/UserGuide.md](doc/UserGuide.md) covers this firmware's menus and
  features. Maus-Tec's general setup docs for the device (hardware, first setup) are at
  [maustec.io/eom](https://maustec.io/eom); they describe the official firmware, not this one.
* **If a new version freezes** or keeps restarting in its first 30 seconds, unplug the device and
  plug it back in: it goes back to the version it had before
  ([automatic rollback](doc/UserGuide.md#automatic-rollback)). A device whose bootloader is older
  than 2.0.1 (last flashed over USB with stock 2.0.0 or older) does not roll back.

![The Live page during an automatic session: arousal against the limit, motor speed and a chart of the last two minutes](doc/images/webui-live.png)
*The control page, shown with the development mock device and its simulated session ([more screenshots](doc/WebUI.md)).*

<a name="how-this-firmware-differs-from-stock"></a>

## What this firmware adds

Each item starts with the version that brought it; *2.1.3* is not released yet, and its items
have not been tried on a device yet. The full list, with every caveat, is in [doc/Differences.md](doc/Differences.md); every change is in
[CHANGELOG.md](CHANGELOG.md) and the pages it links to.

* *2.1.1* **A control page served by the device:** the Live page (arousal against the limit, a
  chart, Manual / Automatic, motor speed, an Orgasm button), every setting in the device's menu
  order, recordings, plugins, and a STOP button on every page. Like the WebSocket API, it has no
  password: anyone on your network can use it (on an open Wi-Fi network: anyone nearby).
* **Safety stops:** *2.1.1* the STOP button on the main screen stops the motor even while
  a message is showing. *2.1.2* A crash no longer leaves the motor running (tried on a bench unit).
  *2.1.3* STOP works as soon as the button goes down, and the motor stops by itself if the pressure
  sensor gives no readings, something holds the device up for 5 seconds, or the plugin that runs it is
  gone or keeps failing.
* *2.1.0* **Safe online updates:** a bad update rolls back on its own, the motor and accessories
  stay stopped during an update, and there is a stable and a test channel. *2.1.3* Updates can also be
  started from the control page.
* **Recordings and replay:** *2.1.0* correct CSV columns and an events column (edges, denials,
  orgasms). *2.1.1* Optional automatic recording of every automatic session, marks, download and
  charts on the control page, and a [replay tool](#trying-settings-on-a-recording) that shows
  what other settings would have done.
* *2.1.3* **Phone Link, experimental:** control from an Android phone over Bluetooth, without Wi-Fi. Off
  by default ([doc/UserGuide.md](doc/UserGuide.md#phone-link-experimental)).
* **Plugins:** *2.1.1* install over the network and load without a restart (tried on a device
  with one plugin), using much less memory while loading. *2.1.3* This project's plugins can be
  browsed, installed and updated on the control page, which also has their settings; the device can
  update them by itself too.
* *2.1.3* **Four more vibration modes, experimental:** Tide, Staircase, Heartbeat and Surge
  ([doc/UserGuide.md](doc/UserGuide.md#vibration-mode)).

<details>
<summary>More: calibration, memory and stability fixes, ESP-IDF 6.1.1</summary>

* *2.1.1* **Calibrate Limit:** measures your rest level and squeezes and suggests an Arousal
  Limit; nothing changes until you apply it. Tried on a device.
* *2.1.0* **Much more free memory:** the lowest during boot with three plugins went from 5.7 KB to
  47.7 KB. *2.1.1* About 21 KB more at all times.
* *2.1.0* **Stability:** the HTTP/WebSocket server no longer locks up, boot no longer freezes, and
  a bad setting is rejected instead of crashing the device. *2.1.2* No freeze when Wi-Fi drops
  with mDNS on (not yet tried with a real Wi-Fi drop).
* *2.1.0* **Average pressure works;** in stock it was always 0, so with "Use average values"
  arousal never built up.
* *2.1.1* **Edging timing follows the real clock,** so decay, ramp and detection no longer change
  when the device is busy.
* *2.1.0* **Bluetooth:** two accessories can stay connected, and a failed connection no longer
  freezes the device.
* *2.1.3* **ESP-IDF 6.1.1** instead of the unmaintained 4.4, with a few limits listed in
  [doc/IDF61.md](doc/IDF61.md).
* *2.1.3* **WiFi Setup:** the device gets its network from any phone or computer, with a QR code and without an app
  (not yet tried on a device).
* *2.1.3* **Wi-Fi** comes back by itself after an outage, joins the strongest access point, and also
  works with networks without a password.

![Plugin settings form on the control page](doc/images/webui-plugin-settings.png)

![A recording's chart on the Recordings page: rounds, denials, motor speed and pressure](doc/images/webui-recording.png)

</details>

## Compatibility with stock

* **Apps and tools (WebSocket API):** clients written for stock keep working; this fork adds
  commands, fields and events. Exceptions: `configLoad`, which never did anything, is removed,
  and `restart` is refused while automatic or plugin mode runs or the motor is on
  ([doc/WebSocket.md](doc/WebSocket.md#compatibility-errors-and-limits)). *2.1.3* limits the size of a
  message, and `setMode` to plugin control turns the motor off if no plugin has it.
* **Settings:** a stock `config.json` loads. The firmware upgrades older files itself, missing
  settings keep their default, out-of-range values are corrected, and a value the setting cannot
  hold (the wrong type, or 256 for a motor speed) is ignored
  ([doc/Configuration.md](doc/Configuration.md)). Two settings act differently: Pattern vibration mode
  (`vibration_mode` 4) did nothing in stock and now runs the motor in automatic mode, and since *2.1.3*
  Motor Ramp Time 0 is full speed at once (in stock 2.0 the motor stayed at Motor Min Speed).
* **Plugins:** existing plugins load and work; the added functions are only for plugins that ask for
  them. Since *2.1.3* only the plugin that has the motor can drive it, and `delay` waits at most
  100 ms ([doc/PluginHostAPI.md](doc/PluginHostAPI.md)).
* **Going back** to an older version or to stock: from 2.1.3 (the ESP-IDF 6.1 build), going back
  to 2.1.1 or later is safe; to go back to 2.0.x or stock, install 2.1.1 first and let it start
  once. Bluetooth pairings made by plugins (`ble_secure`) do not carry over between the two builds:
  pair again. Read [doc/IDF61.md](doc/IDF61.md#switching-between-44-and-61-on-a-device) and the
  [CHANGELOG](CHANGELOG.md) before going back.

## Trying settings on a recording

`tools/replay` runs the device's own control code on your computer over an SD-card recording: it
checks that it reproduces what the device recorded, then shows where the device would have
stopped with other settings. It needs Python 3 and a C compiler, not the device. A recording made
before 2.1.3 does not hold its settings: give its `config.json` after it.

```
python3 tools/replay/replay.py check LOG.csv
python3 tools/replay/replay.py sweep LOG.csv --vary sensitivity_threshold=200:400:50
```

The same replay runs in a browser on the
[replay page](https://xboarder56.github.io/eom3k-community-firmware/replay/) (your files stay in
the browser). It replays the recorded pressure, so it cannot know how your body would have
answered a different stop: see [doc/Replay.md](doc/Replay.md).

## Pages online

These pages open once 2.1.3 is released; the replay is there already.

Start here: **[xboarder56.github.io/eom3k-community-firmware/start/](https://xboarder56.github.io/eom3k-community-firmware/start/)**

* [Phone control](https://xboarder56.github.io/eom3k-community-firmware/phone/), experimental: control your device over Bluetooth, with
  firmware 2.1.3 or later and Chrome on Android or a computer
  ([how](doc/UserGuide.md#phone-link-experimental)).
* [Replay](https://xboarder56.github.io/eom3k-community-firmware/replay/): try settings on a recording. No device needed.

At home, the page the device serves itself is the usual way to control it ([doc/WebUI.md](doc/WebUI.md)).

## Update channels and test builds

Devices look for updates at the address in `remote_update_url` (in `config.json`). These are addresses
for the device, not pages to visit:

| Channel | `remote_update_url` | What it offers |
|---|---|---|
| Stable (default) | `https://xboarder56.github.io/eom3k-community-firmware` | Final releases (`vX.Y.Z` tags) only |
| Test | `https://xboarder56.github.io/eom3k-community-firmware/test` | Every test build and every release, release candidates (`vX.Y.Z-rc.N`) included |

Update > **Beta Updates** on the device or Device > Firmware on its page switches between them (since 2.1.3); more in the [user guide](doc/UserGuide.md#update-channels-joining-or-leaving-the-test-channel);
how test builds are numbered and published is in [doc/Building.md](doc/Building.md).

## Building

Requirements: git, Python 3.11, about 2 GB of disk for the PlatformIO ESP-IDF 6.1.1 toolchain,
and **a checkout path without spaces**.

```sh
git clone --recurse-submodules https://github.com/Xboarder56/eom3k-community-firmware.git
cd eom3k-community-firmware
python3.11 -m venv .venv
.venv/bin/pip install platformio
.venv/bin/pio run -e eom3k-idf61           # -> .pio/build/eom3k-idf61/firmware.bin (the release image)
```

To install your build, copy `firmware.bin` to the SD card and use the device's SD card update.
[doc/Building.md](doc/Building.md) has the details: the ESP-IDF 4.4 build, what `-t upload`
writes, version numbers, installing plugins, and the mirrored dependencies that keep this fork
buildable.

## Development

Built with ESP-IDF and PlatformIO. See [doc/](doc/) for technical documentation.
Before changing code read [AGENTS.md](AGENTS.md) (rules, commands, what must change together); to review it, [AUDIT.md](AUDIT.md).

`tools/ui-render/build.sh` draws every on-device menu as images on your computer, with the
firmware's own UI code (C compiler and Python 3; see [tools/ui-render/README.md](tools/ui-render/README.md)).

## License

MIT License — see [LICENSE](LICENSE) and [RELICENSING.md](RELICENSING.md).

---

**Edge-o-Matic** is a registered trademark of Maus-Tec LLC.

The Bluetooth® word mark and logos are registered trademarks owned by Bluetooth SIG, Inc.
and any use of such marks by Maus-Tec LLC is under license.
