# Plugin host API: what this firmware adds

This fork adds host functions for plugins: HTTP(S) requests, more Bluetooth (GATT) access for
`ble_driver` plugins, and byte/crypto helpers. They are additions only. Existing plugins load and
behave exactly as before, and a plugin gets none of this unless it declares the permission and
calls the function. The generated `plugin-api.json` (attached to each release) lists every function
with its arguments.

On this page:

- **New or changed in 2.1.3:** [`delay(ms)`: at most 100 ms](#delayms-at-most-100-ms-since-213), [`speed_change` can repeat](#speed_change-can-repeat-since-213), [`mode_set` and `user_stop` for toys](#mode_set-and-user_stop-for-toys-since-213), [Only the plugin that has the motor drives it](#only-the-plugin-that-has-the-motor-drives-it-since-213), [Raising the limit for a session](#raising-the-limit-for-a-session-since-213), [Lowering automatic mode's speed](#lowering-automatic-modes-speed-since-213), [Pulses on the motor output](#pulses-on-the-motor-output-since-213), [`session_start`: a person starts automatic mode](#session_start-a-person-starts-automatic-mode-since-213), [`round_start`: automatic mode starts the motor](#round_start-automatic-mode-starts-the-motor-since-213), [The knob while a plugin has the motor](#the-knob-while-a-plugin-has-the-motor-since-213), [Losing the motor](#losing-the-motor-since-213), [Several names in `ble_name`, and `ble_peer_name()`](#which-toys-a-plugin-gets).
- **Older and general:** [Traps in the plugin language](#traps-in-the-plugin-language), [HTTP and HTTPS (`net:http`)](#http-and-https-nethttp), [Bluetooth (`ble_driver` plugins)](#bluetooth-ble_driver-plugins), [Bytes and crypto (no permission)](#bytes-and-crypto-no-permission), [Additions in 2.1.0-rc.5](#additions-in-210-rc5), [Testing](#testing).

Calls use the usual mt-actions forms: `{"fn": arg}` or `{"fn": [arg1, arg2]}`, with the result in
`$_` or captured with `"to": "$var"`. Functions without arguments are called as `{"fn": []}`.
Byte arrays are declared as plugin variables, e.g. `"variables": {"frame[32]": 0}`.

Values, since 2.1.3 (before, each of these went wrong, see [changes/2.1.3.md](changes/2.1.3.md#for-plugin-authors)):

* `true` is 1 and `false` is 0, as `get_config` gives a switch.
* An event handler or a function can have byte arrays of its own (`"vars": {"buf[16]": 0}`), new and
  empty on every run. A function can return one or store it in a plugin variable.

## `delay(ms)`: at most 100 ms (since 2.1.3)

`delay` holds up the device, not only the plugin: while a handler waits, there is no control step, so
no limit check, and the buttons do nothing. One call therefore waits at most 100 ms; a longer one
is cut to 100, with a warning in the log. A `ble_driver` plugin has the same cap: its event
handlers run on the control loop's task, which also waits for the plugin while its `tick` handler
is in a `delay`.

To wait longer, keep the time and go on in a later `tick`, whose argument is the same clock as
`millis()`.

Do not call `delay` in a loop. If handlers hold up the device for 5 seconds with the motor on, the
motor stops (the motor watchdog, [UserGuide.md](UserGuide.md)).

## `speed_change` can repeat (since 2.1.3)

Every stop sends `speed_change` 0, also when 0 was the last speed sent, so that a toy that missed one
can be stopped. A `ble_driver` plugin also gets the present speed (0 included) once after `connect`,
when the writes of its `connect` handler are out. A driver should send the toy its command every
time, not only when the value differs from the last. While a plugin pulses the motor (since 2.1.3,
below) it carries the average.

## `mode_set` and `user_stop` for toys (since 2.1.3)

A `ble_driver` plugin gets these two events as other plugins do. A driver that runs something of its
own (a pattern, a pulse) should end it on `mode_set` 0.

| Event | Argument | When |
| --- | --- | --- |
| `mode_set` | `mode`: `0` manual, `1` automatic, `2` plugin | Whenever the mode is set, also to the same one again. Every STOP (the device's button, a client's `stop`) and every stop of the device's own sends `0`, also if nothing was running |
| `user_stop` | always `0` | With `mode_set` `0`, if a user's stop ended a running session (automatic or plugin control, or the motor on) |

Neither needs a permission. A driver gets them at its next `tick` (about 10 ms), not in the middle of
another plugin's handler. If the mode was set several times in between, it gets the last one, and a
`0` before it if manual mode was among them. The order of `mode_set` 0, `user_stop` and
`speed_change` 0 is not fixed.

```json
"events": {
  "mode_set": {"args": ["mode"], "actions": [{"log": "$mode"}]},
  "user_stop": {"actions": [{"log": "stopped"}]}
}
```

## Only the plugin that has the motor drives it (since 2.1.3)

`request_motor_control` takes the motor, also from another plugin that has it. From then on, and
until it is released, lost (below) or the user or another plugin takes it:

- `set_motor_speed` works only for that plugin. For any other it is an error. A plugin that had the
  motor and lost it gets that error once, and its further calls do nothing, until it has the motor
  and has set a speed again. Check `get_output_mode()` if you need to know.
- `release_motor_control` works only for that plugin: manual mode at the speed set last (motor off if it
  was pulsing, see `set_motor_pulse`). For any other
  it does nothing, with no error and no `mode_set` event. It never ends automatic mode.

While the device connects a toy or searches the accessory port, `request_motor_control` and
`start_automatic_control` do nothing: the control loop does not run then. Ask again later. The `connect` handler of
the new toy comes after that, and may take the motor.

A toy that is being disconnected (from the menu, the web page or an app) gets a last `speed_change` 0, and no speed
above 0 after it. Its connection ends 0.6 to 1 second later: send what the toy still needs within 0.6 seconds.

For a `ble_driver` plugin this is per toy: with two toys on the same plugin, only the one whose handler
took the motor has it.

**After a STOP nobody gets the motor.** The device's STOP button (since 2.1.3) and a client's `stop` hold:
`request_motor_control`, `start_automatic_control` and `set_motor_speed` do nothing, with no error, until the
user presses another button, turns the knob, or sets a mode or a speed. That is so in your `user_stop` and
`mode_set` 0 handlers too, and for a `pluginEvent` from an app. So after asking for the motor look at
`get_output_mode()`: `"manual"` means refused. End your session on `mode_set` 0. MANUAL, a 0 of the knob and a
plugin that gives the motor back hold nothing.

## Raising the limit for a session (since 2.1.3)

`set_arousal_threshold_offset(offset)` (`arousal:write`) moves the limit for this session. A raised limit
now needs the plugin that raised it: the user's own limit is back when that plugin is turned off, removed or
replaced, when its toy disconnects, or when its handlers have kept failing for 5 seconds. Automatic mode goes
on, and stops the motor at once if arousal is over that limit. In manual mode an offset above 0 does nothing,
with no error: set it on `mode_set` 1. An offset of 0 or less works as before, and stays until the session
ends.

## Lowering automatic mode's speed (since 2.1.3)

`set_motor_scale(percent)` (`motor:write`) lowers the motor in automatic mode without taking it: 85
means 85 % of every speed automatic mode works out. `get_motor_scale()` (`motor:read`) returns the
percentage in use, 100 when there is none.

- It only ever lowers. Values are held at 0 to 100, and 100 is no change.
- The motor, toys, accessories, recordings and the web page get the lowered speed. The ramp, the
  Arousal Limit, stops and cooldown work as without it: the ramp takes as long and has a lower top.
- The motor is not taken below Motor Min Speed. 0 turns it off; automatic mode goes on behind it.
  Orgasm detection then sees a motor that is off, as in a cooldown (`od_series_context_gate`).
- It is not applied in manual mode or while a plugin has the motor. Manual mode and a plugin that
  takes the motor start from the lowered speed, so the motor does not go up.
- It is for this session. It is 100 again in manual mode, after every stop, and when the plugin that
  set it is turned off, removed or replaced, or its toy disconnects. It stays through a plugin's turn
  with the motor (`request_motor_control`, then `start_automatic_control`).
- In manual mode the call does nothing, with no error. For a whole session, set it on `mode_set` 1.
- The last plugin to set it counts, and it is one value: two plugins do not add up.

Older firmware does not have these functions: calling one there is an error.

## Pulses on the motor output (since 2.1.3)

`set_motor_pulse(bpm, duty)` (`motor:write`) switches the motor output on and off at a steady rhythm:
`bpm` beats a minute (20 to 1000), `duty` percent of each beat on (20 to 80). On is the speed the
motor is set to, off is 0. It is meant for a valve on the motor output, and works with a motor too.

| Function | Permission | Returns |
| --- | --- | --- |
| `set_motor_pulse(bpm, duty)` | `motor:write` | `1` set, `0` not: manual mode (so after every stop too), another plugin has the motor, or no memory |
| `end_motor_pulse()` | `motor:write` | Nothing. Ends this plugin's pulses. **It does not stop the motor: that is then steadily on** |
| `get_motor_pulse()` | `motor:read` | Beats a minute in use, whichever plugin set them; `0` for none |

- **It only interrupts a motor that runs.** The Arousal Limit, cooldown, stops, the motor watchdog
  and everything else act as without it, and at once. After a cooldown a new beat begins when
  automatic mode starts the motor again.
- It works in automatic mode for any plugin, and in plugin mode for the one that has the motor. The
  last plugin to set it counts. It stays when that plugin takes the motor or starts automatic mode
  again.
- **Values outside the limits are held at the nearer end.** 0 BPM is 20 BPM, not an end: a 0 from a
  calculation gone wrong must not leave the output on.
- **A change counts from the next beat,** so there is no double beat and no half break. Call it as
  often as you like, also with the same values.
- Set while the motor runs, it begins with the time off.
- The device's own timer makes the edges, to about 1 ms, whatever the screen, the SD card or Wi-Fi
  do. No time on or off is shorter than 10 ms. This is worked out and tested on a computer, not yet
  measured on a device. While the device writes its flash memory (when a phone is paired, for
  example) a beat can be longer.

**How it ends.** Always with the motor off, except by `end_motor_pulse()`:

| What happens | The motor |
| --- | --- |
| Manual mode, whoever sets it, and `release_motor_control` | Off. Without pulses, manual mode keeps the present speed |
| Any stop | Off, as always |
| Another plugin takes the motor | Off, until that plugin sets a speed |
| The plugin is turned off, removed or replaced, its toy disconnects, or it keeps failing for 5 s | The WebSocket `stop`, as for a plugin that has the motor (see "Losing the motor") |
| `end_motor_pulse()` | **On, steadily,** at the speed set. For a vacuum valve that is suction without end. A plugin for a valve never calls it; it ends the session instead: `request_motor_control`, `set_motor_speed(0)`, `release_motor_control` |

**What others see.** `get_motor_speed()`, the screen, the web page and recordings have the speed of
the time on, not the beats. Bluetooth toys, wired accessories and `speed_change` get the average (the
speed times `duty`): a toy cannot follow the beats, and at the full speed it would run harder than
the motor does. `speed_change` comes when the average changes, not with the beats. A recording names
the rhythm in its `events` column ([Configuration.md](Configuration.md)).

The device's main screen has the rhythm as its title in plugin mode ("Plugin 120 BPM").

If the machine moves the sensor with every beat, the device can take beats for squeezes. Nobody has
measured this yet.

One user has run a valve with it in automatic mode, on 2.1.3-rc.3, and says it works as expected;
nobody has measured it. Older firmware does not have these functions: calling one there is an
error, which ends the handler and leaves the motor running steadily. A plugin for a valve has to find
out before a session, once, for example in `tick`:

```
if $can_pulse == 0 do
  $can_pulse = 1
  get_motor_pulse()
  $can_pulse = 2
end
```

A 1 that stays says that the firmware cannot pulse. When automatic mode starts, the plugin then takes the
motor, sets 0 and keeps it (`request_motor_control`, `set_motor_speed(0)`). It must not give it back in
the same handler: before 2.1.3 the motor then runs on at its old speed.

## `session_start`: a person starts automatic mode (since 2.1.3)

`mode_set` 1 does not say who switched automatic mode on: a plugin that starts it again after a rest of its own
(`start_automatic_control`) sends it too. `session_start` comes only when a person did it: argument `0` for the
device's AUTO button, `1` for the web page, an app or a phone. It comes after `mode_set` 1.

- Begin with it whatever belongs to a new session: a game, a lock, a count, a time limit. With `mode_set` 1 such a
  thing begins again after every rest of another plugin.
- None if automatic mode was on already, or could not be started (a firmware update is running).
- `ble_driver` plugins get it too. WebSocket clients do not.
- Older firmware, 2.1.3-rc.3 included, never sends it.

## `round_start`: automatic mode starts the motor (since 2.1.3)

The event `round_start` comes when automatic mode has started the motor, once for each round:

| Argument | When |
| --- | --- |
| `0` | Automatic mode was switched on, by the user, a client or a plugin (`start_automatic_control`) |
| `1` | The pause after a denial is over and the motor starts again |

- It comes at the control step after the start, with the motor already running, and after `mode_set` 1 (for
  `ble_driver` plugins the order of the two is not fixed).
- MANUAL and AUTO during a pause: the pause goes on, and the round then begins with `1`.
- None if the motor was stopped or taken before that step. None in manual mode or while a plugin has the motor.
- `ble_driver` plugins get it too. WebSocket clients do not: `readings` has the same in `ctl`.
- Up to 2.1.3-rc.3 there was no such event: a plugin had to watch `get_motor_speed` for the motor going on.
- It is not `edge_start`, which says that a squeeze has become a sustained clench.

## The knob while a plugin has the motor (since 2.1.3)

In plugin mode a turn of the knob on the main screen comes to the plugins as the event `knob_turn`, with the
steps turned: above 0 clockwise, below 0 the other way. The firmware itself does nothing with it then. (Up to
2.1.3-rc.3 the knob did nothing at all in plugin mode.)

- Every feature plugin gets it, not only the one that has the motor. One that does not drive the motor at that
  moment must leave it alone. `ble_driver` plugins do not get it.
- Not in manual mode (the knob sets the speed) or automatic mode (it sets the Arousal Limit), nor while the
  controls are locked, or a menu or a message is open. A message that a plugin shows (`notify`) takes the knob too.
- Let a turn down to nothing switch the motor off, as in manual mode, and never let a turn start a motor that
  something else has stopped.

```json
"events": {
  "knob_turn": {"args": ["steps"], "actions": [{"log": "$steps"}]}
}
```

Older firmware never sends it, and loads a plugin that has a handler for it.

## Losing the motor (since 2.1.3)

A plugin that took the motor (`request_motor_control`) loses it, and the motor stops, when:

- it is a `ble_driver` and the toy whose handler took the motor disconnects. The `disconnect` handler
  runs first: call `release_motor_control` there to hand the motor back to manual mode, which
  keeps the speed set last;
- it is replaced while the device runs;
- its errors keep coming, no more than 1 s apart, for 5 s, and it has not called `set_motor_speed`
  in that time. A handler ends at its first error, so one that fails on every `tick` before it
  sets a speed would otherwise leave the motor running for good.

The last one also counts in automatic mode for the plugin that called `set_motor_scale` last in the
session, also with 100, unless it goes on calling it: a plugin that switches the motor on and off
with the scale would otherwise leave it on. All three count for the plugin whose pulses run
(`set_motor_pulse`, above).

It is the WebSocket `stop` (manual mode, motor 0): no plugin can take the motor again until the user
does something ([WebSocket.md](WebSocket.md), `stop`).

## Traps in the plugin language

None of these gives an error at load, and most give none at all. Checked with this firmware; older
versions do the same.

Values and variables:

* **Text made while running is lost.** A plugin variable keeps numbers, byte arrays, and text that is
  written in the plugin file. Text from `concat`, `to_string` or `http_response_body` is gone when the
  handler ends, and the variable then holds the number 0. Keep the number and make the text again, or
  copy the text into a byte array (`bytes_append`).
* **One character counts as its code.** In a calculation or a comparison the text `"5"` is 53, so
  `"5"` + 1 is 54, while `"12"` + 1 is 13. `get_system_config` returns text: a setting of 9 reads as
  57 there.
* **Two settings are not for plugins.** `set_system_config` gives an error for `remote_console_enabled` (Remote
  Console, changed only on the device) and, since 2.1.3, for `remote_update_url` (where firmware updates come from), in
  any letter case. A plugin can be installed by any web page on the network, and must not decide what firmware
  the device gets. For the same reason the device takes no firmware update over a connection from itself.
* **Two more are checked as `configSet` checks them** (since 2.1.3): a `time_zone` that is no POSIX TZ string is an
  error, and so is `use_ssl` without a usable certificate and key on the SD card. The setting stays as it was.
* **The Wi-Fi password is not for plugins** (since 2.1.3). `get_system_config("wifi_key")` is an error; every
  other setting can be read.
* **Text that starts with `$` is taken for a variable.** `notify("$5")` is an error. Put something in
  front of it.
* **A function cannot calculate straight into a plugin variable.** In a function, `$x += 1`,
  `$x = $x + 1` and a call's result put into `$x` are lost. Calculate in a local variable, then
  `$x = local`. In an event handler all of these work.
* **An argument hides a plugin variable of the same name.** In `on :speed_change with speed`, `$speed`
  is the argument.
* **Numbers from a calculation are exact up to 16,777,216** (32-bit floats). `millis()` passes that
  after 4 hours and 40 minutes. Since 2.1.3 the difference of two whole numbers and every comparison of two are exact
  all the same: `now - $last` is right at any time, also when `millis()` turns negative after 24.8 days. A sum is not:
  `millis() + 5000` is up to 128 ms off after days, and an end stored that way may never come. Keep the
  start and the length, and test `now - $start >= length`. Before 2.1.3 differences were off as well.

Errors and limits:

* **An error in a condition does not end the handler.** `if` then runs its `else` part, and `unless`
  its main part. An error anywhere else ends the handler, and so does a function that the firmware does
  not know, also in a condition.
* **A function called without its permission ends the handler with no message and no log line.**
* **A `while` loop ends after 10,000 rounds** without saying so.
* A plugin's errors are shown on the screen at most once every 10 seconds (since 2.1.3). The log has
  them all.

Settings:

* **`set_config` cannot change an on/off setting:** "failed to store key". So a plugin cannot turn
  itself off.
* **`set_config` does not check the setting's range:** 50 is stored with a maximum of 20.
* A changed setting has no event. A toy driver that uses one in `speed_change` applies it at the
  next speed.

Events:

* `arousal_change` carries the arousal value itself, in the same counts as the Arousal Limit (not a
  percentage). It is also sent when nothing changed: at every control step while a menu or another
  page than the main one is open.
* `mode_set` is sent each time a mode is set, also when it is the mode the device is in.
* A driver can get a `tick` before its `connect`.
* `sensor_fault` (since 2.1.3, not for drivers): `1` when the pressure sensor gives no reading and the
  motor was stopped for it, `0` when the readings are back.

## HTTP and HTTPS (`net:http`)

Requests never block. `http_request` returns at once, and the result arrives later as the
`http_response` event, delivered only to the plugin (or BLE driver instance) that made the request.
**The response is available only inside that handler**; it is freed when the handler returns.

| Function | Returns |
| --- | --- |
| `http_request(method, url[, body[, flags]])` | Request ID > 0, or `-1` busy, `-2` invalid method/URL, `-3` not enough memory |
| `http_set_header(name, value)` | `0`, or `-1` (up to 4 headers on the next request) |
| `http_busy()` | `1` while a request is running or waiting to be delivered |
| `http_response_id()` | ID of the response being delivered |
| `http_response_body()` | Body as text (capped at 4096 bytes) |
| `http_response_length()` | Bytes received, or `-1` if the body was cut off at 4096 |
| `http_response_copy(array)` | Copies the body into a byte array |
| `http_json_has(path)`, `http_json_string(path)`, `http_json_int(path)` | Read the JSON body by dotted path, e.g. `state` or `items.0.name`. A body nested more than 16 levels deep is not read, as one that is not JSON (since 2.1.3) |

Event `http_response` (permission `net:http`): payload is the HTTP status, or `-1` connection
failed, `-2` timed out, `-3` out of memory.

Details:

* Methods: GET, POST, PUT, PATCH, DELETE, HEAD. URL up to 255 characters, body up to 1024 bytes,
  10 s timeout.
* A body that looks like JSON is sent as `application/json`, otherwise as a form, unless you set
  `Content-Type` with `http_set_header`.
* `flags = 1` skips TLS certificate verification (self-signed devices). Without it, HTTPS
  servers are verified against the built-in CA bundle.
* HTTPS follows up to 3 redirects. Plain HTTP never follows redirects (one could lead to HTTPS,
  which needs far more memory than was checked for); the plugin gets the 3xx status. Error bodies
  (4xx/5xx) are delivered, so a JSON error code can be read.
* **One request at a time on the whole device.**
* **There may be no network yet.** Since 2.1.3 the device does not wait for Wi-Fi when it starts: in the
  first seconds after power-on (for as long as it takes when the router is away) a request ends with
  `-1`, as at any time without a network. Try again later; do not take the first failure as final.

### Memory

Measured on an EOM3K:

| Request | Peak heap |
| --- | --- |
| Plain HTTP | ~15 KB |
| HTTPS to an internet host (GitHub Pages, verified) | more than 42 KB |

The device has roughly 20-57 KB free, depending on the loaded plugins (each costs roughly 2-3
times its `plugin.json` size while loaded; the Lovense driver alone leaves ~57 KB). On 2.1.0-rc.5
with three plugins (Lovense, Coyote, a ~30 KB feature plugin), Wi-Fi and Bluetooth on, about 20 KB
stays free: plain HTTP fits, HTTPS does not. If plugins leave less than 50 KB when Bluetooth
starts (since 2.1.3 at the start, with Wi-Fi on: 66 KB, because the network is joined after it and takes
about 16 KB), the device skips Bluetooth and shows "Bluetooth off: low memory". A request is
refused with `-3` unless at least 12 KB (HTTP) or 52 KB plus a 20 KB contiguous block (HTTPS) is
free. In practice, **HTTPS works only with one small plugin loaded; use plain HTTP for devices on
your own network.** HTTPS requests also wait while a Bluetooth device is being connected.

TLS uses mbedTLS's fixed buffers. Dynamic buffers (`CONFIG_MBEDTLS_DYNAMIC_BUFFER`) lower the
handshake peak, but they made the online firmware update fail partway through the download, so
they stay off.

### Example: release an OpenSmartTimer

Use the timer's IP address (a DHCP reservation helps). mDNS lookups are enabled in the firmware,
so `smarttimer.local` may also work, but that has not been tested on a device.

```json
"variables": {"rid": 0, "state": ""},
"events": {
  "orgasm_denial": {"actions": [
    {"http_request": ["POST", "http://192.168.1.42/api/v1/timer/release", "{}"], "to": "$rid"}
  ]},
  "http_response": {"args": ["status"], "actions": [
    {"http_json_string": "state", "to": "$state"},
    {"log": "$state"}
  ]}
}
```

## Bluetooth (`ble_driver` plugins)

### Which toys a plugin gets

The plugin's `match` object says it, with one of these or both:

| Field | Takes |
| --- | --- |
| `ble_name` | A toy with exactly this name. Since 2.1.3 also several names with `\|` between them |
| `ble_name_prefix` | Every toy whose name begins with this. One only: a `\|` in it is a character like any other |

```json
"match": {"ble_name": "Nova|Nova 2|Wand|4 Plus"}
```

* Upper and lower case differ, and spaces count: write none beside a `|`. An empty name between two `|` takes
  nothing.
* An empty `ble_name_prefix` takes nothing (before, it took every device nearby).
* Older firmware, and a 2.1.3 installed before the update of 30 December 2026, take the whole text for one name, so
  there a list finds no toy, and there is no `ble_peer_name()`.
* **Only toys that an installed `ble_driver` plugin takes are listed,** in the device's menu and on the web page. The
  same rule picks the plugin when a toy is connected; if several take the name, the first one loaded gets it.
* Since 2.1.3 the device asks for the scan response too, the only place where some toys give their name.
  (Tried on a device, but not yet with such a toy.) A toy that first gives a shortened name is listed by it if a plugin takes it, and then by
  its whole name, which is the one that counts when it is connected.
* `ble_peer_name()` (since 2.1.3, below) tells a plugin for several toys which one it has.

### Functions and events

Writes still go to the first writable characteristic found unless the plugin calls
`ble_use_characteristic`. Everything below applies only to the calling plugin's own connection.

| Function | Permission | Returns |
| --- | --- | --- |
| `ble_use_characteristic(uuid)` | `ble:write` | `1` found and writable, else `0` |
| `ble_tx_busy()` | `ble:write` | `1` while a write is queued or awaiting its response |
| `ble_request_mtu()` | `ble:write` | `0` started (result: `ble_mtu` event) |
| `ble_mtu()` | `ble:write` | Current ATT MTU (23 until negotiated; the EOM offers 256) |
| `ble_read(uuid)` | `ble:read` | `0` started (result: `ble_read` event), `-1` busy, `-2` not found, `-3` not readable |
| `ble_subscribe(uuid[, mode])` | `ble:notify` | Same codes; mode `1` notify (default), `2` indicate, `0` stop |
| `ble_secure()` | `ble:secure` | `0` started (result: `ble_secured` event) |
| `ble_is_secure()` | `ble:secure` | `1` if the link is encrypted |
| `ble_rx_length()`, `ble_rx_byte(i)`, `ble_rx_copy(array)`, `ble_rx_string()`, `ble_rx_uuid()` | none | Data being delivered (inside `ble_read` / `ble_notify`) |
| `ble_peer_name()` | none | Since 2.1.3: the connected toy's name, as it was matched. In `connect` and every later handler of the connection, `disconnect` included; `""` in a call that is not made for a connection |

| Event | Permission | Payload |
| --- | --- | --- |
| `ble_read` | `ble:read` | Bytes read (max 128), or negative error |
| `ble_notify` | `ble:notify` | Bytes received (max 128) |
| `ble_subscribed` | `ble:notify` | `0`, or negative error |
| `ble_secured` | `ble:secure` | `0` when encrypted, or negative error |
| `ble_mtu` | `ble:write` | Negotiated MTU, or negative error |

Details:

* UUIDs: `"150A"`, `"0x150A"`, 8 hex digits, or a full 36-character UUID. Bluetooth-base UUIDs
  match in either spelling.
* One read or subscribe at a time per connection.
* One write is **at most 63 bytes**, and at most `ble_mtu()` - 3: 20 until the plugin has negotiated a
  larger MTU with `ble_request_mtu`. More than 63 is an error and nothing is sent (since 2.1.3;
  before, only the first 63 bytes went out and the call reported success). Send longer data in parts,
  each after `ble_tx_busy()` is `0` again.
* A new `ble_write` replaces a waiting one **of the same kind**, so a toy never gets outdated speeds
  before its stop. Different commands all go out (since 2.1.3; before, any new write replaced the
  waiting one, so of two commands written in one handler only the second was sent). The same kind is
  the same characteristic, the same function (with or without response) and the same command name:
  * `Vibrate:12;` has the name `Vibrate:`, `Air:Level:3;` has `Air:Level:`: up to the last `:`, made of
    letters, digits, `_` and `:`. A command without a value (`Battery;`) is its own name.
  * Everything else is one kind, and the newest replaces a waiting one: byte arrays, text with a
    line end, several commands in one write, single letters.

  Up to 4 kinds wait; a fifth drops the oldest. A toy may get a command twice, but never an older
  value after a newer one, and what the plugin wrote last is what it gets last. For a sequence of
  frames of one kind, wait for `ble_tx_busy()` to be `0` before the next one.
* When the Bluetooth stack is out of buffers or busy, the EOM tries a write again every 50 ms,
  and after 5 tries every 200 ms, until it is out, a newer write has replaced it or the device
  has disconnected (since 2.1.3). `ble_tx_busy()` is `1` for the first 5 tries, then `0`, so that a
  plugin that waits for it goes on and replaces the old frame with its present value.
* `ble_secure` bonds with LE Secure Connections, "Just Works" (the EOM cannot show or enter a
  passkey). Bonds are stored and survive restarts (up to 3). If the device forgot the bond, the
  EOM drops its copy so the next `ble_secure` pairs again.
* The EOM connects to at most 3 Bluetooth devices at once.

## Bytes and crypto (no permission)

| Function | Notes |
| --- | --- |
| `sha256(data, out)` | 32-byte digest into `out` (capacity >= 32) |
| `hmac_sha256(key, data, out)` | Key up to 64 bytes, data up to 128 bytes |
| `random_bytes(out, count)` | Hardware RNG |
| `hex_to_bytes(hex, out)` / `bytes_to_hex(data)` | Spaces, `:` and `-` are ignored in hex |
| `bytes_append(out, data)` | Append a string or array; `-1` if it does not fit |
| `bytes_append_int(out, value, size)` | 1, 2 or 4 bytes little-endian; negative size = big-endian |
| `bytes_read_int(data, offset, size)` | Same sizes; unsigned |
| `bytes_clear(out)` | Length 0 |
| `bytes_equal(a, b, n)` | Constant-time compare of the first `n` bytes |

`data` arguments accept a string or a byte array (up to 128 bytes); `out` arguments are written
in place, up to the array's declared capacity.

## Additions in 2.1.0-rc.5

### Remote events (`remote_*` handlers)

A WebSocket client can trigger a feature plugin's handler with
`{"pluginEvent": {"plugin": "<plugin name>", "event": "release", "value": 0}}`, which runs the
plugin's `remote_release` handler with `value` as its argument. Only handlers whose name starts
with `remote_` can be triggered this way, so a plugin decides what is remotely callable by naming
handlers. Event names after the prefix: lowercase letters, digits and `_`, up to 24 characters.
`ble_driver` plugins cannot be triggered (their events go to per-device instances).

```json
"remote_release": {"args": ["value"], "actions": [
  {"http_request": ["POST", "http://192.168.1.42/api/v1/timer/release", "{}"], "to": "$rid"}
]}
```

The handler runs on the web server task: keep it short (`http_request` returns at once).

### New and changed events

| Event | Payload | Notes |
| --- | --- | --- |
| `edge_start` | arousal level | Orgasm detection starts tracking a sustained clench. Only while detection is armed. Registered before rc.5 but never fired. |
| `orgasm_denial`, `orgasm_permit`, `orgasm_start` | arousal level | Was always 0 before rc.5 |
| `lock_changed` | 1 locked, 0 unlocked | From a plugin, a WebSocket `setLock` or the BACK+OK escape hatch |
| `config_changed` | 0 | After the device settings are saved |

`ble_driver` plugins now also receive `orgasm_denial`, `orgasm_permit`, `orgasm_start` and
`edge_start`, as well as `speed_change` and `arousal_change`.

## Testing

`tools/plugin-tests/` has the test plugins and scripts used to validate these functions on a
device.
