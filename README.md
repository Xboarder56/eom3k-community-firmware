# EOM3000 Community Firmware

Unofficial community firmware for the Maus-Tec Edge-o-Matic 3000 (EOM3000) automated edging
device. Not affiliated with or endorsed by Maus-Tec. This repository was called
`Xboarder56/edge-o-matic-3000` until 2026-12-06; old GitHub links redirect here.

This is community firmware, not an official Maus-Tec release: report problems here, not to
Maus-Tec support.

## Getting started

* **Install:** download the latest [release](https://github.com/Xboarder56/eom3k-community-firmware/releases)
  and follow its "Installing" notes (Update menu, SD card or USB).
* **Control page:** this firmware serves its own page. Open `http://<device address>/` on a phone
  or computer on the same network (see "Web page" below).
* **Using the device:** [doc/UserGuide.md](doc/UserGuide.md) covers this firmware's menus and
  features. Maus-Tec's general setup docs for the device (hardware, first setup) are at
  [maustec.io/eom](https://maustec.io/eom); they describe the official firmware, not this one.

## How this firmware differs from stock

"Stock" is Maus-Tec's last official firmware; this fork started from its 2.1.0-rc.1. Each item
starts with the version that brought it. 2.1.0, 2.1.1 and 2.1.2 are released; *2.1.3* is not yet
released, and its items have not been tried on a device yet. Details are in [CHANGELOG.md](CHANGELOG.md).

**Features**

* *2.1.1* A control page served by the device itself (see Web page below).
* *2.1.1* Early Stop (off by default): stops the motor as soon as a squeeze would take arousal over
  the limit, instead of after it peaks. Tried in simulation, not yet with a person.
* *2.1.1* Calibrate Limit: measures your rest level and squeezes and suggests an Arousal Limit;
  nothing changes until you apply it. With Limit Scaling (off by default) it instead scales your
  limit by how hard you clench today against a saved reference clench. Calibrate Limit is not yet
  tried on a device.
* *2.1.1* Limit Floor (off by default): a plugin can no longer lower the limit below a percentage
  of your Arousal Limit. Not yet tried on a device.
* *2.1.1* Pattern vibration mode runs the motor (a wave between the minimum and maximum speed); in
  stock it did nothing, so a config with `vibration_mode` 4 now runs the motor in automatic mode.
  Not yet tried on a device.
* *2.1.1* Orgasm detection: an experimental Series mode (off unless chosen) that reports only a
  series of short contractions, and an optional Auto Re-zero for a detector stuck after a lasting
  pressure change.
* *2.1.1* Inflation check (off by default): the resting pressure against a target, to inflate a
  plug to the same level each time. The on-screen part is not yet tried on a device.
* *2.1.0* Recordings: correct CSV columns, saved every 15 seconds, and an events column (edges,
  denials, orgasms, mode changes). *2.1.1* Optional automatic recording of every automatic session
  (with three minutes after it), marks from a knob click or the API, the firmware version in each
  recording, and download over the network.
* *2.1.1* Device menus reorganised by what you change during a session and what you set up once;
  every setting is documented in [doc/Configuration.md](doc/Configuration.md).
* *2.1.0* Updates: a test channel for numbered test builds, and online updates with Bluetooth on.
* *2.1.3* Built on ESP-IDF 6.1.1 instead of the unmaintained 4.4. No setting, menu or command
  changes, but: Wi-Fi channels 12 and 13 are found only passively (joining can take longer), a
  custom update server must give `https://` image addresses, and a plugin's HTTPS request may be
  refused while a recording runs ([doc/IDF61.md](doc/IDF61.md)).

**Safety**

* *2.1.0* Updates: a bad update rolls back on its own, a failed SD-card install can be retried, and
  the motor and accessories stay stopped during an update.
* *2.1.1* The stop button on the main screen always stops the motor, even while a message is
  showing; in stock the first press only closed the message.
* *2.1.1* A STOP that ends a session is reported to clients and in the recording.
* *2.1.1* Turning Bluetooth off or checking for updates disconnects accessories first, with the
  motor stopped while it waits.
* *2.1.1* Out-of-range values are held to range: a TS-code vibrate speed (which could give any
  speed), the knob raising the Arousal Limit (stops at 2048) and the clench boost amount.
* *2.1.1* Connecting to Wi-Fi or a Bluetooth accessory from the menus, which holds up the buttons
  and edging control, stops the motor and switches to manual first. Not yet tried on a device.
* *2.1.1* A restart over the API is refused while a session runs or the motor is on.
* *2.1.2* A crash no longer leaves the motor running: the device stops it before halting (tried on
  a bench unit with the ESP-IDF 6.1 build).
* *2.1.3* Pressure sensor fault: if the sensor gives no reading for about 0.3 s, the motor stops
  as with STOP, in every mode, with a message; nothing restarts by itself. Not yet tried on a
  device.
* *2.1.0* The Wi-Fi password no longer appears in the serial log.

**Fixes**

* *2.1.0* The HTTP/WebSocket server no longer locks up, and boot no longer freezes.
* *2.1.0* A bad setting (in `config.json`, over WebSocket or from a plugin) is rejected instead of
  crashing the device, which for `config.json` meant a crash at every boot.
* *2.1.0* Average pressure works; in stock it was always 0, so with "Use average values" arousal
  never built up.
* *2.1.0* Bluetooth: two accessories can stay connected, and a failed connection no longer freezes
  the device. *2.1.1* An accessory disconnecting no longer risks a crash.
* *2.1.0* Much more free memory: the lowest during boot with three plugins went from 5.7 KB to
  47.7 KB. *2.1.1* About 21 KB more at all times, from smaller SD-card buffers.
* *2.1.1* Edging timing (decay, ramp, detector) follows the real clock, so it no longer changes
  when the device is busy (screen, Wi-Fi, SD logging); saved settings keep their effect.
* *2.1.1* Screen: messages no longer overwrite each other, and the first press on a dimmed screen
  only wakes it (not yet tried on a device).
* *2.1.1* Saving a plugin's settings and taking a screenshot no longer pause the control loop.
* *2.1.2* The device no longer freezes when Wi-Fi drops with mDNS on (router restart, out of range,
  or the restart after an update). Not yet tried with a real Wi-Fi drop.
* *2.1.2* Motor Min Speed can no longer end up above Motor Max Speed from the menus, and the
  record symbol keeps blinking (both not yet tried on a device).
* *2.1.3* Wi-Fi keeps reconnecting after an outage instead of giving up after five tries, and the
  control page starts whenever the device gets an address.
* *2.1.3* The Bluetooth icon and "Enable Bluetooth" show whether Bluetooth is actually running,
  and a failed start says why ("low memory" or "start failed").
* *2.1.3* A Bluetooth toy no longer misses its last speed (such as stop) when the Bluetooth stack
  is briefly busy, and changing a plugin's settings while it runs can no longer crash the device.
* *2.1.3* A broken update feed or an oversized WebSocket message can no longer halt the device or
  use up its memory.

**Web page**

* *2.1.1* Open `http://<device address>/`: the Live page (arousal against the limit, a chart of
  the last 30 s, 2 or 5 minutes, Manual / Automatic, the motor speed and an Orgasm button), every
  setting in the device's menu order (Basic and Advanced), recordings (start, stop, marks,
  download, charts by round), plugins, diagnostics, and a STOP button on every page.
* *2.1.1* Pressure calibration for Limit Scaling can run from the page (not yet tried on a device).
* *2.1.3* Plugin settings: a settings form for each plugin, including text settings the device's
  menu cannot edit (such as Smart Lock's Timer Address).
* Like the WebSocket API, it has no password: anyone on your network can use it.
  See [doc/WebUI.md](doc/WebUI.md).

**Plugins and API**

* *2.1.0* Plugin functions for HTTP(S) requests, Bluetooth reads, notifications and encryption,
  byte and crypto helpers, a session-only limit offset, starting automatic mode, and the denial
  count ([doc/PluginHostAPI.md](doc/PluginHostAPI.md)).
* *2.1.1* Plugins install over the network (`tools/plugin_install.py`) and load without a restart
  (tried on a device with one plugin), and need much less memory while loading (smart-lock: 37 KB
  instead of 105 KB, measured on a computer). Limits on plugin recursion and events keep a plugin
  from crashing the device or locking up the control loop.
* *2.1.3* Turning off the plugin that runs the motor stops the motor, and turning off the plugin
  that locked the controls (such as Smart Lock) unlocks them, on the device and from the web page.
* *2.1.0* WebSocket API: a state snapshot, denial reset, button lock, plugin triggers, connected
  devices and more events. *2.1.1* A readings rate per client, every setting described by the
  device (`configSchema`), recording list and download, marks, calibration, denial reasons and
  error codes. *2.1.3* Plugin settings (`pluginConfig`, `pluginConfigSet`) and whether Bluetooth
  is running (`btRunning`). Existing clients keep working, except that `configLoad` (which did
  nothing) is gone and `restart` is refused during a session ([doc/WebSocket.md](doc/WebSocket.md)).

## Trying settings on a recording

`tools/replay` runs the device's own control code on your computer over an SD-card recording: it
first checks that it reproduces what the device recorded, then shows where the device would have
stopped, and what the orgasm detector would have reported, with other settings. It needs Python 3
and a C compiler, not the device.

```
python3 tools/replay/replay.py check LOG.csv config.json
python3 tools/replay/replay.py sweep LOG.csv config.json --vary sensitivity_threshold=200:400:50
```

The same replay runs in a browser on the
[replay page](https://xboarder56.github.io/eom3k-community-firmware/replay/) (2.1.1; your files stay
in the browser). It replays the recorded pressure, so it cannot know how your body would have
answered a different stop: see [doc/Replay.md](doc/Replay.md).

## About this fork

Upstream (`MausTec/edge-o-matic-3000`) no longer accepts contributions, and its `mt-actions`
plugin runtime submodule was deleted, which left the firmware unbuildable. This fork keeps it
buildable and self-hosted:

* `lib/mt-actions` -> [Xboarder56/mt-actions](https://github.com/Xboarder56/mt-actions): a
  verified reconstruction of the plugin runtime (v1.3.2 in 2.1.0; v1.3.3-xb.2 with thread-safety
  fixes since 2.1.1, plus an ESP-IDF 6.1 build fix since 2.1.2). See that repo for how it was
  validated.
* [eom-hal-dist](https://github.com/Xboarder56/eom-hal-dist) (precompiled HAL): the ESP-IDF 4.4
  build (`lib/eom-hal`) is Maus-Tec's HAL, mirrored and pinned at tag `eom3k-v2.1.0-rc.1`. The
  ESP-IDF 6.1 build, the release image since 2.1.3, uses this fork's HAL builds for ESP-IDF 6.1
  (branch `idf-6.1`, tags `v2.4.1+xb.N.idf61`), pinned by commit in `platformio.ini` (`[idf61]`);
  see [doc/IDF61.md](doc/IDF61.md).
* Other Maus-Tec-hosted dependencies are mirrored, with the pinned commits protected by an
  `eom3k-v2.1.0-rc.1` tag: [ts-code](https://github.com/Xboarder56/ts-code),
  [mt-accessory-common](https://github.com/Xboarder56/mt-accessory-common).
* Third-party submodules (u8g2, semver.c) still point at their upstreams.
* CI builds every push and pull request to `main`, and weekly (to catch a vanished dependency
  early). Tags `v*` publish a GitHub Release with the app image (`eom3k-firmware-<version>.bin`
  since 2.1.0-rc.5, `firmware.bin` before), `bootloader.bin`, `partitions.bin` and
  `plugin-api.json`, and update the update channels (below). The app image is what USB flashing
  writes at `0x10000` and what the on-device updater downloads. Since 2.1.3 it is the ESP-IDF 6.1.1
  build (env `eom3k-idf61`); `bootloader.bin` is still the ESP-IDF 4.4 bootloader every release has
  shipped. The last ESP-IDF 4.4 app image is
  [2.1.2's](https://github.com/Xboarder56/eom3k-community-firmware/releases/tag/v2.1.2).

### Update channels and test builds

Devices check the address in `remote_update_url` (in `config.json`) for updates:

| Channel | `remote_update_url` | What it offers |
|---|---|---|
| Stable (default) | `https://xboarder56.github.io/eom3k-community-firmware` | Final releases (`vX.Y.Z` tags) only |
| Test | `https://xboarder56.github.io/eom3k-community-firmware/test` | Every test build and every release, release candidates (`vX.Y.Z-rc.N`) included |

A release candidate goes to the test channel only (and is a GitHub prerelease); a final release
goes to both. Test builds come from the `Test build` workflow: on every push to a `feature/**`
branch, or on demand from the Actions tab. Each is numbered by its workflow run and sorts after the
release it was built on (`tools/dev_version.py`):

* after `v2.1.0-rc.6`: `2.1.0-rc.6.dev.44`, newer than rc.6 and older than rc.7
* after `v2.1.0`: `2.1.1-dev.44`, newer than 2.1.0 and older than 2.1.1

A channel only moves forward: publishing a version that is not newer than the one already offered
is refused, so devices are never offered an older build (a deliberate rollback needs
`FEED_FORCE=1`). Test builds are not GitHub Releases; the latest test image is hosted next to the
test feed and replaced by the next one. A device with a test build will not be offered an older
stable release when switched back to the stable channel; it moves on at the next release (or flash
a release over USB).

### Building

Requirements: git, Python 3.11, about 2 GB of disk for the PlatformIO ESP-IDF 6.1.1 toolchain
(about 2 GB more for the ESP-IDF 4.4.6 one if you also build `eom3k`), and **a checkout path
without spaces** (ESP-IDF 4.4 refuses to build from one, even through a symlink; ESP-IDF 6.1 has
not been tried from one).

```sh
git clone --recurse-submodules https://github.com/Xboarder56/eom3k-community-firmware.git
cd eom3k-community-firmware
python3.11 -m venv .venv
.venv/bin/pip install platformio
.venv/bin/pio run -e eom3k-idf61           # -> .pio/build/eom3k-idf61/firmware.bin (the release image, default env)
.venv/bin/pio run -e eom3k                 # the ESP-IDF 4.4 build (not released since 2.1.3)
.venv/bin/pio device monitor -b 115200     # serial console
```

To install your build, copy `firmware.bin` to the SD card and use the device's SD card update, as
for a release image. `pio run -e <env> -t upload` writes more than the app: the env's
bootloader, the partition table and an empty OTA data partition too (so the device starts the
app in the first slot). For `eom3k-idf61` that bootloader is ESP-IDF 6.1's own, which has not run
on a device yet; releases publish the ESP-IDF 4.4 one (doc/IDF61.md).

The firmware version comes from `git describe` (`bin/pio/build_flags.py`). A build checked out
exactly on its tag (detached, as a release build is) carries the plain version, e.g. `2.1.2`.
Commits after the tag add `+<sha>`, and a branch other than `main` adds its name
(`2.1.2+<sha>.feature.x`). Test builds get their version from `tools/dev_version.py`. Tag your own
releases with a SemVer suffix, e.g. `v2.1.0-rc.1.xb.1`.

Plugins go on the SD card as `/plugins/<name>/plugin.json`, by hand or over the network with
`python3 tools/plugin_install.py <device-ip> plugin.json`; see
[eom-plugins](https://github.com/MausTec/eom-plugins) and [mt-sdk](https://github.com/MausTec/mt-sdk),
and [doc/PluginHostAPI.md](doc/PluginHostAPI.md) for the functions this fork adds.

## Development

Built with ESP-IDF and PlatformIO. See [doc/](doc/) for technical documentation.

`tools/ui-render/build.sh` draws every on-device menu as images on your computer, with the
firmware's own UI code (C compiler and Python 3; see [tools/ui-render/README.md](tools/ui-render/README.md)).

## License

MIT License — see [LICENSE](LICENSE) and [RELICENSING.md](RELICENSING.md).

---

**Edge-o-Matic** is a registered trademark of Maus-Tec LLC.

The Bluetooth® word mark and logos are registered trademarks owned by Bluetooth SIG, Inc.
and any use of such marks by Maus-Tec LLC is under license.
