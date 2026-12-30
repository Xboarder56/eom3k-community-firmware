# How this firmware differs from stock

Back to the [README](../README.md).

"Stock" is Maus-Tec's last official firmware; this fork started from its 2.1.0-rc.1. Each item
starts with the version that brought it. 2.1.0, 2.1.1 and 2.1.2 are released; *2.1.3* is not yet
released, and not all of it was tried on a device ([what was tested](changes/2.1.3.md#what-was-tested)). Details are in [CHANGELOG.md](../CHANGELOG.md)
and, for 2.1.3, in [changes/2.1.3.md](changes/2.1.3.md).

On this page: [what acts differently](#compatibility-with-stock) (read this first if you come from stock),
[safety](#safety), [features](#features), [the web page](#web-page), [plugins and the API](#plugins-and-api),
[fixes](#fixes).

## Compatibility with stock

* **Apps and tools (WebSocket API):** clients written for stock keep working; this fork adds
  commands, fields and events. Exceptions: `configLoad`, which never did anything, is removed,
  and `restart` is refused while automatic or plugin mode runs or the motor is on
  ([doc/WebSocket.md](WebSocket.md#compatibility-errors-and-limits)). *2.1.3* limits the size of a
  message, and `setMode` to plugin control turns the motor off if no plugin has it.
* **Settings:** a stock `config.json` loads. The firmware upgrades older files itself, missing
  settings keep their default, out-of-range values are corrected, and a value the setting cannot
  hold (the wrong type, or 256 for a motor speed) is ignored
  ([doc/Configuration.md](Configuration.md)). Two settings act differently: Pattern vibration mode
  (`vibration_mode` 4) did nothing in stock and now runs the motor in automatic mode, and since *2.1.3*
  Motor Ramp Time 0 is full speed at once (in stock 2.0 the motor stayed at Motor Min Speed).
* **Plugins:** existing plugins load and work; the added functions are only for plugins that ask for
  them. Since *2.1.3* only the plugin that has the motor can drive it, and `delay` waits at most
  100 ms ([doc/PluginHostAPI.md](PluginHostAPI.md)).
* **Going back** to an older version or to stock: from 2.1.3 (the ESP-IDF 6.1 build), going back
  to 2.1.1 or later is safe; to go back to 2.0.x or stock, install 2.1.2 first and let it start
  once. Bluetooth pairings made by plugins (`ble_secure`) do not carry over between the two builds:
  pair again. Read [doc/IDF61.md](IDF61.md#switching-between-44-and-61-on-a-device) and the
  [CHANGELOG](../CHANGELOG.md) before going back.

## Safety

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
  as with STOP, in every mode, with a message; nothing restarts by itself. The same if something holds
  the device up for 5 seconds while the motor is on, and if the plugin that runs the motor is gone or keeps
  failing.
* *2.1.3* STOP on the device keeps plugins from the motor until another button is pressed or the knob is turned,
  as STOP on the web page does. Tried on a device with STOP on the web page, not yet with the button.
* *2.1.3* STOP acts as the button goes down, however long it is held; in stock a push of more than half a
  second did nothing. Every stop is sent to toys and wired accessories again.
* *2.1.3* The pause after a stop goes on through manual mode, so MANUAL and AUTO no longer start the motor
  at once.
* *2.1.3* Motor Ramp Time 0 is full speed at once, as in 0.x; in stock 2.0 the motor stayed at Motor Min
  Speed.
* *2.1.0* The Wi-Fi password no longer appears in the serial log.

## Features

* *2.1.1* A control page served by the device itself (see [Web page](#web-page) below).
* *2.1.1* Early Stop (off by default): stops the motor as soon as a squeeze would take arousal over
  the limit, instead of after it peaks. Tried in simulation, not yet with a person.
* *2.1.1* Calibrate Limit: measures your rest level and squeezes and suggests an Arousal Limit;
  nothing changes until you apply it. With Limit Scaling (off by default) it instead scales your
  limit by how hard you clench today against a saved reference clench. Tried on a device.
* *2.1.1* Limit Floor (off by default): a plugin can no longer lower the limit below a percentage
  of your Arousal Limit. Not yet tried on a device.
* *2.1.1* Pattern vibration mode runs the motor (a wave between the minimum and maximum speed); in
  stock it did nothing, so a config with `vibration_mode` 4 now runs the motor in automatic mode.
  Tried on a device.
* *2.1.1* Orgasm detection: an experimental Series mode (off unless chosen) that reports only a
  series of short contractions, and an optional Auto Re-zero for a detector stuck after a lasting
  pressure change.
* *2.1.1* Inflation check (off by default): the resting pressure against a target, to inflate a
  plug to the same level each time. Tried on a device.
* *2.1.0* Recordings: correct CSV columns, saved every 15 seconds, and an events column (edges,
  denials, orgasms, mode changes). *2.1.1* Optional automatic recording of every automatic session
  (with three minutes after it), marks from a knob click or the API, the firmware version in each
  recording, and download over the network.
* *2.1.1* A replay tool and a replay page: they run the device's own control code over a recording
  and show what other settings would have done ([doc/Replay.md](Replay.md)).
* *2.1.1* Device menus reorganised by what you change during a session and what you set up once;
  every setting is documented in [doc/Configuration.md](Configuration.md).
* *2.1.0* Updates: a test channel for numbered test builds, and online updates with Bluetooth on.
* *2.1.3* Four experimental vibration modes: Tide, Staircase, Heartbeat and Surge. They stop at the limit
  like Ramp/Stop.
* *2.1.3* Bluetooth Remote, experimental and off by default: control from a phone or computer over
  Bluetooth, without Wi-Fi ([doc/UserGuide.md](UserGuide.md#bluetooth-remote-experimental)). Tried with
  Chrome on a Mac, not yet with an Android phone.
* *2.1.3* Firmware updates can be started from the web page, and the device can update its plugins.
* *2.1.3* Built on ESP-IDF 6.1.1 instead of the unmaintained 4.4: Wi-Fi channels 12 and 13 are found only passively (joining can take longer), a
  custom update server must give `https://` image addresses, and a plugin's HTTPS request may be
  refused while a recording runs ([doc/IDF61.md](IDF61.md)).

## Web page

* *2.1.1* Open `http://<device address>/`: the Live page (arousal against the limit, a chart of
  the last 30 s, 2 or 5 minutes, Manual / Automatic, the motor speed and an Orgasm button), every
  setting in the device's menu order (Basic and Advanced), recordings (start, stop, marks,
  download, charts by round), plugins, diagnostics, and a STOP button on every page.
* *2.1.1* Pressure calibration for Limit Scaling can run from the page (not yet tried on a device).
* *2.1.3* Calibrate Limit without Limit Scaling can, too (on a device only started and stopped so far).
* *2.1.3* Plugin settings: a settings form for each plugin, including text settings the device's
  menu cannot edit (such as a lock plugin's Timer Address). Browse plugins installs and updates this
  project's plugins.
* Like the WebSocket API, it has no password: anyone on your network can use it (on an open Wi-Fi
  network: anyone nearby). See [doc/WebUI.md](WebUI.md).

## Plugins and API

* *2.1.0* Plugin functions for HTTP(S) requests, Bluetooth reads, notifications and encryption,
  byte and crypto helpers, a session-only limit offset, starting automatic mode, and the denial
  count ([doc/PluginHostAPI.md](PluginHostAPI.md)).
* *2.1.1* Plugins install over the network (`tools/plugin_install.py`) and load without a restart
  (tried on a device with one plugin), and need much less memory while loading (smart-lock: 37 KB
  instead of 105 KB, measured on a computer). Limits on plugin recursion and events keep a plugin
  from crashing the device or locking up the control loop.
* *2.1.3* Turning off the plugin that runs the motor stops the motor, and turning off the plugin
  that locked the controls (such as Post-Orgasm Torture) unlocks them, on the device and from the web page.
* *2.1.3* A plugin can pulse the motor output, for a valve in place of the motor. Not tried on hardware
  ([doc/PluginHostAPI.md](PluginHostAPI.md)).
* *2.1.0* WebSocket API: a state snapshot, denial reset, button lock, plugin triggers, connected
  devices and more events. *2.1.1* A readings rate per client, every setting described by the
  device (`configSchema`), recording list and download, marks, calibration, denial reasons and
  error codes. *2.1.3* Plugin settings (`pluginConfig`, `pluginConfigSet`) and whether Bluetooth
  is running (`btRunning`). Existing clients keep working, except that `configLoad` (which did
  nothing) is gone and `restart` is refused during a session ([doc/WebSocket.md](WebSocket.md)).

## Fixes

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
* *2.1.3* WiFi Setup: the network's name and password are given from a phone or computer, over a network the device
  opens for it, instead of in `config.json` on the SD card (not yet tried on a device).
* *2.1.3* Wi-Fi keeps reconnecting after an outage instead of giving up after five tries, and the
  control page starts whenever the device gets an address. It joins the strongest access point, and
  networks without a password work.
* *2.1.3* The Bluetooth icon and "Enable Bluetooth" show whether Bluetooth is actually running,
  and a failed start says why ("low memory" or "start failed").
* *2.1.3* A Bluetooth toy no longer misses its last speed (such as stop) when the Bluetooth stack
  is briefly busy, a toy with two motors (Lovense Edge, Nora, Max) no longer keeps one running after STOP,
  and changing a plugin's settings while it runs can no longer crash the device.
* *2.1.3* Format SD Card in the Main Menu prepares a card, also one that the device cannot read (not yet tried on a device).
* *2.1.3* The screen says when the SD card cannot be used or a setting could not be saved.
* *2.1.3* A broken update feed or an oversized WebSocket message can no longer halt the device or
  use up its memory.
