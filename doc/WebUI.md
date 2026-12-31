# The control page

The device serves its own control page (since 2.1.1). Open it in a browser on the same
network:

```
http://<device address>/        for example http://eom3k.local/
```

The page is built into the firmware: it needs no internet, no app and no install (the one part that
asks the internet, and only when you tell it to, is [Browse plugins](#browse-plugins)). It works on a
phone and on a computer. Its theme is Auto by default: it follows the phone or computer's own
light or dark setting (and changes with it), and is dark when there is no setting. The button at
the right of the top bar steps through Auto (a half-filled circle), Light (a sun) and Dark (a
moon); the choice is kept in that browser only (not on the device).

Screenshots, taken from the mock device (`web/ui/dev/mock_device.py`, see [Developing](#developing)):
its simulated session and recordings, not a real one.

| Live, on a phone | Settings (Basic) | A recording's chart |
|---|---|---|
| ![Live page on a phone](images/webui-phone.png) | ![Settings page, Basic](images/webui-settings.png) | ![Recording chart](images/webui-recording.png) |

More: [the Live page on a computer](images/webui-live.png),
[a plugin's settings form](images/webui-plugin-settings.png).

## What to know first

- **The page has no password.** Anyone on your network can open it and run the device, and on a Wi-Fi
  network without a password anyone nearby ([user guide](UserGuide.md#the-control-page-and-apps)).
- **STOP is on every page.** It stops the motor and holds it off until you do something yourself:
  [STOP](#stop).
- **When the page is not connected it cannot stop anything.** Use the STOP button on the device.
- **While the device's buttons are locked, its own STOP button does nothing.** The page's STOP stays:
  [Locked device buttons](#locked-device-buttons).

| I want to ... | Read |
|---|---|
| know what a page is for | [The pages in short](#the-pages-in-short), [Each page in detail](#each-page-in-detail) |
| know what STOP does and what it cannot do | [STOP](#stop) |
| know why controls are greyed out | [Locked device buttons](#locked-device-buttons), [The connection](#the-connection) |
| know whether a setting was saved | [Saved, or only in use](#saved-or-only-in-use) |
| install or update a plugin | [Browse plugins](#browse-plugins) |
| update the firmware from the page | [Firmware updates](#firmware-updates) |
| use a phone or computer over Bluetooth, without Wi-Fi | [Bluetooth Remote](#bluetooth-remote) |
| read a chart | [Charts](#charts) |
| change or build the page | [Developing](#developing), [Notes for restyling](#notes-for-restyling) |

<a name="pages"></a>

## The pages in short

| Page | What it is for |
|---|---|
| Live | The page for a session: arousal against the limit, the motor, rounds and denials, Manual / Automatic, the [Orgasm](#orgasm) button, the motor speed in manual mode, quick settings, the chart, and Calibrate Limit. |
| Settings | The device's menus, in their order and with their names, and the settings the menus do not have. Basic shows each menu's own rows, Advanced all of them. |
| Recordings | Start and stop a recording, set marks, download recordings, and see a recording's summary and chart. |
| Plugins | The installed plugins and their settings; install one from the project's list or from a file; remove one. |
| Device | Lock and unlock the device's buttons, update the firmware, Wi-Fi, the clock, the connections, restart, and diagnostics. |

More on each: [Each page in detail](#each-page-in-detail).

## STOP

STOP sends `{"stop": true}` (firmware 2.1.1 and later, which list `stop` in
`info.features`): manual mode and motor 0 at once, as the device's own STOP button does, carried
out again by the device's control loop, and **held**: no automatic-mode step and no plugin can
start the motor again until you do something yourself (press a button or turn the knob on the
device, choose Automatic, or set a speed). The Live page says so while it holds
(`stopLatched` in the readings), also after the device's own STOP button (since 2.1.3). A recording keeps running. doc/WebSocket.md, "stop".

Older firmware gets `{"setMotor": 0}`, as the device's own stop button works there. Before the page
knows which firmware it talks to (just after connecting), it sends both in one frame.

The page sends it at once, on its open connection, even while a download, an upload or a save is
running; it does not wait for them. On the device it waits behind at most the two download pieces
asked for ahead (tens of milliseconds); a download only runs in manual mode with the motor off. With `stop`, it sends it again (after 0.15 and 0.5 seconds)
only while the device has not yet replied with the hold set (a busy device); once it has, the hold
itself redoes the stop on every control pass. With `setMotor` it always sends it twice more. It
never sends it again once you set the motor or the mode. Then it checks the readings: once the device reports manual
mode with the motor at 0 (and, with `stop`, the hold) the button shows **STOPPED**. If it still sees
the motor running it sends STOP again (twice at most); if that does not hold either it shows
**NOT CONFIRMED: PRESS AGAIN**.

If the device reports that the hold was ended after this STOP (someone pressed a button or turned
the knob on the device, or used another page), that was a person's choice and stands: the page
sends nothing more, whatever the motor does, and the button shows **STOPPED, HOLD ENDED** with a
note that the motor may run again. If the hold was ended in a way the page cannot date (no reading
after the stop), the button shows STOPPED with a note that plugins may take the motor again.

A speed or a mode set from the page just after a STOP ends the page's checking: that action is
the user's. A slider drag still going when STOP is pressed is not such an action: the slider sends
nothing more until that drag ends; a new touch, a key, assistive technology, − and + send at once. The button still goes back to **STOP** by itself: 4 s after STOPPED, HOLD ENDED, and
2.5 s after the checking ended when the action did not end the hold (a speed of 0).

**A STOP that got lost with its connection** (Wi-Fi gone without a close, a phone that slept) is sent again
as soon as the page is connected again, before anything else, and the page says so. Over Wi-Fi, if nothing
at all has come from the device for 1.2 seconds after STOP, the page opens a new connection for it at once. A
STOP pressed while not connected is sent too, if the page connects within a minute. It is not sent
again once the device has answered it, once you have set the speed or the mode on the page since, or
when it is more than a minute old: by then someone may have started something new at the device. The page then says that
it was not sent.

What it cannot do:

- **When the page is not connected it cannot stop anything.** The button then says so: use the
  STOP button on the device. The same while the page is still loading, or if its load was cut off:
  "Loading: use the STOP button on the device".
- The device runs one WebSocket command at a time, for every connection. A STOP that arrives while
  the device is busy runs right after: opening or closing a recording on a slow card (about a
  second, at most 3 seconds), a settings save (`configSave`, at most 4 seconds), a browser
  loading this page (about 2 seconds at most once its request has arrived; several loads in a row
  add up), the list of recordings (`logList`, longer the more there are: estimated 1 to 5 seconds a page
  with 300 to 1000 of them), a console command (`serialCmd`, at most 10 seconds), plugin settings read or saved
  (at most 1 second), a plugin installed and loaded at once (at most 3 + 20 seconds), or a reply
  to a page or app that has stopped reading (at most 3 seconds). Commands from other pages or apps are not run in arrival order after such a wait, so a
  speed another client set just before your STOP can run after it and end the hold
  (doc/WebSocket.md, "stop").
- With older firmware (`setMotor 0`) a plugin can take control back, and an automatic step already
  under way can write its speed just after it. The resends and the check above catch the second; a
  plugin that keeps taking control back is shown as not confirmed.

## Locked device buttons

While the device's buttons are locked (`setLock`: an app running a session, the wearer's
keyholder, or Lock on the Device page), the page's controls that change the device are off too:
on Live the mode, the speed, Orgasm, the denials reset, the quick settings and Calibrate Limit; the
whole Settings page (and its Save bar) and the whole Plugins page but the settings of the installed plugins, where
each plugin's "enabled" switch stays usable while it is on, so a plugin can still be turned off
(the device takes nothing else under the lock); once off it stays off until the unlock. Each group that is off says so
once: "Locked · unlock on the Device page", with a link. There is no banner: the yellow lock
in the top bar shows the lock, and a tap on it opens the Device page, which starts with "Device
buttons" and its Unlock (the device's BACK+OK, held for 5 s, also unlocks). Lock there asks first: while
locked, the device's buttons and knob do nothing, its STOP button included.

Left on: **STOP**, always; the chart's span, the folds and "Forget" on Live, which change nothing
on the device; the Recordings and Device pages. A slider value still waiting to be sent is dropped
when the lock arrives, and an action confirmed in a dialog is checked again after the dialog.

This is page-side only. The firmware goes on accepting `setMotor` and `setMode` while the buttons
are locked, because an app that locks them drives the motor with those same commands; a second page
or any other client is not held by it.

## Orgasm

The Live page's **Orgasm** button: "Orgasm", and under it what it does, "motor to 128 (50%)".
**One click** (or Enter or Space) sends one `{"setMotor": N}` at once, with no hold and no
question: N is Motor Max Speed (`motor_max_speed`, from the settings or `getState` `motorMax`,
whichever the page heard last), or 255 if that is 0. `setMotor` switches to manual mode by itself,
so there is no moment in between, and no `setMode` is sent. Until N is known the button is off.

- A double click, or a key held down, sends once: a click within 1 s of the click before is the
  same press. A touch that starts a scroll is no click and sends nothing.
- It never looks like STOP: an outline in the chart's orgasm purple, mixed case, two lines, in the
  page (STOP is solid red, capitals, docked). On a phone it is as wide as the page, under
  Manual / Automatic; from 700 px it is 240 px at the end of their row. It does not move when the
  mode changes: the speed row comes and goes below it.
- After a STOP it ends the hold, as any speed above 0 does: the user's choice.
- From automatic mode, a control step already under way can write its own speed just after the
  command. The page checks the readings 0.5 s later and sends `setMotor` once more if the device is
  in manual mode, not held, at another speed above 0: at most once per press, and the check after
  that only says what the device reports. Only for a press made outside manual mode, and only if no
  reading since the reply has shown manual at that speed: once it took, a change is the wearer's
  (the knob, the device's STOP button) or another client's, and the page leaves it and says nothing.
  Never when the motor reads 0 ("another speed" is never 0; nothing is said either: that is a STOP,
  not a failure), never after a STOP (the page's, the device's STOP button or another client's: a
  `user_stop` event), another mode (`mode_set`), another speed set from the page, or a lost
  connection (a reconnect ends the check). A plugin that takes the motor back is not fought: the
  page says so and sends nothing more.
- During a firmware update the device refuses it (`busy`) and the page says that an update is
  running (any other `busy` reads "The device is busy", with the device's reason). Not connected: it
  sends nothing and says so.
- After it the motor runs at N until STOP or another speed; there is no timer.

## Saved, or only in use

A changed setting is in use at once; the device writes it to the SD card a moment later. Since 2.1.3 it says
when that did not work, and which values it did not take ([WebSocket.md](WebSocket.md), `configSet`), and the page
shows it:

- After Save on Settings it waits for the device's answer: "Saved.", or "In use, but not saved" with the
  reason (no SD card, or the card could not be written). Without an answer in 5 seconds it says that.
- A banner stays on every page while the settings are in use but not saved: they are lost at the next
  restart. It also comes after a quick setting or a calibration, and the restart question says it too. It goes when a
  save works (Device, "Save settings to the card", tries again).
- A value that was not taken (a number the setting cannot hold, a text that is too long, Use SSL without its
  files) is named, and stays in its box as an unsaved change.

## The connection

After every connect the page reads the device again: its version, its state and its settings. A read that
fails (the device is busy, short of memory, or updating) is tried again every 3 seconds. **When no reading
has come for about 3 seconds the figures on Live are greyed out**, with a line that says so, and the page
asks for readings again. A Wi-Fi connection that has gone silent is given up after 9 seconds, 3 when the
page comes back to the front.

The page connects again by itself, first after half a second, then after longer and longer waits of up to 15 seconds; they
start over once a connection has lasted 10 seconds. The device has room for four connections, and a fifth page or app
closes the one that was quiet the longest: the page then says so. Close a page or app you do not need.

## Browse plugins

Plugins > **Browse plugins** (since 2.1.3) shows the plugins of
[eom3k-community-plugins](https://github.com/Xboarder56/eom3k-community-plugins) and installs the one you
pick. **Show** gets the list. A row for each plugin: its name, its version and the memory it takes, what
it does in two lines at most (the rest is in the dialog), and at the right what can be done. On a wide
screen the version and the memory stand in columns. A plugin that is not installed has **Install**; an
installed one has **Update** when the list's version is newer (the row then reads "0.2.0 → 0.3.0"),
**Reinstall** when it is the same ("0.3.0 installed"), and **Replace** when the installed one is newer or
its version is not known. Plugins with an update come first, under **Updates**; the others follow under
the list's groups. One that needs newer firmware than the device has says "Needs firmware 2.1.3" where
its button would be (the device's version is in the tooltip, and on the Device page): a plugin that uses
functions the firmware does not have fails while it runs, and could leave the motor on. (On a test
version of the very firmware it needs it is offered, with a note.)

The button downloads the file and checks it; then the page shows what to know before anything goes to the
device: the warning the plugin comes with (such as "Untested on real hardware"), what it may do, in plain
words (changing the device's settings and network access are in a colour), what it replaces, how much memory it
takes, its author, and a link to its page on GitHub. After that it is the same install as
**Install a file**: only in manual mode with the motor off, not while the controls are locked, loaded
at once if the device can. It sends nothing to the motor, and STOP works all the while.

**Memory.** The size in the list (after the version; under "Memory" on a wide screen) is what a plugin takes of the device's memory for as long as it is installed, to about a tenth of a KB: the kind
**Free heap** (Device > Diagnostics) counts. Before the install the page also names the size of its code, which goes to
a space of its own, about 25 KB for all plugins together; code that no longer fits there takes ordinary memory.
The plugin repository measures both with the device's own loader, so they are close, not exact. Loading a
plugin takes more for a moment. A list need not have the figure: without it the page says nothing about memory.

**Update all** appears beside **Updates** when more than one update is offered. It names them with their versions and asks
once; then it updates one after the other, each checked as above, with a line for each. An update that asks for more
permissions than the installed version, comes with a warning the installed version did not have, or is
for newer firmware is not made this way: it is named, and waits for its own Update button, which shows what is new. A
damaged file is passed over; a lost connection, a session that starts, the lock or Cancel ends the
run, and the summary says what was done and what was not tried. A plugin that was removed and only
runs until the restart is not updated: the list offers it as not installed.

**Who asks GitHub.** Your browser, only when you tap Show, Refresh or a plugin's button; the device does not
go online. GitHub sees your internet address, as with any website, but not the device's address
(no referrer) and no cookies. The list and the files are on
`https://xboarder56.github.io/eom3k-community-plugins/`; no other address is asked. The computer or phone
needs the internet at that moment; without it, install a file.

**What is checked.** The size and the CRC-32 of the file against the list, that the name and the
version in it are the list's, and that every top-level member is there only once (two readers of JSON could
otherwise see different permissions in the same file); the device checks the CRC-32 again on its card. That catches a
damaged, cut off or outdated file. It does not prove who wrote it: list and file come from the same place, so
whoever could change one could change the other. That they come from the project's own site is what HTTPS
says. The list also has each file's SHA-256, for tools; the page does not check it, because from the same site it
would prove nothing more (and browsers do not offer SHA-256 to a page without HTTPS, as the
device's is). Nobody checks what a plugin does but the people who read its source.

| It says | Why |
|---|---|
| GitHub could not be reached | No internet on this computer or phone, a blocked address, or no answer in 20 seconds |
| GitHub answered with an error (404, 503, ...) | GitHub has a problem, or the list is not published |
| What came back is not the plugin list | Something else answered (a guest network's login page), or the list is damaged. The page takes a list whole or not at all |
| The file on GitHub is broken or not the one in the list | The list was renewed a moment ago (GitHub keeps files for up to ten minutes), or the file is damaged. Nothing was sent to the device |
| A session is running, no SD card, short of memory, ... | As for a file: the device's own refusals. The plugin that was installed before stays |
| Not confirmed | The connection was lost while the device was loading it; the page looks once it is connected again |

A page closed in the middle leaves nothing behind that is loaded. If two pages install at the same time, the one that
began last goes on and the other says that its upload is no longer open.

The device can update its plugins by itself too ([Update > Update Plugins](UserGuide.md#updating-the-plugins)),
by the same rules.

Bluetooth Remote does not have it: that page reaches no network, and plugins are not installed over
Bluetooth. How the list is made: the plugin repository's README.

## Firmware updates

Device > Firmware (since 2.1.3; not over Bluetooth). Two ways:

- **Check for updates** asks the update address the device uses (its setting `remote_update_url`, so the
  beta channel or a server of your own too) for the newest version. Your browser asks, only when you tap
  it; the device does nothing for it. If there is a newer one, **Update** has the device update itself, as Update via
  Internet in its Update menu does: it asks the same address again, decides itself and downloads. If the browser
  cannot read the address (no internet here, or a server that does not allow it: it must send
  `Access-Control-Allow-Origin`), Update is offered all the same. An update that the device downloads goes on
  when the page is closed.
- **Install a file** sends a firmware file from this computer or phone (`eom3k-firmware-….bin` of a release):
  drop it on the box or tap the box to choose it. The page then asks before anything starts.
  (Dropped beside the box, here and on Plugins, a file does nothing: the browser does not open it.)
  The device looks at its beginning first and refuses anything but whole firmware for the Edge-o-Matic
  3000; nothing is erased for that. Keep the page open until the device restarts.

**Beta updates** (off by default) is the same switch as Update > Beta Updates on the device: it sets
`remote_update_url` to the project's beta channel or back to its stable one
([UserGuide.md](UserGuide.md#update-channels-joining-or-leaving-the-test-channel)). With an address of your own, or
none, it cannot be changed and says why. Settings > Update has a button that leads there.

Before either starts, the page says which version it is, how long it takes, and that toys are disconnected.
An older version can be installed, with a warning: it is the way back. Versions before 2.1.3 have no updates from
the page, only the device's Update menu; before you go back to 2.0.x or the original firmware install 2.1.2 and let
it start once (the clean-up of Bluetooth pairings).

An update does not start while a session runs, the motor is on, the controls are locked, a recording runs or
is being saved, a plugin is being installed, or in the first 30 seconds of a new firmware; the page says which.
While it runs nothing can start the motor and the device does nothing else. STOP can be pressed at any time; it
changes nothing then. **Cancel** works until everything has arrived.

**Only from the device's own page,** so that no other web page can start one. It works under every name the
device is reached by, through a forwarded port and through a reverse proxy, if the proxy passes on the `Host`
header or sends `X-Forwarded-Host` (Caddy and Traefik do). nginx does not by itself; its `location` needs, besides the
WebSocket lines:

```
proxy_set_header Host $http_host;
```

(`$http_host` keeps the port, `$host` drops it.) Without it the page works, but says in place of the buttons that the proxy
must pass on the header, or which address to open for the update. The same goes for changing the update address on Settings. The
demo page and a page opened from a file cannot update a device, and say so. If the update address
(`remote_update_url`) is not this project's, the page names it before it starts.

After the restart the page connects again and says how it ended:

| It says | Meaning |
|---|---|
| Version ... runs. Leave the device on for another half a minute | The new firmware is on trial. If it is switched off or crashes now, the old one comes back |
| Updated: version ... runs | It has kept itself. Reload the page to get the one that belongs to it |
| ... did not start properly or was cut off: the device runs the old version | The new one did not start or not for 30 seconds, and the device went back |
| Not updated. (reason) Nothing was changed | It ended before the restart; the old firmware never stopped. Try again |
| The device has not come back | No answer for two minutes. Look at its screen. (After an update from another network address, or with Wi-Fi off in the settings, the page may just not find it) |

The commands behind it, and what makes it safe: [WebSocket.md](WebSocket.md), `firmwareInfo` and the two after it.

<a name="phone-link"></a>

## Bluetooth Remote

**Experimental:** tried with Chrome on a Mac, not yet with an Android phone or on Windows. Firmware with Bluetooth Remote (since 2.1.3, the
`phoneLink` feature, [BLE.md](BLE.md)) can also be controlled over Bluetooth, from the same page on
this project's website:

```
https://xboarder56.github.io/eom3k-community-firmware/phone/
```

The [home page](https://xboarder56.github.io/eom3k-community-firmware/start/) of the project's website leads there, and to the
replay. Each final release publishes the page that matches it; before the first release with Bluetooth Remote
the address says "404". Release candidates have theirs at `/phone/test/`
([Building.md](Building.md#the-projects-web-pages)). The start screen has the bar of the
project's website at the top, with the page's name and the way to the other pages. The bar is gone while a
device is connected, and while a lost link is being taken up again, so that a slip of the finger does not take you
away from STOP; the page's own top line stands there instead. It is back after Disconnect. A copy of the page
opened from anywhere else has no bar.

That copy talks Bluetooth only: it never connects to a network address, and nothing in it reaches
the device's own page, which stays as it is (built without any of the Bluetooth code) and keeps
working over Wi-Fi. Opening the page needs the internet once; after that the page talks to the
device over Bluetooth alone.

| Start screen | Pairing: waiting for the knob |
|---|---|
| ![Bluetooth Remote start screen](images/phone-link-start.png) | ![Pairing, waiting for the knob](images/phone-link-pairing.png) |

**Browsers.** Chrome on an Android phone, and Chrome or Edge on a computer (Windows, macOS, Linux,
ChromeOS). No browser on an iPhone or iPad can use Bluetooth from a page (Apple allows none), and
neither can Firefox or Safari: the page says so instead of the Connect button.

**The first time.** On the device: Networking > Bluetooth Remote > Pair a Device. On the page: Connect,
pick "Edge-o-Matic 3000" in the browser's list, accept the phone's pairing request, then click the
knob on the device when the page asks. The page shows each step as it happens (the step that waits
on you is highlighted), and what to do when the device says no (BACK, or the knob not clicked in
time). After that, Connect is all it takes; a reload connects by itself in browsers that remember
Bluetooth devices for a page (otherwise tap Connect). The Device page has a Bluetooth Remote card: the link, Disconnect, and **Forget
this EOM** (this browser forgets it; to remove the phone on the device: Networking > Bluetooth Remote >
Devices > Forget). The page tells the device what it runs on ("Mac", "Windows PC", an Android phone's
model), which the device's list shows if it cannot read the phone's own name. That goes to the device only.

**What is the same.** Every page: Live with its chart and events (the chart's readings come from the
Live characteristic, as fast as the page asks, up to the device's limit of 20 a second; the rest of
the card from the device's JSON readings, 2 a second), Settings, plugin settings, recording start, stop and marks, the device buttons lock,
calibration, and STOP, which over Bluetooth writes the device's Stop characteristic ahead of
anything else waiting; a motor, mode or lock command the page had not yet sent is then dropped, and the device drops
what it had not yet run (each such request fails with "Not done: STOP came first").

**What is not.** Downloading recordings and installing or removing plugins work over Wi-Fi only
(the device refuses them over Bluetooth): their buttons are not shown, and a line says to use the
device's own page. One tab at a time holds the link; another tab says so and does not connect.

**A STOP that got lost** with the link is sent again on the next one, as over Wi-Fi (see "STOP").
Until then use the STOP button on the device.

**The motor by hand needs the page in front.** While this phone sets the motor speed in manual mode,
the device stops the motor when it hears nothing from the phone for its lease time (3 s by default),
and at once if the link is lost; the page then says the device stopped it, and the events list shows
"STOP (by the device: the remote's link went quiet or was lost)". Automatic mode and plugins carry on
without the phone. **So does a motor left running by switching from Automatic to Manual**, until you
set a speed on the page: only a speed set by the phone counts as the phone driving. Stay close, and
press STOP before you go. The page sends a keepalive every second while it is shown, and holds a screen
wake lock while it drives the motor.

Two choices made on purpose:

- **No keepalives while the page is hidden.** A hidden page cannot show STOP, so it lets the lease
  run out: the motor stops a few seconds after the phone's screen goes off or the page goes to the
  background, if the phone set it by hand.
- **A hidden page lets go of the link after two minutes** (20 s when the page is open in another
  tab, so that tab can Connect), as the Wi-Fi page lets go of its WebSocket. On the device that is a lost link: a device buttons lock set from this page is
  released with it (the device never keeps a lock with no remote, [BLE.md](BLE.md)). The page connects again when it
  is shown.

## Each page in detail

What is on each page, piece by piece. This part is the page's specification: read it to look one thing up.

### Live

- The page for a session.

- At the top: a ring for arousal against the limit in use, the session's time under it (the ring turns red from 85 % of the limit; a tick on its track marks the highest arousal of the session, its figure in the ring's tooltip; a note says when Limit Scaling or a plugin makes the limit differ from the Arousal Limit as set), the motor in percent with a bar, the round (the denials plus one) and its time, **Denials** (the device's count since start-up or its last reset, the number on its screen; a tap offers the reset, with a confirm), and **Last denial**, the time since the last one.

- Under them the controls: **Manual / Automatic** (the mode in use says what it is doing: running, cooldown and the seconds left, resuming, stopped and held; while a plugin has the motor a third segment "Plugin" names it), **Orgasm** (see below), and in manual mode only the motor speed (slider, − and + in steps of 5).

- Then, folded: quick settings (Arousal Limit and Motor Max Speed; under "More" the other motor speeds and the ramp, Early Stop, Clench Boost, Detection Armed, Vibration Mode; a change is sent at once, one at a time per setting, and of several quick ones the newest; the box then shows the value the device has, or, if that could not be read back, the one sent).

- While the pressure sensor gives no readings (`getState` `sensorFault`, event `sensor_fault`) a line under the controls says that the motor was stopped for it.

- Then the chart of the last 30 s, 2 or 5 minutes (see "Charts"), and in one line under it what the detector sees and the pressure above rest (the raw reading in its tooltip), then, folded, **Calibrate Limit**.

- With Limit Scaling off it suggests an Arousal Limit from three clenches (firmware 2.1.3 and later): "Suggested limit 172 (now 160)" with the warnings the device's screen shows, **Apply**, which sets it as APPLY on the device does, and Discard; Apply can be clicked 0.7 s after the result appears, so that a click meant for Stop is not one; the optional motor check is on the device only.

- With Limit Scaling on: what it does to the limit, in plain terms ("Your limit of 200 works as 196: clench 294, 2 % weaker than your reference (300)"), and the pressure calibration run from the page (what still has to hold before a start, the device's prompts and a live clench bar; the result as today's clench against the reference, the adjustment with its direction ("x0.98 (2 % lower)") and what the limit works as, the device's other values folded under Details; **Use this adjustment** and **Make this my reference**, each with a confirm, Discard, and Stop; the device stays the source of truth: the section shows its `calibrate` status, polled every 250 ms while measuring and every 2 s otherwise, and only while it is open; over Bluetooth a poll also waits while another message is waiting, and for a second after the device answers `ble_busy`), then the last session and the device's events.

- Readings: 10 a second, 30 while the 30 s window shows. If the connection cannot keep up with 30 (15 or more readings dropped within 10 s, 5 % of those due, by `getState` `readingsDropped`; one now and then is no reason), back to 10 for 2 minutes, then 30 is tried again; the page says so once, as information.

### Settings

- Follows the device's menus, in their order and with their names: **Edging Menu** (what the left button opens), **Edging Settings**, **Orgasm Detection**, **UI Settings**, **Networking**, **Update**, **System Info**, each a folding section (its header opens and closes it, with a tap or the keyboard).

- In a section the menu's own rows come first, then its submenus folded under their device names (Motor & Cooldown, Arousal Tuning, Sensor & Scaling; Rhythm Rule, Long Clench Rule, Extras, Series (exp.)), then, under "Only on this page", settings the device's menus do not have (network names, calibration values, console options).

- The Edging Menu's Arousal Limit, Motor Max Speed and Cooldown Delay are the same settings as in Edging Settings: a change in one shows in the other, and is saved once.

- A device row with no setting of its own is a button to where the page does it, named for where it goes: Calibrate Limit and Set Reference open Live's Calibrate Limit (Set Reference only with Limit Scaling on), Start/Stop Recording opens Recordings, Arousal Chart opens Live, Reset Denial Count asks and resets as on Live, Connection Status and System Info open Device.

- Plugin Settings (on the Plugins page), Check for Updates (on the Device page), Update Plugins (Browse plugins on the Plugins page), Accessory Port and Accessories (**Accessories** on the Device page) are left out. So is Format SD Card, which can only be done at the device.

- **Basic** (the start) shows each section's own rows, so the Edging Menu's three settings show twice, as on the device; **Advanced** adds the submenus and "Only on this page". The search box looks in all of them from either view.

- A small "?" after a setting's name opens its help in a popover (a click or a tap, or the pointer resting on it for a moment; a click anywhere else, Escape, or the pointer leaving closes it): one help text (the device's, or the page's own line where the device's would mislead), then the setting's key, range and default. The popover opens under the "?", or over it when there is no room, and never covers STOP.

- A tap on the name goes to its field; a changed setting has a dot before its name.

- Times in ms are also shown in seconds. Orgasm Detection shows what the detector sees now. The three values a calibration measures (`cal_clench`, `cal_rest`, `cal_noise`) are shown but not editable.

- Changes are saved together, and what is typed while a save is under way stays, unsaved; a setting that needs a restart says so, and the page offers the restart.

- Turning Wi-Fi off asks first: after the restart the page cannot connect until Wi-Fi is turned on again at the device.

- "Saved." is said only once the device has written its settings to the card (firmware 2.1.3 and later say so; see "Saved, or only in use").

### Recordings

Start and stop the SD-card recording, marks 1 to 9 (shown while a recording runs), the recordings on the card, newest first (by the time in the name; ones named `log-boot...`, made before the clock was set, come after the dated ones, or before them while the clock is not set), downloads (each 4 KB piece checked against its CRC-32; packed by the device, five pieces asked for ahead, and the readings stream paused while a download runs), and for a recording its summary (length, denials, the average and the longest round, when an orgasm was reported, the vibration mode (since 2.1.3), the firmware that recorded it) and its chart (see "Charts"), with a chip for each round ("Round 2 · 0:45, peak 177, limit 170"; the last, "Final run", says when the orgasm came); a tap on a chip zooms to that round; "How to read this chart" is folded under the chart.

### Plugins

- **Installed** comes first: a fold for each plugin that is loaded, with its name and version (firmware 2.1.3 and later) on its row. In the fold: what the plugin says of itself, its settings if it has any, and **Remove** (takes effect at the next restart; until then the row says "removed, runs until the restart").

- Under them those the start-up guard skipped.

- Then install one from the project's list (see "[Browse plugins](#browse-plugins)") or a plugin file (drop it on the box or tap the box to choose it, then **Install**; at most 48 KB; firmware 2.1.1 and later load it at once when they can, and the page says why when it waits for the restart).

- Firmware 2.1.3 and later: a plugin's settings are read when its fold is opened (`pluginConfig`): switches, number fields with the plugin's range, text boxes (text settings, such as a lock plugin's Timer Address (OpenSmartTimer Lock, MagBound Lock), can only be edited here); a setting's "?" opens what the plugin says about it, its key, range and default.

- Save sends only what changed (`pluginConfigSet`); the device takes all or nothing and the form reads its values again.

- What is typed and not saved stays when the list is read again (Refresh, a reconnect, another page and back); Reload drops it.

- A number outside the range keeps Save off.

### Device

- **Device buttons** first (locked or not, with the reason; Lock, with a confirm, and Unlock: `setLock`), then the firmware (with **Check for updates** and **Install a file**, see "Firmware updates"), Wi-Fi with its signal, the radios (firmware 2.1.3 and later: Bluetooth "on in settings, not running" when it is set on but did not start or is paused for Check for Updates) and the SD card, the clock (set it from the browser when the device has no time server), **Accessories** (firmware 2.1.3 and later, below), the connections to the device, save the settings file now, restart, and, folded, **Diagnostics**: memory, why it last started, the longest control-loop gap (with a reset) and the longest wait of the plugin task (firmware 2.1.3 and later), how busy the two processor cores are and were at most (firmware 2.1.3 and later; a warning above 85 % on the control loop's), the processor core of the control loop, the plugins and the web server (firmware 2.1.3 and later; a warning when one is on the wrong core), free stack per task, readings and recording rows dropped.

- **Accessories** (features `bluetoothScan` and `accessoryPort`; not on the Bluetooth Remote page): the Bluetooth toys and the wired accessories
  that are connected, **Search**, and **Connect** for what was found; **Disconnect** for a toy. Search and Connect are off, with the
  reason, while a session or the motor runs or the buttons are locked: the page stops nothing to be able to search. While the
  device connects, its own STOP button does nothing; STOP on the page works. The card shows only what the device answers, asked
  every 2 seconds, so also what another page or the device's menu began. Tried on a device with two
  Bluetooth toys; wired accessories with the mock device only.
- On a wide screen the short lists sit two side by side.

### Where STOP sits, and the top bar

The big **STOP** button is on screen on every page. On a phone, and on a tablet held upright,
it is docked at the bottom, full width (at most 720 px), above the page tabs (the dock keeps clear
of the home bar, and no page content stays hidden under it). From 900 px wide, or on a phone held
sideways, the tabs move to a rail on the left. On a wide screen STOP stays docked at the bottom,
centred over the page and at most 720 px wide (about twice a phone's). On a phone held sideways
(600 px high or less) STOP goes into the top bar instead and nothing is docked at the bottom.
Every button, tab and switch is at least 44 px in both directions. On a phone a dialog is a
sheet just above the dock, as wide as the screen, with its buttons across it; STOP stays in front. In a dialog the Tab key goes round its buttons and STOP, and when it closes the focus is back where it was.

The top bar is one slim row: the name ("EOM" when the rest leaves no room for the whole of it),
then what there is to say, as plain words with a dot or an icon, and, only while the page is not connected, the connection as a coloured dot with
one word (Connecting, Offline, Paused; the dot alone under 340 px); tap it to connect
now. While connected it is hidden: STOP and a banner say when the connection is lost. Beside the connection: a red record symbol with the running time while an SD-card
recording runs (as the ring on the device's screen), a yellow lock with the word "Locked" (the icon alone on a phone) while the device's buttons
are locked (a tap opens the Device page, where Unlock is), and a round dot in the colour of the knob's light with the word "Knob" (firmware with the `knobLight`
feature): the colour the device reports it set, from `getState` and the `knob_light` event, so a
plugin's colour shows too; an outlined empty dot when the light is off. Its label reads "Knob
light: #rrggbb". On a phone it is not shown while the page is not connected: the colour is not known
then, and the connection needs the room for its word. With STOP in the top bar (a phone held
sideways) the bar never pushes STOP off the screen: under 760 px the lock is its icon alone, and
STOP gives up width (its words wrap) before anything else would. `knob_light` events are not listed among the Live page's events.

### The session on the Live page

The device keeps no session figures, so the page counts them
itself from the readings while it is open and connected: a session is the time in automatic or
plugin mode. The top of the page shows its time (under the ring), the round under way and its time, the time since
the last denial, and the highest arousal as a tick on the ring; both times come from the device's
clock (`millis`). The session's own count of denials and the share of the time the motor ran are in
"Last session" once it ends. While the tab is hidden for up to 2 minutes the page gets no
readings but still hears when a session starts, stops or has a denial. A session whose start the page did not
hear (before it opened, or while it was not connected) shows a "+" after its times. A "~" before the
time means that the connection was lost for more than 10 seconds during the session: it may have been
stopped and started again meanwhile. The last finished session of a minute or more is kept in that browser
only (its local storage; "Forget" removes it); nothing is stored on the device. For figures that do
not depend on a page being open, record the session and open the recording's summary.

### Charts

One chart for the Live page and a recording (`js/chart.js`). Its lanes share one time axis: arousal
with the limit as a red step line (its value in a pill at the left, a faint red above it, a dot for
each denial, below the limit when Early Stop stopped the motor before it was reached), the motor in percent (dashed: 80 %), and pressure above rest on its own scale (the
Pressure switch hides this lane; the choice is kept in the browser). Each lane has its name above
it and nothing else written in it; the legend under the chart names only the marks (limit, denial,
cooldown, orgasm, STOP, a knob mark). Cooldowns are grey bands across all lanes. Where there were no
readings for more than 2 seconds (the page was hidden, or not connected) the lines stop and go on after
the gap. Along the top: numbered denials (on Live with the device's count, as on
its screen and in **Denials**, so the round that ends in D8 is round 8; in a recording counted from the start of the
file, as its rounds; D1, D2; "D4-5" when close together, on a second row if
needed), knob marks (M1), a calibration, a change of the limit (→175), the orgasm, and "STOP"
(amber, with a line through the lanes) where a STOP ended a running session: the device's STOP
button, this or another page's STOP, or `setMotor` 0 in automatic or plugin control (event
`user_stop`, a recording's `user_stop`; firmware 2.1.1 and later). A tap, or a hover with a
mouse, puts a line through the lanes and reads out the time, the state (Manual, Running, Cooldown,
Plugin), the round, arousal and the limit, the motor and pressure above rest. A recording's chart
also zooms: −, +, Fit, a drag to move along, two fingers to pinch, and ctrl or cmd with the mouse
wheel.

From a recording: a denial is the first `denial` row; the device writes one on every check while
arousal stays over the limit, so further `denial` rows before the motor runs again are the same
denial. A round runs from the session's start (`mode_auto` or `mode_plugin`), or the motor running
again after a cooldown, to its denial; the part after the last denial is the final run. `orgasm|series` (the
experimental series detector) counts as one orgasm, labelled "series (experimental)".
`recording_start=<version>` in the first row is the firmware that made the recording, not an event. The
settings and plugins a recording names since 2.1.3 (`settings=`, `set:`, `plugin:`) are no events either;
the summary shows the vibration mode it began with.
Files without mode events (older firmware) count as automatic when they have denials. Pressure above
rest is the pressure less the `baseline` column. On the Live page the cooldowns come from the
readings' `ctl`, the limit from `threshold`, and the stops from the `orgasm_denial` events.

## Developing

The page and the WebSocket share that one address: a browser asking for `/` gets the page, and the
page connects its WebSocket to the same `/`. Apps that use the WebSocket keep connecting to `/` as
before ([WebSocket.md](WebSocket.md)); nothing changes for them. There is no other address (no
`/ui`).

The page is in `web/ui/src`: `index.html`, `style.css` and plain JavaScript in `js/` (no
framework, no build tools beyond Python). `web/ui/build_page.py` joins and minifies them into one
gzipped page; every firmware build runs it (`bin/pio/web_ui.py`) and embeds the result, so the
build needs nothing but Python. The build fails if the page grows beyond 85 KB gzipped (it is about
67.7 KB), or if it asks the network for anything but the plugin list and the newest firmware version
(`DEVICE_ADDRESSES`, `DEVICE_FETCHES`). The minifier
leaves out comments, and spaces, line breaks and a few signs that mean nothing; `node web/ui/tests/build_test.js` compares the
script's syntax tree before and after (it needs Node only).

```
python3 web/ui/build_page.py                 # build into web/ui/build (sizes printed)
python3 web/ui/build_page.py --out /tmp/ui   # build elsewhere
python3 web/ui/build_page.py --dev           # development build, into web/ui/build-dev
python3 web/ui/build_page.py --demo          # standalone demo page, web/ui/dist/demo.html
python3 web/ui/build_page.py --pages         # the Bluetooth page (Bluetooth Remote), web/ui/dist/phone/index.html
```

**The Bluetooth build** (`--pages`) adds `js/ble_proto.js` (the frames and binary readings of
[BLE.md](BLE.md)), `js/ble_conn.js` (`BleConn`, the connection, with the same interface as the
WebSocket's `Conn`) and `js/ble_ui.js` (start screen, pairing, the Bluetooth Remote card, Wi-Fi-only
notes), `style_ble.css`, and the bar of the project's website with its font (`web/site/`, shown by `bleTop`
in `ble_ui.js`). In the shared files the WebSocket connection is kept between
`// @ws-begin` and `// @ws-end`, which only the Bluetooth build removes, and that build's own
connection between `// @pages-begin` and `// @pages-end`, which every other build removes. The
device's build fails if any of the Bluetooth code reaches it (`DEVICE_FORBIDDEN`), so the firmware's
page is byte for byte what it was. The Bluetooth page has no size budget (it is not in the firmware;
about 105 KB gzipped, 30 of them the font of the bar). Its tests, without a device or a phone:

```
node web/ui/tests/ble_proto_test.js          # the page's codec and the fake device against test/ble_vectors
node web/ui/tests/ble_page_test.js           # the page in Chromium against a fake Bluetooth device (Playwright)
```

`web/ui/dev/fake_bluetooth.js` is that fake: a stand-in for `navigator.bluetooth` with the device's
service, frames, pairing states, lease and Stop, wrapped around the demo device's simulated session
(`dev/demo_device.js`). It is for tests only and never part of a build. `ble_page_test.js` takes
`PLAYWRIGHT` (where the package is) and `CHROMIUM` (a browser to use) from the environment, and
writes the screenshots above with `SHOTS=<folder>`. How the page gets to GitHub Pages is in
[Building.md](Building.md#the-projects-web-pages).
For the bench: `tools/ble-phone/ble_check.py` ([its README](../tools/ble-phone/README.md)).

**The page always connects to the device it came from** (`ws://` or `wss://` plus its own address
and `/`). Development-only code is kept between `// @dev-begin` and `// @dev-end` lines in the
JavaScript; only `--dev` keeps it, and the firmware build never passes it. There is one such block:
`?ws=<address>` points a page opened from `localhost` at another device or mock. It must never
reach the firmware: a link with `?ws=` could otherwise point the page at any server, which could
show the motor as stopped while it runs, swallow STOP, and receive plugin uploads. `build_page.py`
fails the build if the production page reads the URL at all (`location.search`, `location.href`,
`URLSearchParams`, a `ws` parameter) or still has a dev marker (`PROD_FORBIDDEN`). To change pages,
use `location.hash`.

**Without a device:** `web/ui/dev/mock_device.py` is a pretend device (needs the Python package
`websockets`, version 13 or later). It serves the page from `web/ui/src`, rebuilt on every load (the
development build; `--prod` serves the firmware's), at `/` like the device, and
answers the WebSocket commands the page uses, with the device's refusals, from a settings schema
taken from the firmware (`web/ui/dev/fixtures/device.json`). After a change to the settings, their ranges or
their help texts write that file again: `python3 web/ui/dev/fixtures/make_fixture.py` asks the firmware's
own `configSchema` and `configList`, built for this computer (a C compiler and the submodules; CI runs it with
`--check`). A simulated session makes readings,
denials and events.

```
python3 web/ui/dev/mock_device.py --port 8080    # then open http://127.0.0.1:8080/
```

Test hooks (plain GET, answering JSON) set its state: `/_mock/set?mode=auto`, `?sd=0` (no card),
`?lock=1`, `?slowcard=1`, `?slowlog=30` (ms per download or upload piece), `?rtt=20` (every frame to
the page arrives 20 ms late, as over Wi-Fi; commands still run one at a time), `?biglog=48000` (adds a
2.1 MB recording), `?manylogs=150` (adds that many small ones), `?noload=low_memory` (`pluginInstall` does not load the plugin now; empty to undo), `?loadms=15000`
(the load takes 15 s, and the mock sends nothing meanwhile, as the device),
`?corrupt=2` (bad pieces), `?savefail=1` (the settings cannot be written to the card), `?noconfigresult=1` (firmware
before `configSet`'s `ignored` and `notSaved`),
`?race=1` and `?retake=1` (the two `setMotor 0` STOP cases above; with `stop` neither happens, as on
the device), `?nostop=1` (firmware before `stop`), `?button=1` (a device button press: ends a
stop's hold), `?knob=1` (a turn of the knob: ends the hold and, in manual mode, moves the motor by
`delta`, default 10), `?time_valid=0`, `?fail_next=<code>`, `?denials=3`, `?offset=-60` (a plugin's limit offset),
`?cfg_<key>=<value>` (a setting changed on the device itself, for example `?cfg_cal_enabled=1`),
`?nostateplugins=1` (firmware before `getState` `plugins` and `pluginControlBy`), `?btfail=1` (with
`?cfg_bt_on=1`: Bluetooth set on but not running, `getState` `btRunning` false), `?owner=<name>`
(with `?mode=plugin`: the plugin that took the motor; empty for plugin mode set by `setMode`),
`?sensorfault=1` (the pressure sensor gives no readings; 0: it is back), `?nosensorfault=1` (firmware
before `getState` `sensorFault`);
`/_mock/drop` and `/_mock/down?s=5` drop the connections; `/_mock/log` lists the commands received.

**Tests of the page** (`web/ui/tests/`) open it in a browser against a mock device of their own and
ask nothing of the network: `page_test.js` (single behaviours, each on its own), `live_test.js` (the Live page, STOP, the lock, sessions, Settings, the
theme; about 3 minutes), `phone_test.js` (the layout at phone widths) `update_test.js` (firmware updates; about 2 minutes) and `store_test.js` (Browse plugins,
against a fake of the list's site). CI runs them all, side by side (build.yml, `web-page-tests`; `page_test.js --part 1/3` is every third of its tests). They need Node, Playwright
with its Chromium and the Python package `websockets`; `lib.js` says how to point them at copies you have.

```
node web/ui/tests/live_test.js
```

**Demo page:** `python3 web/ui/build_page.py --demo` writes `web/ui/dist/demo.html` (not in git):
one self-contained file, about 260 KB (76 KB gzipped), that runs anywhere a browser can open it,
from a file or any static web host, with no device. It is the firmware's page as built, plus
`web/ui/dev/demo_device.js`, which replaces `WebSocket` with a pretend device: the essentials of
`mock_device.py` ported to JavaScript, with the settings schema from `web/ui/dev/fixtures/device.json`.
All its data is synthetic:

- four seconds after the page opens, an automatic session starts and is recorded: the motor ramps
  up, the limit stops it (a denial), the cooldown passes; four denials, a mark after the second,
  then an orgasm, the motor runs on for 8 s, and the session ends in manual and the recording stops
  (about 2 minutes in all). Choosing Automatic again plays another one;
- two older recordings on the Recordings page, and the new one, which download like on a device;
- the calibration (`calibrate`, Limit Scaling on; turned off, the plain one): 20 s at rest (8 s), then the pretend user
  clenches three times (the mock also has hooks for clenches too fast, a rejected result, and
  none at all);
- settings, lock, marks, a pretend list for Browse plugins, plugin install (loaded at once) and remove, and
  restart (4 s away).

The page shows a "Demo - no device" badge ("Demo" on a phone), and its Content-Security-Policy
allows no network access at all (`connect-src 'none'`). The demo is never built into the firmware:
`web/ui/build` is built without it, byte for byte the same, and `PROD_FORBIDDEN` is checked on the
demo page too.

**On a device, without flashing:** copy the built `web/ui/build/index.html.gz` to the SD card as
`www/index.html.gz` and restart the device: it looks for the file once, at start-up. It then serves
it instead of the built-in page while the card is free (no session, no recording, no update);
otherwise, or when the file is not gzip, it serves the built-in one, at the same `/`. Remove the
file and restart to go back. This is a development aid only: the file is read on the web server's
task, and a screen update of the control loop waits for a read that is under way, for up to two ticks
(20 ms). Without the file, a page load never touches the card. To try a page against a device without copying
it, open the mock's development build with `http://127.0.0.1:8080/?ws=<device address>`.

The firmware side is `src/system/web_ui.c`. It has no route of its own: the WebSocket handler at `/`
(`src/system/websocket_handler.c`) gets every request for `/`, and hands a plain GET (a connection
that is not a WebSocket) to `web_ui_send_page` (the decision is `web_ui_route`, unit-tested). With
ESP-IDF 4.4 and 5.x that handler is also called with GET right after the server has answered a
WebSocket upgrade; by then the connection is a WebSocket, so it gets nothing more. The comment
there names the IDF lines this rests on; check them again on an IDF upgrade. The page goes from
flash a slice at a time (no heap buffer), with `Content-Encoding: gzip`, `Cache-Control: no-cache`
and an `ETag` made of the firmware version and the page's CRC-32, so a browser gets
`304 Not Modified` until the page changes. It runs on the web server task, like every WebSocket
command; nothing touches the control loop.

Time: while the server sends the page it runs no WebSocket command from any client, `stop`
included, so a page load is cut off 2 seconds after its request has arrived (`WEB_UI_DEADLINE_MS`),
whatever the browser does: one that reads slowly, stops reading, or vanishes. (Reading the request
itself is the server's: it waits up to 5 seconds for each piece of a request that arrives in part,
as for any connection.)

Since 2.1.3 a load that keeps nobody waiting may take up to 8 seconds (`WEB_UI_ALONE_DEADLINE_MS`):
over a weak link the page does not arrive in 2, as one lost packet alone costs 1.5 s. Nobody waits
while the server has no other connection (no other page, no app), no phone is connected over Bluetooth,
and the server is not being stopped. The server looks at that before every write and at least every
20 ms, and it is woken at once when somebody connects. From then on the load has its 2 seconds as
before: if they are not over, it goes on until they are; if they are, it ends at once, and that
browser has to load the page again. So nobody who is connected, or who connects, waits longer for
a page load than before. The server cannot tell whose a new connection is: a browser that opens a second
one of its own ends the longer time too. The development page from the SD card (above) never gets it.

The response (head included, with
`Content-Length`; no chunked encoding) is written by `web_ui.c` itself, 2 KB at a time, each write
only once `select()` reports room for all of it, waiting at most until the deadline; lwIP reports
room only while more than its low-water mark (about 2.9 KB) of the send buffer is free, so the write
then never blocks. A normal load takes 0.1-0.3 s. The one case beyond its time is lwIP failing to
allocate a segment (the heap exhausted): a write then waits inside lwIP until the connection's send
timeout (0.5 s, checked on an ACK or lwIP's 1 s poll), so up to about 1.5 s more, and the same for
the FIN. `httpd_resp_send_chunk` is not used: it loops until every byte is out, each `send()`
blocking up to the server's 3 s send timeout, with no bound overall.

Memory: the page needs no buffer of its own, but lwIP copies it into the connection's send queue
and the Wi-Fi driver copies each segment again until it is sent. The server turns Nagle's algorithm
off for every connection (for the WebSocket), and with it off each small write (then the chunked
framing) left as a segment of its own, each holding a full 1.5 KB block: a page load took 26-28 KB
of heap for about 0.2 s, and the free heap fell to 9.5 KB in a test with a recording and a 10 Hz
readings stream. The page's connection now turns Nagle's algorithm back on (it closes after the
response, so nothing else is affected): about 5 full segments plus the driver's copies, 11-15 KB
measured, which is bounded by lwIP's 5.7 KB send buffer rather than by the page's size. In the same
test the lowest free heap was 25-27 KB.

## Notes for restyling

The structure and behaviour are meant to stay; the look is meant to change.

- The look, in five rules (the comment at the top of `style.css`): one flat page whose sections
  are parted by a hairline, and nothing boxed but what floats over it (a dialog, a notice, the
  save bar); colour for data and state only (the chart's colours, STOP, a warning), with controls
  neutral and what is on, chosen or the main action filled in the text colour; type in four sizes
  (12, 14, 16, 20 px) and the ring's figure, in two weights; gaps of 4, 8, 12, 16 and 24 px,
  corners of 8 px (12 px for STOP and a dialog); and no sentence on the page that a name, a
  "?" or this document can carry.
- Colours, sizes and fonts are CSS variables at the top of `style.css` (`--bg`, `--surface`,
  `--surface-2`, `--border`, `--text`, `--muted`, `--danger`, the chart colours `--c-*`, the sizes
  `--fs-*`, `--stop-h`, `--nav-h`, `--top-h`, `--rail-w`, `--tap`; `--accent` is the focus ring). The layout (dock or rail) is chosen in `js/ui.js` (`layoutQuery`) and set as
  `data-layout` on the page, and where STOP sits (`data-stop`: `dock`, or `top` on a phone held
  sideways) beside it; the CSS keys off both. Dark is the
  default; the light values override some of them in two places that must stay the same: a
  `prefers-color-scheme: light` rule (Auto, the system set to light) and `:root[data-theme="light"]`
  (Light chosen). `data-theme` on `<html>` is set by `js/ui.js` (`setTheme`) and, before the first
  paint, by the small script in the head of `index.html`; the choice is kept in localStorage
  (`eom.theme`). The charts read their colours when drawing and are drawn again on a change.
- Elements are built in JavaScript with `h('tag.class', attrs, ...children)` (`js/util.js`); each
  page is one object in its own file with `build` and `show`. Classes are plain and few (`card`,
  a section of a page; `row`, `field`, `badge`, `banner`, `seg`, `fhelp`). A setting's "?" and its
  popover are `infoBtn` (`js/settings_meta.js`; `.info-btn` and `.tip` in the CSS).
- The rules that are only for a phone (banners, the recordings list, dialogs as sheets) are the two
  media blocks at the end of `style.css`, after the rules they change. Browse plugins is the other
  way round: its rows are made for a phone, and one media block after them puts the version and the
  memory in columns from 640 px.
- The Settings page's tree (sections, rows, submenus, "Only on this page") and the one-line hints
  are in `js/settings_meta.js` (`TREE`, `HINTS`). `TREE` mirrors the device's menus
  (`src/menus/`): change both together, and check the order with `tools/ui-render` (its rows.tsv
  is the device's tree). A setting the firmware adds that is in no section shows up under
  "Other", so nothing is ever hidden.
- Ideas: show the restart
  banner when scrolled down; an icon set with one stroke weight; the STOP states could use motion
  as well as colour.
