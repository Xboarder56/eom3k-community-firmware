# Changelog

Releases of this fork (Xboarder56/eom3k-community-firmware, called Xboarder56/edge-o-matic-3000 until 2026-12-06).
Upstream history is in the git log.
A release's GitHub text is the short summary between `<!-- release-notes -->` and `<!-- /release-notes -->`
at the top of its section (tools/release_notes.py); write it before tagging.

## 2.1.3 (unreleased): ESP-IDF 6.1.1 image, plugin settings on the web page

<!-- release-notes -->
**Community firmware, not an official Maus-Tec release.** This is the Xboarder56 fork of the
Edge-o-Matic 3000 firmware. Please report problems on this repository, not to Maus-Tec support.

### Installing
- **Before you update, put `eom3k-firmware-2.1.2.bin` on the SD card** (from the
  [2.1.2 release](https://github.com/Xboarder56/eom3k-community-firmware/releases/tag/v2.1.2)).
  It is the way back if 2.1.3 misbehaves: install it from the SD card like any update. On a device
  that never had a bootloader from 2.0.1 or later flashed over USB (for example one that came
  with 2.0.0 and was only updated over the air), a failed update is not rolled back by itself, and
  this file is the only way back.
- **From 2.1.2:** Update menu, as usual.
- **From 2.1.1 or older:** with mDNS on (the default) the screen stays on "Update successful.
  Restarting...", the Wi-Fi freeze fixed in 2.1.2, in the old firmware one last time. Turn the
  power off and on, then leave it on for a minute: a new version keeps itself only after 30 seconds
  of running. From 2.1.0 or older, install by hand once (USB, or the SD card with
  `eom3k-firmware-2.1.3.bin`); 2.1.0's update feed address no longer works.
- **Bluetooth:** the first start of 2.1.3 clears the pairings of plugins that use encrypted
  Bluetooth (`ble_secure`). Pair those accessories again. To go back to 2.0.x or the stock firmware
  later, install 2.1.1 or 2.1.2 first and let it start once.
- **From 1.2.0 or older (0.x too):** Edge Delay, Max Additional Delay, Minimum On Time and Motor Start
  Speed now keep their values, as Cooldown Delay, Cooldown Jitter, Arousal Hold-Off and Motor Min
  Speed. Updating to 1.3.0 up to 2.1.2 dropped them: if you came that way, check those four in
  Edging Settings.
- No setting changes value, but **Motor Ramp Time 0 now means full speed at once** (see below).

### In short
- **Built on ESP-IDF 6.1.1** instead of 4.4, which Espressif no longer maintains. What you may notice:
  - **Wi-Fi:** joining a network on channel 12 or 13 can take longer. Channels 1 to 11 are unchanged.
  - **Updates from your own server:** the image address behind a custom `remote_update_url` must be
    `https://` now. The official update channels already are.
  - **Plugins:** a plugin's HTTPS request may be refused while a recording runs. No shipped plugin
    uses HTTPS.
- **More free memory: about 20 KB, a third more** (calculated, not yet measured on a device). Most of it
  was set aside for things the firmware never used. Saving settings, recordings and a web page left
  open on a sleeping phone also take less, and so do bursts of traffic in your network. **Each plugin
  takes 3 to 24 KB less** (a small Lovense one 0.5): what a plugin does is stored more tightly, in
  memory nothing else could use. Plugin files stay as they are.
- **STOP on the device** stops the motor as the button goes down. Before, holding it for more than
  half a second did not stop the motor. Every STOP also sends toys and accessories a stop again, in
  case one missed it.
- **The motor also stops by itself** if the pressure sensor gives no reading for about 0.3 seconds, if
  something holds the device up for 5 seconds, or if the plugin that runs it keeps failing for 5
  seconds. The screen says so, and nothing restarts by itself.
- **Motor Ramp Time 0** means full speed at once, as in the original 0.x firmware. Before, the motor
  stayed at its minimum speed. Check this setting before a session if yours is 0.
- **Quick settings on the Live page: a value changed back was not sent.** With the Arousal Limit
  set to 600 and then, without leaving the box, back to 180, the page showed 180 but the device
  kept 600. Fixed. In 2.1.1 and 2.1.2, go by the limit inside the ring: it is the one in use.
- **Wi-Fi comes back by itself** after a router restart or an outage; before, it gave up after five
  tries. With several access points the device joins the strongest one, and the web page also
  connects on iPhones when the device's name is long.
- **Web page:** a cleaner look with far fewer words, tidied for phones; a setting's help is behind
  a "?". It says when settings are in use but not saved, keeps unsaved changes, and its charts no
  longer cut off tall clenches.
- **Plugin settings on the web page:** each plugin has a form, text settings included. While the
  controls are locked, only turning a plugin off is taken. Turning off the plugin that has the motor
  stops the motor.
- **Browse plugins on the web page:** install and update the project's plugins without downloading a
  file first. Your browser gets them from GitHub, only when you ask. Permissions and warnings are
  shown before the install.
- **Firmware updates from the web page** (Device > Firmware): check for a new version and have the device
  install it, or send it a firmware file. Only the device's own page can do it, only whole firmware for this
  device is taken, and the version you have stays until all of it has arrived undamaged.
- **Update > Update Plugins on the device:** updates the installed plugins without a computer.
- **Four new vibration modes, experimental:** Tide, Staircase, Heartbeat and Surge. They stop at the
  limit like Ramp/Stop.
- **Phone Link, experimental: control from a phone over Bluetooth, without Wi-Fi.** Off by default
  (Networking > Phone Link, while Bluetooth is on). Android with Chrome, or Chrome or Edge on a
  computer; not iPhones. A motor speed you set from the phone stops when the phone goes quiet for 3
  seconds or is lost. **An automatic session does not, nor does a motor left running by switching
  from Automatic to Manual:** use it at close range, with the device's own STOP button within
  reach. The page for the phone: <https://xboarder56.github.io/eom3k-community-firmware/start/>
  (for a release candidate: <https://xboarder56.github.io/eom3k-community-firmware/phone/test/>).
- **Many fixes** for plugins, toys, menus and recordings: see Fixed below.

### Tried on a bench unit
An earlier ESP-IDF 6.1.1 build: Wi-Fi, the web page, recordings, restarts, crash handling (the
motor stops), a Lovense Domi paired and driven through its plugin, installing from the SD card from
4.4 to 6.1 and back, and a new image keeping itself after 30 seconds.

**Everything else in this version was only tested on a computer so far**, much of it with the
firmware's own code: the memory changes, the new stops, Phone Link, the new vibration modes, Wi-Fi
reconnecting, the new web page, and a real session. Of the toys and accessories only a Lovense Domi was
ever at hand: Lovense Edge, Nora and Max, Nobra, Coyote and wired accessories were only simulated,
and no iPhone was tried.
<!-- /release-notes -->

### Added
- **Firmware updates from the web page.** Device > Firmware: **Check for updates** and **Update** (the device
  downloads it, as Update via Internet), or **Install a file**. doc/WebUI.md, "Firmware updates".
  - **Not during a session:** refused while the motor is on, automatic or plugin mode runs, the controls are
    locked, or a recording or a plugin install is under way. Then it does what the Update menu does: disconnects
    toys, pauses Bluetooth, and nothing can start the motor until the restart.
  - **Only this firmware:** the device checks the first bytes and the size before it erases anything (another
    project, another chip, a bootloader, a merged image, a cut-off download), and the SHA-256 of the whole image
    before it starts from it. A lost connection, a closed page or a power cut leaves the old one running.
  - **The page says how it ended,** after the restart too: the new version, or that the old one is back.
  - An older version can be installed, with a warning. Not over Phone Link.
  - WebSocket: `firmwareInfo`, `firmwareOnline`, `firmwareUpload`, feature `firmwareUpdate`
    ([doc/WebSocket.md](doc/WebSocket.md)). Taken only from the device's own page (under any name, through a
    forwarded port or a reverse proxy that passes on `Host`), or from a program that is no browser: a web page from
    elsewhere cannot start one (`not_own_page`).
  - The update address (`remote_update_url`) can no longer be changed by other web pages (`configSet` lists it as
    `ignored`) or by a plugin (`set_system_config`).
- **Update via Internet** (also in the Update menu) refuses an image of another project before it erases
  anything, and gives up when the server sends nothing for 20 seconds. The server of the image must have a
  certificate for its own name; before, one for any name was taken.
- **Web page: Browse plugins** (Plugins). Shows the plugins of eom3k-community-plugins and installs the one
  you pick, with the same `pluginInstall` as a file. doc/WebUI.md, "Browse plugins".
  - **Only when you ask:** nothing is requested before you tap Show. The browser asks GitHub, not the device, which
    has no memory to spare for it. Phone Link does not have it.
  - **Before the install:** the plugin's warning ("Untested on real hardware"), its permissions in plain
    words, read from the file itself, and what it replaces. Update shows where the list has a newer version.
  - **Too old firmware:** the list knows the oldest firmware each plugin runs on, and the page does not
    offer one that needs newer. (Install a file still takes any plugin, as before.)
  - **Checked first:** size, CRC-32, name and version, before the first byte goes to the device.
  - **Update all,** when more than one update is offered: one after the other, with a line for each. One that asks
    for more permissions than before, or has a new warning, waits for its own Update button.
  - The page did not grow past its limit: it leaves out more characters that mean nothing (2.6 KB less).
- **Update menu: Update Plugins.** The device reads the project's list over HTTPS, shows which installed plugins
  have a newer version, asks once and updates them. doc/UserGuide.md, "Updating the plugins".
  - Only with the motor off and no session, recording or lock: otherwise it says so and touches nothing. Nothing can
    start the motor meanwhile, as during a firmware update; Bluetooth is paused.
  - An update that asks for more permissions, has a new warning or needs newer firmware is named, not made.
  - Files are checked (size, CRC-32, name, version, permissions) before they take the old one's place. A power cut
    at any moment leaves the old plugin or the new one.
  - It needs 50 KB of free memory while it connects, and says "Low memory" if they are not there. 8 KB of flash.
- **`pluginList` has each plugin's `version`,** and the Plugins page shows it; with `{"details": true}` also its
  permissions and the number of its warning. 36 bytes of memory per plugin.
- **`pluginInstall` refuses a file with its name, version, permissions or warning number in it twice.** The device reads the first,
  most other programs the last, so such a file could look harmless and not be.
- **Phone Link, experimental: a paired phone controls the device over Bluetooth, without Wi-Fi.** Checked
  on the host with a simulated phone and Bluetooth stack; not yet tried on a device or with a phone.
  - **Off by default** (Networking > Phone Link > Enable Phone Link, while Bluetooth is on). While it is
    off the device does not advertise. While it is on, people nearby can see the device's Bluetooth
    name, and one of the three Bluetooth links is kept for the phone: at most two toys connect, and a
    third is refused with a message, without stopping the motor.
  - **Pairing:** Pair a Phone accepts a new phone for 60 seconds, and the device asks "Allow this phone?".
    Only a click of the knob or of ALLOW, made on that question, allows it: not a long push, not a push
    that began earlier. BACK or 30 seconds refuse. There is no code, so allow a phone only when you
    have just tapped Connect on it. Two phones at most; Paired Phones forgets them. Another device
    cannot take a paired phone's place.
  - **Stopping:** the phone's STOP has a way of its own that waits for nothing. It wins over everything the
    phone sent before it. If the link drops before the device confirmed a STOP, the page sends it
    again as soon as it is connected.
  - **When the phone is lost:** a speed the phone set stops when the phone is silent for
    `phone_link_lease_ms` (3000) or its link is lost: the screen says "Motor stopped: phone link lost.",
    and clients get `user_stop` with `source` `"link"`. Setting the speed at the device takes the motor
    over; a button that only closes a message does not. **An automatic session goes on without
    the phone, and so does a motor left running by switching from Automatic to Manual.** That is
    intended: it is for control at close range. A lock set from the phone is released.
  - **The page** is the device's control page over Bluetooth, for Chrome on Android, and Chrome or Edge on
    a computer. No iPhone browser can do this. Downloading recordings and installing plugins need
    Wi-Fi. It is a separate page on this project's website, <https://xboarder56.github.io/eom3k-community-firmware/phone/>,
    not part of the firmware ([doc/WebUI.md](doc/WebUI.md#phone-link)). Release candidates have theirs at
    `/phone/test/`.
  - Settings `phone_link_on` and `phone_link_lease_ms`. Protocol: [doc/BLE.md](doc/BLE.md); feature
    `phoneLink`, `info.transport`, `info.ble`, `getState.phoneLink`, `transport` in `clientList`, and
    the codes `ble_frame_error`, `ble_busy`, `reply_too_large`, `not_over_ble` and `stopped`
    ([doc/WebSocket.md](doc/WebSocket.md)). `tools/ble-phone/ble_check.py` checks a device from a computer.
  - Without it: the device has about 1.2 KB less free memory (2.2 KB in the ESP-IDF 4.4 build), and about
    1 KB less again while Bluetooth is on (worked out from the build, not measured on a device).
- **A start page for the project's website,** <https://xboarder56.github.io/eom3k-community-firmware/start/>: it
  leads to phone control and to the replay, and says what each needs. Both now say in their top line which
  page they are and link back. A release publishes the phone page that matches it
  ([doc/Building.md](doc/Building.md#the-projects-web-pages)).
- **Wi-Fi networks without a password.** Leave `wifi_key` empty, or press "No password" at WiFi
  Password on the web page's Settings. **On such a network anyone nearby can open the device's control page and
  run the motor: the page has no password.** With a password set, the device joins only WPA2 or WPA3, never an
  open or weaker network of the same name. WEP and WPA1 stay unsupported. Checked with a
  simulated radio; not yet tried on a device.
- **Four new vibration modes, experimental** (Edging Settings > Vibration Mode; `vibration_mode` 5 to
  8; the web page's Vibration Mode). Not yet tried on a device. Each stays between Motor Min Speed and
  Motor Max Speed and stops at the Arousal Limit like Ramp/Stop: the stop, cooldown, hold-off, Clench
  Boost, STOP and orgasm detection are the same. After a cooldown each starts again from the beginning.
  - **Tide** (5): slow swells on the ramp, a mix of an 11 s and a 29 s wave, never under 40 % of it.
  - **Staircase** (6): 12 levels, a step every 8 s, four up and one back; about 2 minutes 15 seconds to
    the top. It has its own pace: Motor Ramp Time does not change it.
  - **Heartbeat** (7): two 0.13 s pulses at the ramp's height, then a rest at 35 % of it; a beat
    every 1.2 s at the start of the ramp, every 0.6 s at its top.
  - **Surge** (8): a hum at 30 % of the ramp, and every 6 to 18 s a burst to the ramp's full height
    for 1.5 to 3 s, at random.

  With Motor Ramp Time 0, Tide, Heartbeat and Surge start at full height at once, also after every
  cooldown. Mean speed over the first 150 s at Motor Min Speed 10, Motor Max Speed 255, ramp 60: Tide
  132, Staircase 154, Heartbeat 116, Surge about 82 (Ramp/Stop 186). A config with one of them, read by
  2.1.2 or older, runs as Pattern. The replay tool knows them (`--vibration-mode tide`, ...).
- **Heartbeat and Surge may make the device stop sooner.** The motor's vibration shows in the
  pressure reading: a speed step of 80 lifts it by 26 to 44 counts within a second, and a rise above
  the gate counts as a squeeze. Tide and Staircase change speed slowly and are less affected.
- **Motor watchdog.** If the control loop has not run for 5 seconds while the device's motor is on
  (a plugin, the SD card or a menu action holds it up, or it hangs), the motor stops. Until now it
  kept its speed, with no limit check and dead buttons. A timer outside the main loop stops it the
  way the WebSocket `stop` does: manual mode, motor 0, plugins held off until a user action. When
  the loop runs again, toys and wired accessories are told 0 and the screen says "Motor stopped:
  the device was busy."; while it is held up they cannot be told, and keep their speed. It is not
  reported as `user_stop`. Nothing restarts by itself. Checked on the host; not yet tried on a
  device.
- **Plugins can lower automatic mode's speed** for the rest of a session: `set_motor_scale` (0 to
  100 %) and `get_motor_scale` (doc/PluginHostAPI.md). It can only lower. The ramp, the Arousal
  Limit, stops and cooldown stay the same, and it ends in manual mode, at every stop and when the
  plugin is turned off or gone. If that plugin's handlers keep failing for 5 s, the motor stops.
  `getState` has it as `motorScale`. Nothing changes without a plugin
  that uses it. Checked on the host; not yet tried on a device.
- Plugin settings over the WebSocket: `pluginConfig` reads a plugin's settings (key, label, type,
  value, default, range) and `pluginConfigSet` changes them as Plugin Settings on the device does,
  all or nothing, saved to `/plugincfg/<name>.json`. While the controls are locked only turning a
  plugin off (`enabled` false) is taken. `pluginList` gains `hasSettings`; feature `pluginConfig`
  (doc/WebSocket.md). Turning off the plugin that has the motor (`pluginControlBy`) stops the motor
  as `stop` does, reported as `user_stop` `"remote"`; the device's Plugin Settings menu does the
  same. A WebSocket `stop` sent while one of these runs waits at most 1 s (0.5 s for the main task
  to take it, 0.5 s for the answer; `busy` and `timeout` otherwise). Turning off the plugin whose
  `lock_controls` was the last to lock the controls unlocks them (`lock_changed` 0), here and in
  the device's menu; a `setLock` lock, or one another plugin took after it, stays.
- Web page: the Plugins page has a settings form per plugin (switches, number fields with the
  plugin's range, text boxes). Text settings, such as a lock plugin's Timer Address (OpenSmartTimer Lock, MagBound Lock), can be edited
  there; the device's menu cannot edit them (doc/WebUI.md).
- `getState` `btRunning`: whether Bluetooth is actually running. `btOn` stays the setting, which
  is still on when Bluetooth did not start or Check for Updates has paused it. The web page's
  Device page shows "Bluetooth on in settings, not running" then (doc/WebSocket.md, doc/WebUI.md).
- Web page: a pressure sensor fault is shown. The Live page says under the controls that the motor
  was stopped for it until the readings are back, lists it with the device's events, and marks it
  on the chart; a recording's chart marks it too. Tried against the pretend device only.

### Changed
- **More free memory.** About 14 KB of heap and 6 KB of static memory more at all times with Wi-Fi and
  Bluetooth on, and 157 KB less flash (the image fills 82 % of its partition, was 90 %). Calculated from
  the builds and from the image's own code run on a computer; not yet measured on a device.
  - ESP-IDF 6.1 settings that came unchanged from 2020 or that nothing uses: queues for 200 display
    transfers, the FreeRTOS timer task, texts of assertions, IPv6 (it never had an address), access point
    code, a certificate store, path buffers, idle task stacks, the Bluetooth scan list (doc/IDF61.md).
  - Saving the settings takes 3 KB instead of 10. Readings, replies and events take about half. A
    recording's waiting rows lie in memory nothing else can use (4 KB).
  - A plugin's compiled actions are words instead of structures with pointers, in instruction RAM no code
    fills (mt-actions, `MTA_CODE_IN_IRAM`): magbound-lock holds 8.4 KB instead of 32, opensmarttimer-lock 7.8
    instead of 25, coyote 5.8 instead of 14. A tick takes 12 to 27 % fewer instructions. The runtime
    behaves as before: the same trace for 28 plugin files and 3,000 random programs.
  - A small network frame waits for its acknowledgement in a buffer of its own size, not in 1.5 KB: a
    client that stopped answering holds up to 7 KB, not 25. Ten announcements at once from other devices
    in the network (mDNS) usually hold 4 KB, not 18.
  - For developers: a failed assertion prints its address, not file and line; the release has the ELF that
    turns it back. The serial log has no colours any more.
- **Plugins can no longer read the Wi-Fi password.** `get_system_config("wifi_key")` is an error now. No
  shipped plugin asked for it.
- **A client's `stop` takes no lock.** Commands now run one at a time whichever way they come (Wi-Fi or
  Phone Link), and `stop` alone does not wait for its turn. A `setMotor` or `setMode` that was running
  when a stop came no longer ends it. Over Wi-Fi alone nothing else changes. Checked on the host.
- **Bluetooth pairings:** the device keeps five instead of three, two of them for phones. A toy that pairs when
  three are stored replaces the oldest toy that is not connected; before, it was the oldest
  of all, connected or not.
- **The main screen shows the pause after a stop:** "Paused 3 s" in place of "Auto Edging", counting down
  to when the motor starts again by itself. Checked on the host; not yet tried on a device.
- The release image (GitHub release, stable and test update channels) is the ESP-IDF 6.1.1 build,
  env `eom3k-idf61` (doc/IDF61.md); it is also the default env. The ESP-IDF 4.4 build (`eom3k`)
  is still built by CI, so merges from upstream keep compiling, but is no longer published; the
  last 4.4 image is 2.1.2's. A release's `bootloader.bin` stays the ESP-IDF 4.4 bootloader every
  release has shipped (CI checks its SHA-256); updates never change the bootloader.
- ESP-IDF 6.1 build: Wi-Fi dynamic RX buffers capped at 10 (was 16). A burst of mDNS packets from
  the network used to hold about 27 KB of memory for a few milliseconds and took the lowest free
  memory during a recording to about 20 KB; the cap holds about 10 KB less.
- ESP-IDF 6.1 build: the two inter-processor call task stacks are 1536 bytes (was 1024); one had
  only 192 bytes left at idle, and flash writes go through it.
- **Web page on a phone**, tidied (layout and wording only; no control does or sends anything
  else). A recording's chart has no text above it: "How to read this chart" is folded under it, and
  a tapped moment is read out under the chart, as on Live. Marks are shown only while a recording
  runs, as a 3 x 3 pad. The recordings list keeps each name on one line. The loaded plugins are a
  block each instead of a table, and the plugin settings start with one line (the rest under
  "more"). A dialog is a sheet above STOP with large buttons. While the page is not connected the
  top bar says "Offline" in words (the knob light's dot gives way), and the banner no longer repeats
  what the STOP button says. The clock card shows "not set" without a "Set by: -" row. Limit
  Scaling's prompt keeps its height, so the bar and Stop do not jump. Chart text is 12 px on a
  phone (was 11). A pull down at the top no longer reloads the page; buttons dim when pressed; the
  page keeps clear of a notch when the phone is held sideways, and STOP in its top bar stays whole
  on screen when the bar is full (a recording, the lock and no connection at once used to push its
  end off the screen). Wide screens: the recording chart's
  new order, the Marks and the texts are the same; nothing else changes there.
- **Web page, new look and far fewer words** (look, layout and wording only; no control does or
  sends anything else, and STOP is untouched). The page is flat: its sections are parted by a thin
  line instead of each being a bordered card. Colour is for data and state (the chart, STOP, a
  warning); buttons, switches and the chosen mode are neutral, filled in the text colour when on.
  Four type sizes instead of twenty-one. The top bar says things in plain words with a dot or an
  icon, not in pills. **Settings**: the grey line under every setting is gone; a small "?"
  after its name opens its help (one text: the device's, or the page's own line where the
  device's is misleading), key, range and default in a popover. The paragraphs at the top of the page and
  of the menus moved to doc/WebUI.md, and a link row's button is named for where it goes
  (Recordings, Live, Limit Scaling, Device). **Live**: the session's time is under the ring; the inflation line shows only with an Inflation Target
  set, as on the device's screen (it was a bare figure without one); the
  chart's lanes carry their names only and its legend six marks instead of nine entries; orgasm
  detection and pressure are one line under the chart instead of two tiles; Limit Scaling lists
  only what still has to hold before a start, and folds the result's details; no notice repeats a
  change of mode. **Recordings**: no "Not recording." above Start, a recording's summary in one
  line of facts. **Plugins**: the install note is one line (the rest under "more"). **Device**:
  the buttons' lock comes first, Diagnostics is folded and no longer repeats the Wi-Fi signal, the
  SD card, the connections or Limit Scaling, and on a wide screen the short lists sit side by
  side. Dialogs and notices say the same in fewer words. The device's page is about 1.8 KB
  smaller.

- **Toy plugins get `mode_set` and `user_stop`.** A `ble_driver` plugin was told only the speed,
  arousal, denials, permits and orgasm events, so one that runs a pattern of its own (the Coyote's
  denial zap, up to 10 s) could not end it on STOP. The arguments are those other plugins get:
  the mode (0 manual, 1 automatic, 2 plugin), and 0 (doc/PluginHostAPI.md). A plugin has to use
  them; in the plugin repository the Coyote does from its version 0.1.1.
- **A plugin's `delay` waits at most 100 ms per call.** It took any length and held up the whole
  device meanwhile, with the motor at its speed. A longer delay is cut to 100 ms with a warning in
  the log; a negative one, which waited more or less for ever, does not wait. None of the plugins
  in this fork's examples or plugin repository uses `delay` (doc/PluginHostAPI.md).

### Fixed
- **A turn of the knob could start the motor again after STOP.** If something held the device up for a moment, a
  turn (or a press) made before the stop was handled after it. Whatever was turned or pressed before a
  stop does nothing now.
- **A plugin that took the motor from automatic mode and set it to 0** could, very rarely, lose that 0: the motor
  then ran on without a limit until STOP. The same for a client's `setMode` plugin with `setMotor` 0.
- **A lock taken while the Update menu prepared an update** could not be taken off again from the web page, and BACK
  did nothing. Unlocking works during an update now, locking does not.
- **A power cut during a plugin install could lose a plugin** that is kept as a file in the `plugins` folder itself
  (`plugins/foo.json`, not `plugins/foo/plugin.json`): the old file stayed behind as `foo.prev` and was not put
  back at the next start. Now both kinds are.
- **Closing or restarting a Bluetooth scan** at the moment a toy was found could crash the device.
- **Half a message on a weak connection:** a reply the network took only in part was left unfinished, and
  the client read the next one as its rest. The device now finishes it or closes the connection.
- **`info` and `pluginList`** lost up to 2 KB of memory until the next restart each time they ran short of
  it, and `configList` left settings out. They answer `no_memory` now.
- **Opening UI Settings > Language** read every `.json` file on the card whole: with a plugin of 48 KB it
  took nearly all the memory there is. It takes about 3 KB now.

- **Web page: tall clenches were cut off in the charts.** The top of the pressure lane was rounded to the
  nearest step, so it could end up to 28 % below the highest clench, on Live and in recordings; the
  figure read out was right. It is now always at or above the highest value.
- **Web page: time without readings was drawn as a straight line.** After a hidden tab or a lost connection
  the Live chart joined the last reading to the next one: a motor that had stopped at once looked as if
  it had slowed down gradually, and a cooldown could stretch over the gap. The lines now stop where there
  were no readings for more than 2 seconds, and the limit line starts with the first reading.
- **Web page: denials and rounds had different numbers in different places.** On Live the chart numbered
  denials from the start of the session and the figures above it used the device's count, so one
  denial could be "Denial 1" and "8". The chart now has the device's numbers, the legend says so, and in a
  recording with several sessions a round has the number of the denial that ends it. A round's chip says "limit 176"
  instead of "stopped at 176": with Early Stop the motor stops before the limit is reached.
- **Web page: a session that began while the page was hidden or not connected had a wrong time,** without
  the "+" that marks one the page did not see begin, and a stop and a new start in a hidden tab
  counted as one session. A hidden tab now follows starts, stops and denials; after a lost connection
  the time has a "+" or, if the connection was away for more than 10 seconds during a session, a "~".
- **Web page: a recording just made could be missing from the list.** The device lists its files in the card's
  order, about 58 at a time, so with more files a new one showed only after "Load more". The page now
  reads the whole list and shows the newest first.
- **Web page: a page load that was cut off left a STOP button that did nothing** and did not say so. Until the
  page has loaded completely, the button now says "Loading: use the STOP button on the device".
- **Web page: Stop in the calibration missed about half of all mouse clicks,** because the card was built anew
  four times a second and a button replaced under the pointer gets no click. (Touch worked, and the motor
  is off during a calibration.) The buttons of the calibration, the Save bar and the "Not connected" banner now stay
  in place, so they also keep the keyboard focus.
- **Web page: the mouse wheel changed a number box that had the focus.** In Chrome, scrolling with the
  pointer over the Arousal Limit just typed changed it, and Quick settings applied that. The wheel now
  scrolls the page there, in Quick settings, Settings and the plugins' settings.
- **Web page: typed settings could disappear.** On Settings, what was typed while a save was under way was
  thrown away without a word. On Plugins (new in this release), a short loss of the connection, Refresh, or
  a look at another page closed the form and dropped what was typed. Unsaved changes now stay.
- **Web page: "Not installed" although the plugin was installed.** If the connection was lost while the device
  was loading a new plugin, the page could not know the outcome but said "Not installed". It now says that
  the install is not confirmed, looks at the device's list once it is connected again, and says what it
  finds.
- **Web page: turning Wi-Fi off had no real warning.** The page said it would connect again by itself. It now
  asks, and says that after the restart only the device can turn Wi-Fi on again.
- **Web page: Bluetooth turned on beside Wi-Fi went off again "for the device's limits".** The page now gives the
  reason, Wi-Fi is on, and names the setting that allows both (Bluetooth With WiFi, under Advanced).
- **Web page: "Saved" although nothing was saved.** Without an SD card, or with one that cannot be written,
  changed settings are in use only until the next restart. The page now waits for the device to say how
  the save went, says "In use, but not saved" with the reason, and shows a banner as long as it is so. A
  value the device did not take, such as a password that is too long or Use SSL without its certificate,
  is named and stays in its box.
- **Web page: small corrections.** Vibration Mode says that Global Sync runs as Depletion, and Detection
  Mode names Series, in its choices and its help. The calibration no longer says "without Limit
  Scaling" when Calibrate Limit was only just opened on the device, says why a start failed at once and
  what your limit works as after "Use this adjustment". One notice for a mark instead of two, the card's size in GB, an offer
  to reload the page after a firmware update, readable red labels in light mode, the Tab key stays
  in a dialog, and notices no longer cover STOP on a very low screen.
- **Tests of the web page are part of the repository** (`web/ui/tests`) and run in CI, and the settings that its mock device and the
  demo page have are now made from the firmware's own code: they had missed Series mode and the newer
  help texts.
- **Replay page: three texts were wrong or missing.** With Motor Max Speed below Min Speed the stops stay the
  same; only at 0 is nothing stopped. Orgasm reports in Series mode are labelled "series", not "rhythm".
  Where the device would use another value than the one typed (Auto Re-zero 1000 is 30000 there, Drift
  follow 2 is 5), the page says so.
- **Web page: a STOP pressed on a connection that had died was lost.** After Wi-Fi drops or a phone's
  sleep the page could look connected for up to 10 seconds; a STOP pressed then never reached the device,
  and the motor ran on. The page now notices within about a second, connects again and sends the stop. It does not
  if you have set the speed or the mode since, or if the STOP is more than a minute old.
- **Web page: old figures were shown as if they were live.** If the first read after a connect failed, the
  page kept the figures from before for good, or stayed empty. It now tries again every 3 seconds, and greys the
  figures out when no reading has come for about 3 seconds.
- **Web page: with a fifth page or app open, all of them lost the connection in turn.** The device has room for
  four. The pages now wait longer between attempts and say what is wrong. Also: one notice instead of two when the
  device is short of memory, and screen readers hear "Stopping" and "Stopped".
- **Clench Boost with Detection Mode Series or Rhythmic Only could keep the motor off for good.** After a
  lasting rise of the resting pressure, such as air added during a session, the detector saw a clench
  that never ended, and the boost held arousal over the limit. In Auto the long-clench rule ends
  that. The boost now ends in every mode once a clench has lasted Sustained Fallback (5 s by default) and
  is back for the next clench. Auto and Sustained Only work as before, and there are no other orgasm
  reports than before. Checked on the host; not yet tried on a device.
- **Update Frequency below 10 could keep the Arousal Limit from working.** With `update_frequency_hz` 1
  the pressure was read once a second, most squeezes fell between two readings, and automatic mode
  never stopped the motor; at 2 and 3 it stopped much later. The lowest value is now 10, and a lower
  one in `config.json` or from a client is raised to it. The default is 50, and the setting is not in the
  device's menus. Checked on the host.
- **Arousal Hold-Off had no upper limit outside the device's menu.** The Arousal Limit is not checked during
  the hold-off, so a typing mistake such as 300000 on the web page or in `config.json` gave five
  minutes without a stop after every start. It is now at most 30000 (30 s, the menu's top) however it
  is set. Checked on the host.
- **An update from 1.2.0 or older (0.x too) dropped four timing settings.** Edge Delay, Max Additional Delay, Minimum
  On Time and Motor Start Speed were deleted from the settings file, and the settings that replaced
  them started at their defaults: the 0.6.4 pause of 10 to 20 seconds after a stop became 1 to 2
  seconds. Their values now go to Cooldown Delay, Cooldown Jitter, Arousal Hold-Off and Motor Min
  Speed. One of these that is already in the file is not changed, Arousal Hold-Off is held at 30 s,
  and Motor Min Speed at Motor Max Speed. A device already updated to 1.3.0 or later has lost the old values.
  Checked on the host; not yet tried on a device.
- **The menu took rhythm settings that switch the rhythm rule off.** Rhythmic Min Peaks went from 0 to 15,
  but the detector remembers 8 contractions: with 9 or more the rhythm rule never reported, until the
  value became 8 by itself at the next start. The menu now offers 2 to 8. 1 is no longer possible
  anywhere (raised to 2): with it, Series mode reported an orgasm after a single squeeze; the rhythm
  rule needs three contractions with 1, 2 or 3 alike. Rhythm Interval Min saved above Rhythm Interval
  Max stopped both the rhythm rule and Series mode: the menu now lowers Min to Max and says so, as it
  does for the motor speeds. Checked on the host with the firmware's own menu code; not yet tried on a
  device.
- **The texts about the long-clench rule said too much** (help, guide, Configuration.md, web page). A
  clench that lasts Sustained Fallback is reported as an orgasm only if arousal is still at Arousal
  Gate at that moment. While you only hold, arousal fades, so at the default gate of 70 % a steady
  hold is not reported, as in stock 2.0.4. The texts now say so; the detector works as before.
- **Setting texts corrected.** Help on the device and the page: the Arousal Limit stops the motor (it said
  "orgasm detection"), Sensor Sensitivity is explained, Pressure Smoothing warns that 30 or more with
  averaged values can hide squeezes from the limit, Auto Re-zero does affect the motor with Clench
  Boost on, and mDNS, the SSL files, the language file and the update address have a help text.
  [Configuration.md](doc/Configuration.md) now has every setting (the screen, knob light and network ones
  were missing), says which values are corrected and which ignored, and when Arousal Decay Mode 1 is
  faster or slower. `examples/config.json` has the three Series settings.
- **MANUAL or STOP, then AUTO, skipped the rest of the pause after a stop.** The motor started again at
  once, however long Cooldown Delay was. The pause now goes on meanwhile, as up to 1.2.0, and automatic
  mode starts in what is left of it, with the motor off. A plugin that has taken the motor or starts
  automatic mode itself still starts at once. Checked on the host; not yet tried on a device.
- **Calibrate Limit suggested a limit that could never be reached** when `arousal_peak_min_amplitude`
  (config file and web page only) was set above your squeeze: such squeezes add nothing to arousal,
  and the motor never stops. The result now says "! Squeezes do not count", with Limit Scaling too.
  Checked on the host; not yet tried on a device.
- **A new SD card got no `config.json`** until a setting was changed, so there was no file to edit and
  "Configuration not found. Default values will be used." came at every start. The first start now
  writes one with the defaults, as 0.x did. It never does if a settings file or a copy of one is on the card,
  also when it could not be read. Checked on the host; not yet tried on a device.
- **An SD card taken out while the device runs was never noticed.** The card's icon stayed, and saving and
  recording failed until a restart, also with the card back in. At the next write that fails (a setting,
  a recording, a screenshot) the device now checks whether the card still answers. If not, the icon goes
  out and the screen says "SD card is gone: put it in and restart." The device does not look for the card
  in between, because that would hold up the screen. Checked on the host in part; not yet tried on a
  device.
- **A recording asked for with `recordingStart` could end by itself.** If an automatic recording (Auto CSV
  Record) was still running, in the session or the three minutes after it, the request was answered with
  that file, which then ended with the three minutes. The request now takes the recording over: it runs
  until it is stopped. The web page hides its Start button at that time, so this concerned other clients.
  Checked on the host; not yet tried on a device.
- **`tools/recording_download.py --latest` could fetch an old recording.** One made before the clock was
  set (`log-boot...`) sorted after every dated one and stayed "the latest" for good. Dated recordings now
  come last, and one with `-1` after its name comes after the one without.
- **Files on the SD card:** an update file whose name ends in `.BIN` is offered in the Update menu like one
  in `.bin`; a screenshot taken before the clock is set is named by the start's number
  (`screenshot-boot12-000345.bmp`), so a later start no longer replaces it; a language or certificate file
  the card cannot give the size of is not read, where it could have overrun the device's memory.
- **Messages:** a recording that cannot be made says "Not recording: check the SD card." (or "low memory")
  instead of "Error opening logfile!"; settings from a newer firmware are used, and the message now says
  so and that unknown ones are dropped at the next save; "Preparing recording..." is spelled right.
- **At the limit the motor stops before plugins hear of it.** A plugin that took its time over a denial
  kept the motor on meanwhile (half a second in a test); the motor is now written first.
- **The device's STOP button did nothing when held for more than half a second** (or tapped for less
  than about 25 ms): it acted only on a normal press, when the button came up. So a long, firm push
  left the motor running. STOP now stops the motor as the button goes down, however long it is
  held, also with a message on screen. While the controls are locked it is ignored, as before.
  Checked on the host with the firmware's own screen and button code; not yet tried on a device.
- **STOP pressed together with the button beside it could start the motor again.** STOP stopped the
  motor, then the release of AUTO/MANUAL (right) switched automatic mode on. Any button that is
  down together with STOP is now ignored until it is let go; its next push works as usual. Checked
  on the host; not yet tried on a device.
- **The left and right button pressed together in a menu could start the motor.** The left one closed
  the menu (or left the chart page), then the release of the right one started automatic mode on the
  main screen, or ended it with the motor left on. A button now acts only if the screen is still
  the one it was pushed on. So a message that comes up while you are pressing a button is no
  longer closed unseen either. Checked on the host; not yet tried on a device.
- **The main screen stood still in manual mode with the motor off.** The pressure and the inflation mark
  were drawn again only when arousal or the motor speed changed, so while you inflated the plug
  or let air out they were seconds behind or stopped short (since 1.2.0). They now follow the pressure. A
  message that came up then (from a plugin, "Screenshot saved.", "Update complete.") was not drawn
  either, and the next button press closed it unseen; it now shows at once. Checked on the host;
  not yet tried on a device.
- **"Saved!" was shown although a setting could not be saved.** Settings are written in the
  background, and a failed write (the card pulled out, full or broken) was only logged, so the
  change was gone after the next restart. The screen now says "Not saved: check the SD card." A
  setting changed with the knob on the main screen, by an app or by a plugin says so once, until a save
  works again. The new value stays in use until the restart. UI Settings > Language no longer says
  "Saved!" without a card. Checked on the host; not yet tried on a device.
- **"No updates found." was shown when the online check had failed,** for example without Wi-Fi. It
  now says "Online check failed. None on the SD card." Checked on the host; not yet tried on a device.
- **Without a usable SD card the device started with default settings and did not say so,** so the
  Arousal Limit was 600 instead of your own. It now shows "No usable SD card: default settings." at the
  start. Checked on the host; not yet tried on a device.
- **A push longer than half a second did nothing on most buttons.** ENTER, EDIT, SAVE, HELP, OK, BACK and
  "Press any key..." now take a long push as they take a short one. AUTO/MANUAL and MENU on the main
  screen, a row's START, STOP or DISC, and START, RUN and APPLY in Calibrate still need a short one.
  Holding BACK in a menu still goes straight to the main screen, and the left and right button
  held together still only unlock the controls. Holding HELP in a number or on/off input no longer puts
  the saved value back without a word; BACK does that. Checked on the host; not yet tried on a device.
- **A message covered the main screen for as long as the controls were locked,** because no button closes
  it then. While they are locked, messages now close by themselves after 5 seconds, except one that
  belongs to something still going on ("Connecting..."). Checked on the host; not yet tried on a device.
- **In plugin control the right button read PLUGIN** but switched to manual. It now reads MANUAL.
- **The arousal bar became short again at high arousal.** Above about twice its full scale it started from
  the left again, so with an Arousal Limit of 158 or less, arousal 822 looked like 45 %. It now stays full. The
  peak mark the same. Checked on the host; not yet tried on a device.
- **Networking: "Connect to ..." could disconnect.** The row was not updated when the device got its link by
  itself (new in 2.1.3) or lost it, and pressing it then did the opposite of what it said. It now
  follows the link, and a press does what the row says. Turning Enable WiFi on says "Connecting...", and
  the cursor stays on its row. Checked on the host; not yet tried on a device.
- **UI Settings > Language used up memory** each time it was opened (about 3 KB with 200 files on the card)
  and for each text a language file does not have (about 100 bytes; the example files have 16 of the texts).
  A `.json` file on the card with a number where the language's name belongs crashed the device. All fixed; the
  menu also opens faster, and menu titles are translated too. The French file showed no pressure.
  Checked on the host; not yet tried on a device.
- **Languages the screen cannot show are no longer offered.** The device's fonts have Western European
  letters only, so with Russian or Japanese every label was blank, STOP included. A device set to one of
  them now shows English.
- **Accessory Port > Start Scan left the motor running** while it held up the device, for up to about 6 seconds
  if the bus hangs. It now stops the motor, toys and wired accessories first and switches to manual,
  as the other menu actions that make the device wait do. Checked on the host; not yet tried on a device.
- **Texts on the device's screen:**
  - While the controls are locked the button labels read LOCKED, as in earlier versions.
  - Connect to Wi-Fi, pairing, scanning the accessory port, turning Bluetooth off and Check for Updates say "Motor stopped, now in manual."
    if they ended a session.
  - A recording that cannot start says whether the SD card is missing or to check it (was "Error opening
    logfile!"); "Preapring recording..." is spelled right.
  - Greyed Enable WiFi and Enable Bluetooth say which one to turn off first (was "Please see manual").
  - Accessories: a wired accessory is no longer struck through, an empty list says "Nothing connected.", and
    a row stays selected after DISC.
  - Motor speeds, Sensor Sensitivity and LED Brightness (0 to 255) also show the percentage.
  - A setting's title that is too long for its bar moves through it (many plugin settings), numbers of 8 or more
    digits and limits of 5 digits are shown whole, and scrolling rows no longer cut accented letters in half.
  - Denial Display and plugin settings say "Saved!". Limit Scaling's left button reads CANCEL while it measures.
  - The screensaver's plug follows the pressure again.

  Checked on the host; not yet tried on a device.
- **Two buttons pressed together on a dark screen could start the motor.** The first only woke the screen,
  but the second still acted, so MENU with AUTO started automatic mode. A button that goes down while the one
  that woke the screen is held is now ignored too. STOP always stops the motor, also then. Checked on the
  host; not yet tried on a device.
- **Toys and wired accessories kept running while a menu made the device wait.** In manual mode,
  Networking > Connect to ..., turning Bluetooth off, pairing a toy and Check for Updates stopped only
  the device's own motor. Other toys and wired accessories kept their speed until the wait was over (up to 40 s
  for Wi-Fi, longer for pairing), and STOP on the web page could not reach them. They are now sent
  speed 0 first, and the wait starts once that has gone out to a Bluetooth toy (up to 1 s). Only
  these actions, started in the menu, do this; a Wi-Fi drop or reconnect stops nothing. Checked on
  the host; not yet tried on a device.
- **Sensor Sensitivity kept the value you were trying out.** Leaving it with BACK did not put the
  saved sensitivity back: the sensor went on with the tried one until a restart, while the screen
  and the web page showed the saved one. With a lower one, squeezes read smaller and arousal might
  never have reached the limit. The saved value is now back in use however the setting is
  closed without SAVE; LED Brightness the same. SAVE could also leave the old sensitivity in use
  until a restart, if the web page or a plugin changed any setting while you were turning the knob; the
  saved value is now always the one in use. Checked on the host with the firmware's own menu code
  (`tools/ui-render --check`); not yet tried on a device.
- **The first start after an update from 2.0.x or 2.1.0 could save half-read settings, or halt.** The
  converted settings were saved in the background while they were still being read, so the file could
  be written with zeros in it, and the save could give back a lock it never took. The save now
  waits until everything is read. Checked on the host; not yet tried on a device.
- **Changing the language twice crashed the device.** The first dictionary was freed again and the
  later ones never. Each is now freed once, and a language file that is missing or broken leaves
  English. Checked on the host; not yet tried on a device.
- **A plugin that took the motor while it was being removed kept it.** `pluginRemove` is refused while a
  plugin has the motor, but one could take it in the moment the card was being written, and it runs
  until the restart. The motor now stops then, as when a plugin is turned off. Checked on the host; not
  yet tried on a device.
- **The WebSocket `stop` could be skipped when memory ran out.** Reading the message, parsing it and
  setting up its reply each need memory; if any of it was missing the stop did not run. It now
  runs in all these cases, and is counted and reported once. A message of up to 63 bytes, as the web
  page's STOP is, needs no memory to arrive; a longer one that finds none still ends the connection,
  so send `stop` alone. The reply may be missing. Valid JSON that could not be read for lack of memory is
  answered `no_memory`, not `parse_error`. Two errors in one reply no longer use freed memory.
  Checked on the host with the real web server and every allocation failing in turn; not yet tried on
  a device.
- **A toy that missed its stop could not be stopped from the device.** Speed 0 went to toys and wired
  accessories only when the speed changed. If a toy missed it (a write given up, an error reply),
  the motor was already at 0 and pressing STOP again sent nothing; a wired accessory ignored the
  repeat from every kind of stop. Every stop now sends 0 again: STOP on the device and from a client,
  `setMotor` 0, the sensor fault, the motor watchdog and the menus that make the device wait. A toy
  or accessory that has just been connected gets the present speed once, so one that is still
  running stops. Checked on the host; not yet tried on a device.
- **`setMode` to plugin control from a client left the motor running with nobody in charge.** With no
  plugin holding the motor it kept its last speed, without a limit. It is now set to 0. If a plugin
  has the motor, nothing changes. Checked on the host; not yet tried on a device.
- **`ble_subscribe` worked only for the first characteristic of a service.** For any other the
  search for its notification setting ended before it began (error `-3`). It now ends at the next
  characteristic. Checked on the host; not yet tried with a toy.
- **A plugin without the motor could end automatic mode, or drive another plugin's motor.** Any
  plugin's `release_motor_control` switched to manual mode at the present speed, also from automatic
  mode, where the motor then ran on without a limit; and while one plugin had the motor, another
  could set its speed or release it. Both now work only for the plugin that has the motor (for a
  toy's plugin: that toy, as two toys can use the same one). From any other, `release_motor_control`
  does nothing, and `set_motor_speed` is an error as before, but a plugin that has lost the motor
  gets it once, not on every call: each one put a message on the screen that took the next button
  press. A second plugin that asks for the motor still takes it over. In plugin mode set by a
  client (`setMode`), a plugin must now ask for the motor before it can set a speed. Checked on the
  host with the real plugin code and two tasks interrupting each other; not yet tried on a device.
- **The motor kept running when the plugin that ran it was gone.** If a plugin had taken the motor
  and its toy disconnected, it was replaced by a new version, or it failed on every
  step before setting a speed, the device stayed in plugin mode at the last speed. The motor now
  stops as with the WebSocket `stop`, in manual mode, with the message "Motor stopped: its plugin
  is gone." (or "failed"; that takes 5 s of errors in a row without a new speed). Another plugin or
  another toy disconnecting changes nothing. Checked on the host with real plugin
  code; not yet tried on a device.
- **A plugin that failed on every step made the menus unusable.** It put a message on the screen up to
  50 times a second, and each message takes the next button press, so the plugin could not be turned
  off on the device (STOP worked). A plugin's errors are now shown at most once every 10 seconds;
  the log has them all. Checked on the host; not yet tried on a device.
- **Wired accessories (accessory port).** An accessory that had been unplugged made Check for Updates
  refuse with "Accessory stop failed" until a restart. The check now says "No accessory answer.
  Unplugged? Retry, or BACK to resume.", and the retry goes on. Networking > Accessories lists only
  those that answer; one that is plugged in again works again, as before. Choosing the same
  accessory twice sent it every command twice, and an unknown chip was reported as connected: it now
  says "Unsupported device." Checked on the host; not yet tried on a device.
- **`ble_write` cut a message at 63 bytes and reported success.** Longer data is now an error that names
  the limit, and nothing is sent; the limit is in doc/PluginHostAPI.md. No plugin in the plugin
  repository sends more than 20 bytes.
- **For plugin authors:** doc/PluginHostAPI.md lists the traps of the plugin language, and says what
  `arousal_change` and `sensor_fault` carry. `set_led_color` holds a value over 255 at 255 (256
  was 0, off).
- **Depletion with Motor Min Speed 0 stopped without a stop:** the motor eased off to 0 at the limit,
  but no denial was counted, no cooldown ran and plugins were not told, so it started again as soon
  as arousal fell. It is now a stop like any other (lost in 1.3.0).
- **Vibration Mode changed during a session** starts from the new mode's start speed. Depletion went on
  from the speed it had when it last ran, which could be a jump to full speed.
- **Motor Min Speed raised, or Motor Max Speed lowered, during a session** counts at once: Ramp/Stop
  stayed below the new minimum until the next start, and Depletion stopped easing off.
- **Cooldown Jitter is random again.** Since 1.0 it gave the same pauses in the same order after every
  start.
- **Cooldown Delay 0 with Cooldown Jitter 0 let the motor run on over the limit.** It stopped for one
  control step, about 0.03 s, and started again although arousal was still over the Arousal Limit,
  about once a second. The motor now stays off until arousal is back under the limit, as with any
  other cooldown. Other settings are not affected. Checked on the host; not yet tried on a device.
- **Motor Ramp Time 0 is full speed at once again**, as in the original 0.x firmware. From 1.0 on
  the motor stayed at Motor Min Speed for good with it (Ramp/Stop and Depletion). **If you have it
  at 0, the motor now goes straight to Motor Max Speed**, at the start and after every pause: set a
  ramp time first if you do not want that. Any other value works as before (the default is 30).
- **A plugin that stopped the motor and handed it back at once left it running.** A plugin's motor
  speed is written at the next control step, but manual mode started from the speed last written.
  So `set_motor_speed(0)` followed by `release_motor_control()` in the same handler (or a release
  straight from the `orgasm_denial` handler) left the motor running in manual mode at its old
  speed, up to full speed. Manual mode now starts from the speed that was asked for last, written
  at once (0 while STOP holds or during an update). Switching from automatic to manual keeps the
  motor at its speed as before. Found with the replay tool on the host; not yet tried on a device.
- **A plugin that raised the limit stopped the orgasm reports.** The detector's arousal gates
  (`od_arousal_gate_percent`) were a percentage of the limit in use, which includes a plugin's
  offset (`set_arousal_threshold_offset`). A plugin that raised the limit, to let arousal go
  higher, raised the gates with it, so arousal never reached them and no orgasm was reported. The
  gates now leave out an offset that raises the limit; one that lowers it lowers them as before,
  held at the same Limit Floor. Nothing changes without a plugin's offset (the same replayed rows
  on real recordings).
- **Series Gate ignored a plugin running the motor.** With `od_series_context_gate` on, Series
  mode reported only while automatic mode had run the motor in the last 15 s, so once a plugin had
  held the motor for longer, nothing was reported even with the motor on. The motor on under a
  plugin's control now counts as in automatic mode; manual mode still does not. A plugin acting on
  `orgasm_start` (such as one that runs the motor on after an orgasm) now gets Series reports while
  it holds the motor, including those of a quick run of deliberate squeezes, as automatic mode does.
- **A quick setting changed back was not sent** (Live page). The box in use kept the value from
  before the first change as the saved one, so going back to that value counted as no change: Arousal
  Limit 600, Enter, then 180, Enter, and the page showed 180 while the device kept 600. The same
  went for every quick number and list, and in Chrome for the switches. The page now always
  compares with the device's value. Since 2.1.1. Two more in the same place: when a change was
  taken but the settings could not be read back, the page showed the old value again; and quick
  taps on − and + were lost when replies were slow (six taps of +10 from 200 gave 240 with replies
  150 ms late). Tried in Chromium and WebKit against the pretend device, not yet with a real one.
- **The web page said "A firmware update is running" whenever the device was busy**, and "A
  calibration is already running" when it was only slow to take a request. It now says that the
  device is busy, with its reason, and names an update only when there is one.
- **Plugins with byte arrays of their own could crash the device.** An event handler's array was
  added to the plugin's memory on every run and never freed: memory shrank, and at the 128th array
  the device used freed memory. A function that returned its own array, or stored it in a plugin
  variable, did so at once. One such variable could also stand for another of a different handler.
  No plugin in this fork's plugin repository or in Maus-Tec's uses such arrays. Tested on the host,
  not yet tried on a device.
- **`true` in a plugin counted as 0**, so `return 0 unless config.enabled == true` did the opposite
  of what it says. It is 1 now. No known plugin uses it. Not yet tried on a device.
- **A deeply nested JSON reply could overflow the stack** when a plugin read it
  (`http_json_string` and the like). A reply nested more than 16 levels deep is now not read. Not
  yet tried on a device.
- **The Plugins page showed its lock hint twice** while the controls were locked (once at the top,
  once in the plugin settings card). It shows once.
- **Plugin settings changed while the plugin runs** (Plugin Settings on the device, and the new
  `pluginConfigSet`). The settings were changed on the main task while the plugin's handlers could
  be reading them on another (a Bluetooth toy plugin with its toy connected reads its settings at
  every tick), which could crash the device; a change that ran out of memory could leave the
  plugin with its defaults. Settings are now read and changed under the plugin's own lock, and a
  change that cannot be completed puts the previous settings back whole. If the plugin keeps
  running for more than 0.1 s the change is refused ("Plugin busy" on the device, `busy` over the
  WebSocket).

- **Pressure sensor fault stops the motor** (ESP-IDF 6.1 build). When the ADC could take no
  sample, the 6.1 HAL returned 0, which reads as far below the baseline: arousal never rose and
  the motor kept running. The HAL (eom-hal v2.4.1+xb.3.idf61) now returns
  `EOM_HAL_PRESSURE_FAULT` (0xFFFF), and the firmware never uses it as a pressure: the last good
  reading is kept, and arousal, the average, detection and calibration leave the step out. After
  about 300 ms without a reading (time, not steps, whatever `update_frequency_hz`) the motor is
  stopped through the WebSocket `stop` path in every mode, manual included (accessories and
  plugins told, plugins held off until a user action), with the message "Pressure sensor fault:
  motor stopped." and an error in the log. Nothing restarts when the readings come back;
  automatic or plugin control started again before the fault has cleared (1 s of good
  readings) is stopped again; pressing AUTO on the device then shows the message again. The main
  screen shows "Pres: --" until the fault has cleared, not the last good value. The 4.4 build
  cannot detect the fault (its HAL is Maus-Tec's) and is unchanged. Recordings mark the steps
  without a reading `sensor_fault` (pressure columns repeat the last good reading; the classic
  serial stream leaves those steps out), WebSocket clients and plugins get the event
  `sensor_fault` once per fault (1 stopped, 0 back) and `getState` has `sensorFault`. A user's
  stop in the same control-loop pass as a fault stop is still reported as `user_stop`. The replay tool replays
  `sensor_fault` rows as faults. Bench builds can simulate it with `-DEOM_ADC_FAULT_TEST=<s>`.

- **Bluetooth icon shows whether Bluetooth runs.** The status-bar icon was set only at boot, and
  there even when NimBLE could not start (ESP-IDF 6.1 build: `nimble_port_init` failed, logged as
  "NimBLE init failed"). Turning Bluetooth on or off in Networking, and Check for Updates pausing
  and restarting it, left the icon as it was. The icon now follows every start, stop and failed
  start. `getState` `btOn` stays the configured setting (see `btRunning` under Added).

- **"Bluetooth off" message names the cause.** When Bluetooth would not start from Networking >
  Enable Bluetooth or on leaving Check for Updates, the message always said "low memory". It now
  says "low memory" only when too little memory was free, and "start failed" when the Bluetooth
  stack itself failed to start (ESP-IDF 6.1 build; the 4.4 build reports no such failure).
- **Enable Bluetooth is saved as on only if Bluetooth started.** Before, a failed start from
  Networking > Enable Bluetooth still saved the setting as on, so the menu showed on while
  Bluetooth was off and the next start-up tried again. The setting now stays off.

- **Toys with two motors kept one running after STOP** (Lovense Edge and Nora; the Max now and then).
  The device kept only one waiting write per toy, so of the two commands such a plugin sends for a
  new speed, the second replaced the first: the first motor seldom got its speed, and when it had
  got one, its stop was lost in the same way, at a denial as well as at STOP. Now the newest write
  of each command waits (`Vibrate:`, `Vibrate2:`, `Rotate:`, `Air:Level:`; up to 4), so both motors
  follow the speed and both stop. A toy with one motor gets its stop as fast as before, with no
  outdated speeds ahead of it. No plugin needs a change (doc/PluginHostAPI.md). Checked on the host
  with the real plugins and simulated toys; not yet tried with a toy.

- **A Bluetooth toy could miss its last speed, such as stop.** When the Bluetooth stack was briefly
  out of buffers or busy, a toy plugin's write was dropped instead of tried again (the retry
  tested the wrong error code), so the toy could keep its last speed. Such a write is now tried
  again every 50 ms, and after 5 tries every 200 ms, for as long as the toy is connected, so a stop
  is not given up; a newer write of the same command replaces it, so the newest speed is the
  one that goes out. A write to a toy that is no longer connected is not retried.

- **Wi-Fi gave up for good.** After a router restart or a short outage the device tried five times
  and then never again, so the control page (and its stop button) stayed unreachable until a
  restart. It now keeps trying for as long as Wi-Fi is on, every 5 s at first and then once a
  minute; the pauses keep the scans rare for Bluetooth running alongside. Whenever it gets an address the
  control page and the `.local` name start too; before, a device that started while the router was
  off could join the network later with no control page. Networking > Connect no longer reports a
  failure at once because of an earlier failed attempt, and turning Networking > Enable WiFi on now
  actually connects (it did nothing until a restart).

- **A broken update feed could halt the device.** Check for Updates now checks every part of the
  online feed before using it, and refuses an answer that is too large (over 8 KB) or too deeply
  nested, instead of halting on an unexpected value.

- **Check for Updates crashed on versions of 40 characters or more,** such as a build of your own from a
  branch with a long name; releases are shorter. Their length no longer matters.
- **Updates from your own server:** a `version.txt` that ends in a line break, as editors write it, is
  understood again (it was in 0.6.4), and an error page is no longer read as a version ("404" was
  offered as an update). Checked on the host; not yet tried on a device.

- **Update via Internet stayed offered after a failed check.** Each check now starts afresh, so
  an earlier "update available" no longer stands when the next check fails.

- **SD update list showed any ESP32 program.** Only `.bin` files built for this device are listed
  now.

- **One WebSocket message could use up the device's memory.** A message is now limited to 256
  values and 16 commands (`too_many_values`, `too_many_commands`); a full `configSet` has about
  80 values and the web page sends one command per message. When memory is short, only the first
  command of a message runs (`stop` always runs). See doc/WebSocket.md, "Size of a message".

- **Going back in the menus after many submenus** could open the wrong menu once the menu history
  had wrapped around (after ten levels).

- **With several access points, Wi-Fi settled on a weak one.** The device joined the first access
  point of your network it found, starting on the channel it had used last, so after a drop it went back
  to the same one, however far away. It now listens on all channels and joins the strongest, at
  every connect and reconnect. That makes a connect up to 2 seconds longer; while the network is
  away nothing changes, also for Bluetooth toys. It still stays with an access point for as long
  as the link holds. Checked with a simulated radio; not yet tried on a device.

- **The web page stayed on "connecting" on iPhones when the device's address was long.** The web server
  refused requests with more than about 510 bytes of headers. Safari's request for the page's
  connection has about 494 at `eom3k.local`, and the address counts twice, so a name of 20 characters
  or more (`edge-o-matic-3000.local`) was too long: the page loaded but never connected, STOP
  included. The limit is now 1024 bytes. Checked on the host with the real web server; not yet tried with an
  iPhone.

- **Networks with a 32-character name, and keys of 64 hex digits, could not be joined.** Both lost
  their last character on the way to the Wi-Fi driver. A name (`wifi_ssid`) can now have at most 32
  bytes, the longest there is; the setting used to take 64. Checked with a simulated radio; not yet
  tried on a device.

- **Networking > Connect says why it failed:** "Wrong password?", "Network not found.", "The
  network needs a password." or "Network has no WPA2 or WPA3." instead of "ESP_FAIL". The log has the reason too. The guide now says which
  networks work (doc/UserGuide.md). Not yet tried on a device.

- **A lock text cut inside an accented letter or emoji took every browser offline.** A reason longer than
  63 bytes (`setLock`, or a plugin's `lock_controls`) could be cut in the middle of a character; browsers
  must close a connection that sends such text, so the page stayed offline, STOP and Unlock included, until
  the lock was released at the device. The cut now falls between characters. Likewise a text the
  device cannot read, such as an accented network name in a `config.json` saved in an old Windows encoding:
  its bad bytes are now sent as `?`. Checked on the host with the real web server; not yet tried on a
  device.

- **The WebSocket `configSet` answered like a success when nothing was saved or taken.** Its reply now has
  `notSaved` (`no_sd` without a card, `save_failed` when the last save could not write it) and
  `ignored`, the names it left out: not a setting, a wrong type, or a text too long, such as a 65-character
  Wi-Fi password. The `configList` message and the `config_changed` event that follow a save
  have `notSaved` too. Both members are absent when all is well, so existing clients see no difference;
  the web page shows them (above). Feature `configResult` (doc/WebSocket.md). Checked on the host
  with the real web server; not yet tried on a device.

- **The Wi-Fi symbol showed full strength at any signal.** It has its four pictures again: a cross without a
  connection, a dot below -80 dBm, one arc, and two from -60 dBm. It also follows a drop or a new connection
  at once (before, up to 10 seconds later). Not yet tried on a device.

- **WebSocket clients missed events, denials included, while the server was busy** (starting a recording, a
  settings save, a slow page load). Only four messages can wait for it, and in automatic mode the knob's
  colour (`knob_light`, up to 5 a second) took the places. Only one `knob_light` waits now, and the
  latest colour always follows. In a test with the server busy half of the time 18 to 19 of 19 denials
  arrived (before, 11 to 13). One can still be lost when several events come at once; the log then says so
  (doc/WebSocket.md). Checked on the host with the real web server; not yet tried on a device.

- **Use SSL without a certificate locked you out.** Without `cert.pem` and `key.pem` on the SD card no web
  server started and nothing said so. `configSet`, and so the web page, now leaves `use_ssl` out
  when the files are missing or are not PEM files (`ignored` in the reply). If HTTPS still cannot
  start, there is no web page, as before, but the device's screen says why and what to do; it
  never uses plain HTTP instead. How to turn SSL off on the card is in doc/Configuration.md. **The port setting now
  counts with SSL too:** it always listened on 443. Port 80, the default, still means 443; if you have
  another port set, use `https://<name>:<port>/`. Checked on the host up to the start of the HTTPS server; not
  yet tried on a device.

- **Small things for apps and lists.** A WebSocket `nonce` comes back as it was sent, also a number above
  2147483647 (a clock in milliseconds) or a text. A plugin without a `display_name` is listed by its
  name instead of `<untitled>`, on the device too. Update files on the SD card are also found with
  `.BIN` in capitals. doc/WebSocket.md now describes the limit of four connections and what gets no
  answer; doc/Serial.md is no longer empty.

- **Wi-Fi came back after Disconnect or Wi-Fi off.** If a reconnect attempt was already starting
  when you chose Disconnect (or turned Wi-Fi off), the device could join the network again and
  show it as connected, without the control page or mDNS. Such a link is now dropped at once.

- **Turning Wi-Fi on with too little free memory halted the device.** Networking > Enable WiFi now
  shows "WiFi off: low memory." (or "start failed.") and leaves Wi-Fi off instead.

- **The control page could show the controls unlocked while they were locked.** When a lock and an
  unlock came at nearly the same moment, the last `lock_changed` sent could be the older one, and
  the reason could be read while it was being changed. The last report now always matches the lock.

- **A removed plugin kept the controls locked.** Removing the plugin that locked the controls
  (`pluginRemove`, the Plugins page's Remove) now unlocks them, as turning it off does; it still
  runs until the restart and may lock them again. A lock from an app, or from another plugin after
  it, stays.

## 2.1.2 (2026-12-07): crash motor stop, Wi-Fi drop fix

<!-- release-notes -->
**Community firmware, not an official Maus-Tec release.** This is the Xboarder56 fork of the
Edge-o-Matic 3000 firmware. Please report problems on this repository, not to Maus-Tec support.

### Installing
- **From 2.1.1:** Update menu, as usual. With mDNS on (the default) the screen then stays on "Update successful.
  Restarting...": that is the Wi-Fi freeze this release fixes, in the old firmware one last time.
  Turn the power off and on, then leave it on for a minute: a new version keeps itself only after
  30 seconds of running, and a power cut before that goes back to 2.1.1 (update again if so).
- **From 2.1.0 or older:** install by hand once (USB, or the SD card with
  `eom3k-firmware-2.1.2.bin`); 2.1.0's update feed address no longer works.
- No setting changes value.

### In short
- **Safety: a crash no longer leaves the motor running.** On a crash the device halts, as the stock
  firmware does; the motor used to keep its last speed until the power was pulled. It now stops
  first. A Bluetooth or wired accessory stops only when its link does.
- **Fixed: the device froze when Wi-Fi dropped** with mDNS on (the default): after a router restart,
  out of range, or on the restart after an update (the screen stayed on "Restarting..."). Inherited
  from 2.0.x and the stock firmware.
- **Fixes:**
  - Motor Min Speed can no longer end up above Motor Max Speed from the device menus (the motor
    slowed to a stop in automatic mode and no denial came).
  - The record symbol keeps blinking on the edging screens.
  - WebSocket readings could stop until the web server restarted when its work queue was full;
    the queue is now kept shorter. A rarer case remains (several stalled clients at once).
  - The version no longer shows as `2.1.1+HEAD`.
- **Replay page:** shows a setting only while it can change the replay.
- **For developers:** the firmware also builds for ESP-IDF 6.1.1 (`eom3k-idf61`, doc/IDF61.md).
  That image is not published; this release is the ESP-IDF 4.4 image.

### Tried on a bench unit
Restarts over the network (the Wi-Fi drop fix), the crash motor stop (on the ESP-IDF 6.1 build),
recordings and the web page. Not yet tried on a device: a real Wi-Fi drop (router restart, out of
range), the crash motor stop on this ESP-IDF 4.4 image, the motor speed menu check and the record
symbol fix.

Full list: [CHANGELOG.md](https://github.com/Xboarder56/eom3k-community-firmware/blob/main/CHANGELOG.md).
<!-- /release-notes -->

### Added
- An ESP-IDF 6.1.1 build, `eom3k-idf61`, next to the ESP-IDF 4.4 one, which stays the release
  image and is unchanged (doc/IDF61.md). It has run on a bench unit (Wi-Fi, web page, recordings,
  restarts, crash handling, a Lovense Domi paired and driven through its plugin), not yet in a
  session, and is not published. Its Wi-Fi starts in ESP-IDF 6.1's world-safe country mode (channels 12 and 13 scanned
  only passively), and it has about 6 KB less free memory than the 4.4 build.
- Bluetooth bonds saved by a build on another ESP-IDF are cleared at start-up (6.1 saves them
  8 bytes larger, and 4.4 overran a stack buffer reading one); pair again after switching. Also in
  the re-released 2.1.0 and 2.1.1. To go back from a 6.1 build to 2.0.x or the stock firmware,
  install 2.1.1 or later first and let it start once (doc/IDF61.md).

### Changed
- Replay page: a setting is shown only while it can change the replay (for example the series
  settings only in series mode, Boost Amount only with Clench Boost on). Motor Max/Min Speed and
  Ramp Time moved to their own group: with the recorded pressure they change only the motor line.
  `update_frequency_hz` and `inflation_target_percent`, which a replay does not use, are no
  longer offered.

### Fixed
- A crash left the motor running: the device halts on a crash (as the stock firmware does), and
  the motor's PWM kept its last speed with the buttons dead until the power was pulled. The crash
  handler now switches the motor off first. A Bluetooth or wired accessory stops only when its
  link does.
- The device halted when Wi-Fi dropped while mDNS was on (the default): a router restart,
  going out of range, or the restart after an update (the screen stayed on "Restarting..."). On
  the ESP-IDF 4.4 build the Wi-Fi disconnect handler stopped mDNS from inside the event loop,
  which then called mDNS's freed handler. mDNS now stays up across a drop and follows the link
  itself. Inherited from 2.0.x.
- The record symbol stopped blinking on the edging screens when nothing else changed there, for
  example after STOP during a recording's post-roll in manual mode; it changed only with a button
  press. Those screens now redraw when the dot blinks.
- Motor Min Speed above Motor Max Speed: in automatic mode (Ramp/Stop) the motor slowed to a stop
  and no denial came. Lowering Motor Max Speed below Motor Min Speed in the device menus now
  lowers Motor Min Speed to it, and raising Motor Min Speed above Motor Max Speed puts it back to
  Motor Max Speed, with a message, as configSet, `config set`, plugins and config.json already did.
  Ramp/Stop also ramps from the lower of the two, as Pattern does, should a minimum above the
  maximum get past that check (a replay's `--set`).
- WebSocket: at most 4 broadcasts wait for the web server again (was 8, since 2.1.0-rc.3). Its
  mailbox holds 6 and also carries session closes; on ESP-IDF 4.4 a broadcast queued into a full
  mailbox was lost without an error, and a lost readings broadcast stopped readings until the web
  server restarted. Readings take at most one place, so 3 are left for events. Still open: when 3
  or more clients stall at once, their closes can fill the mailbox, and readings can stop again.
- Release images named themselves `2.1.1+HEAD` (2.1.0 too): a build checked out on its release
  tag now carries the plain version.

## 2.1.1 (2026-12-07): Live page, menus, plugin safety and fixes

**Re-released 2026-12-07 with one fix:** at start-up the firmware checks the saved Bluetooth bonds
(`nimble_bond` in NVS). If any record has the wrong size for this build, saved by a build on another
ESP-IDF version (the ESP-IDF 6.1 build of 2.1.2 saves them 8 bytes larger, and reading one overran a
stack buffer each time Bluetooth started), all Bluetooth bonds are cleared; pair again where needed.
Nothing else is touched, and nothing changes when every record fits. Nothing else changed.
To go back from an ESP-IDF 6.1 build to 2.0.x or Maus-Tec's firmware, install
this re-released 2.1.1 first and let it start once.

<!-- release-notes -->
**Community firmware, not an official Maus-Tec release.** This is the Xboarder56 fork of the
Edge-o-Matic 3000 firmware. Please report problems on this repository, not to Maus-Tec support.

### Installing
- **From 2.1.0:** the repository and its update feed moved (`Xboarder56/eom3k-community-firmware`),
  and 2.1.0's old feed address does not redirect. Install this version by hand once (USB, or the SD
  card with `eom3k-firmware-2.1.1.bin`); 2.1.1 then updates itself from the new feed.
- **From a 2.1.1 test build:** Update menu, as usual.
- **Behaviour change:** Pattern vibration mode (`vibration_mode` 4) now runs the motor in automatic
  mode. In 2.1.0 it did nothing, so a config with `vibration_mode` 4 makes the motor run after the
  update.

### In short
- **Web page on the device.** Open `http://<device address>/` on a phone or computer:
  - The **Live** page shows arousal against the limit and a chart of the last 30 s, 2 or 5 minutes.
    It has Manual / Automatic, the motor speed and an Orgasm button.
  - **Settings** follows the device's menus, with Basic and Advanced views.
  - **Recordings:** start, stop, marks, download and charts by round.
  - Also plugins, diagnostics, a light/dark/auto theme, and a **STOP** button on every page.
  - Like the WebSocket API it has no password: anyone on your network can use it.
- **Device menus reorganised.**
  - The left button's **Edging Menu** has what you change during a session: Arousal Limit, Motor
    Max Speed, Cooldown Delay, recording, Arousal Chart, Reset Denial Count, Auto CSV Record and
    Knob Marks.
  - **Edging Settings** and **Orgasm Detection** keep the main settings on top, with the rest in
    submenus marked ">".
  - No setting changes value.
- **New, all off by default:**
  - **Early Stop:** stops on a rising squeeze before it crosses the limit.
  - **Calibrate Limit:** suggests an Arousal Limit; nothing changes until you apply it.
  - **Limit Floor:** a plugin can't push the limit below a share of yours.
  - **Inflation check:** the same plug pressure each time.
  - **Series detection mode** (experimental) and **Auto Re-zero.**
- **Recordings:**
  - An optional automatic recording of every automatic session.
  - Marks from a knob click or the API.
  - The firmware version in each file.
  - Download over the network.
- **Plugins:**
  - Install over the network and load without a restart.
  - Much less memory while loading (smart-lock: 37 KB instead of 105 KB).
  - New limits on how deeply a plugin can call itself and how many events plugins can trigger in
    each other. A plugin, or several plugins answering each other, can no longer crash the device
    or lock up the control loop.
- **Safety:**
  - The main screen's stop button always stops the motor, even with a message showing.
  - A stop that ends a session is reported to clients and in the recording.
  - The motor stops, and the device switches to manual, before a Wi-Fi or Bluetooth connect from
    the menus, before Bluetooth is turned off and before an update check.
  - Out-of-range values are held to range (TS-code speed, the knob's limit, the boost amount).
  - A restart over the API is refused while a session runs.
- **Fixes:**
  - Edging timing follows the real clock, so it no longer changes when the device is busy.
  - About 21 KB more free memory (smaller SD-card buffers).
  - Screen messages no longer overwrite each other, and the first press on a dimmed screen only
    wakes it.
  - An accessory disconnecting no longer risks a crash.
  - Saving plugin settings and taking a screenshot no longer pause the control loop.
- **WebSocket API (additive):**
  - A readings rate per client (up to every control sample) and full readings frames.
  - `configSchema`, `logList`/`logGet`, `pluginInstall`, calibration, marks.
  - Denial reasons and error codes.
  - Two changes reach existing clients: `configLoad` (which did nothing) is gone, and `restart` is
    refused during a session.
- **Replay page:** check a recording against the firmware's own control code in your browser, and
  try other settings: <https://xboarder56.github.io/eom3k-community-firmware/replay/>. Your files
  stay in the browser.

### Not yet tried on a device
These were checked on a computer, in simulation or with the native tests only:
- Limit Floor and Calibrate Limit
- Early Stop with a person
- the inflation check on the device's screen
- Pattern mode running the motor
- the wake-only first press and the stronger screen dim
- calibration from the web page
- the motor stop before a menu connect
- the HTTPS server's larger stack

Loading a plugin without a restart was tried with one plugin.

### Known
- The device reports its version as `2.1.1+HEAD` (2.1.0 did the same, `2.1.0+HEAD`). It's a
  build label only: updates compare `2.1.1`. A fix is planned for the next release.

Full details: [CHANGELOG.md](https://github.com/Xboarder56/eom3k-community-firmware/blob/v2.1.1/CHANGELOG.md),
[User guide](https://github.com/Xboarder56/eom3k-community-firmware/blob/v2.1.1/doc/UserGuide.md),
[Web page](https://github.com/Xboarder56/eom3k-community-firmware/blob/v2.1.1/doc/WebUI.md),
[WebSocket API](https://github.com/Xboarder56/eom3k-community-firmware/blob/v2.1.1/doc/WebSocket.md).

**Full Changelog**: https://github.com/Xboarder56/eom3k-community-firmware/compare/v2.1.0...v2.1.1
<!-- /release-notes -->

Repository renamed to `Xboarder56/eom3k-community-firmware`. The update feed moved with it: `remote_update_url`
now defaults to `https://xboarder56.github.io/eom3k-community-firmware` (test channel: `/test`). GitHub Pages does
not redirect the old `https://xboarder56.github.io/edge-o-matic-3000` address, so config file version 6
(`migrate_to_6`) moves a `config.json` that holds it, or its `/test`, to the new address on the first start (also
with one trailing slash); any other value is kept. A device still on 2.1.0 cannot find this version through its
old feed: install it by hand once. Older entries below keep the address as it was then.

**Behaviour change for an existing config:** Pattern mode (`vibration_mode` 4) now runs the motor in
automatic mode. In 2.1.0 it did nothing, so a config.json with `vibration_mode` 4 makes the motor
run after the update (see "Vibration mode Pattern" below).

**Not yet tried on a device** (checked on a computer, in simulation or with the native tests only):
Limit Floor; Calibrate Limit; the HTTPS server's larger stack (`use_ssl`); the stronger screen dim;
the inflation check on the device's screen (its `getState` report was read from a device); Early
Stop with a person (simulation only); Pattern mode running the motor; the first press on a dimmed
screen only waking it; calibration from the web page; the motor stop before a Wi-Fi or Bluetooth
connect from the menus. Loading a plugin without a restart was tried on a device with
one plugin only.

Web page, Orgasm: the check after a press no longer undoes a stop made elsewhere. It used to send
the speed again whenever the device read another one, over and over, so the device's own STOP
button (which does not hold the stop), the knob or another client setting 0 was undone. Now it
sends again at most once per press, never when the motor reads 0, and not after a `user_stop` event
or another mode (`mode_set`); STOP itself is unchanged.

Web page, motor slider: a drag still going when STOP is pressed no longer sends a speed (which
ended the stop's hold); the slider sends again once that drag has ended.

Web page, recording download: the page counts the next offset itself (offset plus the piece's
length) and treats a reply whose `next` differs as a bad piece, read again.

**Device menus reorganised.** No setting, key or value changes; only where the rows are and four
labels. STOP is not changed.

- **Left button, Edging Menu** (what you change during a session): Arousal Limit, Motor Max Speed,
  Cooldown Delay, Start/Stop Recording, Arousal Chart, Reset Denial Count, Auto CSV Record, Knob
  Marks. The first three are the same settings as in Edging Settings. Start/Stop Recording keeps
  the cursor on its row. Denial Display moved to UI Settings.
- **Main Menu > Edging Settings:** Arousal Limit, Motor Max Speed, Calibrate Limit, Cooldown Delay,
  Vibration Mode, Inflation Target, then Motor & Cooldown > (Motor Min Speed, Motor Ramp Time,
  Cooldown Jitter, Arousal Hold-Off), Arousal Tuning > (Early Stop, Clench Boost, Boost Amount,
  Arousal Decay Rate, Limit Floor) and Sensor & Scaling > (Limit Scaling, Set Reference, Sensor
  Sensitivity). Clench Boost, Boost Amount and Arousal Decay Rate came from the orgasm menu: they
  act on arousal.
- **Main Menu > Orgasm Detection** (was "Orgasm Settings"): Detection Armed, Detection Mode,
  Sustained Threshold, Arousal Gate, then Rhythm Rule >, Long Clench Rule >, Extras > (Recovery
  Time, Auto Re-zero, Relax Gate, Relax Gate Level, Episode Tracking) and Series (exp.) >.
- Labels: "Clench Arousal Boost" is "Clench Boost", "Series Context Gate" "Series Gate", "Reverse
  Menu Scroll" "Reverse Scroll", "Connected Accessories" "Accessories" (so none scrolls). The
  example language files use the key "Orgasm Detection".
- A row that opens a submenu ends in ">" (also a plugin with settings in Plugin Settings).
- The web page's Settings follow the same tree: the device's sections in its order (Edging Menu,
  Edging Settings, Orgasm Detection, UI Settings, Networking, Update, System Info), each menu's
  rows in its order, its submenus folded under their names, and the device's labels (Clench
  Boost, Series Gate, Reverse Scroll, Denial Display, Language). Settings the menus do not have
  follow under "Only on this page". The Edging Menu's three settings are the ones in Edging
  Settings, kept in step. Basic shows each section's own rows; Advanced adds the submenus.
- Screensaver and Denial Display have help texts (HELP on the device, "more" on the web page).

WebSocket API additions. Two changes reach existing clients: `configLoad`, which never did anything,
is removed (now `unknown_command`), and `restart` is refused (`session_active`) while automatic or
plugin mode runs or the motor is on. Nothing else is removed or renamed; existing clients otherwise
work unchanged (checked with the new contract test against reply shapes recorded from 2.1.0).

- **Readings rate per client:** `{"streamReadings": {"hz": N}}` (1-50) instead of the fixed ~15 Hz;
  `true` keeps ~15 Hz. Readings are now sent once per new control-loop sample, so a fast client gets
  every sample (~35 Hz measured) and never duplicates. Verified on hardware: 5, 10, 15, 30 Hz
  requests measured 5.0, 10.0, 15.0, 30.2 Hz.
- **`info`** reports `apiLevel`, `features`, `readingsMaxHz` and `maxFrame`.
- **Error codes:** failed commands add a `code` string next to `error`/`errno`.
- **`getWiFiStatus` and `getSDStatus`** (documented before but missing) now exist; `wifiStatus`
  reports the real IP and signal strength and a `connected` flag; `sdStatus` size is in MB as
  documented, plus `sizeBytes`.
- **Frame limit:** inbound frames over 4 KB get a `frame_too_large` error and the connection closes
  (previously any size was allocated).
- **`getState`** reports `recording` (true while an SD-card recording runs; feature
  `recordingState`).
- **`readings` frames carry everything a recording row has, and say which sample they are**
  (`info.features`: `readingsFull`). New fields, about 110 bytes more per frame: `seq` (number
  of the control sample; a gap means samples you were not sent), `sampleMs` (time of the sample;
  `millis` stays the send time), `threshold` (the limit in effect, with a plugin's offset, as in
  the recording), `detectMode` (`R`/`S`, as in the recording), `ctl` (`running`, `cooldown` or
  `resuming`) with `ctlLeftMs` (cooldown time left, random extra included), and `trough` (the low
  point squeezes are measured from). Nothing about the frame rate or the control loop changes.
- **The `orgasm_denial` event says why** (`denialReason`): `"reason": "limit"` when arousal was
  over the limit, `"earlyStop"` when the Early Stop setting stopped the motor on a squeeze still
  rising. Plugins get the event exactly as before.
- **New command `pluginInstall`**: puts a plugin on the SD card over the WebSocket, in pieces
  of 2 KB, so plugins can be installed and updated without taking the card out
  (`tools/plugin_install.py <device-ip> plugin.json`). The file takes the old one's place only
  when it is complete and checked (size up to 48 KB, checksum, well-formed JSON nested at most 24
  deep, the right `"name"`, and a read-back from the card); until then, and after any error, the
  plugin installed before stays. The device then loads the plugin at once (a running plugin of
  the same name is replaced once the new one has loaded), shows a message and sends a
  `plugin_installed` event; if it cannot load it now (short of memory, the plugin in use, the file
  refused) it loads at the next restart, and the reply's `loadError` says why. Refused while automatic or plugin mode is
  running or the motor is on, and during a firmware update. There is no prompt on the device.
- **New commands `logList` and `logGet`**: list the recordings on the SD card and download
  them over the WebSocket, 2 KB at a time with a checksum on every piece, so a recording can be
  fetched without taking the card out (`tools/recording_download.py <device-ip> --latest`).
  Only `.csv` files in the card's top folder can be read. Downloads wait until the card is not
  needed: refused while automatic or plugin mode is running, the motor is on, or a recording
  is being written. The list works at any time.
- **New command `configSchema`**: describes every setting (key, type, default, smallest and
  largest value, choices, unit, help text), so an app can build its settings screen from the
  device instead of from a list of its own. It is generated from the definitions the firmware
  itself uses, so it cannot fall behind when a setting is added. It comes in pages of at most
  3 KB (four with help texts, two without). It never contains the value of a setting; the Wi-Fi
  password is marked `"secret": true`. `tools/ws-stress/ws_contract.py --schema` checks it
  against `configList`.
- **New setting `remote_console_enabled` ("Remote Console" in the Networking menu), off by
  default, and the `serialCmd` command it switches on.** With it on, a program on your network
  can run a few **read-only** console commands over the WebSocket: `help`, `echo`, `pwd`, `ls`,
  `cat`, `system tasklist`, `system time`, `config list`, `config get`. Everything else is
  refused: commands that change something, the I2C commands, `run`, output to a file. The Wi-Fi
  password is sent as `********`; a file with a private key, or one that is not text, is not sent.
  Note that the WebSocket has no password: while it is on, anyone on your network can read the
  text files on the SD card.
  The setting can be changed only at the device, in the menu or in `config.json` on the SD card
  (`"remote_console_enabled": true`). `configSet` refuses it (`"code": "local_only"`) and so does
  a plugin's `set_system_config`; `configSchema` marks it `"localOnly": true`.
  `tools/ws-stress/ws_contract.py --serial` checks the setting, every refusal and the commands.
- `system tasklist` (console) printed a free-stack column that was never filled in; it now
  shows each task's least free stack. `config list` no longer leaks memory when it cannot print.
- **Deeply nested messages are refused** (`"code": "nesting_too_deep"`) instead of parsed.
  More than 8 levels of `{`/`[` in one message never happens in a real command (they use two),
  but by the size of the parser's stack frames about 25 levels would overflow the server task's
  stack and restart the device (not tried on a device). The connection stays open.
- A reply the device has no memory left to build now comes back as `"code": "no_memory"`
  instead of crashing, and the command is not run. Replies are built in one block of memory of
  their own size; a 3 KB reply used to need about 9 KB for a moment. `info` reports the nesting
  limit as `maxDepth`. Messages over 512 bytes are logged to the serial port by size and first
  characters only, and anything that names `wifi_key` in any spelling is logged by size only.
- `tools/ws-stress/ws_contract.py`: API contract and readings-rate test; `--marks` checks the
  `mark` command, `--limits` the frame-size and nesting limits, `--readings` the new readings
  fields (and the denial reason, if a denial happens while it runs), `--plugin-install` what
  `pluginInstall` refuses (it installs nothing), `--logs` the recording list and download
  (read-only).

Edging. **Early Stop: new setting `arousal_early_stop`, off by default** (Edging Settings:
"Early Stop"): stop the motor as soon as the squeeze in progress would take arousal over the
limit, instead of at its peak. Only the decision to stop (and to stay stopped) changes; the
arousal value itself is worked out as before. In simulation a squeeze from rest stopped the motor
0.19 to 0.44 s sooner. It can add a denial for a squeeze that would
only just have stayed under the limit, and the arousal value in a denial event can be below the
limit. See doc/Configuration.md, "Early Stop".

**Limit Floor: new setting `arousal_limit_floor_percent`, off (0) by default** (Edging Settings:
"Limit Floor", 0-100 in steps of 5). A plugin can lower the limit for a session with an offset
(`set_arousal_threshold_offset`); until now it could take it down to 10 whatever your Arousal
Limit. With a floor, the limit in use never goes below that percentage of the Arousal Limit: at
50, a plugin can halve it and no more. It does not limit an offset that raises the limit, and it
does not hold back the knob, the menu or a plugin that changes the Arousal Limit itself. With 0
nothing changes (the control simulation prints the same bytes as before, with and without plugin
offsets). See doc/Configuration.md, "Limit Floor".

**Calibrate Limit** (Edging Settings, under "Arousal Limit"): measures your resting pressure,
noise and squeeze size and suggests an Arousal Limit (squeeze size x the new setting
`calibrate_limit_percent`, default 100; config file and API only). Manual mode only; eight
seconds at rest, three squeezes, and an optional three-second motor check that runs only if you
press RUN and stops at any button, mode change, motor command or control lock. Nothing changes unless you
press APPLY, which sets and saves the Arousal Limit and returns to Edging Settings. `getState`
reports the last result as `calibration` (feature `calibration`). See doc/Configuration.md,
"Calibrating your limit".

Recording. **New setting `record_auto_sessions`, off by default** (Edging menu: "Auto CSV
Record", config file or `configSet`): starts an SD-card recording each time automatic mode starts
and ends it three minutes after the return to manual. Recordings started or stopped by
hand from the menu are left alone.

- **Post-roll.** An automatic recording keeps running for three minutes after you return to
  manual, then ends by itself, so that what follows the stop is recorded (an orgasm can last
  about two minutes). Switching back to automatic in that time continues the same recording.
  "Stop Recording" still ends it at once. It ends without a message (the record icon goes out),
  because a message would appear minutes later and take the next button press.

- **Marks in recordings.** A mark is a note in the recording's `events` column (`mark1` to
  `mark9`; the CSV header is unchanged). **New setting `record_knob_marks`, off by default**
  (Edging menu: "Knob Marks"): while a recording is running, a click of the knob on the main
  screen writes `mark1` instead of opening the main menu, and holding the knob for half a second
  opens the main menu. Without a recording, a click opens the menu as before. The knob LED goes
  white for a moment to confirm a mark. New WebSocket command `{"mark": N}` (1-9; feature `mark`)
  does the same from a client, and every mark is sent to `streamEvents` subscribers as a `mark`
  event.
- A recording started by `record_auto_sessions` no longer shows "Recording started": that
  message stayed until a button was pressed and took the press, and turning the knob did nothing
  until then. The record icon shows that a recording is running. Starting one by hand still shows
  it.

Control loop timing. Arousal decay, the motor ramp, the orgasm detector's baseline and the clench
boost now follow real time instead of the number of control-loop passes, at the speed measured on
2.1.0 with the default settings. Saved settings keep their effect.

- **`update_frequency_hz` other than 50** (config file or `configSet` only, no menu entry): the
  setting now only sets how often the pressure is read. Decay and ramp no longer change with it,
  so a device with another value behaves as it would at 50. Compared with 2.1.0 the motor ramp is
  faster above 50 (at 100, a ramp setting of 60 took about 120 s and now takes about 85 s) and
  slower below 50 (at 34, about 61 s before and about 85 s now).
- Arousal starts at 0 at power-on instead of jumping to the resting pressure, and stops at 65535
  instead of wrapping around.
- **New setting `od_auto_rezero_ms`, off (0) by default** (Orgasm Detection > Extras: "Auto Re-zero", with
  Off, 1 min, 2 min and 5 min; any time from 30 s in the config file or `configSet`): un-sticks
  the orgasm detector. The detector measures clenches against the resting pressure; once the
  resting pressure has moved up (re-inflating, a change of position) it can stay in its "detected"
  state for the rest of the session and report nothing more. With a value of 30000 or more
  (120000 is a good value) it re-zeroes on the current pressure after that many ms off the old
  resting level, once the pressure has been steady for 10 seconds. It does not affect the motor or
  edging. **Known side effect when on:** if an orgasm lasts longer than the set time and its
  contractions pause for about 10 seconds or more (or `od_recovery_ms` plus 1 second, if that is
  longer) and then resume, the detector takes them for a new event. It reports extra
  `EVT_EDGE_START` events, at least one and one for each contraction that relaxes fully before the
  next, and a second `EVT_ORGASM_START` if it recognises a regular series again. A larger value
  makes that less likely. Leave it off if a plugin counts those events.
  `od_auto_rezero_before_orgasm` also applies it before an orgasm has been reported.

Settings renamed during the test builds keep their values. A config file from an earlier
2.1.1-dev build that still uses an old name is read as the new one: `arousal_peak_gate` is
now `arousal_peak_min_amplitude`, `arousal_trough_relax_s` is `arousal_drift_follow_s`,
`arousal_count_rising` is `arousal_early_stop`, `od_rebaseline_ms` is `od_auto_rezero_ms` and
`od_rebaseline_all_states` is `od_auto_rezero_before_orgasm`. The value gets the same range
checks as under the new name; if a file has both names, the new one is used. The old name
leaves the file at the next save. Before, an old name was ignored and the setting went back to
its default.

Documentation: [`doc/Configuration.md`](doc/Configuration.md) explains every setting, how
edging and the orgasm detector relate, what the timing settings mean in practice and the stuck
detector. [`examples/config.json`](examples/config.json) now lists every setting at its default. The
help text for `update_frequency_hz` and `od_clench_arousal_boost_amount` is corrected.

Bluetooth accessories. A Bluetooth accessory disconnecting (switched off, battery empty, out of
range) no longer risks a crash. Its driver used to be torn down by the Bluetooth stack while the
plugin was still sending to it; the teardown and the plugin's `disconnect` handler now run on the
plugin task, after everything else has finished with the accessory. Disconnecting from the
Connected Accessories menu is safe even if the accessory has already gone. Turning Bluetooth off
in the Networking menu, or choosing Check for Updates, now disconnects connected accessories
first ("Disconnecting accessories..."); losing the connection is what stops an accessory that
runs patterns on its own. If one won't disconnect, it says so ("Couldn't disconnect accessories.
Try again.") and leaves Bluetooth on. It waits only until the accessories are gone, and gives
up after as long as a connection can take to drop (about 3.5 seconds, at most 10). If there
are accessories to wait for, the motor is stopped and the device switches to manual mode first,
because edging control pauses while it waits. Check for Updates still stops the motor and
switches to manual once the update screen opens.
In 2.1.0, turning Bluetooth off stopped it under the running plugins, which could crash, and the
Update menu asked you to disconnect them yourself.
Two rare cases after a pairing that got no answer from the Bluetooth stack are closed as well.
A connection that came up late, after the device had stopped waiting for it, could stay counted
as connected, so that Bluetooth would not turn off and Check for Updates refused until a restart;
connections are now tracked one by one and each ends exactly once. And small amounts of memory
were never returned: 64 bytes for such an attempt, and about 300 bytes when a connection closed
while a transfer to the accessory was still unanswered.
Connecting to a device that has the name of a supported accessory but offers no services crashed
the firmware (as did running out of memory while its services were being listed); it now ends with
"Unable to find suitable driver." And a connection attempt could wait for ever if the stack could not start
reading a service's characteristics; it now fails.

Messages on screen. A message can come from the menus, a plugin, the web API or the serial
console at the same moment. One could replace another before it was read, or be drawn half
written. Now each waits its turn: a message stays until you dismiss it, and one that arrives
meanwhile from somewhere else is shown next. The message of an operation in progress
("Connecting...") still appears at once; a message it covers comes back afterwards. A message
with a word longer than 40 characters (a long name in a plugin error, for example) wrote past
the end of its line buffer; long words are now split over lines. A message sent with the TS-code
display command is shown as it is; a `%` in it used to be read as a format instruction.

Stop button. The stop button on the main screen now always stops the motor, even while a message
is showing. Before, the first press only closed the message and the motor kept running. Other
buttons still only close the message.

Connecting from the menus. Connecting to Wi-Fi (Networking menu) or to a Bluetooth accessory (its
scan list) blocks the screen, the buttons and the control loop until it succeeds or fails, which
can take tens of seconds. The device now stops the motor and switches to manual mode first; before,
the motor kept running at its speed meanwhile, with no button and no edging control to stop it.

STOP reported. When a STOP ends a running session (automatic or plugin control, or the motor
on), the device now says so: a `user_stop` event to WebSocket clients, with `source` `"button"`
(the STOP button on the main screen) or `"remote"` (the `stop` command, or `setMotor` 0 in
automatic or plugin control), and `user_stop` in the recording's `events` column. It is sent after
the stop has acted; the stop itself, the page's STOP message and its resends are unchanged. A stop
that found nothing running, and resends, report nothing. The charts on the web page mark it
"STOP" (amber, with a line through the lanes; legend "STOP"), apart from the Denial flags.

TS-code speed (fix). A vibrate command's speed is now held to range before it becomes a motor speed:
a percentage above 100 % (`V2`, for example) runs the motor at 255 and one below 0 % or not a
number stops it. Before, a value out of range was converted as it was, which C leaves undefined: it
could give any speed. A percentage is now rounded (50 % gives 128, was 127).

Plugin runtime (mt-actions), limits against plugins that never stop. A plugin function that
calls itself (directly or through others) now stops after 10 nested levels with one
`cycle-detected` error; it used to nest until the stack overflowed and the device restarted. A
handler that raises its own event again (a `mode_set` handler calling `request_motor_control`)
now runs at most 16 more times per dispatch, one after another, instead of nesting until the
stack overflowed. Events the firmware sends to every plugin (`mode_set`, `speed_change`, ...),
when raised by a plugin's handler, now reach the plugins after that handler has returned instead
of inside it, and still before the next plugin's handler for the same event runs (so it sees the
new mode). Two plugins answering each other's `mode_set` with `request_motor_control` used to
run 612 handlers, three about 31,000 (overflowing the main task's stack), four about 2 million
(hours of logging, buttons unread); now 66, 147 and 260, then the rest is dropped with one
warning naming the plugin. The motor change itself is made at once as before. A full event queue logs one line per
drain instead of one per event. The plugin task (Bluetooth driver plugins) has 6 KB of stack
instead of 4 KB, for the error at the nesting limit: 2 KB less free memory. No known plugin nests
more than 7 levels or answers its own `mode_set` in a loop.

Plugin runtime (mt-actions). An event raised from inside a running handler runs when that
handler has finished. A text argument made while the handler ran (by `concat`, `to_string` or a
host function) was gone by then; it now travels with the event. The firmware's own events carry
numbers only, so no shipped plugin was affected. A plugin for which memory runs out while it
loads is now not loaded ("Failed to load plugin" in the log); before, it was loaded with parts
missing and could misbehave or crash when its events ran.

Memory. Each loaded plugin takes 316 bytes less: the queue for events a plugin raises from inside
its own handler is now made when the first such event comes, not with the plugin. A plugin's
settings list takes about a tenth of the memory it did (28 bytes and the texts per setting instead
of 350 to 450 bytes): 2.9 KB less for smart-lock, 2.2 KB for the Lovense Max driver, 2.0 KB for the
Coyote driver, 1.4 KB for sensitivity-per-denial. Settings behave as before. With both changes
smart-lock takes 23.8 KB once loaded, where it took 27.0 KB (figures from a model of the device's
memory, not measured on a device). A third change is built in (the flag `-DMTA_LOAD_ARENA=1` in
platformio.ini): the several hundred small parts of a loaded plugin (actions, arguments, conditions,
names) are taken from a few larger blocks instead of one block each. It saves another 2.6 KB for
smart-lock, 1.6 KB for the Coyote driver and 0.9 KB for sensitivity-per-denial (model figures; on a
device about 4 KB more free heap with smart-lock and sensitivity-per-denial loaded). A plugin's file is
now closed before the plugin is parsed, not after it is loaded, which leaves about 130 bytes more
free at the point where loading needs the most; and a file whose size cannot be read is skipped
with an error in the log. Passing an event to the plugins no longer takes and frees a block of
memory each time (it did on every pass of the main loop, for `tick`).

Serial log of WebSocket commands. **New setting `log_ws_commands`, off by default** (web page:
Settings > System Info, "Log WebSocket Commands"): the device wrote every WebSocket
command, its reply and each frame's type to the USB serial log, and at 115200 baud each byte takes
about 0.1 ms during which the server answers nothing else (about 25 ms of every `logGet`). Now it
does only with the setting on. Warnings and errors are logged as before. Applies at once.

SD card memory. The SD card's file system now works in 512-byte sectors (`CONFIG_WL_SECTOR_SIZE`
512, was 4096), the card's own sector size, so its buffers, held for as long as the card is
mounted, are an eighth of the size: about 21 KB more free memory at all times (measured on a
device: 69.2 KB free when idle instead of 47.6 KB, the lowest since start 53.3 KB instead of
32.0 KB). Downloading a 2 MB recording took the same time, and every WebSocket test passed.

Example plugin. [`examples/plugins/adaptive-limit`](examples/plugins/adaptive-limit) is an example of
a plugin that lowers the limit a little while edges come quickly and gives it back when they stop,
within bounds, for the session only. It is not installed and not part of a release, is off until
enabled, and is meant to be used with a Limit Floor. It has been run on the plugin runtime on a
computer, not on a device.

HTTPS server (`use_ssl`, off by default). The server's task was started with the plain server's
4 KB stack instead of the 10 KB the TLS server asks for, because our settings were copied over
the TLS defaults. It now keeps the larger stack. With `use_ssl` off nothing changes.

Serial console (test builds only). The `tasklist` command showed 0 as every task's least free stack
("High W") and as the total; it now shows the real figures.

Setting limits. Turning the main-screen knob (or a plugin's "adjust arousal limit" action) now
stops raising the Arousal Limit at 2048, the menu's maximum; it never lowers a higher value set in
the config file or over the API. `od_clench_arousal_boost_amount` is limited to 0-50 like the menu
(a config file could hold any value, and a large one made one clench an instant denial).

Pressure smoothing. A change to `pressure_smoothing` made over `configSet`, from a plugin or the
console (there is no menu entry) now takes effect on the next control tick instead of after a
restart. An edit to `config.json` is read at start-up, as before. The new averaging window starts
filled with the current average, so the average carries on without a jump. If the device is too
short of memory for the new window it keeps the old one and logs a warning. With the value
unchanged it behaves as before.

Plugin loading. A plugin file is now read from the card a part at a time (one function or event
at a time) instead of whole, so the file and its parsed form are never in memory at once. The
plugin that results is the same, and takes the same memory once loaded; the memory needed while
loading drops from about 3.7 times the file's size to the plugin itself plus its largest part
(smart-lock, a 28.7 KB file: 105 KB before, 37 KB now; measured on a computer with the device's
heap model, not yet on a device). A file that is not taken this way (not one JSON object,
malformed, nested deeper than 24 levels, larger than 48 KB) is read whole as before, so what
loaded before still loads and the error messages are the same.

Plugins load without a restart. A plugin installed over the WebSocket (`pluginInstall`) is loaded
straight after it is put on the card, by the main task between two screen updates: added, or in
place of the running plugin of that name once the new one has loaded completely (a file the loader
refuses, a card pulled or memory running out mid-load leaves the old plugin running). The old one
is freed only after no other task is using it (the web server, the Bluetooth scan and the plugin
task each mark when they walk the plugin list); its settings menus close. It is not unloaded, and
the reply says `in_use`, if it is a driver with an accessory connected or holds the controls lock.
A load is only tried with enough free heap (`low_memory` otherwise): 12 KB kept free, plus the
load's peak counted as the file's size, three times its largest part (a function, an event or a
top-level member, found by one read of the file without parsing it: util/plugin_parts.c) and
2 KB. Against the peaks of the eleven plugins of eom-plugins (host heap model, 1.3 to 2.4 times
the file) that counts at least 1.14 times each. At 45 KB free (Wi-Fi, a client, a recording)
plugins up to about 15-18 KB load at once, 10 KB for one with a very large part; larger ones
still load at the restart. A file the scan cannot walk is counted as read whole (four times its
size); a live load never falls back to reading a file whole that it counted in parts. Whatever happens the
file stays installed and loads at the next restart. The start-up crash guard also watches these
loads. Copying a plugin to the card by hand still needs a restart; `pluginRemove` still takes
effect at the restart. Tested on a computer (the swap under ASan with every read and every
allocation failing in turn, and the hand-off between the tasks), and on a device with one plugin.

Waking the screen. A press of any button while the screen was dimmed, off or showing the
screensaver woke it and then also did what the press does on a lit screen: with Knob Marks on and
a recording running, the click that woke the screen also wrote a mark; other presses opened a menu
or closed a message. Now the first press only wakes the screen (the whole press: its going down
wakes the screen, and its click or hold is used up as well), and it no longer ends a stop sent by
a client. The next press counts as usual however soon it comes. The motor stop (middle button on
the main screen) still stops the motor with the screen dark. Turning the knob is unchanged.

Screen dim. Screen Dim Delay only set the panel's contrast to 0, which on this OLED makes the
screen barely darker; it now also shortens the pre-charge time and lowers the VCOMH level (SSD1306
commands 0xD9 and 0xDB), so the dim is plain to see, and a press puts back u8g2's values for all
three (contrast 0xCF). The screen used to wake at full contrast, 0xFF, and so got brighter after its
first dim; it is now as bright as at power-on throughout. Fixed: after 49.7 days on, the dim and the timeout were counted from a 64-bit time
against a 32-bit clock, so the screen dimmed (or went off) again at once after every press.
Checked on a computer (the commands that reach the panel).

Faster recording downloads on the control page. The page asked for one 2 KB piece at a time and
waited for each before asking for the next, with the readings stream running alongside, so every
piece cost the device's time plus a full network round trip. It now keeps three pieces asked for
ahead (still taken strictly in order, each checked against its CRC-32; anything wrong forgets the
ones on their way and goes on from the same place) and pauses the readings stream while a download
runs, as `tools/recording_download.py` never had one. Against the development mock with 20 ms of
network delay and 15 ms of device time per piece, a 2.1 MB recording took 39 s before and 17 s now
(15.5 s of that is the mock's assumed device time, which no page change can beat). Before the
change the page was exactly as fast as the tool on the mock, so the slowness seen on the device is not
reproduced off it; pausing the readings aims at the one difference on the device, unverified. Not yet measured on a device. The Plugins page says
whether an installed plugin runs now or waits for the restart, and why, and does not give up the
connection while the device loads the plugin.

Inflation check (`inflation_target_percent`, off by default; Edging Settings > Inflation Target).
With a target of 50 to 95 % set, the main screen shows the resting pressure as a percentage of the
sensor's range next to the status icons, with a check within 2 points of the target, an arrow up
to inflate a little or down to let some air out. It is read only with the motor off (and 1 s after
it stopped), smoothed over 2 s, and hidden while the motor runs. `getState` reports `inflation`
`{percent, target, status}` (feature `inflation`), and the web page shows it on the Live page.
Display only: nothing about edging changes. Checked on a computer (the logic in native tests, the
screen in the host renderer).

Web page charts. One chart in lanes for the Live page and for a recording: arousal against the
limit (a red step line with its value, a stop dot, a faint red above it), the motor in percent, and
pressure above rest in its own lane (can be hidden), with cooldowns as grey bands and numbered
stops, marks, a calibration, limit changes and the orgasm along the top. Tap or hover to read every
lane at one moment. A recording's chart zooms (buttons, drag, pinch, ctrl+wheel) and lists its
rounds ("Round 2 · 0:45, peak 177, stopped at 170"; a tap zooms to it); its summary gives the
denials, the average and the longest round, the orgasm and the firmware that recorded it (from
`recording_start=`). `orgasm|series` counts as one orgasm. The Live page's first card shows a ring
for arousal against the limit (glowing from 85 %), the motor, the round, the denials and the time since
the last denial, with the session's figures, once each; the chart offers the last 30 s, 2 or 5
minutes. The readings-rate menu is gone: 10 a second, 30 for the 30 s window (back to 10 for 2
minutes only when the connection keeps dropping readings, then 30 again).

Web page layout for every screen. On phones the dock is slimmer (STOP 52 px, tabs 52 px with
11 px labels) and keeps clear of the home bar; no page content is left under it. From 900 px wide,
or on a phone held sideways, the tabs go into a rail on the left. STOP stays docked at the bottom,
centred over the page and at most 720 px wide (about twice a phone's); only on a phone held sideways
does it go into the top bar, to keep the height for the page. The top
bar is one 48 px row: the connection is a dot with one word, shown only while not connected, and the name becomes "EOM" rather than
being cut off when the Demo badge, the recording pill, the lock and the knob light are all shown.
Every button, tab, switch and "more" is at least 44 px. The Live page counts denials once: the
session's count while a session runs (the device's count since start-up differed when the page
joined a session part-way).

Knob light on the web page. The header shows a dot in the colour of the device's knob light:
the arousal colour in automatic mode, the mode colours, a plugin's `set_led_color`. Every change of
the light now goes through one firmware function (`knob_light_set`), which keeps the colour;
`getState` gains `knobLight` (`"#rrggbb"`, `"#000000"` when off) and clients subscribed to events
get a `knob_light` event when it changes, at most 5 a second, the latest colour always following
(feature `knobLight`). A native test fails if anything in src/ sets the light around it. Colours
set inside the closed HAL itself, if any, are not seen.

Calibrate from the web page. The Control page's Limit Scaling card now runs the pressure
calibration through the `calibrate` command: the preconditions (Limit Scaling on, manual mode,
motor off, buttons unlocked), the rest step with its countdown, then the device's own prompt
("Clench now", "Relax", "Too fast") and a live bar of the clench against the rise that counts, the
result with the device screen's values and the reason a result is not used, and **Use this
adjustment** and **Make this my reference** (the device's APPLY and Set Reference), each with a
confirm. The card says in plain terms what Limit Scaling does, always with the direction: "Your
limit of 200 works as 196 today: your last calibration clench (294) was 2 % weaker than your
reference (300)"; a result reads "Today's clench: 294 (reference 300)", "Adjustment: x0.98 (2 %
lower)", "Your limit: 200 → works as 196", the other values under Details. Stop works at any time; the device shows the same run and its
buttons stop it too. The `calibrate` status gains `rise`, `riseNeeded` and `prompt` while the
clenches are measured. The Settings page's hint points there (or to Calibrate Limit on the device).

Web page: Live and Control are one page (five tabs: Live, Settings, Recordings, Plugins, Device;
an old `#control` link opens Live). Under the ring and its figures are Manual / Automatic, whose
pressed half says what the mode is doing (running, cooldown and the seconds left, stopped and
held, or which plugin has the motor), the new **Orgasm** button, and in manual mode the motor speed
(slider with − and +). Quick settings and Limit Scaling are folded sections of Live. **Orgasm**
switches to manual and runs the motor at Motor Max Speed (255 if that is 0) with **one click**: one
`setMotor`, no `setMode`; a double click or a key held down sends once (doc/WebUI.md, "Orgasm").
**Denials** (the figure was called Stops, now named as on the device's screen and in the API) is
always the device's count, with the reset behind a tap, and **Last denial** the time since the last;
the round is that count plus one, and the session's own count is in "Last session". The charts
name them the same way: flags "Denial 1" ("D1" when narrow, "D4-5" merged) and a "Denial" dot in
the legend, where they said Stop. The highest
arousal of a session is a tick on the ring. **Locked buttons:** while the device's buttons are
locked, the page's controls that change the device are off, except STOP; each group says
"Locked · unlock on the Device page" once. No banner: the lock pill in the top bar opens the Device
page, whose new "Device buttons" card has Lock (with a confirm) and Unlock (`setLock`). Recordings
and Device stay usable. Page-side only: the firmware still accepts `setMotor` and `setMode` while
locked. STOP's label no longer stays on "STOPPED" (or "STOPPED, HOLD ENDED") when a speed or mode
is set from the page just after a STOP; what STOP sends is unchanged.
A theme button in the top bar: Auto (follows the phone or computer, the default), Light or Dark,
one tap to the next. Kept in this browser (not on the device) and applied before the page first
shows, so it never flashes the other theme.
Settings, Advanced: the row of group buttons at the top is gone; each group's header opens and
closes it (tap or keyboard), as before.
The motor slider's round thumb now sits on its line in Safari (WebKit): the slider had no
`appearance: none`, so WebKit drew its own thumb above the line and Chromium its own control.
The on/off switches' knob is now centred: 4 px from the track's edge on every side, off and on
(it was 3 px from the top and 5 px from the bottom, and 5 px from the end when on). One rule serves
every switch on the page.

`getState` gains `plugins` (the names of the plugins loaded, in load order, at most 16, each cut
to 32 bytes) and `pluginControlBy` (the plugin that took the motor with `request_motor_control`,
or `null`), feature `statePlugins`. The page names the plugin on the mode switch and counts the
plugins on the Plugins tab. The name is copied when the plugin takes the motor and forgotten at
the next change of mode; nothing runs on the control loop. `tools/ws-stress/ws_contract.py --check`
compares them with `pluginList`.

Orgasm detection, experimental. **New Detection Mode "Series (exp.)" (`od_mode` 3), off unless
selected**: reports an orgasm only for a series of short contractions with relaxation between
them, and never for a held clench, a long hold or single firm clenches; contractions on top of a
held clench still count. It needs no resting baseline. It changes the orgasm report (recordings,
WebSocket `orgasm_start`, plugins) and does not stop or start the motor itself. With Clench
Arousal Boost off (the default) it never affects the motor. With the boost on, it can change how
long the boost runs (a long clench or rhythm is not ended by the fallback or the rhythm
confirmation, and a series report ends it), so arousal, and when the motor stops, can differ from
Auto. Its values come from the
existing rhythm settings and published measurements, not from anyone's recordings; three new
settings apply to it only: `od_series_min_rise` (0: `od_peak_min_amplitude`),
`od_series_max_width_ms` (1000) and `od_series_context_gate` (off). A quick run of deliberate
squeezes about 1 s apart is still reported. With any other mode nothing changes (replays of real
recordings are identical row for row). An older firmware turns mode 3 into 2 (sustained only).
A series report keeps `R` in `detect_mode_used` and `detectMode`; it is marked `orgasm|series` in
the recording's `events` column, and the WebSocket `orgasm_start` event now has a `source`
(`rhythm`, `sustained` or `series`). `getState` `detection` adds `mode` and `source`.
See doc/Configuration.md, "Series mode". `tools/replay` accepts `--od-mode series`.

Recordings name the firmware that wrote them: the first row's `events` column has
`recording_start=<version>` after its other names (for instance
`mode_auto|recording_start=2.1.1-dev.17`). No column or line is added; the header is unchanged.
See doc/Configuration.md, "Recording".

Vibration mode Pattern. **Pattern (`vibration_mode` 4) now runs the motor**: a smooth wave from
Motor Min Speed to Motor Max Speed and back, one wave every 10 s, starting at the minimum; it stops
at the limit like Ramp/Stop and starts again at the minimum after the cooldown. Before, selecting it
(possible over the WebSocket or in config.json) left the motor off in automatic mode. It is now
also in the Vibration Mode menu (Edging Settings).

Settings that do nothing. `store_command_history` and `console_basic_mode` only affect the serial
console, which this firmware never starts. They are left out of `configSchema` and so of the web
settings page; config.json, `configList` and `configSet` keep them.

SD-card writes off the control loop. **A plugin's settings saved from its menu and the MENU+BACK
screenshot are now written by a task of their own (SDWRITE)**, like the settings file, so a slow
or failing card no longer pauses the control loop during those writes. Up to 4 files wait; a full
queue says "Save failed" or "Screenshot failed." at once, a write that fails later says so when it
ends. A plugin's settings file is now written as `.tmp` and then put in place, so a power cut while
saving no longer leaves it empty. Screenshots are 1-bit BMP files of about 1 KB, stored the right
way up (the 24-bit ones before needed about 48 KB of memory and, going by the code, were stored
upside down; not checked against a device). What still reads the card on the control loop is
listed in doc/Configuration.md, "Writing to the SD card".

Replay tool (a computer program, not part of the firmware image): `tools/replay` runs the
firmware's own control code over an SD-card recording and its `config.json`. `check` says whether
the replay reproduces the recording row by row; `run`, `sweep` and `report` show where the device
would have stopped and what the orgasm detector would have reported with other settings. Python 3
and a C compiler; macOS and Linux. See doc/Replay.md, which also says what a replay cannot tell
you.

Replay web page: `tools/replay/web/build.py` builds the same replay as one HTML file. Open a
recording and its `config.json` from your disk, change a setting with a slider, and the charts
and the list of stops follow. The control code is the same C files compiled to WebAssembly, and
gives byte for byte the rows of the command line tool. The files you open never leave the
browser: the page has no server and forbids itself every network connection. It can be opened
from a disk or served by any web server. See doc/Replay.md, "In a browser".

The replay and its page read damaged and older recordings. Lines a power cut or a full card left
broken (cut short, garbled, repeated, padded with NUL or 0xFF bytes) are skipped and counted;
small faults (Windows line ends, a byte order mark, trailing commas, columns in another order) are
repaired. A restart or a gap of more than 5 s inside one file starts a new part, replayed afresh
and shaded on the charts. Recordings without the events column, from stock 2.1 firmware, and
readings-only files are read too. Files over 32 MB, binary files and files missing a needed
column are refused with the reason. `check` and the new `--strict` still refuse any damage.

The page has a "Load example" button: a made-up 9-minute automatic session (not from a person),
built with the firmware's own recording code, for trying the page without a recording.

The page now says which firmware it was built from, and is published with the firmware: test
builds put it at `/replay/test/`, releases at `/replay/`, from the same commit. A recording that
names a different firmware (`recording_start=`) gets a note that results may differ. Every change
to the firmware runs the replay and page tests.

The replay page is laid out again for a first visit: three steps (open a recording, check it, try
other settings), larger file pickers that name the chosen files, the check's verdict in plain
words, the stops and orgasm reports of the replay next to the recording's above the chart (also on
a phone, where the chart stays in view), and the settings under their menu names with a line of
help each. The numbers are unchanged.

Menu renderer (a computer program, not part of the firmware image): `tools/ui-render/build.sh`
draws every on-device menu and screen as images with the firmware's own UI code, for reviewing a
menu change before flashing. It finds the menus itself. `--check` (about 2 s) runs on every build
and fails on a blank screen, a menu that no longer opens or a UI file that stops compiling. See
tools/ui-render/README.md.

Unused code removed. The WebAssembly runtime (WAMR, `components/wamr`), the app runtime built
on it, the Applications menu it fed (only in the `eom3k-wasm` build, now gone) and the tlibmp
submodule were never part of a release image. The native tests now take cJSON 1.7.16 from
`test/vendor/cjson` instead of the WAMR submodule, so CI fetches no submodule for them.

## 2.1.0 (2026-12-02): first stable release of this fork

**Re-released 2026-12-07 with one fix:** at start-up the firmware checks the saved Bluetooth bonds
(`nimble_bond` in NVS). If any record has the wrong size for this build, saved by a build on another
ESP-IDF version (the ESP-IDF 6.1 build of 2.1.2 saves them 8 bytes larger, and reading one overran a
stack buffer each time Bluetooth started), all Bluetooth bonds are cleared; pair again where needed.
Nothing else is touched, and nothing changes when every record fits. Nothing else changed.
To go back from an ESP-IDF 6.1 build to 2.0.x or Maus-Tec's firmware, install
2.1.1 or this re-released 2.1.0 first and let it start once.

**Community firmware, not an official Maus-Tec release.** This is the Xboarder56 fork of the
Edge-o-Matic 3000 firmware, based on Maus-Tec's 2.1.0-rc.1. Please report problems on this
repository, not to Maus-Tec support. It uses the same version numbers as Maus-Tec's firmware, so
going back to official firmware is a manual reflash.

This release includes everything from 2.1.0-rc.2 to rc.6 (sections below) and the changes in this
section. In short, since 2.1.0-rc.1:

- **Stability:** the HTTP/WebSocket server no longer locks up (rc.2), boot no longer freezes
  (rc.5), bad settings can no longer crash the device, and a failed Bluetooth connection no longer
  freezes it.
- **Updates:** a bad update rolls back on its own, SD installs handle errors and allow a retry,
  the motor and accessories stay stopped during an update (rc.6), and online updates work with
  Bluetooth on. A separate test update channel carries numbered test builds.
- **Memory:** much more free memory (lowest during boot 5.7 KB to 47.7 KB with three plugins).
- **Bluetooth:** two accessories can stay connected; pairing a second one no longer drops the first.
- **Plugins:** HTTP(S), Bluetooth GATT and byte/crypto helpers (rc.4); a session-only threshold
  offset, starting automatic mode and the denial count (this release).
- **WebSocket API:** state snapshot, denial reset, button lock, plugin triggers, connected devices
  and more events (rc.3, rc.5).
- **Recordings:** correct CSV columns, saves every 15 seconds, and a column marking edges, denials,
  orgasms and mode changes; average pressure works again.

**Verified on hardware (EOM3K):** online updates (rc.5 to rc.6, and test builds with Bluetooth on
and three plugins), confirmation of a new image after 30 seconds, the memory figures above,
invalid settings sent over WebSocket being ignored without a crash, average pressure, and plugin
loading. **Not yet verified on hardware:** two Bluetooth accessories at once, rollback after a reset
in the first 30 seconds, an SD install failure and retry, the motor stop in the Update menu, and
the recording event markers.

**Known issues:**
- A Bluetooth accessory disconnecting can, rarely, crash the device (its driver is freed while
  still in use).
- While controls are locked (including a lock set over WebSocket), the buttons, stop included, are
  ignored; hold BACK+OK for 5 seconds to unlock.
- The firmware download does not check the server's host name.
- Wi-Fi stops reconnecting after 5 failed attempts until the device restarts.
- The control loop runs at about 33 Hz while decay, ramp and baseline constants assume 50 Hz.

Changes since 2.1.0-rc.6:


### Memory

- **Much more free memory, measured on the device with three plugins (Lovense, smart-lock,
  sensitivity-per-denial).** The ESP-IDF heap debugging options are now off: light heap
  poisoning, which added guard bytes to every allocation, and heap tracing, which nothing used.
  The lowest free memory during boot went from 5.7 KB to 47.7 KB (plugin loading no longer
  nearly runs out), plugins keep about a quarter less (smart-lock 38.5 KB to 28.7 KB), and free
  memory with Wi-Fi on rose from about 73 KB to about 89 KB (about 54 KB with Bluetooth on, up
  from about 40 KB). The trade-off: heap buffer overruns are no longer caught at the next free
  of that memory.
- **Online updates work with Bluetooth on.** Check for Updates now pauses Bluetooth for the update
  (it already requires that no Bluetooth accessory is connected) and starts it again if you leave
  the menu without updating, so you no longer need to turn Bluetooth off first. Measured before
  this change with three plugins and Bluetooth on: the update check succeeded, but the download's
  HTTPS connection ran out of memory. Verified on the device: with Bluetooth on, Check for Updates
  downloaded and installed dev.7, the device restarted with Bluetooth back on, and the update was
  confirmed after 30 seconds.
- The `eom3k-debug` build turns heap debugging back on through a small overlay, `sdkconfig.debug`
  (light heap poisoning and heap tracing). Use it when chasing a heap corruption or leak: a buffer
  overrun then stops the device with `CORRUPT HEAP: Bad tail at 0x...` when that memory is freed.
  Release and test builds are unchanged.
- Bluetooth start and stop are now safe to repeat. Switching Bluetooth on in the Networking menu
  when there is not enough memory now says so instead of risking a halt, and switching it off
  when it never started (for example skipped at boot for low memory) no longer crashes.

### Plugin API

- **`start_automatic_control()`** (`motor:write`): switches the device to automatic edging, for
  example to start the next round after a plugin held motor control. Returns 1 on success, 0 if
  refused (during a firmware update).
- **`set_arousal_threshold_offset(offset)`** (`arousal:write`): adjusts the arousal threshold for
  the current session only, such as lowering it after each denial. Edging decisions, orgasm
  detection, the arousal bar marker and recordings use the saved threshold plus the offset
  (minimum 10). The offset is never saved to the SD card and resets when the device returns to
  manual mode. `get_arousal_threshold()` still returns the saved setting.
- **`get_denial_count()`** (`arousal:read`): the denial counter shown on the edging screen.

### Test builds

- New **test update channel** for trying changes on a device without making a release. Point
  `remote_update_url` at `https://xboarder56.github.io/edge-o-matic-3000/test` to get every test
  build. Builds run on each push to a `feature/**` branch or on demand, and are numbered so each one
  is offered as an update: `2.1.0-rc.6.dev.44` after rc.6, `2.1.1-dev.44` after 2.1.0. The
  stable channel (the default address) still changes only on releases, and releases also move
  test-channel devices to the release. See README, "Update channels and test builds".
- Feed publishing now replaces only its own channel and stops if it cannot read the current site,
  so publishing one channel never removes the other. Concurrent publishes (a release and a test
  build) cannot overwrite each other, and a release can no longer be dropped by a queued test build.
- Test builds now carry their test version in the image's app descriptor too, so the boot log and
  the SD-card update list show `2.1.0-rc.6.dev.N` instead of the `git describe` name. A version
  longer than the descriptor's 31 characters fails the build instead of being cut short.
- Local incremental builds keep the app descriptor version current: when the version changes
  (`EOM_VERSION` set or cleared, a new commit), the build now reconfigures CMake automatically
  (`bin/pio/app_version_stamp.py`). Before, the descriptor could keep an earlier version until a
  clean build. Builds where the version is unchanged are not slowed down.
- A channel only moves forward: a version that is not newer than the one already offered is not
  published (for example a re-run of an old build, or a tag that finishes after a newer one), so
  devices are never offered an older build.

### Changes

- The serial log no longer shows the Wi-Fi password. WebSocket messages that carry settings
  (`configList` replies, `configSet` commands with `wifi_key`) are logged by size only.
- The Update menu item is called **Check for Updates** again (rc.6 named it "Stop & check
  updates"). Selecting it still stops the motor and wired accessories and saves an active
  recording before checking, as in rc.6.

### Bugs Fixed

- **Settings can no longer crash the device.** A setting with the wrong type in `config.json`, in
  the WebSocket `configSet` command, from the console or from a plugin is now ignored with a
  warning in the log instead of crashing the device. A non-text value for a text setting such as
  `{"hostname": 5}` crashed it, and in `config.json` that meant a crash at every boot. Text that
  is too long for its setting is now rejected rather than stored without an end marker, so a
  Wi-Fi key or hostname is never silently cut short or corrupted. A number that does not fit its
  setting (such as a motor speed of 300) is rejected rather than wrapping around.
- Settings are kept within usable ranges: `sensitivity_threshold` 10 or more,
  `update_frequency_hz` 1-100 (0 stopped edging entirely), `pressure_smoothing` at least 1,
  minimum motor speed no higher than the maximum, the rhythmic interval maximum no lower than
  its minimum, percentages 0-100, times not negative, and modes limited to their defined values.
- A `config.json` that is not valid JSON now falls back to the defaults directly, without first
  running the config file updates on nothing.
- WebSocket `configSet` no longer shows "Your config file has updated to work with this
  version" and saves twice on every change. It also no longer sends an invalid
  `sensor_sensitivity` straight to the sensor; the checked value is applied instead.
- **Average pressure works again.** It was always 0: the smoothing buffer was allocated but never
  connected (and its memory leaked). With "Use average values" turned on, edging compared 0
  against the threshold, so arousal never built up. The average now also shows in WebSocket
  readings (`pavg`), recordings (`avg_pressure`), the plugin `get_pressure_average()` and the
  pressure icon. Its sum no longer overflows with large `pressure_smoothing` values. Changing
  `pressure_smoothing` still takes effect after a restart.
- **Two Bluetooth accessories can stay connected.** Pairing a second accessory used to disconnect
  the first: a newly scanned device started with connection handle 0, and the pre-connect
  "disconnect" then hit handle 0, the first accessory's connection. That disconnect also used a
  reason the Bluetooth controller does not accept (0x16), which made pairing fail with error 530.
  Scanned devices are now marked as not connected, are never disconnected before connecting, and
  disconnects use a valid reason.
- A failed Bluetooth connection no longer freezes the device. The pairing screen waited forever
  for a connection that failed; it now gets the failure (shown as "Failed to connect: <code>")
  and the device keeps running.
- Plugins now hear the switch to manual made by Update > Check for Updates. The menu switches to
  manual while plugin events are paused for the update, so plugins missed it; closing the menu
  now sends the current mode again. Without this, smart-lock did not end a game (and unlock) and
  a plugin tracking a session kept stale state.
- Switching from plugin control to automatic mode (for example with the WebSocket `setMode`
  command) now restarts the vibration mode from its start speed. Before, edging resumed with the
  cooldown or ramp state left over from before the plugin took control.

## 2.1.0-rc.6 (2026-11-27): update safety and recordings

**Update safety and recordings release.** Firmware updates are now safer: a bad update rolls back
to the previous version on its own, failed SD installs leave the device working and allow a
retry, and the motor and wired accessories stay stopped while an update runs. SD recordings get
correct CSV columns, regular saves to the card, and a new column marking edges, denials,
orgasms and mode changes.

Includes everything from 2.1.0-rc.2 through rc.5. Clients, plugins and settings work unchanged.

**After updating:** leave the device on for 30 seconds after its first boot on rc.6. That
confirms the update. Turning it off sooner makes it boot the previous version again, and you can
simply install the update again.

### Firmware updates

- A newly installed image stays eligible for rollback until the main loop has run responsively
  for 30 seconds. Confirmation works offline and without an SD card. A reset before confirmation
  lets a rollback-enabled bootloader return to the previous valid image.
- SD installs now reject missing, incomplete, and oversized images, release resources on errors,
  and allow a retry. Successful SD and online installs restart automatically after a
  three-second notice.
- The Update menu now opens with "Stop & check updates". Selecting it pauses plugins, console
  and WebSocket commands, and plugin event delivery. It then stops the motor, switches to
  manual control, sends an immediate halt (`S00`) to wired TS-code accessories, and saves an
  active recording before checking for updates. Motor speed and automatic modes stay locked
  out until you leave the menu, including after a failed install. Bluetooth accessories have no
  common stop acknowledgement, so the menu asks you to stop and disconnect them first.

### Recordings

- SD recordings now include raw pressure immediately after `millis`, so all 12 CSV values
  match their column headings. Classic serial output keeps its existing format.
- Recordings buffer samples in RAM and write and sync them to the SD card every 15 seconds.
  Stopping a recording saves the final partial batch immediately. A power loss between saves
  can lose the current batch.
- SD recordings have a new last column, `events`, that marks the sample where something
  happened: `edge`, `orgasm`, `denial`, `permit`, and mode changes (`mode_manual`,
  `mode_auto`, `mode_plugin`). The first row names the mode the recording started in. Several
  events in one sample are separated by `|`, and the column is empty otherwise. Existing columns
  keep their positions, and classic serial output is unchanged.

### Technical Stuff

- CI: radio settings lock (`tools/radio_lock.py`, `tools/radio-config.lock`). The build and
  release workflows fail if a Wi-Fi/Bluetooth TX power or PHY setting changes, in
  `sdkconfig.defaults` or in the effective build config, or if any source calls runtime
  radio power, country or protocol APIs. The values are Maus-Tec's (`CONFIG_ESP_PHY_MAX_TX_POWER=20`,
  reduced TX power on, PHY calibration as shipped).
- `data_logger_init()` now runs at boot; it registers the recording event markers.

### Verification

- Firmware builds with no new warnings; the radio settings lock passes.
- Host tests of the SD recording writer: every sample written with CSV rows matching the
  headings, the 15-second write and sync cadence, stop and restart, recovery from allocation and
  sync failures, unchanged classic serial output, and event markers on the right rows (markers
  from before a recording are dropped; re-selecting the same mode adds none).
- Host test of the update gate: running work drains before update mode starts, new work is
  refused during it, and a timeout returns the device to normal operation.
- On hardware (EOM3K, Lovense and smart-lock plugins loaded): online update from 2.1.0-rc.5
  through the release feed downloaded and verified the 1.38 MB image; after the restart rc.6
  logged "Updated firmware confirmed after 30 seconds of main-loop activity" and stayed on rc.6
  across a further reset.
- Not yet verified on hardware: rollback after a reset during the first 30 seconds, SD install
  failure and retry, the update-menu motor and accessory stop, and recording event markers.

### Known issues

- With large plugins loaded, online updates need Bluetooth turned off first (Networking, then
  Enable Bluetooth; it takes effect immediately, and you can turn it back on after the update).
  With Bluetooth on, about 40 KB is free and the HTTPS certificate check runs out of
  memory (`PK verify failed`), which shows as no update found. This also applies when updating
  from rc.5 to rc.6. Updating from the SD card is not affected.
- Updating from rc.5: rc.5 stays on "Update successful" after installing and does not restart.
  Restart the device yourself; rc.6 then starts and confirms itself after 30 seconds.

## 2.1.0-rc.5 (2026-11-24): boot fix and remote control

**Boot fix and remote control release.** Fixes devices freezing on the boot screen, gets
Bluetooth running again with several large plugins loaded, and adds WebSocket commands for
remote control and automation: a state snapshot, denial reset, button lock, plugin triggers and
a list of connected Bluetooth devices, plus new events.

Includes everything from 2.1.0-rc.2 through rc.4. Existing clients and plugins work unchanged;
the only visible change for them is that the arousal events now carry the arousal level instead
of 0. Release assets: the app image is now named after the release
(`eom3k-firmware-2.1.0-rc.5.bin`); online updates find it automatically.

### New Features

- **`getState`**: one snapshot of mode, motor, arousal, threshold, denials, button lock, plugin
  control, orgasm detection, radios and free memory, so a client can resync right after
  connecting.
- **`resetDenials`**: resets the denial counter, like "Reset Denial Count" on the device.
- **`setLock`**: locks or unlocks the device buttons and encoder remotely, with a reason. Holding
  BACK+OK for 5 seconds always unlocks.
- **`pluginList` and `pluginEvent`**: list loaded plugins and trigger a feature plugin's
  `remote_*` handler (for example `remote_release`). A plugin decides what is remotely callable by
  naming handlers `remote_*`.
- **`getDevices`**: Bluetooth devices currently connected through a driver plugin.
- **New events** (plugins and `streamEvents`): `lock_changed` (also for the escape hatch),
  `config_changed` (after settings are saved), `edge_start` (orgasm detection starts tracking a
  sustained clench, while armed; registered before but never fired). `streamEvents` also gets
  `device_connect` / `device_disconnect` with the device and plugin name.

### Bugs Fixed

- **Device froze on the boot screen after connecting to Wi-Fi.** Starting Wi-Fi before the HTTP
  server (so plugins load first) made the server's own IP-event handlers register for the first
  time, so the web server was started twice; the second start failed to bind and
  `ESP_ERROR_CHECK` halted the CPU. The duplicate handlers are removed, starting the server is
  idempotent, and a server that fails to start (for example a missing HTTPS certificate) is now
  logged instead of halting the device.
- **Device froze on the boot screen when plugins left too little memory for Bluetooth.** NimBLE
  asserts if it cannot allocate its buffers. With three plugins (Lovense, Coyote and a ~30 KB
  feature plugin) only 16 KB was left. Bluetooth now has room again (see Technical Stuff), and if
  less than 50 KB is free when it would start, it is skipped with a "Bluetooth off: low memory"
  message instead of freezing.
- **The HTTPS private key was printed to the serial log** when HTTPS was enabled. Only its size is
  logged now.
- **Menus redrew at the tick rate in automatic mode.** Speed changes no longer force a full UI
  redraw; the stats page still updates on every change, and Stop/manual commands still redraw.

### Changes

- `orgasm_denial`, `orgasm_permit` and `orgasm_start` carry the arousal level as their value
  (plugins and `streamEvents`), instead of 0.
- Driver plugins also receive `orgasm_denial`, `orgasm_permit`, `orgasm_start` and `edge_start`.

### Technical Stuff

- Boot order: plugins load, then `wifi_manager_init()` (creates the default event loop), then
  `http_server_init()`. Wi-Fi now initializes after plugins, so plugin parsing gets the larger
  heap, as the rc.4 notes intended.
- `esp_bt_controller_mem_release(ESP_BT_MODE_CLASSIC_BT)` at boot: the controller runs BLE only,
  so the Classic Bluetooth memory (15 KB) goes back to the heap before plugins load.
- Wi-Fi TX buffers are dynamic (`CONFIG_ESP32_WIFI_DYNAMIC_TX_BUFFER`, 32, the ESP-IDF default)
  instead of 16 static buffers, which kept ~26 KB reserved at all times.
- Heap on an EOM3K with three plugins: 101 KB free before Wi-Fi, 58 KB before Bluetooth, about
  20 KB after (Bluetooth takes ~38 KB). Boot logs heap before Wi-Fi and before/after Bluetooth.
  Plain plugin HTTP fits; HTTPS (52 KB) does not with this plugin set, and neither does the
  online update (HTTPS): remove large plugins before updating over the internet, or update from
  the SD card or over USB.
- `device_connect` / `device_disconnect` are sent straight to WebSocket clients rather than through
  the event manager: they fire on the Bluetooth host task, where plugin handlers could deadlock.
  Bound devices are kept in a small mutex-protected table for `getDevices`.
- `pluginEvent` handlers run on the web server task, like plugin events triggered by `setMode`.
- The deprecated `CONFIG_TCP_SND_BUF_DEFAULT` / `CONFIG_TCP_WND_DEFAULT` aliases in
  `sdkconfig.defaults` now match the rc.4 values (5760).
- `mt-actions`: `gen_plugin_api.py` also scans event registrations in the actions directory, so
  `plugin-api.json` lists the Bluetooth and HTTP events (16 events). Runtime unchanged.
- New `src/api/state.c`; test script `tools/ws-stress/ws_rc5.py`.

### Verification (on hardware, EOM3K)

| Test | Result |
| --- | --- |
| Boot with Lovense, Coyote and smart-lock plugins, Wi-Fi and Bluetooth on | Boots; Bluetooth starts; ~20 KB free afterwards (rc.4 + boot-order change froze on the boot screen) |
| Boot without an SD card | Boots |
| `ws_rc5.py`: getState, nonce, resetDenials, setLock + lock_changed, pluginList, pluginEvent errors, getDevices, config_changed | 15/15 pass |
| rc.2/rc.3 network tests (API, 30 connect cycles, stalled reader + latency, 10-session flood) | All pass, worst round trip 0.74 s, no resets |
| Online update rc.4 → rc.5 from the device (GitHub feed, renamed image) | Works with only the Lovense plugin loaded (83 KB free). With all three plugins (~20 KB free) the update check fails (`mbedtls_ssl_setup` -0x7F00, out of memory) and the menu hides "Update via Internet" |
| Connecting a Bluetooth device | Not re-tested in this release |

## 2.1.0-rc.4 (2026-11-24): plugin HTTP and Bluetooth

**Plugin HTTP and Bluetooth release.** Plugins can now make HTTP and HTTPS requests (for example
to release an OpenSmartTimer), read characteristics, subscribe to notifications and set up
encrypted links on Bluetooth devices, and use byte and crypto helpers (SHA-256, HMAC-SHA256,
random bytes, hex). Plugins also load much more reliably at boot, and long-lived WebSocket
subscribers survive Wi-Fi/Bluetooth coexistence backpressure without dropping.

Includes the 2.1.0-rc.2 network stability fix and the 2.1.0-rc.3 API fixes. Existing plugins
work unchanged: everything new is opt-in through new permissions (`net:http`, `ble:read`,
`ble:notify`, `ble:secure`). Plugin author reference: `doc/PluginHostAPI.md`.

### New Features

- **HTTP and HTTPS requests from plugins** (`net:http`). `http_request` returns at once and the
  result arrives as the `http_response` event; JSON responses can be read by path
  (`http_json_string`, `http_json_int`). Custom headers, JSON or form bodies, and an option to skip
  TLS certificate checks for self-signed devices. One request at a time.
- **More Bluetooth for driver plugins.** Write to a chosen characteristic, read characteristics,
  subscribe to notifications or indications, encrypt and bond (LE Secure Connections, "Just
  Works"; bonds are kept across restarts), and negotiate a larger packet size.
- **Byte and crypto helpers** for building and checking binary frames: SHA-256, HMAC-SHA256,
  random bytes, hex conversion, and little/big-endian integer packing.

### Bugs Fixed

- **Long-lived WebSocket clients (such as Magical Wardrobe) getting disconnected every few minutes
  (`code=1006`).** `_send_frame_nonblocking` previously closed a client session immediately on any
  non-blocking `EAGAIN` or partial write. With a 2,896-byte default TCP send buffer, a single
  2.4 GHz Wi-Fi retransmission (~1.5 s RTO) or Bluetooth scan coexistence window filled the send
  buffer with ~12 readings frames and kicked healthy subscribers off. Transient `EAGAIN`
  backpressure now drops the superseded broadcast frame cleanly and only disconnects a peer whose
  send buffer stays full continuously for 5 seconds; partial writes finish their remaining bytes
  within 350 ms so WebSocket framing is never corrupted.
- **WebSocket `setMotor` / `setMode` commands (Allow Orgasm, Stop, manual speed) not updating the
  OLED screen or Bluetooth/accessory drivers.** `cmd_edging_set_motor` previously called
  `eom_hal_set_motor_speed` directly without notifying `orgasm_control`, dispatching
  `EVT_SPEED_CHANGE`, or requesting a UI redraw, and `orgasm_control_set_output_mode` / `configSet`
  did not trigger a UI redraw when `arousal == 0`. As a result, remote Allow Orgasm, Stop, and
  manual speed commands never updated Bluetooth driver plugins (such as Lovense) or wired Maus-Bus
  accessories, left the OLED mode/speed bar frozen until arousal changed, and desynchronized
  `orgasm_control`'s cached speed across Auto/Manual transitions. Manual motor changes now go
  through `orgasm_control_set_motor_speed` (clamped to `0..255`), redraw the UI immediately, and
  dispatch `EVT_SPEED_CHANGE` safely from the main control tick.
- **Plugins failing to load at boot.** Plugins were loaded after Wi-Fi and Bluetooth started,
  when memory is lowest; parsing a plugin briefly needs several times its file size, so with a
  few plugins installed the device fell to under 100 bytes free and later plugins failed with a
  "Failed to parse plugin JSON" error. Plugins now load before the network starts (lowest point
  during boot ~22 KB instead of ~0).
- **Plugin settings stuck at a limit.** If a plugin's default value lay outside the range it
  declares, the first change snapped the setting to the limit and it could never get back. For
  the Lovense driver (`max_level` default 20, declared max 5) the vibration level could not be
  raised above 5 again. The setting's range now includes the plugin's default and the saved value.

### Technical Stuff

- `CONFIG_LWIP_TCP_SND_BUF_DEFAULT` and `CONFIG_LWIP_TCP_WND_DEFAULT` raised from `2896` (2 MSS) to
  ESP-IDF's standard `5760` (4 MSS); lwIP allocates send pbufs dynamically only while data is
  unacknowledged in flight, so static/idle RAM is unchanged. `websocket_open_fd` enables
  `TCP_NODELAY` on WebSocket client sockets, and `_send_frame_nonblocking` tracks
  `client->stall_since_ms` (`WS_CLIENT_STALL_TIMEOUT_MS = 5000`) and completes partial frame tails
  via `select()` (`WS_PARTIAL_SEND_TIMEOUT_MS = 350`).
- New `src/actions/http.c`, `src/actions/bytes.c`; Bluetooth extensions in `src/actions/ble.c`
  and `src/drivers/plugin_driver.c`. NimBLE callbacks only queue results; plugins get them on the
  plugin task like every other driver event.
- HTTP requests run on a short-lived worker task at the lowest priority, so a TLS handshake never
  delays the main loop or Bluetooth drivers. Plain HTTP never follows redirects (one to HTTPS
  could exceed the memory that was checked); HTTPS follows up to 3.
- Memory, measured on an EOM3K: plain HTTP ~15 KB, HTTPS to an internet host (GitHub Pages) more
  than 42 KB. Requests are refused unless 12 KB (HTTP) or 52 KB plus a 20 KB block (HTTPS) is
  free, so **HTTPS only runs with one small plugin loaded** (the Lovense driver alone leaves
  ~57 KB); plain HTTP is the practical choice for devices on your network. HTTPS also waits while
  a Bluetooth device is connecting.
- mbedTLS dynamic buffers were tried and left off: they lower the HTTPS handshake peak (~39 KB),
  but re-allocating the 16 KB receive buffer for every record fragmented the heap and the
  1.4 MB online update failed partway through. TLS keeps fixed buffers, as in upstream.
- Bond storage (`ble_store_config_init`) is now enabled. Encryption is only started when a plugin
  calls `ble_secure`, so other devices connect exactly as before.
- Each plugin load logs the free heap afterward.
- `tools/plugin-tests/` holds the test plugins and scripts used below.

### Verification (on hardware, EOM3K)

| Test | Result |
| --- | --- |
| Plain HTTP: GET, POST with JSON body and header, 404 error body, 6 KB body (capped), busy/invalid arguments | All correct; 30/30 requests in a loop across two hosts |
| HTTPS: GitHub Pages verified (with redirect), self-signed with verification on / off | 200 and JSON parsed / rejected (`-0x2700`) / 200 (development build with dynamic TLS buffers; with the final fixed buffers HTTPS needs 52 KB free and was not re-run) |
| Online update over the internet (test feed, then the real `firmware.bin` from GitHub) | Downloaded 1.38 MB, verified, rebooted into the new slot |
| Update from SD card (`update.bin`) | Works |
| SHA-256, HMAC-SHA256 (RFC 4231 #1), byte packing | Match reference values |
| DG-Lab Coyote 3 (zero output): write to `150A`, MTU, subscribe `150B`, read battery, B1 notifications, 30 B0 frames at 100 ms | All working |
| Lovense Hush with the unchanged driver | Works as before |
| rc.2/rc.3 network tests (API, 30 connect cycles, stalled reader, 10-session flood) | All pass |
| Boot with 4 plugins (Lovense, smoke test, two test plugins): lowest free heap | ~22 KB (76 bytes when loaded after the network, as before) |

## 2.1.0-rc.3 (2026-11-23): API and update fixes

**API and update fixes.** Standard WebSocket keepalive and close now work, clients can subscribe
to device events (denials, edges allowed, orgasm detected, mode changes), `streamReadings: false`
works, and online updates now come from this fork instead of Maus-Tec.

Includes the 2.1.0-rc.2 network stability fix. Existing clients keep working unchanged: the new
features are opt-in, and existing readings fields are unchanged.

### New Features

- **Device events over the WebSocket API.** Send `{"streamEvents": true}` to receive events as
  they happen, using the same names as plugin events:
  `{"event": {"name": "orgasm_denial", "value": 0, "millis": 123456}}`.
  Events: `orgasm_denial`, `orgasm_permit`, `orgasm_start`, `mode_set` (which also carries
  `runMode`). Send `{"streamEvents": false}` to stop. Clients that don't subscribe see no change.
- **Denial count in readings.** Readings now include `denials`, the count shown on the device's
  edging screen (since boot or the last "Reset Denial Count").

### Bugs Fixed

- **WebSocket pings were never answered.** Clients that send standard keepalive pings (most
  WebSocket libraries do by default) timed out and disconnected, so integrations had to turn
  pings off and guess whether the device was still there. The device now replies to pings and
  completes the close handshake, so closing a connection takes milliseconds instead of the
  client's close timeout.
- **`{"streamReadings": false}` did nothing.** Any value turned streaming on. `false` now stops
  readings (system status updates continue).
- **Online updates pointed at Maus-Tec's service.** The Update menu sent the device serial number
  to Maus-Tec, and a future official release could have replaced this fork's firmware. Online
  updates now use this fork's release feed, and the serial number is no longer sent. Devices
  still on the old default address are switched automatically; a custom `remote_update_url` is
  kept. Set `remote_update_url` to `""` in `config.json` to turn online update checks off.
- **Sending `setMode` with a non-text value could crash the device.** It is now rejected with an
  error.
- **Online update checks leaked a connection each time.** The HTTP client is now cleaned up.

### Technical Stuff

- The WebSocket URI handler no longer requests control frames
  (`handle_ws_control_frames = false`), so esp_http_server replies PONG to PING and CLOSE to
  CLOSE (RFC 6455).
- New broadcast flag `WS_BROADCAST_EVENTS`. `api_broadcast_events_init()` registers event-manager
  handlers that queue events through the rc.2 non-blocking broadcast path. Pending broadcast work
  is capped at 8 (was 4) so events aren't crowded out by readings.
- Update feed: `remote_update_url` defaults to `https://xboarder56.github.io/edge-o-matic-3000`
  (GitHub Pages, published by the release workflow): `version.txt` holds the latest version, and
  the index is JSON with the release's `firmware.bin` as the `image` asset. Feed requests verify
  TLS certificates and ignore redirect response bodies. Config file version 5 (migration
  `migrate_to_5`) replaces only the exact old default.
- `tools/ws-stress/ws_rc3.py` checks the new API behavior against a live device.

### Verification (on hardware, EOM3K)

| Test | Result |
| --- | --- |
| Ping answered with pong | 15 ms |
| Close handshake | 17 ms (2.1.0-rc.2: client close timeout) |
| Client keepalive pings every 1 s for 6 s | Connection stays up |
| `streamReadings` true / false | 43 readings in 3 s / 0 after stop |
| `streamEvents`: subscribed, unsubscribed, after `false` | Events delivered / none / none |
| `setMode` with number, null, object | Rejected (`errno 1`), device keeps running |
| rc.2 regression tests (30 connect cycles, stalled reader, 10-session flood) | All pass, worst round trip 0.37 s |
| Config migration from rc.2 | Old Maus-Tec URL replaced |

## 2.1.0-rc.2 (2026-11-23): network stability fix

**Network stability fix release.** This fixes the EOM3000 locking up and becoming unreachable when
too many web or app connections are opened, and the device freezing (screen, buttons, arousal
sensing and motor control) while a connected client is slow or has gone to sleep.

Based on 2.1.0-rc.1 and built entirely from this fork (reconstructed `mt-actions` runtime plus
mirrored dependencies). Everything else behaves the same as 2.1.0-rc.1.

### Bugs Fixed

- **Device stops accepting connections after a few uses (network stability fix).** Every web or
  app connection that closed leaked a network socket. With only 6 sockets available, the device
  refused all new connections after about two connect/disconnect cycles and stayed unreachable
  (also breaking update checks) until it was power-cycled. Sockets are now released on close.
- **Device freezes while a client is connected (network stability fix).** Sensor readings were
  streamed to clients from the main control loop using blocking sends. A client that stopped
  reading (phone asleep, browser tab in background, flaky Wi-Fi) froze the main loop for up to
  5 seconds per update, which stalled the UI, buttons, arousal detection and motor control.
  Broadcasts now run on the web server's own task and never block the main loop. A client that
  can't keep up is disconnected instead of waited on.
- **Possible crash when a client disconnects during a broadcast.** The client list was changed
  by the web server while the main loop was iterating over it. It is now only accessed from one
  task.

### Technical Stuff

- `websocket_close_fd` now calls `close()`. When an httpd `close_fn` is installed,
  esp_http_server does not close the socket itself. Previously `accept()` failed with
  `ENFILE (23)`.
- `websocket_broadcast` serializes the payload and queues it with `httpd_queue_work`. Frames go
  out as a single non-blocking send (`MSG_DONTWAIT`). On a short or failed send the session is
  closed with `httpd_sess_trigger_close`. Readings broadcasts are coalesced (one pending at most),
  and pending broadcast work is capped at 4.
- TCP keepalive on client sockets (10 s idle, 5 s interval, 3 probes) frees slots held by peers
  that vanished without closing.
- `lru_purge_enable` is on, so a new client replaces the least recently used session when all
  slots are full, instead of being refused.
- `CONFIG_LWIP_MAX_SOCKETS` raised from 6 to 10 and `max_open_sockets` from 3 to 4, leaving sockets
  free for outbound connections (OTA, HTTP client). Handler send/recv timeouts are bounded
  (3 s / 5 s).

### Verification (on hardware, EOM3K, against 2.1.0-rc.1)

| Test | 2.1.0-rc.1 | 2.1.0-rc.2 |
| --- | --- | --- |
| Repeated connect, command, disconnect | Fails from the 3rd connection (`accept` ENFILE) | 30/30 succeed |
| Client subscribes to readings, then stops reading (40 s) | Broadcasts block ~6 s each; device and other clients stall | Stalled client disconnected immediately; other clients' worst round trip 0.27 s |
| 10 simultaneous sessions dropped abruptly | n/a (already wedged) | No lockup; responsive within 0.3 s |
| Sessions opened / closed over the run | Sockets leaked on every close | 91 / 91 |
| Free heap before / after | n/a | 44.2 KB / 43.6 KB (no leak) |

## 2.1.0-rc.1 (fork baseline)

Upstream MausTec 2.1.0-rc.1, built from this fork with the reconstructed `mt-actions` v1.3.2
(Xboarder56/mt-actions) and self-hosted dependency mirrors. No functional changes from upstream.
