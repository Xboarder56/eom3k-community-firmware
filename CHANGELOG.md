# Changelog

Releases of this fork (Xboarder56/eom3k-community-firmware, called Xboarder56/edge-o-matic-3000 until 2026-12-06).
Upstream history is in the git log.
A release's GitHub text is the short summary between `<!-- release-notes -->` and `<!-- /release-notes -->`
at the top of its section (tools/release_notes.py); write it before tagging.

## 2.1.3 (unreleased): safety stops, updates and plugins from the web page, ESP-IDF 6.1.1

<!-- release-notes -->
**Community firmware, not an official Maus-Tec release.** This is the Xboarder56 fork of the
Edge-o-Matic 3000 firmware. Please report problems on this repository, not to Maus-Tec support.

### Installing
- **First put `eom3k-firmware-2.1.2.bin` on the SD card** (from the
  [2.1.2 release](https://github.com/Xboarder56/eom3k-community-firmware/releases/tag/v2.1.2)). It is your
  way back: install it in the Update menu like any update. A new version that fails in its first 30
  seconds goes back by itself, but not on a device that came with 2.0.0 or older and was never flashed
  over USB since.
- **From 2.1.2:** Update menu, as usual.
- **From 2.1.1:** Update menu. If the screen stays on "Update successful. Restarting...", turn the power
  off and on, and leave the device on for a minute.
- **From 2.1.0 or older:** install by hand once (USB, or `eom3k-firmware-2.1.3.bin` on the SD card); the
  online update does not find it. The screen can stay on "Restarting..." too.
- **Then update your plugins** on the web page: Plugins > Browse plugins > Show. Older versions of
  Post-Orgasm Torture can run the motor at full speed without an end, and STOP ends a Coyote zap only with
  version 0.1.1 or newer of its plugin.
- **Going back:** to 2.1.2 or 2.1.1 at any time. Before 2.0.x or the original firmware, install 2.1.2 and
  let it start once. Encrypted Bluetooth pairings (the Mercury 1000 plugin) are lost each way: pair again.
- **Release candidates:** the file is `eom3k-firmware-2.1.3-rc.N.bin`; online, only on the test channel.

### Check before your next session
- **Motor Ramp Time 0 now means full speed at once,** at the start and after every pause. Before, the
  motor stayed at its minimum speed.
- **MANUAL or STOP, then AUTO, no longer skips the pause after a stop.** The motor stays off until the
  pause is over; the screen shows "Paused 3 s".
- **If you once updated from 1.2.0 or older,** check Cooldown Delay, Cooldown Jitter, Arousal Hold-Off and
  Motor Min Speed: versions 1.3.0 to 2.1.2 set them back to the defaults. 2.1.3 keeps them.

### Safety
- **STOP on the device** works as soon as the button goes down. Before, a push of more than half a second
  did not stop the motor.
- **Toys with two motors** (Lovense Edge and Nora, sometimes Max) could keep one running after STOP. Fixed.
  Every STOP now also sends all toys and accessories a stop again.
- **The motor stops by itself** if the pressure sensor gives no reading for 0.3 seconds, if something
  holds the device up for 5 seconds, or if the plugin that runs the motor is gone or keeps failing. The
  screen says why. Nothing restarts by itself.
- **A plugin that stopped the motor and gave it back** could leave it running without a limit. Fixed.
- **Live page, Quick settings:** a value changed back was not sent. The page could show an Arousal Limit of
  180 while the device used 600. Fixed.
- **SD card problems are shown:** when the device cannot read the card and starts with default settings
  (Arousal Limit 600), and when a setting could not be saved.

### New
- **Firmware updates on the web page** (Device > Firmware): check for a new version, or send a file.
- **WiFi Setup:** a new device gets its Wi-Fi from any phone or computer, without an app: scan the code on its
  screen and choose your network. Also in Networking > WiFi Setup, for example when you travel. The device keeps
  one network. Untested on hardware.
- **Beta Updates,** a switch in the Update menu and on the web page: also offers versions still being
  tested. Off by default.
- **Plugins:** Browse plugins on the web page installs and updates this project's plugins, and first shows
  what each one may do. Update > Update Plugins updates them on the device. Plugin settings are on the web
  page too.
- **Four vibration modes, experimental:** Tide, Staircase, Heartbeat and Surge. They stop at the limit like
  Ramp/Stop.
- **Calibrate Limit on the web page** (Live page), also without Limit Scaling.
- **Pulses for a valve on the motor output,** up to 1000 beats a minute. Only if a plugin asks for them
  (SeriousKit Pulse; from its version 0.3.1 the knob sets the rhythm in manual mode). One user has run it in
  automatic mode; manual mode is untested on hardware.
- **Phone Link, experimental:** control over Bluetooth, without Wi-Fi, from Chrome on an Android phone, or
  Chrome or Edge on a computer. Not on iPhones. Off by default (Networking > Phone Link, with Bluetooth on).
  - The page: <https://xboarder56.github.io/eom3k-community-firmware/start/> (release candidates:
    <https://xboarder56.github.io/eom3k-community-firmware/phone/test/>).
  - **Stay close, with the device's STOP button within reach.** If the phone is lost, a speed set on the
    phone stops within about 3 seconds. **An automatic session goes on. So does a motor left running by
    switching from Automatic to Manual.**
- **Wi-Fi networks without a password.** Anyone nearby can then open the control page and run the motor.

### Better
- **Wi-Fi comes back by itself** after a router restart, and joins the strongest access point. The web
  page also connects on iPhones when the device's name is long.
- **Web page:** a calmer look with fewer words, and a better layout on phones.
- **Recordings hold their settings:** the replay page needs only the recording, no config.json.
- **Bluetooth and Wi-Fi together** is now the default on a new device. On yours, turn on Bluetooth With WiFi
  (web page: Settings > Advanced > Networking). Bluetooth itself still starts off.
- **More free memory:** about 10 KB more than 2.1.2 (calculated); large plugins take up to 24 KB less.
- **Starts in about 2 seconds** and no longer waits for Wi-Fi: 5 to 8 seconds before, 30 with the router off
  (calculated). The Wi-Fi symbol is a cross until the network is joined.
- **Updates take about 14 seconds less,** from the internet and from the web page (calculated). You see it
  at the update after this one: the version that runs does the updating.
- **Built on ESP-IDF 6.1.1;** 4.4 is no longer maintained. Joining Wi-Fi on channel 12 or 13 can take
  longer, and your own update server must give an `https://` address for the image.

### What was tested
On a bench unit, with an earlier ESP-IDF 6.1.1 build: Wi-Fi, the web page, recordings, restarts, the motor
stop on a crash, a Lovense Domi, SD card installs both ways, and a new version keeping itself after 30
seconds.

**Everything else was only tested on a computer so far,** and nobody has used this version in a session.
Other toys, wired accessories and iPhones were not tried.

**Remember:** the device's STOP button works on the main screen, and not while the controls are locked (hold
the left and right button for 5 seconds to unlock).

All changes: [CHANGELOG.md](https://github.com/Xboarder56/eom3k-community-firmware/blob/main/CHANGELOG.md).
<!-- /release-notes -->

**How this was tested:** unless an entry says otherwise, everything below was tested on a computer only, much
of it with the firmware's own code, and not yet tried on a device.

### Safety
- **STOP on the device acts as the button goes down,** however long it is held, also with a message on screen
  or a dark screen. It used to act when the button came up, and only after a normal press: a push of more than
  half a second (or a tap under about 25 ms) did not stop the motor. While the controls are locked it is
  ignored, as before.
- **Nothing pressed together with STOP, or before it, starts the motor again.** Letting go of AUTO after a
  STOP pressed with it switched automatic mode on, so did letting go of MANUAL after a stop from the web page
  or a phone, and a turn of the knob made just before a stop could be handled after it. All are ignored now.
- **Two buttons together no longer start the motor by accident.** Left and right pressed together in a menu,
  or two buttons on a dark screen, could start automatic mode. A button now acts only on the screen it was
  pressed on.
- **Toys with two motors kept one running after STOP** (Lovense Edge and Nora; the Max now and then). Of the
  two commands such a plugin sends, the second replaced the first. Both go out now, for a new speed too. The
  plugins need no change.
- **A toy could miss its stop.** A command the Bluetooth stack was too busy for was dropped. It is now tried
  again until it is sent or the toy disconnects. Every stop also sends 0 again to toys and wired accessories,
  so pressing STOP once more helps if one still runs. One that has just been connected gets the present speed.
- **Toys and wired accessories kept running while a menu made the device wait** (up to 40 seconds to connect
  to Wi-Fi, longer for pairing). Connect to Wi-Fi, pairing, turning Bluetooth off, Check for Updates and the
  accessory port's Start Scan now stop them first, and the screen says if that ended a session.
- **Pressure sensor fault:** with no reading for about 0.3 seconds the motor stops, in every mode, with a
  message. Without readings arousal cannot rise, so the limit would never stop it. The screen shows "Pres: --"
  until the sensor works again, the web page shows the fault, and recordings mark those steps `sensor_fault`.
- **Motor watchdog:** if the control loop has not run for 5 seconds while the motor is on (a plugin, the SD
  card or a menu holds it up, or it hangs), the motor stops. It used to keep its speed, with no limit and dead
  buttons. A toy cannot be told while the device is held up; it stops when the device runs again.
- **The motor stops when the plugin that runs it is gone:** its toy disconnected, it was removed or replaced,
  or it gave errors for 5 seconds. It used to keep the last speed.
- After each of these three stops nothing restarts by itself.
- **Only the plugin that has the motor can drive it or give it back.** Any plugin could end automatic mode and
  leave the motor on without a limit, or change the speed of another plugin's motor.
- **A plugin that stopped the motor and gave it back at once left it running,** up to full speed and without a
  limit. The same could happen, very rarely, when it took the motor from automatic mode and set it to 0.
- **At the limit the motor stops before plugins hear of it.** A slow plugin kept it on meanwhile.
- **Cooldown Delay 0 with Cooldown Jitter 0** let the motor run on over the limit. It now stays off until
  arousal is under the limit.
- **Update Frequency below 10** could keep the Arousal Limit from working: most squeezes fell between two
  readings. 10 is the lowest value now. (The default is 50; the setting is not in the menus.)
- **Arousal Hold-Off is at most 30 seconds,** however it is set. The limit is not checked during it, so a
  typing mistake on the web page could give minutes without a stop.
- **Live page, Quick settings: a value changed back was not sent** (since 2.1.1). Arousal Limit 600, Enter,
  then 180, Enter: the page showed 180, the device kept 600. In 2.1.1 and 2.1.2 go by the limit inside the
  ring.
- **Web page: a STOP on a dead connection was lost.** For up to 10 seconds after Wi-Fi dropped or a phone
  slept, the page looked connected. It now notices within about a second, connects again and sends the stop,
  unless you have set a speed or mode since or it is more than a minute old. A page that is not loaded
  completely says that its STOP does not work yet.
- **Sensor Sensitivity: BACK kept the value you were trying out** until the next restart. With a lower one,
  arousal might never have reached the limit. The saved value is now always the one in use; the same for LED
  Brightness.
- **No usable SD card:** the device starts with default settings, so with an Arousal Limit of 600, and now
  says so.
- **WebSocket `stop`** also works when memory has run out. It can still wait for a command that is running
  (doc/WebSocket.md, "stop"); the STOP button on the device never does.
- **A plugin that raised the Arousal Limit** for a session and was then turned off or kept failing left it
  raised until the session ended. Now your own limit is back at once. (No plugin of this project raises it.)
- **`setMode` to plugin control** from an app sets the motor to 0 if no plugin has it. It kept running with
  nobody in charge.

### What works differently
- **Motor Ramp Time 0 is full speed at once,** at the start and after every pause, as in the original 0.x
  firmware. Since 1.0 the motor stayed at Motor Min Speed. Other values work as before (the default is 30).
- **The pause after a stop goes on in manual mode.** MANUAL or STOP, then AUTO, used to start the motor at
  once, however long Cooldown Delay was. The main screen shows the pause: "Paused 3 s".
- **MANUAL while a plugin pulses the motor** turns the motor off. Without pulses the motor keeps its speed, as
  before.
- **An update from 1.2.0 or older keeps four settings:** Edge Delay, Max Additional Delay, Minimum On Time and
  Motor Start Speed become Cooldown Delay, Cooldown Jitter, Arousal Hold-Off and Motor Min Speed. Versions
  1.3.0 to 2.1.2 dropped them; a device that went through one of those has lost the old values.
- **Values out of range are corrected:** Rhythmic Min Peaks is 2 to 8 (with 9 or more in the menu the rhythm
  rule never reported; with 1, Series mode reported a single squeeze), and Rhythm Interval Min is lowered to
  Max. A network name has at most 32 bytes.
- **A long push works like a short one** for ENTER, EDIT, SAVE, HELP, OK, BACK and to close a message. AUTO,
  MANUAL, MENU, START, STOP and DISC in a list, RUN and APPLY still need a short one.
- **Use SSL with a port of your own:** the port counts now. It was always 443. Port 80, the default, still
  means 443; with another one open `https://<name>:<port>/`.
- **Languages the screen cannot show** (Russian, Japanese) are no longer offered: every label was blank, STOP
  included. A device set to one of them shows English.
- **ESP-IDF 6.1.1 instead of 4.4** for all published images. Wi-Fi channels 12 and 13 can take longer to join,
  an update server of your own must give an `https://` image address, and a plugin's HTTPS request may be
  refused while a recording runs ([doc/IDF61.md](doc/IDF61.md)). `bootloader.bin` is the same as in earlier
  releases.

### Added
- **WiFi Setup** (Networking menu, and offered once at the first start of a device without a network;
  [doc/UserGuide.md](doc/UserGuide.md#from-a-phone-or-computer-wifi-setup)). The device opens a WPA2 network of its own with a
  new random password, shows it as a QR code, and serves one small page that asks for your network.
  - Nothing is saved before the device has joined. A saved network is named before it is replaced.
  - Only the setup page can be reached over that network, not the control page or the settings. It closes at every
    ending: joined, BACK, 5 minutes without a phone, 15 minutes, or a motor that starts.
  - A network heard with a password is never listed or joined as an open one of the same name.
  - Not offered when `config.json` names a network, without a card, or when the file cannot be read.
  - Bluetooth is off during the setup and comes back afterwards.
  - 85 KB more flash. Only its rules, page and screens have run, on a computer; the part that drives the Wi-Fi has not.
- **Firmware updates from the web page** (Device > Firmware): **Check for updates** and **Update**, or
  **Install a file** ([doc/WebUI.md](doc/WebUI.md#firmware-updates)).
  - Not while the motor is on, a session or a recording runs, or the controls are locked. Then toys are
    disconnected, and nothing can start the motor until the restart.
  - Only whole firmware for this device is taken. The old version stays until everything has arrived
    undamaged, and the page says afterwards which version runs.
  - An older version can be installed, with a warning. Not over Phone Link.
  - Only the device's own page or a program can start it, not a page from elsewhere. Like the rest of the page
    it has no password.
- **Beta Updates** (Update menu; web page: Device > Firmware) joins or leaves the test channel, instead of
  typing its address. It is no setting of its own: it switches `remote_update_url` between the project's two
  addresses, and leaves an address of your own, or an empty one, alone. Turned off on a test version, the
  device keeps that version until a newer final one is out.
- **The time zone from your browser** (web page: Device > Clock): one tap, instead of typing
  `CET-1CEST,M3.5.0,M10.5.0/3`. Recordings are then named in local time.
- **Browse plugins** on the web page (Plugins): shows this project's plugins and installs or updates them
  ([doc/WebUI.md](doc/WebUI.md#browse-plugins)).
  - Your browser gets the list from GitHub, only when you tap **Show**. The device does not go online.
  - Before the install it shows the plugin's warning, what it may do, and what it replaces. A plugin that
    needs newer firmware is not offered.
  - It shows how much memory each plugin takes, measured with the device's own loader.
  - Plugins with an update come first. **Update all** updates several. One that asks for more permissions or has a new warning waits for its own
    Update button.
- **Update > Update Plugins** on the device: finds newer versions of the installed plugins, asks once and
  updates them ([doc/UserGuide.md](doc/UserGuide.md#updating-the-plugins)). Only with the motor off and no
  session, recording or lock. A power cut leaves the old plugin or the new one. A plugin that comes with a
  warning has to be updated on the web page the first time.
- **Calibrate Limit on the web page, without Limit Scaling** (Live page, folded under the chart). It shows
  the same steps as the device and suggests an Arousal Limit; **Apply** sets it, nothing else does. The
  motor stays off: the motor check is on the device only. Stop, or any button on the device, ends it. The
  button in Settings used to lead to a page that could not start it
  ([doc/UserGuide.md](doc/UserGuide.md#calibrate-limit)).
- **Plugin settings on the web page:** open a plugin under **Installed** (Plugins). Its settings and **Remove**
  are there, also texts the device's menu cannot edit, such as a lock plugin's Timer Address. While the
  controls are locked, a plugin can only be turned off. Turning off the plugin that has the motor stops the motor, and turning off the one that locked the controls
  unlocks them, also in Plugin Settings on the device.
- **Phone Link, experimental:** a paired phone controls the device over Bluetooth, without Wi-Fi
  ([doc/UserGuide.md](doc/UserGuide.md#phone-link-experimental)).
  - **Off by default** (Networking > Phone Link > Enable Phone Link, while Bluetooth is on). While it is on,
    people nearby can see the device's Bluetooth name, and at most two toys can connect.
  - **Pairing:** Pair a Phone waits 60 seconds, and the device asks "Allow this phone?". There is no code:
    allow a phone only when you have just tapped Connect on it. Two phones at most; Paired Phones forgets
    them.
  - **When the phone is lost,** a speed set on it stops: at once if the link breaks, after 3 seconds of
    silence otherwise (`phone_link_lease_ms`). **An automatic session goes on, and so does a motor left
    running by switching from Automatic to Manual.** A lock set from the phone is released.
  - **STOP on the phone** goes ahead of everything else. One that was lost with the link is sent again.
  - **The page** is the device's control page, for Chrome on Android, and Chrome or Edge on a computer:
    <https://xboarder56.github.io/eom3k-community-firmware/phone/>. No iPhone browser can do this. Downloading
    recordings, installing plugins and firmware updates need Wi-Fi.
- **Four vibration modes, experimental** (Edging Settings > Vibration Mode). Each stays between Motor Min
  Speed and Motor Max Speed, stops at the Arousal Limit like Ramp/Stop and begins again after a pause.
  - **Tide:** slow swells that grow with the ramp.
  - **Staircase:** 12 steps, one every 8 seconds, four up and one back; about 2 minutes 15 seconds to the top.
    It has its own pace and does not use Motor Ramp Time.
  - **Heartbeat:** two short pulses and a rest, faster as the ramp goes up.
  - **Surge:** a low hum, and every 6 to 18 seconds a burst of 1.5 to 3 seconds.
  - Heartbeat and Surge may stop sooner: a sudden change of speed shows in the pressure and can count as a
    squeeze.
  - 2.1.2 and older run them as Pattern.
- **Plugins can pulse the motor output,** 20 to 1000 beats a minute, for a 12 V valve in place of the motor.
  Nothing pulses unless a plugin asks for it.
  [SeriousKit Pulse](https://github.com/Xboarder56/eom3k-community-plugins/tree/main/drivers/seriouskit-pulse)
  does; read its README first.
  - Pulses only interrupt a motor that may run. The Arousal Limit, the pause and every stop act as always, at
    once.
  - They end with the motor off: with every stop, and when their plugin is turned off, removed or keeps
    failing, or another one takes the motor. Only the plugin itself can go over to a steady motor.
  - Toys and wired accessories get the average speed, not the beats.
  - In plugin control the screen's title is the rhythm ("Plugin 120 BPM").
- **The knob works in plugin control,** if the plugin wants it: SeriousKit Pulse 0.3.1 changes its rhythm with
  it. Before, it did nothing there. New in rc.4.
- **Wi-Fi networks without a password:** leave the password empty, or press "No password" at WiFi Password on
  the web page. **Anyone nearby can then open the control page and run the motor.** With a password set, the
  device never joins an open or weaker network of the same name.
- **A start page for this project's website,** <https://xboarder56.github.io/eom3k-community-firmware/start/>:
  it leads to phone control and to the replay.

### Changed
- **Bluetooth With WiFi (`force_bt_coex`) is on by default:** a new device, or one whose config file does not
  have the setting, lets both be on. A saved "off" stays. With too little free memory the second one does not
  start and the device says "low memory"; the Networking menu now checks that before Wi-Fi is turned on beside
  Bluetooth, and counts the network still to be joined when it turns Bluetooth on, as the start does.
- **More free memory:** about 10 KB more than 2.1.2, calculated and not measured. Saving a setting takes 3 KB
  for a moment instead of 10, and a web page left open on a sleeping phone holds up to 7 KB instead of 25.
- **Plugins take less memory:** MagBound Lock 8 KB instead of 32, OpenSmartTimer Lock 8 instead of 25, Coyote
  6 instead of 14. Plugin files stay as they are.
- **Plugins take less of the processor's time:** the names in a plugin are looked up once, when it is loaded,
  and no longer at every use. What a plugin does 100 times a second takes 42 to 78 % fewer instructions, and
  a speed change for a toy 31 to 75 %. Plugins do the same as before and need no more memory. Counted with
  the firmware's own code on a computer; not yet tried on a device.
- **The control loop keeps a processor core of its own,** as up to 2.1.2. Left alone, ESP-IDF 6.1 puts it on
  the core of Wi-Fi, Bluetooth and the web server (so in 2.1.3-rc.1), where a page being loaded or a network
  being joined held up control steps and the device's STOP button, for up to 0.1 and 0.4 seconds. New: the task
  that sends the toys' writes is on that core too. Up to 2.1.2 it mostly ran beside the network and could wait
  as long; now it has its turn within 0.06 s. The web server and Phone Link's commands are on the network's
  core. All calculated with ESP-IDF's own scheduler code, not yet tried on a device
  ([doc/IDF61.md](doc/IDF61.md#tasks-and-cores)). The page shows the cores under Device > Diagnostics, and
  beside the longest control gap the longest wait of that task, which is what a device has to confirm.
- **How busy the processor is** shows on the web page under Device > Diagnostics, and in `getState` as `cpu`:
  each of the two cores over the last 5 seconds, and the highest so far.
- **The console stays quiet about Bluetooth packets.** Each packet wrote a line, and what came after it
  waited, a phone's commands included. Warnings and errors are still written.
- **The start no longer waits for its own lights.** The knob still turns red, green and blue for a second
  each, now while the device starts and over the main screen. Pressing AUTO, or anything else that sets the
  light, ends it. The start used to wait for every colour and then fade the screen for 0.4 s. With Wi-Fi off
  the main screen is there about 2 seconds sooner (calculated with the firmware's own code on a computer:
  1.2 s after the boot loader instead of 3.4).
- **The start does not wait for Wi-Fi.** The main screen, the knob, the buttons and AUTO are there about 1.3
  seconds after the boot loader, also with the router off. The start used to stand still until the network was
  joined: 3 to 8 seconds on devices, up to 30 and more without the router. The network is now joined
  meanwhile. The Wi-Fi symbol is a cross until then; the control page, Check for Updates, Update Plugins and a
  plugin's network requests work from then on (a lock plugin's game started in the very first seconds says
  "offline"). With Bluetooth on as well (`force_bt_coex`), Bluetooth starts first and the network is joined
  after it; Bluetooth is then skipped unless 66 KB are free instead of 50, which is the same memory as before
  with the network counted in. Calculated with the firmware's own start code on a computer; the radios
  themselves could not be run there, and none of it is tried on a device yet.
- **The SD card's answer line is held high** (the pull-up of GPIO 19; nothing on the board does it). ESP-IDF 6.1
  waits for that before every card command, for up to 40 ms with the screen's bus taken: at every first use
  of the card after a pause (three times at the start), and with the card pulled out, when one read of the
  card could take a second and a settings save could keep the screen still for 2 seconds. Calculated with the
  firmware's own card driver on a computer; not yet tried on a device.
- **A message or a setting on the screen takes less of the processor's time.** The dotted background behind it
  was drawn as 4,096 single pixels, ten times a second; now it is done in one go and looks the same. A picture
  takes about 0.7 instead of 1.25 million instructions, counted on a computer.
- **The screen is redrawn 25 times a second at most.** The main screen was drawn at every reading of the sensor, some 35
  times a second in a session, though most of these pictures were the same as the one before. Keys, messages and
  symbols show at once as before. The control core is busy for 36 instead of 46 % of the time in a heavy session,
  calculated on a computer.
- **A recording's waiting rows go to the card before another file gets it,** so that fewer are lost on a very
  slow card. A normal card lost none before either.
- **The screen goes on while a file is written.** The SD card and the screen share their wires, and the screen
  stood still until the whole file was written: about 0.15 s every 15 s of a recording, and 0.5 to 1 s for
  every changed setting. Now they take turns, and it stands still for about 0.1 s. A save takes about a fifth
  longer for that. On a slow card, and where somebody waits for it (`configSave`, the end of a recording, a
  restart), it does not, and the screen waits as before: a client's `stop` behind it comes 0.01 s later at most.
  Calculated with the firmware's own code on a computer; not yet tried on a device
  ([doc/Configuration.md](doc/Configuration.md#writing-to-the-sd-card)).
- **Recordings hold the settings they were made with** (names in the `events` column,
  [doc/Configuration.md](doc/Configuration.md)), every change while they run, and the plugins that were
  loaded. Numbers and on/off only: no Wi-Fi name, password or other text. The columns are the same, and
  older tools skip the new names.
- **The replay needs only the recording.** The replay page no longer takes a config.json. A recording made
  before 2.1.3 still opens there, with the default settings and a note; `replay.py` takes its config.json as
  before. A setting changed during the recording is replayed from its row on.
- **Recording downloads are faster** (web page and `tools/recording_download.py`). The device searched the
  card for the recording again for every 2 KB: with 30 recordings on it that made 17 card reads for one piece,
  with 100 it made 44 (counted on a computer, with the same file system code). Now the file stays open, and it
  goes out in packed pieces of 4 KB, about 30 % of its size. Not yet timed on a device. For apps: `logGet`
  with `"binary"` and `"deflate"` ([doc/WebSocket.md](doc/WebSocket.md#logget)).
- **Updates erase the flash in blocks of 64 KB,** which the chip does several times as fast as the same room
  in pieces of 4 KB: about 4 seconds of erasing for this firmware instead of 18 (typical chip data, not
  measured). Update via Internet erases the room for the image before it downloads: the progress stands
  still for those seconds and then runs through. An update from the web page erases a block ahead of the
  pieces, and takes about 15 seconds for the file instead of 30. While a block is erased the whole device
  stands still for about 0.15 s, where it was 0.05 s at every piece; the motor is off then and nothing can
  start it. As before, only the partition that does not run is written, and the device starts from it only
  once the whole image is checked. It shows at the update after this one, because the version that runs
  does the updating. Not yet tried on a device
  ([doc/WebSocket.md](doc/WebSocket.md#firmwareinfo), "What stands still").
- **Web page, new look:** flat, with colour only for data and warnings, and far fewer words. A setting's help
  is behind a "?". On a phone, dialogs and the recordings and plugins lists fit the screen, and STOP stays
  whole when the phone is held sideways. No control does anything else than before.
- **Web page, Install a file** (Plugins, and Device > Firmware): a box to drop the file on, or to tap to choose one.
- **The page says when a setting is in use but not saved,** and which values the device did not take.
- **Update via Internet** refuses firmware of another project, or more than fits, before it erases anything,
  gives up when the server is silent for 20 seconds, and checks that the server's certificate is for its own
  name.
- **A toy that pairs when the list is full** replaces the oldest one that is not connected, not simply the
  oldest.

### Fixed

What is told in the past tense went wrong up to 2.1.2 and is fixed.

**Limit, pauses and detection**
- Clench Boost with Detection Mode Series or Rhythmic Only could keep the motor off for good after a lasting
  rise of the resting pressure (air added). The boost now ends when a clench has lasted Sustained Fallback.
- A plugin that raised the limit also raised Arousal Gate, so no orgasm was reported. Series Gate now also
  counts a motor that a plugin runs.
- Depletion with Motor Min Speed 0 stopped at the limit without counting a denial or making a pause.
- Cooldown Jitter gave the same pauses in the same order after every start. It is random again.
- Vibration Mode, Motor Min Speed and Motor Max Speed changed during a session count at once.
- Calibrate Limit warns "! Squeezes do not count" when `arousal_peak_min_amplitude` is set above your squeeze.
- The texts about Sustained Fallback said too much: at the default Arousal Gate of 70 % a clench that is only
  held is not reported. The detector works as before.

**Screen and buttons**
- After one turn of the knob in automatic mode the message with the limit stayed on the main screen for good, over
  the pressure and the count, once the device had been on for 49.7 days.
- A language file of one's own with a wrong `%` part in a text (`%s` for `%d`) crashed the device at that text, again
  after every restart. Such a text is now left out, and English shows.
- The Arousal Chart drew its line too low when the arousal was more than about nine times the limit.
- The main screen follows the pressure while the motor is off, and shows messages at once.
- While the controls are locked, the button labels read LOCKED and messages close by themselves after 5
  seconds.
- In plugin control the right button reads MANUAL, which is what it does.
- The arousal bar stays full at high arousal. It started again from the left.
- Going back through more than ten menus could open the wrong one.
- The Wi-Fi symbol shows the signal again, and the Bluetooth icon whether Bluetooth really runs. If Bluetooth
  cannot start, the screen says why and the setting stays off.
- A plugin's errors are shown at most every 10 seconds. Fifty a second made the menus unusable.
- Long setting titles move through their bar, large numbers are shown whole, speeds also in percent.
- UI Settings > Language: changing it twice crashed the device, and opening it could take nearly all memory.
- Opening UI Settings > Language held up the control loop and the STOP button while it wrote a line to the
  console for every file on the card: 0.3 seconds with 30 recordings, over 2 with 300. Now 0.1 to 0.2
  (calculated with the firmware's own code on a computer).

**SD card and settings**
- Changing the update address or a certificate path while another part of the firmware read it could crash the
  device. Never seen on one.
- "Saved!" was shown although the setting could not be written. The screen now says "Not saved: check the SD
  card."
- A card taken out while the device runs is noticed at the next write.
- A new card gets a `config.json` with the defaults.
- The first start after an update from 2.0.x or 2.1.0 could save half-read settings, or halt.
- A recording asked for by an app while an automatic one ran could end by itself.
- `.BIN` files are found, and screenshots made before the clock is set no longer replace each other.
- Help texts corrected; [doc/Configuration.md](doc/Configuration.md) now has every setting.

**Wi-Fi and network**
- The device tries again for as long as Wi-Fi is on. It gave up after five tries, and the control page stayed
  away until a restart. A device that started while the router was off now gets its control page too.
- With several access points it joins the strongest one, not the first it finds. It still does not change over
  while the link holds.
- The clock was set by the time server half a minute after the start at the earliest, and up to two and a
  half minutes after a network that came later. The time server is now asked when the network is there: within
  5 seconds. A recording or a screenshot made before that has no date in its name.
- The web page stayed on "connecting" on iPhones when the device's address had 20 characters or more.
- Names of 32 characters and keys of 64 hex digits lost their last character.
- Networking > Connect to ... says why it failed, for example "Wrong password?" or "Network not found.", and
  the row always does what it says. Enable WiFi connects without a restart, and says so when there is too
  little memory.
- Use SSL without a certificate left no web page, without a word. The setting is refused without its files,
  and the screen says so if HTTPS cannot start.
- A lock text or setting cut inside a special character took every browser offline.

**Web page**
- Every new tab read the descriptions of all settings again, over a second on Phone Link. The browser now
  keeps them until the firmware changes.
- Over weak Wi-Fi the page did not arrive: a load was cut off after 2 seconds, and one lost packet alone
  takes 1.5. A load now has up to 8 seconds while it keeps nobody waiting: no other page or app connected, no
  phone. When somebody connects meanwhile, the load ends as before (2 seconds after its start, or at once
  when they are over), so a STOP from a page or an app never waits longer for a page load than it did.
  Calculated with the firmware's own code on a computer: the page then arrives with round trips of up to
  0.5 s, or 0.4 s and a lost packet (0.1 s, or 0.02 s and a lost packet, before). A browser that opens a
  second connection of its own gets the 2 seconds only, as before. Not yet tried on a device.
- Tall clenches were cut off in the charts, by up to 28 %. Gaps without readings were drawn as a straight
  line.
- Denials and rounds have the same numbers everywhere, and the session time says when the page missed a part.
- A recording just made could be missing from the list. All are listed now, newest first.
- Stop in the calibration missed about half of all mouse clicks.
- The mouse wheel changed a number box that had the focus.
- Settings typed while a save was under way were lost, and so were quick taps on − and + over a slow
  connection.
- It asks before Wi-Fi is turned off: only the device can turn it on again.
- Old figures were shown as if they were live. They are greyed out after 3 seconds without a reading.
- With a fifth page or app open, all of them lost the connection in turn.
- "A firmware update is running" was shown whenever the device was busy, and "Not installed" for a plugin
  whose end the page had not heard.
- It could show the controls unlocked while they were locked.

**Bluetooth and accessories**
- A wired accessory chosen twice got every command twice, and an unknown one was shown as connected.
- Closing or restarting a scan at the moment a toy was found could crash the device.
- An unplugged wired accessory blocked Check for Updates until a restart. The accessories list shows only what
  answers.

**Updates**
- "No updates found." was shown when the online check had failed.
- A broken or oversized answer from the update server could halt the device.
- Check for Updates crashed on version names of 40 characters or more.
- The SD card list shows only firmware for this device.
- `version.txt` on a server of your own may end in a line break.
- A lock set while the Update menu prepared an update could not be taken off, and BACK did nothing.

**Plugins**
- **Time differences in plugins are exact however long the device has been on.** They got coarser with every hour: the Coyote
  driver sent 7 % fewer frames after a day, 22 % after four, and none at all after 24.8 days until a
  restart. Counted with the firmware's own code on a computer.
- Changing the settings of a running plugin could crash the device.
- Removing the plugin that locked the controls unlocks them. Removing one that takes the motor meanwhile stops
  the motor.
- A power cut during an install could lose a plugin kept as a single file in `plugins`.

**Replay page**
- Three texts corrected, and it says when the device would use another value than the one typed.

### For apps and scripts
[doc/WebSocket.md](doc/WebSocket.md) has the details; new members and commands have an entry in
`info.features`. Existing clients keep working, but check these:
- **Limits:** a message may hold 256 values and 16 commands (`too_many_values`, `too_many_commands`). When
  memory is short only its first command runs, and `stop`.
- **`setMode` to plugin control** sets the motor to 0 if no plugin has it.
- **`configSet`** reports what it did not take (`ignored`) and what was not saved (`notSaved`).
  `remote_update_url` is taken only from the device's own page or a program, `use_ssl` only when its files are
  there.
- **`recordingStart`** takes over a running automatic recording and answers with that file. It then runs until
  it is stopped.
- **`pluginInstall`** refuses a file that has its name, version, permissions or warning number twice.
- **`setLock`** is refused during an update; unlocking works.
- **`info`, `pluginList` and `configList`** answer `no_memory` when memory is short. The first two lost memory
  then.
- **`user_stop`** has a new `source`: `"link"`, for a phone that was lost.
- `sdCard` in `getState` turns `false` when a card that was taken out is noticed.
- `knob_light` events no longer push out others, such as denials. A `nonce` comes back as it was sent.
- A reply that the network took only in part is finished, or the connection is closed.
- **`calibrate`** runs the plain Calibrate Limit with `"plain": true` (feature `calibrateLimit`). Without it
  the command is as before.
- New: `firmwareInfo`, `firmwareOnline`, `firmwareUpload`, `pluginConfig`, `pluginConfigSet`; `version` and
  `hasSettings` in `pluginList`; `sensorFault`, `btRunning`, `motorScale`, `motorPulse`, `phoneLink`, `cores`,
  `cpu`, `pluginGapMaxMs` and `pluginGapMaxAt` in `getState`; `motorPulse` in the readings while a plugin pulses the motor; the event `sensor_fault`. A
  recording names the pulses in its `events` column (`pulse=100/50`).
- `tools/recording_download.py --latest` no longer takes a recording made before the clock was set for the
  newest.

### For plugin authors
[doc/PluginHostAPI.md](doc/PluginHostAPI.md) has the details, and now lists the traps of the plugin language.
- **New:** `set_motor_pulse` switches the motor output on and off, 20 to 1000 beats a minute, and
  `get_motor_pulse` reads it. **`end_motor_pulse` leaves the motor steadily on:** for a valve end the session
  instead.
- **New events:** `session_start` when a person starts automatic mode, not when a plugin does; `round_start` when
  automatic mode starts the motor, 0 when it is switched on, 1 after each pause; `knob_turn`, with the steps
  turned, while a plugin has the motor. From rc.4 on.
- **New:** `set_motor_scale` (0 to 100 %) lowers automatic mode's speed for the rest of a session,
  `get_motor_scale` reads it. It can only lower; the limit and every stop work as before.
- **Toy plugins get `mode_set` and `user_stop`,** so that one with a pattern of its own can end it on STOP.
- **`set_motor_speed` and `release_motor_control`** work only for the plugin that has the motor. Ask for it
  first, also in plugin mode set by an app.
- **`delay` waits at most 100 ms.** It held up the whole device, with the motor at its speed.
- **No longer for plugins:** the Wi-Fi password, and changing `remote_update_url`.
- `ble_write` refuses more than 63 bytes; it cut the data and reported success. `ble_subscribe` works for
  every characteristic, not only the first of a service.
- `true` is 1 (it counted as 0). `set_led_color` holds values over 255 at 255.
- Arrays of a plugin's own no longer use up memory or crash the device. A JSON reply nested more than 16
  levels deep is not read.

### For developers
- `eom3k-idf61` is the released build and the default. `eom3k` (ESP-IDF 4.4) is only built by CI, to keep
  merges from upstream working; it cannot detect a sensor fault.
- Only `src/system/motor_output.c` writes the motor. Every build checks it (`tools/motor_owner_check.py`).
- A failed assertion prints an address instead of file and line. The release has the ELF that turns it back.
- Every task names its core: the control loop and the plugin task have core 1, the network side has core 0.
  CI checks it (`tools/task_cores_check.py`), `getState` says it (`cores`, and `pluginGapMaxMs` for how long
  the plugin task waits there), and [doc/IDF61.md](doc/IDF61.md#tasks-and-cores) has what to check at an
  ESP-IDF upgrade.
- The web page's tests are in `web/ui/tests` and run in CI. A release also publishes the phone page that
  matches it ([doc/Building.md](doc/Building.md#the-projects-web-pages)). `tools/ble-phone/ble_check.py`
  checks Phone Link from a computer.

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
