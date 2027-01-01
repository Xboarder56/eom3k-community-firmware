# User guide: what this firmware adds

This guide covers what the community firmware adds to the Edge-o-Matic 3000 or changes, and how to use it.
Setting up and using the device itself is in Maus-Tec's guide
([Edge-o-Matic_UserGuide.pdf](Edge-o-Matic_UserGuide.pdf)).

"Since 2.1.3" marks what needs firmware 2.1.3 or later; your version is under Main Menu > System Info.
Not everything 2.1.3 brings was tried on a device:
[what was tested](changes/2.1.3.md#what-was-tested).

| I want to ... | Read |
|---|---|
| stop the motor, or unlock the controls | [The stop button and the controls lock](#the-stop-button-and-the-controls-lock) |
| understand a message such as "Motor stopped: ..." | [Messages on the screen](#messages-on-the-screen) |
| find a menu or know what a button does | [Finding your way around](#finding-your-way-around) |
| get the device onto Wi-Fi | [Getting a new device onto Wi-Fi](#getting-a-new-device-onto-wi-fi) |
| control the device from a browser | [The control page and apps](#the-control-page-and-apps), and [WebUI.md](WebUI.md) |
| update the firmware, or go back to the version before | [Updates](#updates) |
| set my Arousal Limit | [Arousal Limit](#arousal-limit) and [Calibrate Limit](#calibrate-limit) |
| choose how the motor runs | [Vibration Mode](#vibration-mode) |
| tune the orgasm detection | [How orgasm detection works](#how-orgasm-detection-works) |
| record a session and look at it | [Recording](#recording), and [Replay.md](Replay.md) |
| connect a Bluetooth toy or a wired accessory | [Bluetooth accessories](#bluetooth-accessories) |
| use a phone or computer as a remote, without Wi-Fi | [Bluetooth Remote](#bluetooth-remote-experimental) |
| install, update or set up a plugin | [Plugins](#plugins) |
| prepare a new SD card | [Formatting the SD card](#format-sd-card) |
| dim the screen or change the language | [Screen, language and denial count](#screen-language-and-denial-count) |
| look up one setting, with its range and default | [Configuration.md](Configuration.md) |
| report a problem | [Reporting a problem](#reporting-a-problem) |

## Finding your way around

The small plug on the main screen swells as you squeeze, and bursts at your hardest squeezes. It counts from
the pressure at which your plug rests, so it moves with an inflated plug too (not in 2.1.3 yet: it comes with the
next version).

On the main screen (the one with the arousal bar):

- **Click the knob** to open the **Main Menu** (Edging Settings, Orgasm Detection, UI Settings,
  Networking, Update and more).
- **Left button (MENU)** opens the **Edging Menu**, what you change during a session: Arousal
  Limit, Motor Max Speed, Cooldown Delay, Start/Stop Recording, Arousal Chart, Reset Denial Count,
  Auto CSV Record and Knob Marks.
  **Hold it for half a second** to open the **Main Menu** instead, as a click of the knob does (since
  2.1.3).
- **Middle button (STOP)** stops the motor and switches to manual, as soon as it goes down.
- **Right button (AUTO / MANUAL)** switches between automatic edging and manual control, and from plugin
  control to manual. The motor keeps its speed when you switch to manual, now without a limit: use
  STOP to stop it. (A motor that a plugin switches on and off in pulses goes off, since 2.1.3.) If you
  go back to AUTO before the pause after a stop is over, the motor stays off for the rest of it.
- **Turning the knob** sets the motor speed in manual mode, and the Arousal Limit in automatic
  mode. In plugin control it belongs to the plugin: SeriousKit Pulse changes its rhythm with it, others
  may do nothing. While a plugin pulses the motor, the title is the rhythm ("Plugin 120 BPM").

After automatic mode has stopped the motor at the limit, the title reads **"Paused 3 s"**: the motor
starts again by itself when the time is up (Cooldown Delay plus Cooldown Jitter; a squeeze that takes arousal
over the limit again starts the time anew).

In a menu, BACK goes up one level; hold it to go straight back to the main screen. The other buttons
in menus and settings work the same with a short or a long push; AUTO / MANUAL on the main screen needs
a short one (under half a second). A row that ends in ">" opens a submenu.

Arousal Limit, Motor Max Speed and Cooldown Delay are in both the Edging Menu and Edging Settings:
the same settings, so a change in one shows in the other.

## The stop button and the controls lock

**The middle button (STOP) on the main screen stops the motor**, as soon as it goes down and
however long you hold it, even while a message is showing. The one exception is the controls lock, below. Other buttons only close the message.
After STOP the motor stays off: no plugin can start it until you press another button or turn the knob (since
2.1.3). That press or turn does its normal job, so AUTO starts automatic mode at once.
Each press also sends toys and wired accessories a stop, even if the motor is off already (since
2.1.3): if a toy keeps running, press STOP again.
STOP pressed twice within a second also ends a recording that Auto CSV Record started (since 2.1.3).
A button you catch together with STOP does nothing. Neither does one you let go after the screen has
changed, for example when you press the left and right button together in a menu.

**Controls lock.** A plugin (such as Post-Orgasm Torture) or a WebSocket app can lock the device's
controls. While locked, **all buttons and the knob are ignored, including STOP**. Since 2.1.3 the three
button labels then read **LOCKED**, and messages close by themselves after 5 seconds. To unlock, **hold the left
button (MENU on the main screen, BACK in menus) and the right button together for 5 seconds**.
This always works, whatever locked the device. Switching the device off and on also clears the
lock. Since 2.1.3, turning off the plugin that locked the controls (its "Enable ..." switch on the
control page's Plugins page), or removing it, also unlocks them.

### Messages on the screen

What the device says when it stops the motor by itself, or cannot use the SD card.

**"Pressure sensor fault: motor stopped."** The device could not read the pressure sensor for
about 0.3 s (since 2.1.3, on the ESP-IDF 6.1 build; the 4.4 build cannot detect it). Without
readings arousal cannot rise, so the device would never stop the motor at the limit. It stops
the motor the same way STOP does, in every mode, manual included, and also stops what a plugin
or accessory was driving. A single missed reading changes nothing: the last good one is kept.

- Nothing restarts by itself, also when the sensor works again. Start again as after STOP.
- Until the fault has cleared, automatic mode or a plugin that is started again is stopped again
  at once. Pressing AUTO on the device then shows the message again. The motor in manual mode stays
  yours to set.
- Until then the main screen shows "Pres: --" instead of a pressure.
- The fault clears after about 1 s of good readings in a row.
- Only missed readings in a row count. A sensor that fails now and then, with good readings in
  between (even one in every two or three), never trips the stop: the missed readings are left
  out and the device runs on the good ones. Recordings show those steps as `sensor_fault`.
- If it keeps happening, the sensor or its connection may be faulty: switch the device off and
  on, and [report it](#reporting-a-problem) if it comes back. Recordings mark the steps without a reading
  `sensor_fault`; WebSocket apps get the event `sensor_fault` and `sensorFault` in `getState`.

**"No usable SD card: default settings."** (since 2.1.3) The device found no SD card when it started, or
could not read it. Your settings are on the card, so it runs with
the default ones: check the Arousal Limit (600 by default) and Motor Max Speed before you start. Changes
are lost at the next restart. The card is looked for only at the start: put it in, then switch the device
off and on. A new card that it cannot read can be [formatted in the device](#format-sd-card).

**"Not saved: check the SD card."** (since 2.1.3) A changed setting could not be written to the card: it
was pulled out, is full or is failing. The new value is in use until the next restart. After putting a
card back, switch the device off and on.

**"Motor stopped: the device was busy."** (since 2.1.3) Something held the device up for
5 seconds while its motor was on: a plugin, a failing SD card, or a menu action that took too long.
Meanwhile it could not watch your arousal or read the buttons, so it stopped the motor, the same
way STOP does. The message appears once the device runs again.

- Nothing restarts by itself. Start again as after STOP.
- Only the device's own motor can be stopped while it is held up. A Bluetooth toy or a wired
  accessory keeps its speed until the device runs again, and is then stopped too (a Mercury 1000 that watches
  its cable stops by itself after 5 seconds). If it takes long,
  switch the toy off by hand.
- A Wi-Fi drop or reconnect does not cause this.
- If it keeps happening, remove the plugin you added last, or try another SD card, and [report it](#reporting-a-problem).

**"Motor stopped: its plugin is gone."** or **"... its plugin failed."** (since 2.1.3) A plugin was
running the motor and cannot any more: its toy disconnected, or the plugin gave errors for 5 seconds
without setting a speed. The motor stops the same way STOP does. Another toy disconnecting, or
another plugin's error, does not stop it.

## Wi-Fi

### Getting a new device onto Wi-Fi

#### From a phone or computer: WiFi Setup

Since 2.1.3, and **not yet tried on a real device**. A device that never had a network offers this at its first start,
once. Later it is Main Menu > Networking > **WiFi Setup**. It needs the SD card, where the network is saved.

1. Choose SETUP. The device opens a Wi-Fi network of its own, for this setup only, and shows a QR code.
2. Scan the code with the phone's camera and join. Without a camera, or on a computer: turn the knob, and the
   device shows the network's name and password as text.
3. The setup page opens by itself on an iPhone. On Android tap **Sign in to network**. If nothing opens, scan the
   second code the device shows, or open the address below it (with mobile data turned off).
4. Choose your network, type its password and press **Join**. The device tries it, and its screen shows how that ended.
   The phone may lose the device's network meanwhile.
5. Joined: the network is saved, and the device shows the address of the control page and a code that opens it. The phone
   must be back on your own Wi-Fi for that.

Good to know:

- **One network is kept.** When you travel, run WiFi Setup there and again at home. The setup names the network it
  replaces, and replaces it only once the new one has joined. After BACK or a failure the old one stays.
- It does not start while the motor or automatic mode runs, and a motor that starts ends it. It ends by itself after 5
  minutes without a phone, and after 15 in all.
- Bluetooth is off during the setup, and toys are disconnected. It comes back afterwards unless there is too little
  memory, or Bluetooth With WiFi is off.
- The setup's network shows the setup page only, not the control page or your settings. Whoever can read the device's
  screen during the setup can join it.

#### By hand, in config.json

The network's name and password can also go into `config.json` on the SD card. The device then does not offer
WiFi Setup.

1. Turn the device off, take the SD card out and open `config.json` on a computer, in a plain text
   editor. (Since 2.1.3 the first start with a card writes the file. If there is none, make one with just
   the four lines below between `{` and `}`.)
2. Set these, and leave the other lines as they are:

   ```json
   "wifi_ssid": "Name of your network",
   "wifi_key": "its password",
   "wifi_on": true,
   "bt_on": false
   ```

   Every line but the last in the file ends in a comma. A `"` or `\` in the name or password needs a
   `\` before it.
3. Put the card back while the device is off, and turn it on. It joins the network while you can
   already use it (since 2.1.3 the start does not wait for that). The Wi-Fi symbol at the top of the
   screen is a cross until the network is joined, which usually takes a few seconds.
4. Main Menu > Networking > **Connection Status** shows "WiFi Connected" and the device's IP address.
   Open `http://eom3k.local/` or `http://<that address>/` in a browser on the same network: that is
   the control page. From there you can change the name and password later (Settings > Networking).

#### Either way

The network must be a 2.4 GHz one. Networking > **Enable WiFi** turns Wi-Fi off and on. Wi-Fi and Bluetooth can be
on together if there is enough free memory (since 2.1.3 on a new device; on one set up before, turn on Bluetooth With
WiFi on the control page: Settings > Advanced > Networking).

### Which Wi-Fi networks work

The device needs a 2.4 GHz network with WPA2 or WPA3, or one without a password (since 2.1.3).
**Old networks with WEP or only WPA (WPA1) are not supported**, nor are ones that ask for a user name or
show a login page in the browser. The name can have up to 32 bytes (accented letters
and emoji take more than one) and the password up to 63 characters; a WPA2 key of 64 hex digits
works too.

**A network without a password:** leave the password (`wifi_key`) empty; on the web page, Settings >
WiFi Password > **No password**, then Save and restart. **Think twice: the control page and the
WebSocket have no password of their own, so on an open network anyone nearby can open them, run the
motor, change every setting and read what they show.** Nothing sent over such a network is encrypted
either. With a password set, the device never joins an open or weaker network of the same name.

When Networking > **Connect to ...** fails it says why (since 2.1.3):

| Message | Meaning |
|---|---|
| Wrong password? | The network is there, but the password did not work. A very weak signal can look the same. |
| Network not found. | No 2.4 GHz network of this name in range. Names are case-sensitive. |
| The network needs a password. | No password is set, but the network has one. |
| Network has no WPA2 or WPA3. | A password is set, but the network is open, or uses WEP or WPA1. |
| No connection yet, still trying. | It took longer than 30 seconds, for instance because the router gave no address. |

After any of these the device goes on trying by itself (next section). Somewhere else than your network is? Use
[WiFi Setup](#from-a-phone-or-computer-wifi-setup).

### Wi-Fi reconnects by itself

When the device is switched on it joins the network in the background (since 2.1.3): the main screen,
the knob and the buttons work at once, also when the router is off. The Wi-Fi symbol at the top is a
cross until the network is joined; the control page, the `.local` name and everything else that needs
the network (Check for Updates, Update Plugins, a plugin that talks to a lock or a server) work from
then on. Before, the device stood still on its start screen until the network was there, for up to 30
seconds.

When the Wi-Fi network goes away (a router restart, out of range) the device tries again by
itself for as long as Enable WiFi is on: a few times at once, then every 5 s, 10 s, 20 s, 40 s and
from then on every minute. When it is back, the control page and the `.local` name work again
without a restart. To stop the attempts, turn Networking > **Enable WiFi** off; turning it on
starts connecting at once, without waiting on the device. Networking > **Disconnect** (shown while
connected) keeps the device off the network until you connect again or restart it.

With several access points (a mesh, repeaters) under one name the device joins the strongest one, at
every connect and reconnect (since 2.1.3; before, the first one it found). It does not change over
while the link holds, even if another one is stronger by then.

<a name="apps-and-the-websocket-api"></a>

## The control page and apps

The device has its own control page: open `http://<device address>/` (for example
`http://eom3k.local/`) in a browser on the same network. It shows the live readings, sets the
mode, the motor and every setting, starts recordings and downloads them, installs plugins, and has
a STOP button on every page. Its Orgasm button (Live page) switches to manual mode and runs the
motor at Motor Max Speed with one click. While the device's buttons are locked, the page's
controls that change the device are off too, except STOP; Unlock is on its Device page. No password: anyone on your network can open it,
and on a Wi-Fi network without a password anyone nearby. See
[WebUI.md](WebUI.md).

**STOP on the page (or an app's `stop` command)** switches to manual mode, turns the motor off and
**holds it off**: plugins cannot start the motor again until you do something yourself (press a
button other than STOP or turn the knob on the device, choose Automatic, or set a speed). Since 2.1.3 the
device's own STOP button does the same. A recording keeps running. The hold is not saved:
after a restart the device starts in manual mode with the motor off anyway.

More about the page's STOP, and what it cannot do: [WebUI.md](WebUI.md#stop).

If you use an app or script that talks to the device over Wi-Fi, the commands and events it can
use are in [WebSocket.md](WebSocket.md).

### Remote Console

**Networking > Remote Console** (off by default) lets a program on your network run a few
read-only console commands over the WebSocket: list the SD card, read small text files on it,
show the settings, tasks and memory. It can't change anything. Writing files, changing settings,
restarting and the internal I2C commands are all refused.

- It can only be turned on **at the device**: in this menu, or with `"remote_console_enabled": true`
  in `config.json` on the SD card. An app can't turn it on, and neither can a plugin.
- While it is on, **anyone on your network can read the text files on the SD card** (32 KB or
  smaller), because the WebSocket has no password. The Wi-Fi password is always hidden, and the
  HTTPS key file and non-text files are never sent.
- Leave it off unless you need it. Details: [Configuration.md](Configuration.md), "Remote Console".

## Updates

Main Menu > Update > **Check for Updates**

The device looks for a newer version online (Wi-Fi must be connected: just after switching on, wait
until the Wi-Fi symbol is no longer a cross) and for firmware files
(`.bin` or `.BIN`) at the top of the SD card; only files built for the Edge-o-Matic 3000 are listed. Each one it finds is listed: "Update via Internet" or
"SD: *version*". Choose one to install. The device restarts by itself when the install is done.
If nothing is found you see "No updates found." If the online check failed (no Wi-Fi, no answer) and
there is no file on the card either, you see "Online check failed. None on the SD card."

Before it checks, the device stops the motor, switches to manual, disconnects any Bluetooth
accessories (see [Bluetooth accessories](#bluetooth-accessories)), saves and ends any running
recording, and pauses Bluetooth. Bluetooth starts again when you leave the Update menu.

If an install fails you see "Failed: ..." and can retry, or press BACK to carry on with the
version you have.

### From the control page

Since 2.1.3. Open the control page (see [Getting a new device onto Wi-Fi](#getting-a-new-device-onto-wi-fi)) > Device > Firmware:

- **Check for updates**, then **Update**: the device downloads and installs the new version itself.
- **Install a file**: sends a firmware file (`eom3k-firmware-….bin`) from your computer or phone.
  Keep the page open until the device restarts.

It takes about a minute. Do not switch the device off. It does the same as the Update menu first: toys
are disconnected (connect them again afterwards), and the motor stays off all the while. But it never ends
a session or a recording for you: stop them first, and unlock the controls. The
page then says whether the new version runs. If anything goes wrong on the way, the version you have goes on
running. An older version can be installed too, with a warning.

There is no password: anyone who can open your control page can do this. Behind a reverse proxy that does not pass on
the address the page was opened at, the page says what to do.

### Updating the plugins

Main Menu > Update > **Update Plugins** (since 2.1.3; Wi-Fi must be connected)

The device reads the project's list of plugins on GitHub and shows which of the installed ones have a newer
version. Select a plugin to see its old and new version; **Update now** updates them all. A plugin
with a "!" is not updated here; select it to see why:

- **"asks for more"**: the new version wants a permission the installed one does not have, for example the
  network. **"has a new warning"**: there is something to read first. Update it on the
  [web page](WebUI.md#browse-plugins), which shows it. A plugin that was installed before 2.1.3 and comes with a
  warning is always one of these the first time.
- **"needs firmware"**: update the firmware first.

It never ends a session or a recording: stop them first, it says so. As Check for Updates does, it disconnects
Bluetooth accessories and pauses Bluetooth until you leave the menu, and nothing can start the motor
meanwhile. A new version runs at once if it can, otherwise after a restart (**Restart now** is then in the
list). Settings stay, and a plugin that is turned off stays off. If the power or the network goes in the middle, each
plugin is either the old version or the new one; start it again to do the rest.

"Low memory" means that there was no room for the secure connection: restart and try again, or use the web page.

### Automatic rollback

After a new version starts for the first time, **leave the device on for 30 seconds**. Once it
has run normally for 30 seconds it keeps the new version. If it is switched off, or crashes and
restarts, before then, it goes back to the version it had before. You can then simply install the
update again.

**The screen is frozen?** Unplug the device, wait 10 seconds and plug it back in. It then starts the version it
had before.

**Exception:** a device last flashed over USB (or at the factory) with stock 2.0.0 or older does not go back by
itself. Only a flash over USB writes the part that goes back (the bootloader); updates from the menu or the SD
card do not change it. Keep the firmware file of the version you have on the SD card before you update.

<a name="update-channels-joining-or-leaving-the-test-channel"></a>

### Update channels: joining or leaving the beta channel

**Beta Updates** joins and leaves the beta channel (since 2.1.3): Main Menu > Update > Beta Updates on the
device, or Device > Firmware > Beta updates on the control page. Both are the same switch, and it is off
unless you turn it on. Then use Check for Updates as usual.

There are two channels:

- **Stable** (the default): releases only.
- **Beta** (up to 2.1.3-rc.4 called the test channel): every test build, release candidate and release. Test builds are for trying out new features
  before a release; they may have problems.

Behind the switch is the `remote_update_url` setting. With an address of your own there, or an empty one
(online updates are off), Beta Updates cannot be changed and says why, so that it does not overwrite yours. To
change the address itself, or the channel before 2.1.3, edit `config.json` on the SD card and restart the
device, or use the control page: Settings > Advanced > Update > Update Channel URL:

- Join the beta channel:
  `"remote_update_url": "https://xboarder56.github.io/eom3k-community-firmware/firmware/beta"`
- Go back to stable:
  `"remote_update_url": "https://xboarder56.github.io/eom3k-community-firmware/firmware"`, or remove the line.

Up to 2.1.3-rc.4 the address was `https://xboarder56.github.io/eom3k-community-firmware` (and `.../test`), and
before 2.1.1 `https://xboarder56.github.io/edge-o-matic-3000`. The firmware changes a `config.json` that still
holds one of them to the new address by itself, on the same channel. A device with older firmware finds
2.1.3 at the old address, installs it, and gets everything after it from the new one.

A device that is running a test build is not offered an
older stable release after going back to the stable channel; it is offered the next release when
it comes out. Channels only move forward: you will not be offered a version older than the one
you have.

## Edging Settings

Main Menu > Edging Settings. The first screen holds what is changed most; three submenus hold the
rest:

- Arousal Limit, Motor Max Speed, Calibrate Limit, Cooldown Delay, Vibration Mode, Inflation Target
- **Motor & Cooldown >**: Motor Min Speed, Motor Ramp Time, Cooldown Jitter, Arousal Hold-Off
- **Arousal Tuning >**: Early Stop, Clench Boost, Boost Amount, Arousal Decay Rate, Limit Floor
- **Sensor & Scaling >**: Limit Scaling, Set Reference, Sensor Sensitivity

### Arousal Limit

Main Menu > Edging Settings > **Arousal Limit** (also the first row of the Edging Menu)

The arousal level at which the motor stops (a denial). Lower stops sooner. The menu goes up to
2048; a value below 10 works as 10. In automatic mode you can also turn the knob on the main
screen to change it, from 10 to 2048. A higher value set in `config.json` (up to 65535) is not
raised further by the knob, and stays as it is until you turn the knob down.

### Vibration Mode

Main Menu > Edging Settings > **Vibration Mode**

How the motor runs in automatic mode, between Motor Min Speed and Motor Max Speed:

- **Ramp/Stop** (the default): speeds up slowly and stops at the Arousal Limit.
- **Depletion**: speeds up too, but eases off as arousal rises.
- **Enhancement**: speeds up with arousal. **It does not stop at the limit.**
- **Pattern**: a smooth wave, 10 seconds long.
- **Tide, Staircase, Heartbeat, Surge** (since 2.1.3, experimental): slow swells; twelve steps, four up and
  one back; a double pulse that gets faster; a low hum with bursts at random. They stop at the limit like
  Ramp/Stop. Heartbeat and Surge change speed fast, which can make the device stop sooner.

**Motor Ramp Time 0** (Motor & Cooldown) means full speed at once, at the start and after every pause (since
2.1.3; before, the motor stayed at Motor Min Speed). Details: [Configuration.md](Configuration.md).

### Calibrate Limit

Main Menu > Edging Settings > **Calibrate Limit** (below Motor Max Speed)

How big a squeeze looks to the device depends on you, the plug, how far it is inflated and the
sensor sensitivity. Calibrate Limit measures your resting pressure and three squeezes and
suggests an Arousal Limit. **Nothing changes unless you press APPLY at the end.**

Before you start: be in manual mode with the motor off (pressing STOP on the main screen does
both), and wear the plug as you would in a session. Otherwise you see "Switch to manual first."
or "Turn the motor off first."

BACK leaves at any step and changes nothing. The screens are:

1. **Start.** Explains what will happen. Press START.
2. **1/3 Rest.** Stay relaxed for 8 seconds while a bar fills.
3. **2/3 Squeeze 1 of 3** (then 2 and 3). Squeeze firmly, then let go. "Rise" shows how big the
   squeeze is right now and how big it needs to be to count. Each squeeze must come within
   15 seconds.
4. **3/3 Motor check** (optional). RUN turns the motor on for 3 seconds at your Motor Max Speed
   to see how much it disturbs the sensor; SKIP leaves it out. While the motor runs, **any
   button stops it**, even when a message is showing on the screen. The motor never starts
   unless you press RUN.
5. **Result.** Turn the knob to see the whole list. "Suggested limit" is the new value and
   "Limit now" is the current one. **APPLY** sets and saves the suggested limit, and takes you
   back to Edging Settings with the message "Arousal Limit set to *N*." BACK keeps your current
   limit. If Limit Scaling was turned on since the measurement, APPLY changes nothing and says so: calibrate
   again.

Warnings that may appear on the result screen:

- "! Squeezes do not count": `arousal_peak_min_amplitude` (config file or web page only) is set higher
  than your squeeze. Such squeezes add nothing to arousal, so the motor would never stop, whatever
  the limit. Lower it or set it to 0.
- "! Sensor near its top": your squeezes nearly reach the top of the sensor's range. Let a little
  air out of the plug, or lower Sensor Sensitivity.
- "! Noise high for limit": the sensor reading is unsteady compared with the suggested limit, so
  small movements could add arousal.
- "! Detector not idle": the orgasm detector did not settle while you were at rest (see
  [Auto Re-zero](#auto-re-zero)).

If something goes wrong (no squeeze within 15 seconds, a squeeze not let go, the mode changed),
the screen says "Calibration stopped.", why, and "Nothing was changed."

The suggestion is a starting point, not a measurement of your edge. Adjust from there with the
knob. The squeezes during calibration are real squeezes to the rest of the device: arousal rises
and plugins see them.

**From the web page** (*2.1.3*): the Live page's **Calibrate Limit** section (folded, under the chart)
runs the same steps, without the motor check. The device shows them on its screen too. **Stop** on the
page, or any button on the device, ends it. At the end the page shows "Suggested limit" with the
limit now, and any warning. **Apply** sets and saves it, like APPLY on the device, which works as well.
Discard, or closing the page, changes nothing. It cannot start during a session, with the motor on, or
while the buttons are locked.

#### Limit Scaling (pressure calibration)

Main Menu > Edging Settings > Sensor & Scaling > **Limit Scaling**. Off by default; with
it off, nothing above changes.

With Limit Scaling on, Calibrate Limit does not suggest a new limit. It measures how hard you
clench today (20 seconds at rest, then three firm clenches; the motor stays off and there is no
motor check) and scales your Arousal Limit by how that compares with your reference clench. **Any
button stops it** while it measures. Clench once when the screen says "Clench now" and let go,
then relax until it asks again: clenches closer than 2 seconds apart are not counted ("Too
fast"). After three such runs, or one that lasts 15 seconds, the calibration stops and the old
one stays. The result screen shows "Scale x*N*", what your limit now
acts as, your clench and the reference. **APPLY** keeps it (and saves); the first one you apply
becomes the reference. If the screen says "! Not used: ..." (sensor top, too small, too noisy,
uneven, or a scale outside x0.5 to x2), APPLY is not offered and the last good calibration stays.

**Set Reference** (below Limit Scaling) makes your last clench the reference, so the scale is x1
again: use it after you set a new Arousal Limit. The scale is kept across restarts.

**From the web page:** with Limit Scaling on, the Live page's Calibrate Limit section runs the
same calibration. It lists what has to hold first (manual mode, motor off, the buttons unlocked), and while
it measures it shows the step, the device's prompt ("Clench now", "Relax", "Too fast") and a bar
with your clench against the rise that counts. The device shows it on its screen at the same time,
and any button there stops it. The result shows the same values as the device's screen, with the
reason if it is not used; **Use this adjustment** and **Make this my reference** each ask before they change anything,
and **Stop** ends the measurement at any time. Details,
including what plugins see: [Configuration.md](Configuration.md), "Pressure calibration".

### Inflation check

Main Menu > Edging Settings > **Inflation Target** (below Vibration Mode). Off by default.

How hard a squeeze looks to the device depends on how far the plug is inflated, so the same
Arousal Limit means something different on a day you pump it more. The inflation check helps you
inflate to the same level each time. Pick a target (50 % to 95 %, or "Off"); the main screen then
shows, next to the icons at the top, your **resting pressure** as a percentage of the sensor's
range and a mark:

- a check: within 2 points of the target (78 % for a target of 80 % is fine);
- an arrow up: below it, inflate a little;
- an arrow down: above it, let a little air out.

It is read only while the motor is off: in manual mode with the motor off, in automatic mode
before the motor starts, and in the pause after a stop. While the motor runs (and for a second
after it stops) the reading and the mark are hidden, because the vibration raises the pressure a
little. Sit still and relaxed when you read it: a squeeze raises it like any pressure. The
reading is smoothed over about two seconds. To find your target, inflate as you like it, read the
percentage (any target shows it), and set that.

It only shows; it changes nothing about edging. If Limit Scaling is on, run **Calibrate Limit**
and press **APPLY** after you change the target or the inflation, so the scale matches the new
inflation. The control page shows the same reading on its Live page. A target that is not one of
the choices (set in `config.json` or from the control page, 78 say) shows as an extra row "Keep
78%".

### Early Stop

Main Menu > Edging Settings > Arousal Tuning > **Early Stop** (off by default)

Normally a squeeze is counted when it peaks and the pressure starts to fall, so the motor stops
at the top of the squeeze that crosses the limit. With Early Stop on, the motor stops as soon as
the squeeze in progress would take arousal over the limit, a fraction of a second sooner. Expect
stops to come sooner and possibly a few more denials (for squeezes that would only just have been
let through). It has not yet been tried on a person; see [Configuration.md](Configuration.md#early-stop-arousal_early_stop).

## Orgasm Detection

Main Menu > Orgasm Detection: Detection Armed, Detection Mode, Sustained Threshold and Arousal
Gate, then **Rhythm Rule >**, **Long Clench Rule >**, **Extras >** and **Series (exp.) >**.

### How orgasm detection works

**The idea.** The detector watches the pressure for an actual orgasm. It first waits for a
**clench**: the pressure rises a set amount above your resting pressure (Sustained Threshold),
once arousal is high enough (Arousal Gate). From there, one of two rules reports an orgasm:

- **The rhythm rule:** a series of contractions, evenly spaced (Rhythm Interval Min to Max apart,
  no more uneven than Rhythm Variance). After Rhythmic Min Peaks of them, it reports an orgasm.
- **The long-clench rule (Sustained Fallback):** the clench has lasted Sustained Fallback (5 s)
  without letting go for longer than Sustained Dropout, and arousal is still at Arousal Gate. While
  you only hold, arousal fades, so **at the default gate of 70 % a clench that is simply held is not
  reported**. A gate of 10 to 20 %, or Clench Boost, makes it report; see
  [Configuration.md](Configuration.md#the-long-clench-rule-and-the-arousal-gate).

An optional third rule, the **relaxation rule** (Relax Gate, off by default, for testing), makes
the rhythm rule stricter: a contraction counts only if the pressure came back down near your
resting pressure since the one before. A held clench with small wobbles then no longer passes as
a rhythm; a real series of contractions, which relax in between, still does.

**Episode Tracking** (off by default, for testing) helps when real contractions are missed. A slow
rise of the resting pressure just before the edge can lift the detector's idea of rest, so that
contractions that follow no longer reach Sustained Threshold above it; the clench then ends after
Sustained Dropout and the count starts again before Rhythmic Min Peaks is reached. With Episode
Tracking on:

- the clench also lasts while contractions keep coming: each new rise of at least Peak Min
  Amplitude above the low point before it counts, if it comes within Sustained Dropout;
- the contraction that starts the clench is counted toward the rhythm (normally it is not);
- the long-clench rule still needs a held clench: time kept going by contractions alone does not
  count toward Sustained Fallback.

Expect more orgasm reports, also for a deliberate hold with wobbles in it (combine it with Relax
Gate to avoid that) and, as without it, for a deliberate train of squeezes. Clench Boost
applies for as long as the longer clench lasts. Tested in simulation on one person's recordings
only; see [Configuration.md](Configuration.md#episode-tracking-od_episode_tracking).

**Series (experimental).** Detection Mode "Series (exp.)" reports only a series of short
contractions with the pressure relaxing in between: Rhythmic Min Peaks of them, each Rhythm
Interval Min to Max after the one before, each narrower than Series Max Width. A held clench, a
long hold and single firm clenches are not reported, and contractions on top of a held clench still
count. A quick run of deliberate squeezes about a second apart **is** reported (Series Gate
stops that at rest and in manual mode, not while automatic mode or a plugin runs the motor). It only changes the orgasm report; it never stops the
motor. Its values come from the existing settings and published measurements, not from anyone's
recordings; see [Configuration.md](Configuration.md#series-mode-od_mode-3-experimental).

After a report the detector waits until the pressure has been back near rest for Recovery Time,
then watches again.

**What it does not do.** It does **not** decide when the motor stops for a denial. That is arousal
against the Arousal Limit (Edging Settings), and it works the same whether the detector sees
anything or not.

**What it does affect:**

- **Reports.** "Edge" when a clench starts and "orgasm" when one is detected: in the `events`
  column of recordings, to plugins (`edge_start`, `orgasm_start`), and to WebSocket apps. Plugins
  can act on them, for example to change what happens after an orgasm; the firmware itself does
  nothing more. With Detection Armed off nothing is reported, but the detector's columns are
  still recorded.
- **Clench Boost** (Edging Settings > Arousal Tuning), if you turn it on: while the detector sees a clench (or a rhythm
  starting), arousal goes up faster, so a clench brings the stop sooner. This is the only way the
  detector can affect the motor.

**The settings**, Main Menu > Orgasm Detection, in the order the menu has them:

| Menu item | Config key | Default | What it does | When to change it |
|---|---|---|---|---|
| ***Start here*** | | | | |
| Detection Armed | `od_detection_armed` | On | Send the edge and orgasm reports. | Off to only record what the detector does, without plugins or apps reacting. |
| Detection Mode | `od_mode` | Auto | Auto uses both rules; Rhythmic Only and Sustained Only use one. Series (exp.) only reports a series of short contractions that relax in between (experimental, see below). | Sustained Only if your contractions are never regular; Rhythmic Only if long holds give false reports; Series to test it. |
| Sustained Threshold | `od_sustained_threshold` | 200 | How far above rest the pressure must rise to count as a clench. | Higher if ordinary squeezes start a clench; lower if your clenches are weak. |
| Arousal Gate | `od_arousal_gate_percent` | 70 % | Watch for a clench only once arousal is this share of the Arousal Limit and report a long clench only if it still is after Sustained Fallback (half of it for a report by rhythm or series). A plugin that raises the limit does not raise this gate. | Lower if real orgasms come at low arousal; 0 to always watch. |
| ***Rhythm Rule >*** | | | | |
| Rhythmic Min Peaks | `od_rhythmic_min_peaks` | 4 | Contractions in a regular series before an orgasm is reported (2 to 8; the rhythm rule needs at least 3, so 2 works as 3 there). | Higher for fewer false reports, at the cost of a later report. |
| Peak Min Amplitude | `od_peak_min_amplitude` | 40 | The smallest rise that counts as one contraction. | Lower if contractions are missed; higher if noise counts. |
| Rhythm Interval Min | `od_rhythmic_interval_min_ms` | 500 ms | The shortest time between two contractions. Not above the Max: the menu then lowers it to the Max and says so. | Rarely. |
| Rhythm Interval Max | `od_rhythmic_interval_max_ms` | 1200 ms | The longest time between two contractions. | Higher if your contractions are slower (see the example below). |
| Rhythm Variance | `od_rhythmic_interval_variance_ms` | 200 ms | How uneven the spacing may be (standard deviation). | Higher if your rhythm is less regular. |
| Rhythm Timeout | `od_rhythmic_timeout_ms` | 1500 ms | No contraction for this long: the series is over. | Higher together with Rhythm Interval Max. |
| ***Long Clench Rule >*** | | | | |
| Sustained Fallback | `od_sustained_fallback_ms` | 5000 ms | A clench this long is reported as an orgasm, if arousal is still at Arousal Gate (at the default gate a steady hold is not). | Higher if long deliberate holds are reported. |
| Sustained Dropout | `od_sustained_dropout_ms` | 500 ms | How long the pressure may dip during the clench without it starting again. | Up to about 1000 ms; see below. |
| ***Extras >*** | | | | |
| Recovery Time | `od_recovery_ms` | 3000 ms | Time back near rest after a report before watching again. | Rarely. |
| Auto Re-zero | `od_auto_rezero_ms` | Off | Take a new, steady resting pressure as rest, so the detector cannot get stuck. | 2 min if the resting pressure drifts up during a session; see below. |
| Relax Gate | `od_relax_gate` | Off | The relaxation rule: a contraction counts only after the pressure came back near rest. | On to test it if long holds are reported as rhythm. |
| Relax Gate Level | `od_relax_gate_counts` | 50 | How near rest the pressure must come, above your resting pressure. | Lower is stricter. |
| Episode Tracking | `od_episode_tracking` | Off | Contractions keep a clench going even under the threshold; the first one counts. | On to test it if real contractions are not reported. |
| ***Series (exp.) >*** | | | | |
| Series Min Rise | `od_series_min_rise` | 0 | Series mode only: the smallest rise that counts as a contraction. 0 uses Peak Min Amplitude. | Higher if small movements are counted. |
| Series Max Width | `od_series_max_width_ms` | 1000 ms | Series mode only: a rise wider than this is a squeeze, not a contraction. | Rarely. |
| Series Gate | `od_series_context_gate` | Off | Series mode only: report only while automatic mode or a plugin runs the motor (or did in the last 15 s). | On if quick squeezes at rest are reported. |
| ***In Edging Settings > Arousal Tuning*** (they act on arousal, not on detection) | | | | |
| Clench Boost | `od_clench_arousal_boost` | Off | Add to arousal while a clench is seen. | On if clenching should bring the stop sooner. |
| Boost Amount | `od_clench_arousal_boost_amount` | 5 | How much is added each control step (about 35 a second). | With Boost on, to taste. |
| Arousal Decay Rate | `arousal_decay_rate` | 60 | Not a detector setting: how slowly arousal fades (see [Configuration.md](Configuration.md)). | It changes edging, not detection: rarely. |

Every key, with its range, is also in [Configuration.md](Configuration.md), "Orgasm detector".

> **An example tuned from one real recording**
>
> - Rhythm Interval Max **2000 ms**: the contractions that were reported came 1.0 to 1.6 s apart;
>   the default stops counting at 1.2 s.
> - Rhythm Variance **350 ms**: their spacing varied by about 240 ms (standard deviation), more than
>   the default allows; a held clench in the same recording varied by about 440 ms.
> - Sustained Fallback **8000 ms**: a deliberate hold of a few seconds in that recording no
>   longer counted as an orgasm; the real one was reported by its rhythm.
> - Clench Boost **on**, Boost Amount **5**: a clench brings the stop a little sooner.
>
> The trade-off: an orgasm less regular than that one may be reported late or not at all, and
> deliberate rhythmic squeezing still counts as a rhythm. Start from the defaults and change one
> thing at a time.

**How to check it.** Make a recording (see [Recording](#recording)) and look at the columns
`detect_state` (0 resting, 1 clench, 2 rhythm, 3 orgasm reported), `detect_mode_used` (`R` rhythm
or `S` clench, for the last report), `baseline` (the resting pressure), `sustained_ms`,
`peak_count` and `last_interval_ms` (the time between the last two contractions), and the `edge`
and `orgasm` events. A WebSocket app sees the same live in each reading: `detectState` (`IDLE`,
`SUSTAINED`, `RHYTHMIC`, `DETECTED`), `detectBaseline`, `detectPeakCount`, `detectSustainedMs`,
`detectLastIntervalMs` and `detectMode`.

### Auto Re-zero

Main Menu > Orgasm Detection > Extras > **Auto Re-zero** (after Recovery Time). Choices: Off (default),
1 min, 2 min, 5 min.

The detector measures clenches against your resting pressure. If your resting pressure rises and
stays up (the plug re-inflated, a change of position), every later reading looks like a clench:
the detector reports an orgasm and then gets stuck, reporting nothing more for the rest of the
session. With Auto Re-zero set, once the new level has lasted that long and has been steady for
10 seconds, the detector takes it as the new resting pressure and starts watching again. 2 min is
a good value.

It does not affect the motor or edging, unless Clench Boost is on. Side effect: a very long orgasm whose contractions pause
for about 10 seconds and then resume may be reported twice; a longer time makes that less likely.
If a value that is not one of the choices was set in `config.json`, the list shows an extra row,
"Keep ...", and the value only changes if you pick another row.

### Sustained Dropout

Main Menu > Orgasm Detection > Long Clench Rule > **Sustained Dropout** (default 500 ms)

A clench that lasts 5 seconds (Sustained Fallback) counts as an orgasm if arousal is still at Arousal
Gate (see "How orgasm detection works" above). Sustained Dropout is how
long the pressure may dip during that time without the count starting again.

**Keep it at about 1000 ms or less.** Above that, the gaps between separate squeezes are bridged
too: steady, deliberate squeezing (about one squeeze a second) then counts as one long clench, and
after 5 seconds the detector reports an orgasm that did not happen. This matters if a plugin acts
on orgasm reports, or if Clench Boost is on.

### Clench Boost

Main Menu > Edging Settings > Arousal Tuning > **Clench Boost** (off by default) and **Boost Amount**
(0-50, default 5)

While the detector sees a clench, add to arousal, so a clench brings the stop sooner. Boost Amount
is how much is added each control step (about 35 times a second).

The boost ends once the clench has lasted Sustained Fallback (5 seconds unless you changed it), and
is back for the next clench. Before 2.1.3 it did not end by itself with Detection Mode Rhythmic
Only or Series: when the resting pressure rose and stayed up (air added), the motor stayed off.

## Recording

Recordings are CSV files written to the SD card. They are useful for looking at a session
afterwards, or for tuning your settings.

### Start and stop by hand

Left button (MENU) on the main screen > Edging Menu > **Start Recording** / **Stop Recording**

The menu shows whichever applies. Starting shows "Recording started:" and the file name;
stopping shows "Recording stopped."

### Auto CSV Record

Edging Menu > **Auto CSV Record** (off by default)

With it on, a recording starts each time you switch from manual to automatic, and ends
**three minutes after you return to manual**, so that what happens after the session (an orgasm
can last a couple of minutes) is in the file too. If you go back to automatic within those three
minutes, the same recording carries on. A recording you started yourself is left alone, and
"Stop Recording" ends an automatic one at once.

Since 2.1.3 **pressing STOP twice quickly** (the second press within a second of the first) on the main screen
does the same: the first press stops the motor as always, the second ends the automatic recording. The
screen says "Recording stopped." for two seconds once the file is saved. It also works during the three minutes,
and with the screen dark, where the first press counts too. A recording you or an app started goes on.
With the controls locked STOP does nothing, twice or once. STOP on the web page or in an app never ends a recording.

Otherwise an automatic recording starts and ends without a message; watch for the **record icon** in the
status bar at the top of the screen. A message appears only if something goes wrong (no card, a
write error).

### Knob Marks

Edging Menu > **Knob Marks** (off by default)

With it on, while a recording is running, **a click of the knob on the main screen writes a
mark** into the recording instead of opening the Main Menu. The knob light flashes white briefly
to confirm (not in plugin control). **Hold the knob for half a second** to open the Main Menu.
When no recording is running, a click opens the Main Menu as usual.

Every click writes the same mark; the device does not count clicks. If you want marks to mean
different things, use a number of quick clicks and count them in the file afterwards. A
suggestion:

| Clicks | Meaning |
|---|---|
| 1 | close |
| 2 | late |
| 3 | false |

If a message is on screen, the first click only closes the message and no mark is written.

If the screen is dimmed, off or showing the screensaver, the first press of any button only wakes
it: no mark is written, no menu opens and no message closes. A button pressed together with it does nothing
either. Click again for the mark; a second
click counts however soon it comes (a quick double click wakes the screen and writes one mark).
The exception is the motor stop: the middle button on the main screen stops the motor whether
the screen is lit or not. The knob keeps working too: see [Screen dim and
timeout](#screen-language-and-denial-count).

### The record icon, files and columns

- The **record icon** in the status bar shows while any recording is running.
- Files go in the top folder of the SD card, named by the date and time they started, as the
  device's clock has it: `log-YYYYMMDD-HHMMSS.csv`. The clock is set from the internet once
  Wi-Fi connects (or by an app), which takes a few seconds after switching on; it is UTC unless you set `time_zone` (see
  [Configuration.md](Configuration.md), "Recording names"). Before the clock is set, a file is
  named `log-boot<N>-<seconds>.csv`: the device's start number and the seconds since that start.
- The device keeps up to 15 seconds of readings in memory between writes to the card. **Before
  switching off**, wait for the record icon to go out, or use Stop Recording.

Each row is one control step (about 35 a second). The columns, in short:

- `millis`: time in milliseconds.
- `pressure`, `avg_pressure`: the sensor reading and its average.
- `arousal`, `motor_speed`, `sensitivity_threshold`: arousal, the motor speed and the Arousal
  Limit.
- `detect_state` through `last_interval_ms`: what the orgasm detector is doing.
- `events`: what happened in that step, such as `edge`, `orgasm`, `denial`, `permit`, `mode_manual`,
  `mode_auto`, `mode_plugin`, marks (`mark1` for a knob click), `calibration` (Limit Scaling: a
  calibration was applied), `user_stop` (the STOP button on the device or on the web page ended a
  running session) and `sensor_fault` (since 2.1.3: the pressure sensor gave no reading at that step;
  `pressure` and `avg_pressure` repeat the last good reading). A report by the experimental Series
  detection mode is `orgasm|series`; its `detect_mode_used` is `R`, as for a report by rhythm.
  The first row also says which firmware made the recording. Since 2.1.3 the first rows also hold
  the settings of the session (`set:sensitivity_threshold=600`), and later rows each one you change,
  so the [replay page](Replay.md) needs only this file. No Wi-Fi name or password is in it.
  Every name in this column: [Configuration.md](Configuration.md#automatic-recordings).

## Bluetooth accessories

### Pairing

1. Main Menu > Networking > **Enable Bluetooth**: on. If the device says "Turn WiFi off first.", Bluetooth With
   WiFi is off (control page: Settings > Advanced > Networking).
2. Main Menu > Networking > **Scan for Devices** > **Start Scan...**
3. Choose your accessory from the list. "Connected!" means it is ready.

Only accessories that one of your installed plugins can drive appear in the list.

**On the web page** (*2.1.3*; tried on a device with two Bluetooth toys, not with wired accessories): Device > **Accessories** searches for toys and wired accessories, connects
them, and disconnects toys. Set manual mode with the motor off first: the page does not stop anything for it.

**Two accessories at once:** pair the second one the same way. Pairing a second accessory no
longer disconnects the first.

Pairing, and Networking > **Connect to ...** for Wi-Fi, make the device wait, for up to about
40 seconds. It first stops the motor, the toys already connected and wired accessories, and switches to
manual (toys and accessories since 2.1.3; before, they could keep their speed meanwhile). If anything was
running, the message says "Motor stopped, now in manual." Networking > Accessory Port > **Start Scan...** does the
same, for a few seconds at most. Wi-Fi
reconnecting by itself stops nothing.

To disconnect one: Main Menu > Networking > **Accessories**, choose it (DISC). A wired accessory is listed
there too; unplug it to disconnect it.

**A wired accessory keeps its last speed when the cable comes out: press STOP first.** Only a Mercury 1000
with community firmware that watches the cable stops by itself, 4 to 5 seconds later (since
2.1.3; untested on hardware). No such Mercury firmware is released yet. The scan shows a Mercury with community
firmware as "Mercury 1000", but the first one with that name does not have the stop, so try it once with nothing
attached. After such a stop, plug
the cable in again, press STOP on this device, and start again.

### Turning Bluetooth off, and Check for Updates

(Update Plugins does the same as Check for Updates here.)

Turning Bluetooth off (Networking > Enable Bluetooth) and Check for Updates both **disconnect
your accessories first** (and a phone or computer connected as Bluetooth Remote). You see "Disconnecting
accessories..." for a moment. Losing the
connection is what stops an accessory that runs patterns on its own. If accessories are
connected, the motor, the toys and wired accessories stop and the device switches to manual first,
because edging pauses while it waits.

If an accessory will not disconnect, you see **"Couldn't disconnect accessories. Try again."**
Bluetooth stays on (or the update does not start). Try again; if it keeps happening, switch the
accessory off and retry.

**"No accessory answer. Unplugged? Retry, or BACK to resume."** (since 2.1.3) A wired accessory you connected
from Networking > Accessory Port does not answer the stop that is sent before the update. If you have
unplugged it, choose Check for Updates again: it goes on. If it is still plugged in, switch it off first.

<a name="phone-link-experimental"></a>

### Bluetooth Remote (experimental)

Since 2.1.3. **Experimental: tried with Chrome on a Mac, not yet with an Android phone or on Windows.** Bluetooth Remote lets a paired
phone or computer control the device over Bluetooth, without Wi-Fi, at close range. (It was called Phone Link in the test
versions rc.1 to rc.4.) It needs Bluetooth on, and on the phone or computer the page <https://xboarder56.github.io/eom3k-community-firmware/phone/> in Chrome on Android, or in Chrome or
Edge on a computer (a release candidate has its page at `/phone/test/` instead). No iPhone browser can do it. More about the page: [WebUI.md](WebUI.md#bluetooth-remote).

Below, "phone" stands for the phone or the computer, and on the device's screen "device" does; there the
Edge-o-Matic is called "EOM".

**Know what stops when the phone is lost** (out of range, battery empty, page closed):

- **A speed you set on the phone: the motor stops,** at once or within about 3 s
  (`phone_link_lease_ms`), also when the page goes to the background or the phone's screen goes off.
  The device says "Motor stopped: remote link lost."
- **An automatic session: goes on,** and stops at the Arousal Limit as always.
- **Automatic, then Manual on the phone: the motor runs on** at the speed it had, without a limit, until
  someone stops it. Set the speed on the page once after switching to Manual, or press STOP, before
  you put the phone away.
- **After you have set the speed at the device,** the motor is yours: the phone's loss changes nothing.

Keep the device's own STOP button within reach.

Main Menu > Networking > **Bluetooth Remote**:

- **Enable Remote**: off by default. While it is on, people nearby can see the device's Bluetooth
  name, and one of the three Bluetooth links is kept for the phone: at most two
  accessories connect ("Bluetooth Remote keeps a link free: two toys at most.").
- **Pair a Device...**: for 60 s the device accepts a new phone. On the phone, open the page, tap
  Connect, pick the device and accept the system's pairing request. The device then asks
  **"Allow this device?"**: click the knob or ALLOW within 30 s to allow it; BACK, or no click,
  refuses. A long push does not allow it, nor does one that began before the question. If the controls
  are locked, unlock them first. There is no code: only allow a phone when you have just tapped
  Connect on it. Two can be paired.
- **Devices**: the paired ones, each one by its own Bluetooth name, such as "Kitchen Tablet", if it tells the device;
  else what it is, such as "Mac", "Windows PC" or "Pixel 8", or "Device 1". A Bluetooth sign marks the one
  connected now. The name stays on the device: its screen shows it, the web page does not. Choose one to Forget it (or Forget All). Also forget the device in the phone's Bluetooth
  settings: both sides must forget each other before that phone can pair again.

The Bluetooth icon gets a mark while a phone is connected, and Networking > Connection Status
says "Remote connected". A lock the phone set is released when its link is lost. The STOP button and
the knob work as always: a speed set with the knob takes the motor over from the phone.

## Plugins

Plugins add toys, locks and ways to run a session. A plugin can only do what its file asks for, and the
control page shows that before an install. Updating the installed ones on the device:
[Updating the plugins](#updating-the-plugins).

### Installing plugins from the control page

Since 2.1.3 the control page's Plugins page can show the project's plugins and install one: **Browse
plugins**, **Show**, then **Install** beside the plugin. It needs manual mode with the motor off, and the
internet on the computer or phone you use (the device does not go online). Read what it shows before you
confirm: what the plugin may do, and any warning. Feature plugins usually ship turned off: turn
them on in their settings: open the plugin under **Installed**, on the same page. Later versions: **Update** or **Update all** there, or
[Update Plugins](#updating-the-plugins) on the device. Details: [WebUI.md](WebUI.md#browse-plugins).

### Plugin settings from the control page

Since 2.1.3 a plugin's settings, which Plugin Settings in the Main Menu shows, can also be read and
changed on the control page's Plugins page (and by apps: `pluginConfig`, `pluginConfigSet` in
[WebSocket.md](WebSocket.md)). The same ranges apply as on the device, the values are saved to the
SD card as the device saves them, and a plugin uses a new value the next time it reads the setting.
Text settings, which the device cannot edit (such as a lock plugin's Timer Address (OpenSmartTimer Lock, MagBound Lock)), can be changed there.

- While the controls are locked, the only change taken is turning a plugin off (its "Enable ..."
  switch). A plugin cannot be turned on, or otherwise changed, until the controls are unlocked.
- Changes are taken in automatic mode too, as Plugin Settings on the device are.
- Turning off the plugin that has the motor (the one the control page names while it runs the
  motor), or that pulses it, stops the motor as STOP does, here and in Plugin Settings on the device. Turning off the
  plugin that locked the controls (such as Post-Orgasm Torture) unlocks them, unless something else (an
  app, or another plugin) locked them after it. Turning off any other plugin changes nothing else.
- Plugin settings are not secret: anyone on your network can read them, as everything else the
  page shows. Don't keep a password in one.

### Installing a plugin without a restart

A plugin installed from the control page or an app (`pluginInstall`) is loaded straight away: the
device shows "Plugin installed:", the plugin's name and "Loaded and running" (a new plugin) or
"Replaced and running" (a newer copy of a plugin that was running). Installing is only possible in
manual mode with the motor off. When a running plugin is replaced, its settings menu closes if it
was open, and it starts again from scratch: what it had counted or remembered since start-up is
gone (its saved settings stay).

The message says "Loads at next restart" instead, and the plugin is on the card all the same, when:

- the device is short of memory. A load keeps at least 12 KB free for Wi-Fi, the WebSocket and
  recordings while it runs. What it needs on top of that depends on the plugin: the file's size
  plus three times its largest single function or event. With Wi-Fi on and a recording running
  (about 45 KB free), plugins up to about 15 to 18 KB usually load at once (about 10 KB for one
  with a very large function); larger ones wait for the restart. While a large plugin loads, the
  control page may miss a few readings;
- the plugin being replaced is a driver with an accessory connected, or has locked the controls;
- the file cannot be loaded (the plugin that was running stays) or the device was busy.

Copying a plugin to the card by hand still needs a restart.

### A plugin that stops the device from starting

If the device crashes while it loads a plugin at start-up (or while it loads one just installed),
it turns that plugin off at the next start and shows "Boot failed in plugin:" with the plugin's file. The file on the SD card is
renamed from `.json` to `.off`; nothing is deleted. It does the same if the device is switched off
**twice in a row** while loading the same plugin (a plugin that hangs while loading). To have the
plugin back, install it again or rename the file back. Only loading is watched: a plugin that
crashes later, while it runs, is not turned off. Details: [WebSocket.md](WebSocket.md),
`pluginList`.

<a name="screen-dim-and-timeout"></a>

## Screen, language and denial count

In UI Settings, **Screen Dim Delay** (`screen_dim_seconds`) dims the screen after that many seconds
without a button press or knob turn, and **Screen Timeout** (`screen_timeout_seconds`) then turns it
off, or shows the screensaver if that is on. 0 turns either off; both are 0 (off) unless you set
them. If the timeout is shorter than the
dim delay, the screen goes straight to off or the screensaver. The screensaver runs at the dim
level. The first press of any button brings full brightness back (and does nothing else, except STOP; see Knob
Marks). **The knob keeps working while the screen is dimmed or off:** a turn wakes the screen and, on
the main screen, also changes the motor speed in manual mode or the Arousal Limit in automatic mode.

Also in UI Settings, **Language** lists the language files on the SD card
([examples/languages](../examples/languages)), up to two folders deep. Texts a file does not have stay in
English. The screen's fonts have Western European letters only, so files in other scripts, such as the
Russian and Japanese examples, are not offered: their labels would be blank.

Also in UI Settings, **Denial Display** (`denial_count_mode`) sets how the denial count on the main
screen is written: Decimal (the default), 8-Bit (three digits, 000 to 255, then 000 again) or Hex
(00 to FF).

Dimming lowers the panel's contrast, its pre-charge time and its drive voltage together: the
contrast alone, as before 2.1.1, made the screen only slightly darker, hard to tell apart
from lit.

<a name="format-sd-card"></a>

## Formatting the SD card

Since 2.1.3. Main Menu > **Format SD Card** prepares a card for the device, also
one that it cannot read: new cards of 64 GB and more are exFAT, which the device does not know. **It erases everything
on the card, recordings and plugins included.** The settings the device is using are kept.

1. Copy what you want to keep to a computer. Certificates (`cert.pem`, `key.pem`), language files and firmware
   files are erased too.
2. In manual mode, with the motor off and no recording, choose Main Menu > Format SD Card.
3. Turn the knob to **ERASE** and press OK. CANCEL is chosen at first, and waiting erases nothing.
4. Leave the power on until the device has restarted by itself. It takes a few seconds, about 10 for a 64 GB
   card without a quick erase.

- Toys are disconnected first, and the motor cannot start while it formats. The web page and apps get
  nothing done meanwhile.
- **"DEFAULT settings are written. Your settings on the card are lost."** The device could not read the card or its
  `config.json` when it started, so it is using the default settings, and those go on the card. If you want your own
  back, press BACK, and copy `config.json` from the card on a computer first.
- "Not erased: a worn card, or a false size.": the card does not keep what is written at its end.
  Some cards are sold with a false size.
- **If the power goes while it formats, your settings are lost with the card's old content.** The device then starts with
  "No usable SD card: default settings.": format again, and set the Arousal Limit and Motor Max Speed before a session.
- If formatting fails, the settings are still in memory: RETRY tries again, also with another card, which is
  erased too. RESTART goes on with the default settings.
- "SD card is gone: put it in and restart.": the card was changed while the device was on. Restart, then
  format.
- The card gets one FAT32 partition, whatever its size, with clusters of 32 KB (64 KB from 32 GiB on, less under 3 GB).
  Cards under about 50 MB or over 1 TB cannot be used. It can only be done at the device, not from the web page or an app.

## Settings only in config.json

Some settings have no menu item. Change them in `config.json` on the SD card (then restart), or
with the WebSocket `configSet` command. After a typing mistake the file cannot be used (a comma too
many, say): the device says "Settings restored from config.json.bak.", uses that copy of the last
settings and keeps your file as `config.json.bad`. Without a copy it uses the defaults.

Each is described in [Configuration.md](Configuration.md):

- `wifi_ssid`, `wifi_key`: your Wi-Fi network (see [Getting a new device onto
  Wi-Fi](#getting-a-new-device-onto-wi-fi)); also on the control page once connected.
- `time_zone`: the time zone of recording names, such as `PST8PDT,M3.2.0,M11.1.0`. The control page sets it for you:
  Device > Clock.
- `remote_update_url`: the update channel (see [Updates](#update-channels-joining-or-leaving-the-test-channel)).
- `calibrate_limit_percent`: how high Calibrate Limit sets the suggestion, as a percentage of
  your squeeze (default 100).
- `arousal_peak_min_amplitude`: the smallest squeeze that adds to arousal.
- `arousal_drift_follow_s`: ignore a slow upward drift of the resting pressure.
- `arousal_decay_mode`: how arousal fades.
- `pressure_smoothing`, `use_average_values`: averaging of the pressure reading.
- `update_frequency_hz`: how often the control step runs.
- `od_auto_rezero_before_orgasm`: let Auto Re-zero act before an orgasm has been reported.

## Reporting a problem

Report it in the [firmware's Issues](https://github.com/Xboarder56/eom3k-community-firmware/issues) on GitHub, not to Maus-Tec support. If it is about one plugin,
use the [plugin repository's Issues](https://github.com/Xboarder56/eom3k-community-plugins/issues); if you are not sure, the firmware's.

Say which version you run (Main Menu > System Info, or the control page's Device page), what you did and
what happened. **Never post your Wi-Fi password, or a `config.json` as it is:** the file holds your
network's name and its password as plain text, and so do its copies `config.json.bak` and
`config.json.bad`. Take both lines out first. A recording holds neither, but it is a record of your
session: share one only if you want to.
