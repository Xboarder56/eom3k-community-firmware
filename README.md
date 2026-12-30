# EOM3000 Community Firmware

Community firmware for the Maus-Tec Edge-o-Matic 3000 (EOM3000), an automated edging device. It is built
on Maus-Tec's firmware and adds our own improvements and tweaks: a control page in your browser, extra safety
stops, more plugins, and regular updates.

**Not an official Maus-Tec release.** The project is not affiliated with or endorsed by Maus-Tec. Report
problems [on this repository](https://github.com/Xboarder56/eom3k-community-firmware/issues), not to Maus-Tec support.

**Versions:** the stable release is 2.1.2. 2.1.3 is in preparation; its release candidates are on the test
channel. What each version brought is in [CHANGELOG.md](CHANGELOG.md).

![The Live page during an automatic session: arousal against the limit, motor speed and a chart of the last two minutes](doc/images/webui-live.png)
*The control page, shown with the development mock device and its simulated session ([more screenshots](doc/WebUI.md)).*

<a name="how-this-firmware-differs-from-stock"></a>

## What this firmware adds

On top of Maus-Tec's firmware ("stock"). The full list, with every caveat, is in
[doc/Differences.md](doc/Differences.md).

**Up to 2.1.2**

- **A control page in your browser:** open `http://<device address>/` on a phone or computer on the same
  network ([doc/WebUI.md](doc/WebUI.md)).
- **Extra safety stops:** STOP on the main screen works even while a message is showing, and the motor turns
  off if the firmware crashes (tried on a bench unit with the ESP-IDF 6.1 build, not with the 2.1.2 image).
- **Updates that go back on their own** when they fail ([with one exception](#install)). The motor stays
  stopped during an update.
- **Stability fixes,** and more free memory.
- **Recordings:** every automatic session can be recorded by itself. The control page shows them as charts,
  and a [replay](doc/Replay.md) shows what other settings would have done.
- **Calibrate Limit** measures your squeezes and suggests an Arousal Limit (tried on a device).
- **Plugins** install over the network (tried on a device with one plugin).

**New in 2.1.3,** which is not released yet. Not all of it was tried on a device
([what was tested](doc/changes/2.1.3.md#what-was-tested)).

- STOP works as soon as the button goes down. The motor stops by itself if the pressure sensor gives no
  readings, or if something holds the device up for 5 seconds.
- Firmware updates and plugins from the control page.
- WiFi Setup: the device gets its network from any phone or computer, with a QR code and without an app.
- Bluetooth Remote (experimental, off by default): control from a phone or computer over
  Bluetooth, without Wi-Fi.
- Four more vibration modes (experimental).
- [All of 2.1.3](CHANGELOG.md#2.1.3)

<a name="compatibility-with-stock"></a>

## Know before you install

- **There is no password.** Anyone on your network can open the control page, or use the API, and run the
  device. On a Wi-Fi network without a password, that is anyone nearby.
- **Not everything was tried on a device.** Some parts are experimental, and some were tested on a computer
  only. This page, [doc/Differences.md](doc/Differences.md) and every release say which.
- **Pattern vibration mode now runs the motor** in automatic mode. In stock it did nothing. From 2.1.3 on,
  Motor Ramp Time 0 means full speed at once.
- **Settings, apps and plugins from stock keep working,** with
  [a few exceptions](doc/Differences.md#compatibility-with-stock).
- **For the hardware and the first setup,** read Maus-Tec's guide at
  [maustec.io/eom](https://maustec.io/eom). It describes the official firmware, not this one.

<a name="getting-started"></a><a name="update-channels-and-test-builds"></a>

## Install

1. Download the [latest stable release](https://github.com/Xboarder56/eom3k-community-firmware/releases/latest).
2. Follow the steps at the top of its text. They give the way from the version you have: the Update menu,
   the SD card or USB.
3. When the new version starts for the first time, leave the device on for 30 seconds.

If it goes wrong:

- **A new version freezes or keeps restarting in its first 30 seconds:** unplug the device, wait 10
  seconds and plug it back in. It goes back to the version it had before
  ([automatic rollback](doc/UserGuide.md#automatic-rollback)).
- **Exception:** a device last flashed over USB (or at the factory) with stock 2.0.0 or older does not go back by itself. Keep
  the firmware file of the version you have on the SD card before you update.
- **Going back by hand:** install the older file from the SD card like any update. Before you go back from
  2.1.3 to 2.0.x or stock, install 2.1.2 and let it start once
  ([more](doc/Differences.md#compatibility-with-stock)).

Test versions come over the beta channel and may have problems
([joining and leaving it](doc/UserGuide.md#update-channels-joining-or-leaving-the-beta-channel)).

<a name="pages-online"></a><a name="trying-settings-on-a-recording"></a>

## Use it and get help

- **[User guide](doc/UserGuide.md):** this firmware's menus and features.
- **[The control page](doc/WebUI.md):** at home, the usual way to control the device.
- **[Every setting](doc/Configuration.md).**
- **[All documents](doc/README.md):** which one is for whom.
- **[Replay page](https://xboarder56.github.io/eom3k-community-firmware/replay/):** try other settings on a
  recording in your browser. No device needed.
- **[Home page](https://xboarder56.github.io/eom3k-community-firmware/start/):** what this firmware is, how to
  install it, and the way to Bluetooth Remote and the replay. It opens once 2.1.3 is released.
- **A problem?** [Report it here](https://github.com/Xboarder56/eom3k-community-firmware/issues), not to Maus-Tec support. Say which version you run, what you did
  and what happened. Never post your Wi-Fi password, or a `config.json` that still has it.

<a name="building"></a><a name="development"></a>

## For developers

- **Before you change code,** read [AGENTS.md](AGENTS.md): the rules, the commands, and what must change
  together. To review code, read [AUDIT.md](AUDIT.md).
- **Building:** [doc/Building.md](doc/Building.md), which also has the update channels, the test builds and
  the project's web pages. 2.1.3 is built on ESP-IDF 6.1.1 ([doc/IDF61.md](doc/IDF61.md)).
- **Apps and plugins:** the [WebSocket API](doc/WebSocket.md), the
  [plugin functions](doc/PluginHostAPI.md), the [Bluetooth Remote protocol](doc/BLE.md) and the
  [plugin repository](https://github.com/Xboarder56/eom3k-community-plugins). All documents: [doc/README.md](doc/README.md).
- **Tools that need no device:** [the replay](doc/Replay.md) runs the device's own control code over a
  recording, and [ui-render](tools/ui-render/README.md) draws every menu of the device as a picture.
- **Why this fork exists:** Maus-Tec's plugin runtime was deleted from their project, which left the
  firmware impossible to build. This fork keeps it buildable
  ([how](doc/Building.md#how-this-fork-stays-buildable)). The repository was called
  `Xboarder56/edge-o-matic-3000` until 2026-12-06; old GitHub links redirect here.

## License

MIT License: see [LICENSE](LICENSE) and [RELICENSING.md](RELICENSING.md). The font of the project's web pages,
Instrument Sans, is under the SIL Open Font License 1.1 ([web/site/OFL.txt](web/site/OFL.txt)); it is not in the
firmware.

---

**Edge-o-Matic** is a registered trademark of Maus-Tec LLC.

The Bluetooth® word mark and logos are registered trademarks owned by Bluetooth SIG, Inc.
and any use of such marks by Maus-Tec LLC is under license.
