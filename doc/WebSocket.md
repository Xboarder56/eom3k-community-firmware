# WebSocket Communication

The Edge-o-Matic 3000 serves as a WebSocket host for streaming data over wireless networks. The NoGasm UI project makes 
use of this, but you are free to develop your own interface.

The WebSocket is at `/` on the device's web port. Since 2.1.1-dev.15 a plain browser request for
`/` (not a WebSocket upgrade) gets the device's own page ([WebUI.md](WebUI.md)), which uses this
API over the same address. WebSocket upgrades to `/` work as before.

The WebSocket interface uses JSON serialization for both sending and receiving packets. The structure of a payload sent 
TO the Edge-o-Matic is a key-value object with each key corresponding to a command, and a value corresponding to the 
arguments to that command. Responses streamed from the device should be handled similarly. 

**Find a command:**

| For | Read |
|---|---|
| Rules for every client: replies, errors, limits, what changed for old clients | [Compatibility, errors and limits](#compatibility-errors-and-limits) |
| Stop, motor, mode and lock | [`stop`](#stop), [`setMotor`](#setmotor), [`setMode`](#setmode), [`setLock`](#setlock), [`resetDenials`](#resetdenials) |
| State, readings and events | [`getState`](#getstate), [`streamReadings`](#streamreadings), [`streamEvents`](#streamevents), [`info`](#info), [`clientList`](#clientlist), [`phoneName`](#phonename) |
| Bluetooth toys and wired accessories | [`getDevices`](#getdevices), [`bluetoothScan`](#bluetoothscan), [`bluetoothConnect`](#bluetoothconnect), [`bluetoothDisconnect`](#bluetoothdisconnect), [`accessoryScan`](#accessoryscan), [`accessoryConnect`](#accessoryconnect), [`accessoryList`](#accessorylist) |
| Settings | [`configSet`](#configset), [`configList`](#configlist), [`configSave`](#configsave), [`configSchema`](#configschema) |
| Calibration and recordings | [`calibrate`](#calibrate), [`mark`](#mark), [`recordingStart` and `recordingStop`](#recordingstart-and-recordingstop), [`logList`](#loglist), [`logGet`](#logget) |
| Plugins | [`pluginList`](#pluginlist), [`pluginEvent`](#pluginevent), [`pluginInstall`](#plugininstall), [`pluginRemove`](#pluginremove), [`pluginConfig`](#pluginconfig), [`pluginConfigSet`](#pluginconfigset) |
| Firmware, clock and the device | [`firmwareInfo`](#firmwareinfo), [`firmwareOnline`](#firmwareonline), [`firmwareUpload`](#firmwareupload), [`restart`](#restart), [`time`](#time), [`setTime`](#settime), [`getWiFiStatus`](#getwifistatus), [`getSDStatus`](#getsdstatus), [`serialCmd`](#serialcmd) |
| What the device sends by itself | [`configList`](#configlist-1), [`serialCmd`](#serialcmd-1), [`wifiStatus`](#wifistatus), [`readings`](#readings), [`event`](#event) |

**An example request sent to the WebSocket channel:**

```json
{
    "configSet": {
        "motor_max_speed": 255
    },
    "configList": {
        "nonce": 1234
    }
}
```
 
**The associated response:**

```json
{
    "configList": {
        "nonce": 1234,
        "_filename": "/config.json",
        "motor_max_speed": 255,
        …
    }
}
```

Multiple commands can be sent in either direction, but only one of each command type can be specified. It is recommended
that you send only one command per request. To track responses to commands, you can use the “nonce” parameter, which 
every command that takes an object supports. This is a number or a text that is returned with the associated response
and can be used to filter duplicate responses. A number may have up to 15 digits; send a longer one as text. Before 2.1.3 only whole numbers up to 2147483647 came back as sent.

**Replies.** Every command's reply comes back under the command's name. A `nonce` is returned
only when the command's value is an object that has one (`"getState": {"nonce": 7}`; a bare value
such as `"setMotor": 128` cannot carry one). A command whose reply would be empty (for example a
`configSet` that worked, sent without a `nonce`) sends no reply at all. A failed command's reply
has `error` and/or `errno` and `code` (below).

**Text.** Everything the device sends is valid UTF-8 (since 2.1.3). A setting or plugin text that is
not, such as a network name in a `config.json` saved in another encoding, has its bad bytes sent as `?`;
do not send such a value back with `configSet`.

**Who hears of a change.** A client is told of what others do only by the messages it subscribes to
(`streamReadings`, `streamEvents`). No event says that another client, or someone at the device, started or
stopped a recording, changed a plugin's settings, removed a plugin or reset the denial count: ask
`getState` (or `pluginConfig`, `logList`) now and then if your client shows these.

**Four connections.** The server has room for four, page loads included. A fifth is let in, and the one that has
**sent** nothing for the longest time is closed for it, also if it is receiving readings. A client that only listens
should send a WebSocket ping or a small command (`time`, `getState`) every 10 seconds or so, and reconnect when
it is closed.

### Compatibility, errors and limits

The API only grows: commands, fields and events are never removed or renamed, and a field never
changes type. New behavior is opt-in, so existing clients keep working. The exceptions, in
2.1.1-dev.15: `configLoad`, which never did anything, was removed (now `unknown_command`), and
`restart` now replies and is refused during a session (see each); the `sdStatus` message, never
sent, is no longer documented. `info` reports what a
build supports (since 2.1.1):

```json
"info": {
    "device": "Edge-o-Matic 3000", "serial": "…", "hwVersion": "2.4.1", "fwVersion": "2.1.1",
    "apiLevel": 1,
    "features": ["readingsHz", "errorCodes", "getWiFiStatus", "getSDStatus", "getState", "streamEvents",
                 "recordingState", "mark", "calibration", "configSchema", "readingsFull", "denialReason",
                 "pluginInstall", "logGet", "serialCmd", "readingsDropped", "recordingControl",
                 "clientList", "pluginRemove", "setTime", "configSave",
                 "timeQuery", "restartReply", "configRestart", "stop", "calibrate",
                 "inflation", "knobLight", "statePlugins", "pluginConfig", "configResult",
                 "phoneLink", "firmwareUpdate", "motorPulse", "logGetBinary", "calibrateLimit",
                 "bluetoothScan", "accessoryPort", "phoneName"],
    "transport": "ws",
    "readingsMaxHz": 50,
    "maxFrame": 4096,
    "maxDepth": 8
}
```

`apiLevel` goes up by one with each set of additions (absent before 2.1.1).

**Errors.** A failed command keeps the existing `error` text and/or `errno` number and, since
2.1.1, adds a stable `code` string meant for programs: `unknown_command` (`"error": "NOT
IMPLEMENTED"`), `parse_error` (invalid JSON, top level), `busy` (firmware update in progress;
never for `stop` and the `firmware...` commands),
`invalid_argument` (`errno` 1), `failed` (`errno` -1), `not_found` (`errno` 255),
`subcommand_not_found` (253), `subcommand_required` (254), `frame_too_large`,
`nesting_too_deep`, `too_many_values`, `too_many_commands` (since 2.1.3), `no_memory` (the device
ran short of memory; see **Memory** below). Over Bluetooth Remote (feature `phoneLink`) a
message can also be answered `ble_frame_error`, `ble_busy` or `reply_too_large`, a command
not offered there `not_over_ble`, and a message the phone sent before a Stop characteristic write
`stopped`: see [BLE.md](BLE.md) section 11.4.
During a firmware update, or while the device updates its plugins (Update > Update Plugins), every command
but `stop`, `firmwareInfo`, `firmwareOnline`, `firmwareUpload` and unlocking (`setLock` false) is answered `busy`; `updating`, which some commands
list, comes only if the update starts while the command is already being handled.
Commands add codes of their own, listed with each command. The control lock (`setLock`, or a plugin's
`lock_controls`) locks the device's buttons and knob; over the WebSocket only `pluginConfigSet`
(except turning a plugin off), starting `calibrate` and its `apply` with a `limit`, firmware updates, and searching for
or connecting accessories are refused with `locked` while it holds.

**Frame size.** Inbound frames larger than `maxFrame` bytes (4096) are answered with
`{"error": "Frame too large", "code": "frame_too_large"}` and the connection is closed. A full
`configSet` is about 2 KB.

**Nesting.** A message with more than `maxDepth` levels (8) of nested objects and arrays is
answered with `{"error": "JSON nested too deeply", "code": "nesting_too_deep"}` and is not
parsed; the connection stays open. Commands use two levels. Firmware that does not report
`maxDepth` has no such check: do not send it deeply nested messages.

**Size of a message.** Since 2.1.3 a message may hold at most 256 values (every object, array,
string, number, `true`, `false` and `null` counts once; a full `configSet` of every setting has
about 80) and at most 16 commands. More values are answered with `{"error": "Too many values in
one message", "code": "too_many_values"}`, more commands with `{"error": "Too many commands in one
message", "code": "too_many_commands"}`. In both cases nothing in the message runs, and the
connection stays open. Each value takes device memory while the message is handled, and every
command's reply is kept until the message is answered, so the limits keep one message from using
up the device's memory. Send one command per message where you can, as the web page does.

**One frame per message.** A message split into WebSocket fragments is not put together: the first
fragment is taken as the whole message (normally answered `parse_error`), the others are ignored. A
`stop` sent that way does not run. A binary message is a piece of a firmware file
(`firmwareUpload`; before 2.1.3 it got no answer). Valid JSON that is not an object
(`"stop"`, `["stop"]`), get no answer, and nothing runs. Browsers and the usual libraries send short messages in one frame.

**Memory.** When the device runs short of memory it answers `{"error": "Out of memory", "code":
"no_memory"}`, at the top level or under the command's name. This does not mean nothing ran:
a command is skipped only when the device cannot set up its reply before running it, or (since
2.1.3) when it is not the first command of its message and free memory is below 20 KB, the level
at which readings pause. `stop` is not skipped (since 2.1.3 also not without memory to parse the
message or for its reply), and its reply may then be missing, or be `no_memory`. Send it alone: a
message of up to 63 bytes needs no memory to arrive; for a longer one without memory the connection is
closed and nothing runs. Skipped commands have no reply of their
own, and the top-level `no_memory` says some were skipped. If the
commands ran but the finished reply could not be built or printed, their results are lost and a
single top-level `no_memory` is sent instead. Before repeating a command that is not safe to run
twice, read the device's state (for example with `configList`).

A contract test (`tools/ws-stress/ws_contract.py`) checks every build against reply shapes recorded
from 2.1.0, so a change that would break an existing client fails the test.

**Serial log.** The device writes each command, its reply and each frame's type to its USB serial
log only with the setting `log_ws_commands` on (off by default; since 2.1.1-dev.18). At 115200 baud
each byte logged takes about 0.1 ms, during which the server does nothing else, so with it on every
command is slower (a 2 KB `logGet` by about 25 ms). Warnings and errors are logged either way.


## Server Commands

These commands are recognized by the WebSocket server running on the Edge-o-Matic 3000:
 

### `configSet`
Sets one or more configuration values.

**Arguments:**

|Argument|Type|Description|
|---|---|---|
|*|\<any>|Config keys / values|

**Example:**
```json
"configSet": { 
    "motor_max_speed": 255 
}
```

One setting cannot be changed this way: `remote_console_enabled`, the switch that lets
`serialCmd` run (since 2.1.1). It is changed only at the device, in its menu or in `config.json`
on the SD card; otherwise anyone on the network could turn it on, and it would protect nothing.
A `configSet` that would change it is refused as a whole, with `"code": "local_only"`, and none
of its other values are applied. Sending the value it already has (as `true` or `false`) is
accepted, so a client that sends back everything `configList` gave it keeps working.
`configSchema` marks such a setting with `"localOnly": true`.

`remote_update_url`, the address firmware updates come from, is taken only from the device's own page or from a
program that is no browser (since 2.1.3; see `firmwareInfo`, "Only from the device's own page"), and from a phone over
Bluetooth Remote. From any other page it is left out and listed in `ignored`, `ignoredReasons` is
`{"remote_update_url": "not_own_page"}`, and `address` names the page to use. The other values of the same `configSet` are
in use. Sending the value it already has is no change and not listed.

A `time_zone` that is not a POSIX TZ string is refused the same way, with `"code":
"invalid_argument"` (since 2.1.1; see `setTime`). A value that is not an object is refused with
`invalid_argument`. Out-of-range numbers are corrected, not refused (see `configSchema`). A
`configSet` that worked replies only with its `nonce` (nothing without one), unless there is
something to report (below); the settings are saved to the card shortly after, and then every client subscribed with `streamReadings` gets a
`configList` message and every `streamEvents` subscriber a `config_changed` event. Since
2.1.1-dev.15 the save runs on a task of its own, so neither the reply nor the control loop waits
for the card (a save used to pause the control loop for about 100 ms); a burst of `configSet`s is
one save, and a change that comes in while a save runs is saved again after it.

**What was not taken or not saved** (since 2.1.3; `info.features` has `configResult`). The reply
says so with two more members, each absent when there is nothing to report. They are no error: there is no
`error`, `errno` or `code`, and the other values of the same `configSet` are in use.

|Member|Type|Description|
|---|---|---|
|ignored|Array|Names (as sent) of the members that changed nothing: not a setting (a misspelled name), a value of the wrong type, a text longer than `maxLen`, or a number the setting cannot hold (such as 256 or -1 for `motor_max_speed`). A number that is only out of range is corrected and not listed. `use_ssl` is listed when turning it on would leave no web page: the certificate or key is missing from the SD card or unusable; with it on already, so are `ssl_cacert_path` and `ssl_prvtkey_path` for files that cannot be used ([Configuration.md](Configuration.md#https-use_ssl)). `nonce`, `notSaved` and names that begin with `_` or `$` are never listed, so everything `configList` gave can be sent back|
|ignoredReasons, address|Object, String|Only when `remote_update_url` was left out: see above|
|notSaved|String|The values are in use, but are gone after a restart: `no_sd` (there is no SD card) or `save_failed` (the last save could not write the card; this one is still tried)|

```json
"configSet": { "nonce": 7, "ignored": ["motor_max_sped"], "notSaved": "no_sd" }
```

The reply does not wait for the card, so the first write that fails is not in it. It is in what
follows the save: the `configList` message and the `config_changed` event have the same `notSaved`
(`no_sd` or `save_failed`) when that save did not work, and lack it when it did. To be certain, send
[`configSave`](#configsave) and read its answer. Without a `nonce` a reply is sent only when it has
one of these members or the next ones.

**Settings that need a restart** (since 2.1.1-dev.15; `info.features` has `configRestart`). Most settings apply at once. The ones `configSchema`
marks `"restart": true` are read only when the device starts (Wi-Fi, Bluetooth, the server's port
and TLS, host name, mDNS, language file): they are stored and saved, but do nothing
until the device restarts. When such a setting now holds another value, the reply adds two members;
they are absent otherwise (sending the value it already has, or a value that is refused or put back,
adds nothing):

```json
"configSet": { "nonce": 7, "restartNeeded": true, "restartKeys": ["wifi_ssid", "hostname"] }
```

`restartKeys` lists the settings that changed, also one the device changed itself while checking
the values; it is left out if the device ran out of memory building it, `restartNeeded` is not.
To apply them, send
[`restart`](#restart), which is refused while a session is running. The device menus apply the
Wi-Fi and Bluetooth switches and the language at once; a Wi-Fi reconnect from
the Networking menu also applies the network settings.
 

### `configList`
Requests all config values to be sent. The reply has `_filename` (the settings file on the card)
and every setting by its key, side by side (see `configList` under Server Responses).

**Example:**
```json
"configList": null
```


### `configSave`
Since 1.0.2; does something since 2.1.1-dev.15 (`info.features` has `configSave`; before that it
did nothing and replied only with the `nonce`). Writes the settings to their file on the SD card
now: the file they were loaded from (`_filename` in `configList`, normally `/config.json`). The
old file is kept as `config.json.bak`. `configSet` saves by itself a moment later, so this is only
needed by a client that wants to know the file is written. Takes any value (`{}`; an object may
carry a `nonce`); there is no path argument. Not refused during a session (`configSet` is not
either). No `configList` message or `config_changed` event follows: the settings did not change.

The reply has `saved: true` and `path`, the file on the card. Refused with `code` `no_sd` (no SD
card) or `save_failed` (the file could not be written; `error` says why). The reply waits up to 4
seconds for the card; a card slower than that gets `save_failed` with an `error` saying the save
goes on, and the file is then written when the card gets to it.

If the device loses power or restarts while it writes the file, it starts the next time with
`config.json.bak`, the settings before that save (since 2.1.1-dev.15; it shows "Settings restored
from config.json.bak."); a cut-short `config.json` is kept as `config.json.bad`.

```json
"configSave": {}
```
**Reply:**
```json
"configSave": {"saved": true, "path": "/config.json"}
```

`configLoad` (since 1.0.2, never did anything) was removed in 2.1.1-dev.15 and is now an unknown
command (`unknown_command`). The file cannot change while the device runs: the card is mounted
once at power-on (a card taken out and put back is not used again until a restart), and only the
device's own saves write `config.json`. Re-reading it would at best undo a `configSet` not yet
saved.
Settings from a card edited on a computer are read at power-on.
 

### `configSchema`
Describes every setting: its key, type, default, limits, unit and help text, so a client can
build a settings form without a list of its own (check `info.features` for `configSchema`). The
descriptions are generated from the same definitions the firmware loads and saves settings with.
Current values are not included; `configList` has those. Two settings that do nothing in this
firmware, `store_command_history` and `console_basic_mode` (read only by the serial console, which
it never starts), are left out since 2.1.1-dev.17; `configList` still lists them and `configSet`
still accepts them.

The whole description is about 17 KB (74 settings, 6 pages; 6 KB in 2 pages without the help), more than the device should hold in memory at once, so
it comes in pages of at most 3 KB. Ask for the first page, then for the page at `next` until a
reply has no `next`.

**Arguments** (all optional):

|Argument|Type|Description|
|---|---|---|
|offset|Numeric|Number of the first setting wanted (default 0)|
|key|String|Describe this one setting only (any letter case)|
|help|Boolean|`false` leaves the help texts out: the whole schema then fits two pages|
|nonce|Numeric|Returned in response|

**Example:**
```json
"configSchema": { "offset": 0, "nonce": 5 }
```

**Response:**

|Parameter|Type|Description|
|---|---|---|
|total|Numeric|Number of settings|
|offset|Numeric|Number of the first setting in `items`|
|count|Numeric|Number of settings in `items`|
|next|Numeric|`offset` to ask for next; absent on the last page|
|items|Array|One object per setting, in `configList` order|

Each item:

|Field|Type|Description|
|---|---|---|
|key|String|Name of the setting, as in `configList` and `configSet`|
|type|String|`"int"`, `"bool"`, `"string"` or `"enum"` (a number that stands for one of a few choices)|
|default|\<any>|Value after a factory reset; `null` for a string that has none|
|min, max|Numeric|Smallest and largest value the firmware accepts. Absent where there is no limit of its own (a time in ms may be any positive number)|
|minNonZero|Numeric|The setting is either 0 (off) or at least this|
|maxLen|Numeric|Longest string kept, in bytes|
|values|Array|Names of an enum's choices, for the numbers 0 upwards|
|unit|String|`"ms"`, `"s"`, `"Hz"` or `"%"`|
|secret|Boolean|`true` for the Wi-Fi password: do not display its value|
|localOnly|Boolean|`true` for a setting `configSet` refuses to change (`remote_console_enabled`): show it read-only|
|restart|Boolean|`true` for a setting that takes effect only after a restart (see `configSet`)|
|help|String|Help text, as shown on the device where the setting has a menu item|

`min`, `max` and `minNonZero` are what the firmware would correct a value to **now**: a few
depend on another setting (`motor_min_speed` cannot exceed `motor_max_speed`,
`od_rhythmic_interval_max_ms` cannot be below `od_rhythmic_interval_min_ms`), so read the schema
again after changing those. `configSet` corrects an out-of-range value instead of refusing it. A number
the setting cannot hold (such as 256 or -1 for `motor_max_speed`) or a value of the wrong type is
ignored, not corrected: the setting keeps its value.

```json
"configSchema": {
    "nonce": 5, "total": 74, "offset": 0, "count": 26, "next": 26,
    "items": [
        {"key": "wifi_ssid", "type": "string", "default": "", "maxLen": 32, "help": "Your WiFi SSID."},
        {"key": "wifi_key", "type": "string", "default": "", "maxLen": 64, "secret": true, "help": "…"},
        {"key": "motor_max_speed", "type": "int", "default": 128, "min": 0, "max": 255, "help": "…"},
        {"key": "update_frequency_hz", "type": "int", "default": 50, "min": 10, "max": 100, "unit": "Hz", "help": "…"},
        {"key": "od_mode", "type": "enum", "default": 0, "min": 0, "max": 3,
         "values": ["auto", "rhythmic", "sustained", "series"], "help": "…"},
        {"key": "od_auto_rezero_ms", "type": "int", "default": 0, "min": 0, "minNonZero": 30000, "unit": "ms", "help": "…"}
    ]
}
```

Errors: `invalid_argument` (an `offset` that is not a whole number from 0 to `total`, a `key` that
is not a string, a `help` that is not a boolean), `not_found` (no setting with that `key`),
`failed` (one setting's description does not fit a page; should not happen), `no_memory`. A reply with an error has no `items`.


### `serialCmd`
Since 2.1.1 (`info.features`: `serialCmd`). Runs one **read-only** command of the device's
console and replies with what it printed: the files on the SD card, the settings as the device
holds them, tasks and memory. It is meant for finding out what a device is doing without taking
the card out. `tools/ws-stress/ws_contract.py <device-ip> --serial` checks all of it.

**Off unless the owner turns it on at the device.** `serialCmd` works only while Remote Console
is on: Networking > Remote Console in the device's menu, or `"remote_console_enabled": true` in
`config.json` on the SD card ([Configuration.md](Configuration.md), "Remote Console"). The
setting cannot be changed over the WebSocket or by a plugin (see `configSet`). While it is off,
every `serialCmd` is answered with `"code": "remote_console_off"` and nothing of the request is
looked at.

The WebSocket has no password. With Remote Console on, anyone on your network can list the SD
card and read the text files on it (32 KB or smaller), plugin files and old copies of
`config.json` included. The Wi-Fi password and a file with a private key are never sent (see
below). Leave it off when you do not need it.

**Arguments:**

|Argument|Type|Description|
|---|---|---|
|cmd|String|One command line: 1 to 200 bytes, no line breaks or other control characters, at most 14 words. Quotes and `\` work as on the console (`ls "my folder"`)|
|nonce|Numeric|Returned in response|

**Commands.** Only these run. The list is a list of what is allowed: a console command added to
the firmware later is not reachable here until it is put on it.

|Command|Prints|
|---|---|
|`help`, `help <command>`|The console's commands. It lists all of them, also those that cannot be run here|
|`echo <words>`|Its words, one per line|
|`pwd`|The SD card's folder. Every command starts there; nothing is kept between commands|
|`ls`, `ls <folder>`|The files and folders in a folder of the card|
|`cat <file>`|A text file of the card, 32768 bytes at most|
|`system tasklist`|Every task with the least free stack it has had, and the heap|
|`system time`|The device's clock|
|`config list`|All settings, as the device holds them (JSON)|
|`config get <key>`|One setting|

Everything else is refused with `"code": "not_allowed"`, and the error text names the reason and
the list above. That covers every command that changes something (`cd`, `mkdir`, `rm`, `fget`,
`fput`, `load`, `config set`, `config save`, `config load`, `system restart`, `system color`,
`system screenshot`), the I2C commands (`bus scan`, `bus read`, `bus write`, `bus writestr`),
`run`, the console's one-letter short names, output to a file (`>`, `>>`), options (`cat -b`), a
path with `..` in it, and arguments a command does not take. To change settings use `configSet`;
to put a plugin on the card use `pluginInstall`; recordings are downloaded with `logGet`.

**What is sent.** The first 3072 bytes of the output; more is cut off and the reply has
`"truncated": true`. Bytes that are not valid UTF-8 text arrive as `?`. The Wi-Fi password is
replaced by `********` wherever it appears: in `config list`, `config get wifi_key` and in any
file. `cat` sends no file that is not text (`binary_file`) and no file with a private key in it
(`private_key`): the HTTPS server's key is a file on the card.

**Response:**

|Parameter|Type|Description|
|---|---|---|
|text|String|What the command printed|
|exit|Numeric|The console's result: 0 if the command succeeded, otherwise not (-1: it failed, and `text` says why; 1: wrong arguments)|
|stackFree|Numeric|Bytes of its 8192-byte stack the command never used (for the firmware's developers)|
|truncated|Boolean|Present and `true` if the output was cut at 3072 bytes|
|nonce|Numeric|Same as initial request|

**Example:**
```json
"serialCmd": {
    "cmd": "config get motor_max_speed",
    "nonce": 1234
}
```
```json
"serialCmd": {
    "nonce": 1234,
    "exit": 0,
    "stackFree": 5216,
    "text": "128\n"
}
```

A reply with an error has no `text`. Refused with `code`:

|Code|When|
|---|---|
|`remote_console_off`|Remote Console is off (the default)|
|`invalid_argument`|No `cmd`, not a string, empty, over 200 bytes, a control character in it, or more than 14 words|
|`not_allowed`|The command, or the way it was written, is not on the list|
|`no_sd`|`ls` or `cat` without an SD card|
|`session_active`|`cat` while automatic or plugin mode is running or the motor is on (the card is needed; `ls` and the other commands still work)|
|`recording_active`|`cat` while a recording is being written|
|`too_large`|`cat` of a file over 32768 bytes; the reply has `size` and `maxSize`|
|`binary_file`|`cat` of a file that is not text|
|`private_key`|`cat` of a file with a private key in it|
|`low_memory`|Less than 40960 bytes of memory are free (the reply has `freeHeap` and `minFreeHeap`): a command needs up to 22 KB for a moment, and the device comes first. Try again later|
|`timeout`|No result within 10 seconds. The command is left to end by itself; until it has, `serialCmd` answers `busy`|
|`busy`|An earlier command that timed out is still running|
|`updating`|A firmware update is running|
|`no_memory`|The device could not build the reply|


### `getWiFiStatus`
Since 2.1.1. Returns the Wi-Fi status (same fields as the `wifiStatus` message) in the reply.
Supports `nonce`.

**Example:**
```json
"getWiFiStatus": {}
```
**Reply:**
```json
"getWiFiStatus": { "ssid": "MyNetwork", "ip": "192.0.2.50", "rssi": -61, "connected": true }
```
 

### `getSDStatus`
Since 2.1.1. Returns the SD card's size. Supports `nonce`.

|Field|Type|Description|
|---|---|---|
|size|Numeric|Size of the card in MB (1,000,000 bytes); 0 without a card|
|sizeBytes|Numeric|Size of the card in bytes; 0 without a card|
|type|String|Type of card (always empty)|

The card is mounted once, at power-on, and these are its values then: a card taken out later still
shows its size, and a card put in later shows 0 until a restart. `getState` `sdCard` says whether a
card is there; since 2.1.3 it turns false when a card that was taken out is noticed.

**Example:**
```json
"getSDStatus": {}
```
**Reply:**
```json
"getSDStatus": { "size": 7948, "sizeBytes": 7948206080, "type": "" }
```
 

### `setTime`
Since 2.1.1 (`info.features` has `setTime`). Sets the device's clock and/or its time zone, for a
device on a network without internet (it sets its clock from a time server otherwise). Recordings
are named by this clock (`log-YYYYMMDD-HHMMSS.csv` in local time; `log-boot<N>-<seconds>.csv`
before the clock is set).

|Argument|Type|Description|
|---|---|---|
|time|Numeric|Seconds since 1970-01-01 UTC, whole, from 2025-01-01 to 2038-01-19 (the device's clock ends there)|
|timeZone|String|Optional. A POSIX TZ string, stored as the `time_zone` setting ([Configuration.md](Configuration.md), "Recording names")|

`{"setTime": 1764900000}` is short for `{"setTime": {"time": 1764900000}}`. Either argument may be
left out, not both.

The clock is set **only until the device has set it from a time server (SNTP)** in this start:
from then on that time is right, and `timeSet` is `false` with `synced: true`. Until then any
client on the network can set any time in the range, as with every command (there is no
password). A wrong time cannot make a recording replace another: a name already on the card gets
`-1` to `-9`. The time zone is applied and saved whether or not the clock is set. Since
2.1.1-dev.15 it is applied at the control loop's next step (within about 30 ms, longer while the
Update menu is open), so a `time` sent at once may still show the old `local` offset.

The reply has `timeSet`, `synced`, `time` (the clock now, seconds since 1970 UTC), `timeValid`
(the clock reads 2025 or later) and `timeZone`. Refused with `code` `invalid_argument` if `time`
is not a whole number in the range or `timeZone` is not a TZ string; nothing is changed then.
```json
"setTime": {"time": 1764900000, "timeZone": "PST8PDT,M3.2.0,M11.1.0"}
```
**Reply:**
```json
"setTime": {"timeSet": true, "synced": false, "time": 1764900000, "timeValid": true,
            "timeZone": "PST8PDT,M3.2.0,M11.1.0"}
```


### `firmwareInfo`
Since 2.1.3 (`info.features` has `firmwareUpdate`; not over Bluetooth Remote, nor are the two commands
below). How a firmware update goes, asked for by this client or another; also answered during the
update. Takes `{}`.

|Key|Type|Description|
|---|---|---|
|version|String|The firmware that runs, as `info` `fwVersion`|
|partition|String|Where it runs from, `"app0"` or `"app1"`. Every update changes it: the sure sign, after the restart, of whether the new firmware runs, also when both have the same version|
|confirmed|Boolean|`false` while a new firmware is on trial: it keeps itself after 30 seconds, and a restart before that goes back to the old one|
|allowed|Boolean|Whether this connection may update the device (see "Only from the device's own page")|
|address|String|The device's own address, `http://192.168.1.20/`: the page to open where `allowed` is `false`. Empty without one|
|state|String|`idle`, `preparing`, `receiving` (an upload: send the pieces), `downloading` (online), `verifying`, `restarting`, or `ending` (over; back to normal in a moment)|
|upload|Boolean|During an update: a file that a client sends (`true`) or the online update|
|done, size|Numeric|During an update: bytes written so far, and in all (0 until it is known)|
|result|String|Why the last update asked for over the WebSocket ended without a new firmware, until the next one starts or the device restarts: see the table below. Left out if there was none|

```json
"firmwareInfo": {}
```
**Reply:**
```json
"firmwareInfo": {"version": "2.1.3", "partition": "app0", "confirmed": true,
                 "allowed": true, "address": "http://192.168.1.20/", "state": "receiving",
                 "upload": true, "done": 409200, "size": 1622208}
```

**What an update does,** for both commands below. The reply only says that it was accepted
(`state` `preparing`); then the device prepares, which takes up to about 15 seconds while toys
disconnect: it disconnects every Bluetooth accessory and Bluetooth Remote, stops wired accessories,
and pauses Bluetooth. From then until the restart nothing can start the motor, plugins stand still and
every other command but `stop` and unlocking (`setLock` false) is answered `busy`. Ask `firmwareInfo` about once a second. When the
new firmware is in place `state` is `restarting` for about 3 seconds, then the device closes the
connections (1012) and restarts. If it ends in any other way, the firmware that ran goes on running,
everything works again, Bluetooth is started again (the toys must be connected again), `state` is
`idle` and `result` says why.

**Only from the device's own page.** `firmwareOnline` and `firmwareUpload` (`check`, `abort` and the pieces
too) are taken from the device's own page, not from another web page; other commands do not ask. Otherwise a web page
from anywhere, open in a browser on the same network, could replace the firmware. The page's site is in the
`Origin` header of the WebSocket's handshake. It is the device's own if its host and port are those of

- the request's `Host` header: whatever name the device is reached by, `http://eom3k/`, a router's name, a
  forwarded port, or a domain behind a reverse proxy that passes `Host` on, or
- the first entry of `X-Forwarded-Host`, for a proxy that puts its own in `Host`, or
- the device's IP address, or `<name>.local` as it announces itself over mDNS now, with `http` or `https` and the
  port as its server runs.

Letter case, a dot at the end and the default port of the Origin's scheme do not matter (`https` in front of the
device's `http` is fine). A page cannot set any of the three headers. More to it:

- Everything else, `null` too (a page opened from a file), is refused with `code` `not_own_page` before anything of the
  command is looked at. For the own page that happens only behind a proxy that replaces `Host` and does not say so:
  let it pass `Host` on ([WebUI.md](WebUI.md#firmware-updates)), or open `address` for the update.
- This does not keep out DNS rebinding, where somebody points a name of theirs at the device's address, so that `Origin` and
  `Host` agree.
- Without an `Origin` the client is allowed: it is a script or a tool, not a browser, and could write any
  header it likes. This keeps out web pages, not programs on your network: those need no password, as for
  every command.
- A connection from the device to itself, as a plugin could make one, may not update it.
- `remote_update_url`, where updates come from, belongs to it: `configSet` takes it from another web page no more than an update,
  and a plugin's `set_system_config` never.

An update asked for this way never ends a session or a recording. Refused with `code`, before
anything is stopped:

|Code|When|
|---|---|
|`updating`|Another update is under way, from a client or in the device's Update menu|
|`locked`|The controls are locked|
|`session_active`|Automatic or plugin mode is running, or the motor is on|
|`recording_active`|A recording is running or still being saved|
|`busy`|A plugin is being installed, or the device is connecting or searching for an accessory|
|`not_confirmed`|The firmware that runs is itself new and has not kept itself yet (30 seconds after its first start)|

`result` can be any of these (it came up while the device prepared), or:

|`result`|Why|
|---|---|
|`cancelled`|`abort`|
|`disconnected`|The connection that sent the file closed|
|`timeout`|No piece came for 20 seconds|
|`toy_connected`|A Bluetooth accessory would not disconnect|
|`accessory_no_answer`|A wired accessory did not answer its stop. If it was unplugged, start the update again: it then goes on|
|`accessory_failed`|A wired accessory did not take its stop|
|`flash_failed`|Writing to the device's flash failed|
|`verify_failed`|What arrived is not whole and undamaged (SHA-256), not the file that was announced, or, online, not firmware for this device|
|`no_update`|Online: the device's update feed has nothing newer|
|`feed_failed`|Online: the feed did not answer, or not with a version|
|`download_failed`|Online: the download broke off, or the image is larger than the partition|

**What is safe.** Only the app partition that is not running is written. The device starts from it only after
all of it was written and its SHA-256 found right, so a lost connection, a closed page or a power cut
leaves the running firmware in place. The version that was in the other partition is gone once writing
has begun. A new firmware that does not run for 30 seconds is taken back by the next restart, on a
device whose bootloader can (doc/UserGuide.md, "Automatic rollback").

**What stands still.** While the flash chip erases, the device does nothing else: no task runs, no reply
goes out, the screen stays as it is. The flash is erased in blocks of 64 KB, each one pause of about
0.15 s (typical chip data, not measured; a chip may take up to 2 s for a block). An online update erases
the room for the whole image when its download begins: about 4 s of such pauses with a moment between
them, in which `firmwareInfo` is answered late, `done` does not move, and an `abort` is taken once it
is over. An upload erases the next block before about every 16th piece. All of it comes after the
device has prepared: the motor is off and nothing can start it until the update is over, so there is
nothing that a `stop` would have to stop in such a pause.

### `firmwareOnline`
Since 2.1.3. The device's own online update, as Update via Internet in its Update menu: it asks the
feed in `remote_update_url`, downloads the image and installs it, if it is newer than what runs. It
goes on when the client that asked for it disconnects. Takes `{}`. `{"abort": true}` gives it up
(from any client), until the image has arrived; the reply's `aborted` says whether it did. An image
that the server announces as larger than the partition is refused before anything is erased
(`download_failed`).

Refused as above, and with `no_feed` when `remote_update_url` is empty.
```json
"firmwareOnline": {}
```
**Reply:**
```json
"firmwareOnline": {"state": "preparing"}
```

### `firmwareUpload`
Since 2.1.3. Installs a firmware file that the client sends.

1. **Begin:** `{"size", "head", "segments"}`: the file's size in bytes, its first 288 bytes in base64, and
   the length of each segment. (An ESP32 image is a 24-byte header, whose second byte is the number of
   segments, then for each an 8-byte header, load address and length, little endian, and its data.) From these the device
   knows, before it erases anything, whether the file is its firmware and whole: the lengths must
   add up to `size`. The reply has the file's `version`, `compare` (`"older"`, `"same"` or
   `"newer"` than what runs; left out if one of them is not a version number), `state` and `chunk`, the
   most bytes a piece may carry (4092). With `"check": true` it stops there: the reply is what a begin
   would get, without `state` and `chunk`, and nothing starts.
2. Ask `firmwareInfo` until `state` is `receiving`.
3. **Pieces:** binary messages, in order: 4 bytes with the offset (little endian), then up to `chunk`
   bytes of the file. Each is answered `{"firmwareUpload": {"next": <offset of the next>}}` once it is
   written, or with `error` and `code`. A second piece may be on its way before the first is
   answered: more gain nothing. About every 16th is answered some 0.15 s later than the others: the
   next 64 KB of flash are erased before it is written.
4. After the last piece `state` is `verifying` for a second or two, then `restarting`.

`{"abort": true}` gives it up, from the client that began it; `aborted` says whether it did (not once
all pieces are there). It also ends when that client's connection closes. To start again wait for
`idle`.

The file must be named as this firmware, which proves nothing about who built it.

About 15 seconds for a file of 1.6 MB (worked out, not measured: 4 KB take about 10 ms on Wi-Fi and 15 ms
to write, and each 64 KB about 0.15 s to erase). An older version is taken too: it is the way back.

|Code|When|
|---|---|
|`not_firmware`|Not an ESP32 application image: a partition table, an ELF, a merged image, anything else|
|`wrong_chip`|For another chip|
|`wrong_firmware`|A bootloader, or another project's firmware|
|`wrong_size`|The file is cut short or has something behind the image, or `segments` are not its own|
|`too_large`|Does not fit; the reply's `maxSize` is the most|
|`invalid_argument`|A missing or malformed argument; a piece that is empty, longer than `chunk` or goes past `size`. The upload goes on|
|`no_memory`|The device ran short of memory. Nothing was started|
|`bad_offset`|A piece is not the one expected; `next` is. The upload goes on|
|`no_upload`|A piece while no upload of this client is `receiving`|
|`flash_failed`, `verify_failed`|As above. The upload has ended|

```json
"firmwareUpload": {"size": 1622208, "head": "6QYCICHICEDu…", "segments": [371260, 21940, 1124852, 2620, 101376, 40]}
```
**Reply:**
```json
"firmwareUpload": {"version": "2.1.4", "compare": "newer", "state": "preparing", "chunk": 4092}
```

### `info`
Since 1.0.2; `apiLevel`, `features`, `readingsMaxHz`, `maxFrame` and `maxDepth` since 2.1.1. Takes
any value (`{}`; an object may carry a `nonce`). The reply:

|Field|Type|Description|
|---|---|---|
|device|String|Always `"Edge-o-Matic 3000"`|
|serial|String|The device's serial number|
|hwVersion|String|Hardware version|
|fwVersion|String|Firmware version, as in `getState`|
|apiLevel|Numeric|1. Goes up by one with each set of additions|
|features|Array|What this build supports; the list is under "Compatibility, errors and limits" above|
|readingsMaxHz|Numeric|Highest `hz` for `streamReadings` (50; 2 over Bluetooth Remote)|
|maxFrame|Numeric|Largest message the device takes, bytes (4096; 2048 over Bluetooth Remote)|
|maxDepth|Numeric|Deepest nesting of objects and arrays the device takes (8)|
|transport|String|Feature `phoneLink`: `"ws"` over a WebSocket, `"ble"` over Bluetooth Remote|
|ble|Object|Feature `phoneLink`, over Bluetooth Remote only: `proto`, `mtu`, `maxReply`, `liveMaxHz`, `leaseMs` of this link ([BLE.md](BLE.md) section 11.1)|

```json
"info": {"nonce": 1}
```


### `time`
Since 1.0.2; replies with the clock since 2.1.1-dev.15 (`info.features` has `timeQuery`; before
that it did nothing and replied only with the `nonce`). Reads the device's clock and changes
nothing; `setTime` is the only command that sets it. Takes any value (`{}`; an object may carry a
`nonce`).

|Field|Type|Description|
|---|---|---|
|time|Numeric|The clock now, seconds since 1970-01-01 UTC|
|timeValid|Boolean|The clock reads 2025 or later: it has been set (by a time server or `setTime`)|
|synced|Boolean|The clock was set from a time server (SNTP) in this start|
|timeZone|String|The `time_zone` setting, a POSIX TZ string|
|local|String|The local time in that zone as ISO 8601 with its offset from UTC, e.g. `"2026-12-04T10:15:00-08:00"` (`+00:00` for UTC). Before the clock is set it reads 1970|

```json
"time": {}
```
**Reply:**
```json
"time": {"time": 1764900000, "timeValid": true, "synced": true,
         "timeZone": "PST8PDT,M3.2.0,M11.1.0", "local": "2025-12-04T18:00:00-08:00"}
```


### `restart`
Since 1.0.2. Restarts the device, like switching it off and on. Takes any value (`{}`; an object
may carry a `nonce`).

Since 2.1.1-dev.15 (`info.features` has `restartReply`) it replies first and restarts about half
a second later, so the reply arrives; then the connection drops. The reply has `restarting: true`
and `recording`: `true` if an SD-card recording is open. That recording is stopped and saved
before the restart, like `recordingStop` (waiting at most 3 s for the card; the device restarts
after that whatever the card does). Then the device closes every WebSocket connection with close
code 1012 ("service restart"), so the clients see the connection end at once, not after a
timeout; a `configSet` sent before is saved (it waits up to 2 s for the card), and the device
restarts, at most about 6 s after the reply. A second `restart` before the device goes down gets
the same reply and changes nothing.

Refused with `code` `session_active` while automatic or plugin mode runs or the motor is on: set
manual mode and motor speed 0 first. Also refused during a firmware update (`busy`), and with
`no_memory` if the device cannot start the restart. A restart already accepted is checked again
after the half second, after the recording is stopped, and right before the device goes down: it
is dropped, with nothing more sent, if a session has started meanwhile (another client, a plugin
or the buttons set a mode other than manual, or the motor on) or a firmware update has begun (the
update restarts the device itself). A dropped restart can be sent again.

Before 2.1.1-dev.15 it restarted at once in any state, without a reply and without closing a
recording.

```json
"restart": {}
```
**Reply:**
```json
"restart": {"restarting": true, "recording": false}
```
 

### `setMode`
Sets the current run mode.

**Arguments:**

|Argument|Type|Description|
|---|---|---|
|mode|String|`automatic` or `manual`, or a run-mode name: `MANUAL_CONTROL`, `AUTOMAITC_CONTROL` (spelled so) or `PLUGIN_CONTROL` (any letter case)|

`PLUGIN_CONTROL` gives the motor to no plugin. Since 2.1.3 it sets the motor to 0 (before, the motor
kept its last speed, with nothing to stop it), and a plugin sets a speed only after its own
`request_motor_control`. If a plugin has the motor already, nothing changes.

`MANUAL_CONTROL` keeps the motor's present speed. Since 2.1.3 the motor goes off instead if a plugin
pulses it (`motorPulse` in `getState`).

The value is the bare string. The reply has `mode`: the run mode now, as a run-mode name. Any other
value fails with `invalid_argument`. Automatic or plugin control ends a `stop` (see there); manual
does not. Since 2.1.3 automatic and plugin control are refused with `busy` while the device connects a toy or
searches the accessory port ([`bluetoothConnect`](#bluetoothconnect)).

**Example:**
```json
"setMode": "automatic"
```
**Reply:**
```json
"setMode": {"mode": "AUTOMAITC_CONTROL"}
```
 

### `setMotor`
Sets vibration speed. Will enter manual mode.

**Arguments:**

|Argument|Type|Description|
|---|---|---|
|speed|Byte|0-255 motor speed (a bare number; values outside are clamped)|

The reply has `speed` (the speed set) and, if the device was not in manual mode, `mode`
(`MANUAL_CONTROL`). A value that is not a number fails with `invalid_argument`. A speed above 0
ends a `stop` (see there); 0 does not. Since 2.1.3 a speed above 0 is refused with `busy` while the device
connects a toy or searches the accessory port ([`bluetoothConnect`](#bluetoothconnect)); 0 always works.

`setMotor` 0 is not a complete stop: it runs on the server task, so a step of automatic mode
already under way can set its own speed just after it, and a plugin can take the motor back at
once. Use `stop` where `info.features` has `stop`.

**Example:**
```json
"setMotor": 128
```
**Reply:**
```json
"setMotor": {"mode": "MANUAL_CONTROL", "speed": 128}
```
 

### `stop`
Stops everything, at once (2.1.1-dev.15; check `info.features` for `stop`): manual mode, motor 0,
and automatic mode's ramp, pattern or cooldown ended. The device's STOP button makes the same stop, with
the same hold (since 2.1.3; before, it held nothing). Unlike
`setMotor` 0 it also holds: until a user action (below), the control loop keeps the motor at 0 on
every step, and plugins cannot take the motor (`request_motor_control`, `start_automatic_control`
and `set_motor_speed` do nothing; the first refusal after a stop is logged). Toys and
accessories on the accessory port get speed 0 at the control loop's next step, as with the STOP
button; since 2.1.3 with every `stop`, also when 0 was the last speed they were sent. A Calibrate
motor check ends. An SD-card recording carries on: `stop` does not close it.

The value is not read: send `"stop": true`, or `"stop": {}` to give it a `nonce`. The reply comes
at once, with the state the stop left: `mode` (the run mode, always `MANUAL_CONTROL`), `motor`
(always 0), `stopLatched` (always `true`) and `millis` (the device time, as in `readings`): a
reading with a later `millis` and `stopLatched` `false` shows that the hold was ended after this
stop. Once it runs, it waits for nothing (when it runs: see below), and it also works
during a firmware update (it is never answered `busy`). Sending it again is harmless while the hold
lasts; sent after the hold was ended, it stops again.

The device's STOP button is never held up, but a `stop` is: the server runs one command at a time,
for every client, so a `stop` waits for whatever the server is doing when it arrives:
- `recordingStart` or `recordingStop`: up to about 1 s on a slow card, 3 s if the device's control
  loop is held up;
- `configSave`: up to 4 s, waiting for the settings saver to write the card (a card that takes
  longer is answered `save_failed` while the save goes on);
- a browser loading the web page (`GET /`, [WebUI.md](WebUI.md)): about 2 s at most once its
  request has arrived, as the page is cut off then; several loads queued one after another add up
  (since 2.1.3 a load may take up to 8 s, but only while nobody else is connected: it ends when a
  client connects, so no client's `stop` waits for it longer than these 2 s);
- any connection whose request or frame arrives only in part: the server waits up to 5 s for each
  further piece (its receive timeout) before it gives up on it.
- `logList`: it looks at every recording on its page of the list, which takes longer the more there are
  (estimated 1 to 5 s for a page with 300 to 1000 recordings on the card);
- `serialCmd`: up to 10 s, waiting for the console command's result (`src/api/serial.c`);
- `pluginConfig` or `pluginConfigSet`: up to 1 s in all (0.5 s for the device's main task to take
  it, 0.5 s for the answer), normally one pass of the main loop;
- the end of a `pluginInstall` that loads the plugin at once: up to 3 s for the main task to take
  the load, then up to 20 s for the load itself;
- a reply to a client that has stopped reading: up to 3 s (the server's send timeout).

A command from Bluetooth Remote that runs on its own task (doc [BLE.md](BLE.md) 13.7) does not hold a
`stop` up: `stop` takes no lock. A `setMotor` or `setMode` that was running when the `stop` came
does not end the hold: the stop is made again after it.

Commands from **different** clients are not run in the order they arrived. After the server has
been busy, ESP-IDF serves the connections with something waiting in the order of their slots
(`httpd_main.c`, `httpd_server` and `httpd_process_session`), not by arrival. So a `setMotor` above 0
sent by another client before the `stop` can still run after it, and end the hold. Commands on one
connection always run in the order sent.

**What ends it** (`stopLatched` in `getState` and `readings` becomes `false`):
- a press of any device button other than STOP, or a turn of the knob (one that moves it), while the
  buttons are not locked (`setLock`): someone is at the device. The STOP button itself does not end
  it, but begins it anew, and neither does a button or a turn that came together with STOP;
- `setMode` to automatic or plugin control;
- `setMotor` with a speed above 0.

Nothing else ends it: not `setMode` manual, `setMotor` 0, `configSet`, `pluginEvent`, a plugin
releasing motor control, or a reconnect. So a `pluginEvent` that is to start the motor does nothing to it
after a `stop` or the device's STOP button: send `setMode` or a `setMotor` above 0 first, if the user wants
that. It is not saved: after a restart or a power cut the device
starts as always, in manual mode with the motor off and nothing latched.

**The device's own stops.** The device stops the motor in the same way, with the same hold
(`stopLatched` `true`), when:
- the pressure sensor gives no readings (event `sensor_fault`);
- since 2.1.3, the control loop has not run for 5 s while the device's motor is on. A `mode_set` 0
  follows when the loop runs again, and accessories get speed 0 then, not before;
- since 2.1.3, the plugin that has the motor (`pluginControlBy`) is gone: its toy disconnected or it
  was replaced, or it gave errors for 5 s without setting a speed.

None of these is reported as `user_stop`.

**Example:**
```json
"stop": true
```
**Reply:**
```json
"stop": {"mode": "MANUAL_CONTROL", "motor": 0, "stopLatched": true, "millis": 1234567}
```


### `streamReadings`
Subscribes to (`true`) or stops (`false`) the `readings` broadcast. Subscribing also subscribes
to system status (`wifiStatus` every 10 seconds, `configList` after settings are saved); `false`
keeps that subscription. Before 2.1.0-rc.3, any value subscribed.

`true` streams at about 15 Hz, as in every earlier version. Since 2.1.1 a client can choose its
own rate with `{"hz": N}` (1 to 50, per connection; check `info.features` for `readingsHz`). The
reply carries the rate used. Each reading is a new sample, so the rate is also limited by the
control loop (about 33-35 Hz on current firmware, lower if `update_frequency_hz` is set below
that, which then also caps `true`); asking for more gives every sample. Firmware
without rate support treats the object as `true`, so it is always safe to send. A non-numeric
`hz` fails with `"code": "invalid_argument"`. Over Bluetooth Remote the rate is at most 2 Hz (`true`
gives 2 Hz) and the reply always carries it.

**Examples:**
```json
"streamReadings": false
```
```json
"streamReadings": { "hz": 30, "nonce": 7 }
```
**Reply** (object form only):
```json
"streamReadings": { "nonce": 7, "hz": 30 }
```
 

### `streamEvents`
Since 2.1.0-rc.3. Subscribes to (`true`) or stops (`false`) device events, delivered as `event`
messages as they happen. Clients that do not subscribe receive nothing new.

**Example:**
```json
"streamEvents": true
```
 

### `getState`
Since 2.1.0-rc.5. Returns a snapshot of the device state, so a client can resync right after
connecting without waiting for `readings`. Supports `nonce`.

Since 2.1.1-dev.15, `{"getState": {"resetControlGap": true}}` replies the same and then starts
`controlGapMaxMs` afresh (since 2.1.3 `pluginGapMaxMs` and the highest values in `cpu` too), to measure one session on its own: the
reply still has the values from before the reset. Any other value changes nothing. There is one figure for the device: a reset
by one client also resets it for every other.

|Field|Type|Description|
|---|---|---|
|runMode|String|`MANUAL_CONTROL`, `AUTOMAITC_CONTROL` (sic) or `PLUGIN_CONTROL`|
|mode|Numeric|0 manual, 1 automatic, 2 plugin|
|motor|Numeric|Current motor speed (0-255)|
|motorMax|Numeric|Configured maximum motor speed|
|motorScale|Numeric|Since 2.1.3: the percentage a plugin has lowered automatic mode's motor speed to (`set_motor_scale`, [PluginHostAPI.md](PluginHostAPI.md)), 0 to 100. 100 when none has, and always in manual mode. `motor` is the lowered speed|
|motorPulse|Object or null|Since 2.1.3 (feature `motorPulse`): a plugin switches the motor output on and off (`set_motor_pulse`, [PluginHostAPI.md](PluginHostAPI.md)): `{"bpm", "duty", "by"}`, beats a minute, the percentage of a beat that is on, and the plugin's name (cut as in `plugins`). `motor` is then the speed of the time on, also in the time off. `null` without pulses, and always in manual mode|
|arousal|Numeric|Current arousal value|
|threshold|Numeric|Arousal threshold in force, without a plugin's offset: `sensitivity_threshold` as configured, or with Limit Scaling (`cal_enabled`) on, that times the calibration scale (`calScale`). The limit in effect, with a plugin's offset, is `threshold` in `readings`|
|pressure|Numeric|Last pressure reading|
|denials|Numeric|Denials since boot or the last reset|
|pluginControl|Boolean|A plugin holds motor control|
|plugins|Array|Since 2.1.1 (feature `statePlugins`): the names of the plugins loaded, in load order, as `pluginList` gives them; at most 16, and a name longer than 32 bytes is cut to 32 (never inside a UTF-8 character). `[]` when none. `pluginList` has them all, whole, with their details. Always present|
|pluginControlBy|String or null|Since 2.1.1 (feature `statePlugins`): the name of the plugin that took the motor with `request_motor_control`, cut as in `plugins`, while `pluginControl` is true. `null` when no plugin has the motor, and when plugin control was set another way (`setMode` `PLUGIN_CONTROL` from manual or automatic mode)|
|stopLatched|Boolean|A `stop` holds, or the device's STOP button (2.1.3+): plugins cannot take the motor until a user action (2.1.1-dev.15; see `stop`)|
|sensorFault|Boolean|Since 2.1.3: the pressure sensor has given no reading for about 300 ms and the motor was stopped for it (event `sensor_fault`); `false` again after about 1 s of good readings. `pressure` is then the last good reading|
|recording|Boolean|An SD-card recording (CSV) is running (since 2.1.1, feature `recordingState`)|
|recordingDropped|Numeric|Since 2.1.1 (feature `recordingControl`): rows the running recording has lost, or else the last one since power-on, because the SD card fell more than about 1.3 s (at 100 Hz; 3.8 s at the usual 34 Hz) behind. Normally 0. A lost row's events and marks go into the next row, so the file shows a gap in `millis` but no lost event.|
|recordingWriterStackMin|Numeric|Since 2.1.1 (feature `recordingControl`): the least free stack, in bytes, any recording's writer task has had since power-on, the card's error paths included; 0 before the first recording. A diagnostic: the stack is 6144 bytes, and a figure under about 512 is worth reporting.|
|sdCard|Boolean|Since 2.1.1-dev.15: an SD card was mounted at power-on. The card is mounted only then, so one put in or put back later is not used until a restart. Since 2.1.3 false also once the card no longer answers, noticed at the next write to it (settings, a recording, a screenshot); true again after a write that works. Before, a card taken out was not noticed until a restart. `getSDStatus` has its size|
|recordingName|String or null|Since 2.1.1-dev.15: the file name of the open recording (`"log-20261204-101500.csv"`, as `logList` names it), also while a stopped one is still being saved; `null` if none is open|
|recordingElapsedMs|Numeric or null|Since 2.1.1-dev.15: ms since the running recording started; `null` when none is running|
|timeValid|Boolean|Since 2.1.1-dev.15: the clock is set (reads 2025 or later), by a time server or `setTime`. Recordings are named by date only then|
|timeSynced|Boolean|Since 2.1.1-dev.15: the clock was set from a time server (SNTP) in this start|
|calibration|Object|Only present after "Calibrate Limit" (Edging Settings) has reached its result since power-on (since 2.1.1, feature `calibration`): `{"rest", "noise", "squeeze", "suggested"}` in sensor counts, `"pickup"` (noise with the motor running; absent if the motor check was skipped or stopped) and `"applied"` (the suggested limit was made the Arousal Limit; always false after a pressure calibration, which sets no limit: see `calScale`). See doc/Configuration.md, "Calibrating your limit".|
|inflation|Object|Since 2.1.1-dev.17 (feature `inflation`): the inflation check (doc/Configuration.md, "Inflation check"). `{"percent", "target", "status"}`: `percent` is the resting pressure as a percentage of full scale (0 to 100, rounded), last taken while the motor was off, or null before the first; `target` is `inflation_target_percent` (0: off); `status` is `"ok"` (within 2 points of the target), `"low"` (below: inflate a little), `"high"` (above), `"off"` (no target set; `percent` is still reported) or `"motor"` (the motor runs or stopped less than 1 s ago, or no at-rest reading yet: `percent` is the last at-rest value). Always present.|
|knobLight|String|Since 2.1.1-dev.17 (feature `knobLight`): the colour of the knob's light as the device last set it, `"#rrggbb"`: the arousal colour in automatic mode (green to red), the mode colour, a plugin's `set_led_color`, the console's `color`, the white mark blink, the boot colours. `"#000000"` while the light is off, also at `led_brightness` 0. The colour as set, not dimmed by `led_brightness`. Changes come as the `knob_light` event. Always present.|
|calScale|Object|Since 2.1.1 (feature `calibrate`): the pressure calibration (Limit Scaling, see doc/Configuration.md, "Pressure calibration"). `{"enabled": bool, "scalePermille", "clench", "ref", "rest", "noise"}`: `enabled` is `cal_enabled`; `scalePermille` the scale in effect in thousandths (1000 is x1; always 1000 when `enabled` is false, else `clench` / `ref` held to 500..2000); the rest are `cal_clench`, `cal_ref_clench`, `cal_rest` and `cal_noise` in sensor counts (0: none yet). Always present.|
|lock|Object|`{"locked": bool, "reason": string}`: the button/encoder lock|
|detection|Object|`{"armed": bool, "state": string, "mode": string, "source": string}`: orgasm detection. `mode` (2.1.1-dev.17+): `od_mode` by name, `"auto"`, `"rhythmic"`, `"sustained"` or `"series"`. `source` (2.1.1-dev.17+): the rule of the last detection since power-on, armed or not: `"rhythm"`, `"sustained"`, `"series"`, or `""` before any|
|wifiOn, btOn|Boolean|Configured radio state|
|btRunning|Boolean|Since 2.1.3: Bluetooth is actually running. `btOn` is the setting, which stays `true` when Bluetooth did not start (too little free memory, or the Bluetooth stack failed to start) and while Check for Updates or Update Plugins has paused it. Always present|
|freeHeap|Numeric|Free internal heap, bytes|
|minFreeHeap|Numeric|Since 2.1.1-dev.15: the least free internal heap there has been since power-on, bytes|
|largestFreeBlock|Numeric|Since 2.1.1-dev.15: the largest block of internal (8-bit capable) heap one allocation can get now, bytes. Much less than `freeHeap` means the heap is fragmented|
|wifiRssi|Numeric or null|Since 2.1.1-dev.15: the Wi-Fi signal, dBm; `null` when the device is not connected to a network|
|resetReason|String|Since 2.1.1-dev.15: why the device last started: `poweron`, `sw` (a restart: menu, `restart`, an update), `panic` (a crash), `task_wdt`, `int_wdt`, `wdt` (watchdogs), `brownout` (supply voltage too low), `deepsleep`, `ext`, `sdio` or `unknown`|
|controlGapMaxMs|Numeric|Since 2.1.1-dev.15: the longest time between two steps of the control loop (arousal, motor and detection; normally 1000 / `update_frequency_hz` + 1 ms, about 30 ms), ms, since its first step after power-on or since the last `resetControlGap`. 0 until there have been two steps. A long one means the loop stalled (the card, the display, a plugin). It also counts the time spent in the device's Update menu and in menu actions that keep the loop waiting (a blocking message such as "Saving...", disconnecting accessories), during which no control step runs. Since 2.1.3 the motor is stopped when a gap reaches 5 s with the motor on (see `stop`, "The device's own stops")|
|controlGapMaxAt|Numeric|Since 2.1.1-dev.15: `millis` of the step that ended that longest gap; 0 if none yet|
|pluginGapMaxMs|Numeric|Since 2.1.3: the longest time from one pass of the plugin task to the next, ms, since power-on or the last `resetControlGap`. That task sends the toys' writes, so this is how long one can have waited to be sent; it runs when the control loop sleeps ([IDF61.md](IDF61.md#tasks-and-cores)). About 20 to 60 ms is normal; a slow handler of a toy's plugin counts too. Measured from the first control step on. 0 until then|
|pluginGapMaxAt|Numeric|Since 2.1.3: `millis` of the pass that ended that longest time; 0 if none yet|
|stacks|Object|Since 2.1.1-dev.15: the least free stack there has been since power-on, in bytes, of each task: `main` (the control loop, which also runs the display and the hardware ticks), `plugin` (plugin drivers) and `httpd` (the web server task that runs WebSocket commands). `null` for a task not started yet. Close to 0 means that task nearly overflowed its stack|
|cores|Object|Since 2.1.3: the processor core each of these tasks is bound to: `main`, `plugin` and `httpd` (the task that runs this command). On a device that is right `main` and `plugin` are 1 and `httpd` is 0 ([IDF61.md](IDF61.md#tasks-and-cores)). -1 for a task that may still run on either core, `null` for one not started yet|
|cpu|Object or null|Since 2.1.3: how busy the processor is, in percent of one core, over the last 5 s: `core0` (Wi-Fi, Bluetooth, the web server), `core1` (the control loop and the plugins), and of `core1` the tasks `main` (the control loop, the screen and most plugins' handlers) and `plugin` (the toys' plugins). `core0Max`, `core1Max`, `mainMax` and `pluginMax` are the highest of these since power-on or the last `resetControlGap`. `null` in the first seconds. A `core1` near 100 means that the control loop no longer keeps its pace: see `controlGapMaxMs`|
|readingsDropped|Numeric|Since 2.1.1 (feature `readingsDropped`): `readings` frames that were due to this connection at its rate but not sent, because the network had not yet taken the earlier ones or free heap was below 20480 bytes. Counted from when the connection opened. See `readings`, "Memory and dropped readings"|
|readingsSkipped|Numeric|Since 2.1.1 (feature `readingsDropped`): control samples since power-on for which no `readings` frame was built at all while a client was subscribed (free heap below 20480 bytes, or the device still busy sending the previous one). These are lost for every subscriber|
|clients|Numeric|Since 2.1.1 (feature `clientList`): WebSocket connections open now, this one included, and a phone connected over Bluetooth Remote (feature `phoneLink`). Plain HTTP requests are not counted. `clientList` says who they are|
|readingsSubscribers|Numeric|Since 2.1.1 (feature `clientList`): how many of them are subscribed to `readings`|
|fwVersion|String|Firmware version|
|millis|Numeric|Millisecond timestamp|
|phoneLink|Object|Feature `phoneLink` (experimental): `on` (the setting `phone_link_on`), `running` (advertising or a phone connected), `connected` (a phone is connected and allowed), `drives` ("the phone drives", [BLE.md](BLE.md) section 10), `paired` (phones on the list, 0 to 2)|

**Example:**
```json
"getState": {"nonce": 7}
```

### `clientList`
Since 2.1.1 (feature `clientList`). Lists every WebSocket connection, so you can see who else is
connected and what they take, for example an app that connected by itself and is subscribed to
readings. Supports `nonce`. The reply is `{"clients": [...]}`, one object per connection:

|Field|Type|Description|
|---|---|---|
|id|Numeric|The connection's number: no other connection since power-on has had it|
|you|Boolean|Only on your own connection: `true`|
|transport|String|Feature `phoneLink`: `"ws"`, or `"ble"` for a phone connected over Bluetooth Remote (listed while it is allowed, with `ip` `""` and `port` 0)|
|ip, port|String, Numeric|The other end's address and port (`ip` is `""` if it could not be read)|
|connectedMs|Numeric|How long it has been connected, ms|
|readingsHz|Numeric|The `readings` rate it asked for (`streamReadings`), to 0.1 Hz; 0 if not subscribed|
|events|Boolean|Subscribed to `streamEvents`|
|readingsDropped|Numeric|As in `getState`, for that connection|
|lastCommandAgoMs|Numeric|How long ago it last sent a command, ms. Absent if it has sent none|

The device has no access control on its network (no password or token, and an Origin check only for
firmware updates: the owner's decision), so any client on the network can see these addresses, as it can already do everything
else.

```json
"clientList": {"nonce": 3}
```
```json
"clientList": {"nonce": 3, "clients": [
    {"id": 7, "you": true, "ip": "192.0.2.10", "port": 52144, "connectedMs": 1520, "readingsHz": 0,
     "events": false, "readingsDropped": 0, "lastCommandAgoMs": 0},
    {"id": 4, "ip": "192.0.2.23", "port": 50311, "connectedMs": 3604112, "readingsHz": 14.9,
     "events": true, "readingsDropped": 12, "lastCommandAgoMs": 3603990}]}
```

### `phoneName`
Since 2.1.3 (feature `phoneName`), over Bluetooth Remote only. What the phone or computer that sends it is called in
Networking > Bluetooth Remote > Devices on the device, unless the device could read the phone's own name over
Bluetooth, which is then shown instead. It names only itself, never the other paired phone. The
page of Bluetooth Remote sends it once per connection: `"Mac"`, `"Windows PC"`, or the model of an Android phone.

|Argument|Type|Description|
|---|---|---|
|name|String|What the screen's font has is kept (ASCII and Western European letters); white space becomes one space, typographic quotes and dashes plain ones, other characters are left out, and it is cut to 32 bytes. `""`: no name|

The reply has `name` after that clean-up. No reply, event or recording ever has the name read from the phone. Supports `nonce`.

|Code|Meaning|
|---|---|
|`only_over_ble`|Sent over a WebSocket|
|`invalid_argument`|`name` is missing or not text|

```json
"phoneName": {"name": "Pixel 8"}
```

### `resetDenials`
Since 2.1.0-rc.5. Resets the denial counter, like "Reset Denial Count" on the device. Responds
with `{"denials": 0}`.
```json
"resetDenials": {}
```

### `mark`
Since 2.1.1 (feature `mark`). Writes a mark into the running SD-card recording: the next row of
the CSV gets `mark1` to `mark9` in its `events` column. Use it to note moments from a script or
another device. Nothing else changes: marks do not affect the motor, arousal or plugins.

The value is the mark number, 1 to 9. `true`, or an object without `id`, means 1. The object form
supports `nonce`. Any other value fails with `"code": "invalid_argument"`.

The reply has the `id` used and `recording`: `true` if a recording is open and took the mark,
`false` if none is open (then nothing is written). Subscribers to `streamEvents` get a `mark`
event for every valid request, and for every mark set with the knob (`record_knob_marks`).

**Examples:**
```json
"mark": 2
```
```json
"mark": { "id": 2, "nonce": 7 }
```
**Reply:**
```json
"mark": { "nonce": 7, "id": 2, "recording": true }
```

### `calibrate`
Since 2.1.1 (feature `calibrate`). Runs the pressure calibration of Limit Scaling
(`cal_enabled`; doc/Configuration.md, "Pressure calibration") from a client: the same steps as
"Calibrate Limit" on the device with Limit Scaling on (20 s at rest, then three firm clenches at least 2 s apart; the
motor stays off), on the device's screen. Since 2.1.3 (feature `calibrateLimit`) it also runs the plain
"Calibrate Limit", with Limit Scaling off: see below. Takes `{"action": ...}` and supports `nonce`:

- `"status"`: the state, nothing changes.
- `"start"`: open the calibration page on the device and start measuring. Refused with `code`
  `cal_disabled` (`cal_enabled` is off), `not_manual` (automatic or plugin mode), `motor_on`,
  `locked` (controls locked), `installing` (a `pluginInstall` is under way), `updating`, or `busy`
  (a calibration is measuring, an earlier request has not been taken yet, or the device is connecting or
  searching for an accessory).
- `"abort"`: while measuring, stop (the page shows the failure, `failure` `aborted`); otherwise
  close the page. Not an error when nothing is open. Any button on the device also stops a run that a
  client started.
- `"apply"`: use the result on the page, as APPLY on the device: stores `cal_clench`, `cal_rest`,
  `cal_noise` (and `cal_ref_clench` if it is 0) and saves. Refused with `cal_disabled`, or
  `no_result` if there is no result that can be used (none, rejected or already applied).
- `"setReference"`: make the last stored clench the reference (`cal_ref_clench` = `cal_clench`, so
  the scale is x1 from now on) and save. Refused with `cal_disabled`, or `no_calibration` if none
  has been stored.

**Without Limit Scaling** (since 2.1.3, feature `calibrateLimit`; doc/Configuration.md, "Calibrating
your limit"): 8 s at rest, three squeezes, and a suggested Arousal Limit. The motor stays off: the
motor check at the end is only for a run started on the device. A client says that it means this run:

- `{"action": "start", "plain": true}`: refused as `start` above, but with `cal_enabled` if Limit
  Scaling is on, and with `no_readings` during a pressure sensor fault.
- `{"action": "apply", "limit": 172}`: as APPLY on the device: makes the suggested limit the Arousal
  Limit and saves. `limit` is the `suggested` the client showed; with another one there by now, or
  none, it is refused with `no_result` and nothing changes. Also refused with `cal_enabled`, and with
  `locked` while the controls are locked. It also takes the result of a run started on the device.

`start` without `plain` and `apply` without `limit` mean the pressure calibration, as before.

`start`, `abort` and `apply` are carried out at the next step of the control loop; the reply does
not wait and shows the state from before, with `"pending": true`. Poll `"status"`.

The reply has `phase` (`off`, `ready`, `rest`, `squeeze`, `result` or `failed`; `motorAsk` and
`motorRun` only in a "Calibrate Limit" run without Limit Scaling), `scaleRun` (the run is, or was,
a pressure calibration), `pending`, `enabled` (`cal_enabled`) and `scalePermille` (the scale in
effect, as in `getState`). While measuring: `squeezes` (0 to 3) and `remainingMs` of the step.
In `squeeze` (since 2.1.1-dev.17): `rise` (the latest reading above rest, sensor counts),
`riseNeeded` (the rise that counts as a squeeze) and, in a pressure calibration, `prompt`, what
the device's screen says: `clench` ("Clench now"), `hold` (a squeeze is going on: let go),
`relax` ("Relax and wait": too soon after the last one) or `tooFast` ("Too fast": the last
squeezes came too close together). In
`failed`: `failure`, one of `no_readings`, `no_squeeze`, `not_released`, `not_manual`, `motor_on`,
`updating`, `no_memory`, `locked`, `installing`, `button`, `aborted` or `too_fast` (pressure calibration only: squeezes came closer than 2 s apart three separate times, or until the step's 15 s ran out). In `result`: `result` with
`rest`, `noise`, `squeeze` (the median squeeze), `smallest`, `largest`, `maxReading` (the highest
reading during the squeezes), `applied`, and in a scale run `scalePermille` (the scale this
result gives, before it is held to 500..2000) and `reject`: `""` if it can be used, else
`clipped` (a squeeze reached the top of the sensor), `small` (squeezes under 50 counts), `noisy`
(rest noise over a fifth of the squeeze), `uneven` (the largest squeeze over twice the smallest)
or `out_of_range` (the scale is outside x0.5..x2). A rejected result changes nothing.
Without Limit Scaling `smallest`, `largest` and `maxReading` are 0, and `result` has (since 2.1.3)
`suggested` (the suggested limit), `limit` (the Arousal Limit now) and `warnings`, the "!" lines of
the device's screen: any of `not_counted` (the squeezes are under `arousal_peak_min_amplitude`: with
it the motor would never stop), `near_ceiling`, `noise_high` and `detector_busy` ("Detector not idle").

When a pressure calibration is applied while an SD-card recording runs, the next row gets `calibration` in its
`events` column.

**Example:**
```json
"calibrate": { "action": "start", "nonce": 3 }
```
**Reply:**
```json
"calibrate": { "nonce": 3, "phase": "off", "scaleRun": false, "pending": true, "enabled": true,
               "scalePermille": 1000 }
```
A later `status` during the squeezes:
```json
"calibrate": { "phase": "squeeze", "scaleRun": true, "pending": false, "squeezes": 1,
               "remainingMs": 12400, "rise": 12, "riseNeeded": 50, "prompt": "clench",
               "enabled": true, "scalePermille": 1000 }
```
The result without Limit Scaling:
```json
"calibrate": { "phase": "result", "scaleRun": false, "pending": false,
               "result": { "rest": 2870, "noise": 9, "squeeze": 172, "smallest": 0, "largest": 0,
                           "maxReading": 0, "suggested": 172, "limit": 160, "warnings": [],
                           "applied": false },
               "enabled": false, "scalePermille": 1000 }
```

### `recordingStart` and `recordingStop`
Since 2.1.1 (feature `recordingControl`). Start or stop the SD-card recording, like "Start
Recording" and "Stop Recording" in the Edging Menu, but without a message on the device's screen
(the recording mark on the screen shows it). Both take `{}` and support `nonce`. Starting while a
recording runs, or stopping while none does, is not an error: the reply reports the current state.

The device carries the request out at the next step of its control loop and then replies, usually
within a few hundred milliseconds (opening the file, or the last save of a stop). The reply has
`recording` (whether a recording is running now) and `name`: the recording now running after a
start, the one just stopped after a stop (absent if there is none).

A start opens the file in the background: the reply waits up to a second for that. If the card is
slower, the reply has `"starting": true` and no `name`: the recording runs (`recording` is
`true`), and `logList` shows its file once it is open. A start while an earlier start's file is
still being opened waits for that open the same way, and replies `"starting": true` too if it is
slow. If the file cannot be opened, a start that
waited replies `open_failed`; after `"starting": true` the recording ends on its own (`getState`
`recording` goes `false`) and the device shows "Not recording: check the SD card."

A stop ends the recording at once: `recording` is `false` from then on (in `getState` too), and
the device saves and closes the file in the background, which a slow card can make take a while.
The reply waits up to a second for that. If it is done, the reply has `dropped` (the recording's
rows lost because the card fell behind, normally 0; see `getState`, `recordingDropped`) and
`writerStackFree` (the least free stack its writer task had, bytes; a diagnostic), or the error
`save_failed`. If not, it has `"saving": true` instead and no error: the result is not known yet.
Until the file is closed, `logList` shows it with `"recording": true`, `logGet` and `serialCmd cat`
are refused with `recording_active`, and a start is refused with `saving`.

A recording started here is like one started from the menu: `record_auto_sessions` never finishes
it. Since 2.1.3 that also holds for a start while a recording that `record_auto_sessions` began is
running (in the session or in the three minutes after it): the same file goes on until it is
stopped. Before, it ended with the three minutes. While it runs, `logGet` and `serialCmd cat` are refused with `recording_active`; stop it
first.

Refused with `code`: `no_sd` (no SD card), `open_failed` (the file could not be opened),
`save_failed` (stopped, but the last rows did not all reach the card), `saving` (a start while the
last recording is still being saved; try again shortly), `timeout` (the control loop did not get
to it within 3 seconds, or a firmware update is starting; the request is withdrawn and not carried
out later, unless the loop had already begun it, so read `getState` before asking again), `busy`
(firmware update; since 2.1.3 also while the device connects a toy or searches the accessory port: try again
when it is done. A recording that runs goes on).
```json
"recordingStart": { "nonce": 3 }
```
```json
"recordingStart": { "nonce": 3, "recording": true, "name": "log-20261204-101500.csv" }
```
```json
"recordingStop": {}
```
```json
"recordingStop": { "recording": false, "name": "log-20261204-101500.csv", "dropped": 0,
                   "writerStackFree": 3500 }
```
With a card that is slow to finish:
```json
"recordingStop": { "recording": false, "name": "log-20261204-101500.csv", "saving": true }
```

### `setLock`
Since 2.1.0-rc.5. Locks or unlocks the device buttons and encoder. Holding BACK+OK for 5 seconds
on the device always unlocks. Responds with the resulting `locked` and `reason`; subscribers to
`streamEvents` get a `lock_changed` event. When the lock changes from two places at nearly the
same moment, an extra `lock_changed` may come; the last one always matches the lock (since 2.1.3).

|Argument|Type|Description|
|---|---|---|
|locked|Boolean|Required|
|reason|String|Optional, shown with the lock (default `Remote lock`). At most 63 bytes are kept; since 2.1.3 never cut inside a character|

A lock taken over Bluetooth Remote is released when that phone's link is lost.

```json
"setLock": {"locked": true, "reason": "Session running"}
```

### `pluginList`
Since 2.1.0-rc.5. Lists loaded plugins: `{"plugins": [{"name", "displayName", "version", "type",
"description", "hasSettings"}]}`. `type` is `feature` or `ble_driver`. `version` (since 2.1.3): the
version in the plugin's file, `""` if it has none, it is longer than 23 characters, or the file had
to be read whole (over 48 KB). `hasSettings` (since 2.1.3,
feature `pluginConfig`): the plugin declares settings (a non-empty `config` block); `pluginConfig`
has them.

With `{"details": true}` (since 2.1.3) each entry also has `permissions` (what the plugin asks for, as
in its file) and `warningId` (the number of the warning it was published with, from its file's
`warning_id`; `""` for none), and `removed: true` if `pluginRemove` has turned its file off and it only
runs until the restart, so that a program that updates plugins can tell when an update asks for more
or comes with a new warning. Not over Bluetooth, where a reply has 4096 bytes at most.

Their names alone, and which of them has the motor, are in `getState` (`plugins`,
`pluginControlBy`; feature `statePlugins`), so a client that polls the state needs no
`pluginList` for that.

Since 2.1.1 the reply also has `skipped` when the start-up guard kept a plugin from loading at this
boot: `[{"path": "/plugins/foo/plugin.json", "reason": "crash", "turnedOff": true}]`. Before each
plugin file is loaded at start-up, the device notes its path in its own flash memory (NVS) and
clears the note when the load returns. A note found at the next start means that start ended
while loading that file:

- `reason` `crash`: the last start ended in a crash or watchdog reset there. The file is turned
  off at once.
- `reason` `powerOff`: the last **two** starts in a row were switched off (or browned out, or
  restarted) while loading that same file. One is not enough: that is just the power switch.
  This also catches a plugin that hangs while loading: the device does not reset itself on a
  hang, so it takes two power cycles.
- `turnedOff`: the file was renamed to `.off`, as `pluginRemove` does (a `plugin.prev` next to it
  is deleted). `false` if the rename failed: the file is then skipped, and the rename tried again,
  at every start until it works.

The device shows "Boot failed in plugin:" and the file. To have the plugin back, install it again
(`pluginInstall`) or rename the `.off` file back. Only loading is guarded: a plugin that crashes
later, while it runs, is not turned off, and the device may keep restarting into it; remove it with
`pluginRemove` or from the card.
```json
"pluginList": {}
```

### `pluginEvent`
Since 2.1.0-rc.5. Runs a feature plugin's `remote_<event>` handler. Plugins choose what can be
triggered by naming handlers `remote_*` (see `doc/PluginHostAPI.md`).

|Argument|Type|Description|
|---|---|---|
|plugin|String|Plugin name, as in `pluginList`|
|event|String|Handler name without the `remote_` prefix: lowercase letters, digits, `_`, up to 24 characters|
|value|Numeric|Optional argument passed to the handler (default 0)|

The response has `plugin`, `event` (the handler's full name, `remote_<event>`), `handled: true`
and the handler's `status`; a `status` other than 0 also gives `errno: -1` and `code` `failed`.
Otherwise it has `errno: 1`, `code` `invalid_argument` and an `error`: `plugin not loaded`,
`plugin has no handler for this event`, or `driver plugins cannot take remote events` (a missing
`plugin` or a bad `event` name gives the same code without an `error` text).
```json
"pluginEvent": {"plugin": "smart-lock", "event": "release", "value": 0}
```

### `pluginInstall`
Since 2.1.1 (`info.features` has `pluginInstall`). Puts a plugin's JSON file on the SD card, in
pieces, and then loads it without a restart (since 2.1.1-dev.17; before, and whenever it cannot be
loaded now, it loads at the next restart, like one copied to the card by hand).
`tools/plugin_install.py <device-ip> plugin.json` does all of the following.

1. **Begin:** `{"name", "size", "crc32"}`. `name` is the plugin's `"name"` (1 to 32 letters,
   digits, `-` and `_`). `size` is the file's length in bytes, at most 49152. `crc32` is
   optional: the CRC-32 of the whole file (as zlib computes it), checked at the end. The reply
   has `chunk` (the most bytes one piece may carry, 2048), `next` (0) and `replaces` (a plugin
   file of this name is there already). Beginning again starts over; so does another client that
   begins, as there is one upload at a time.
2. **Pieces:** `{"name", "offset", "data"}`, in order. `data` is up to `chunk` bytes of the file
   in base64 (standard alphabet, padded, no line breaks) and `offset` is where they go, which
   must be the reply's last `next`. Each reply has the new `next`.
3. The reply to the piece that completes the file has `installed: true`, the plugin's
   `version`, the `path` on the card, `replaced`, `loaded` and `restartNeeded`; it comes once the
   load below has ended (usually well under a second; up to about 25 s at worst). The device shows
   a message ("Loaded and running", "Replaced and running" or "Loads at next restart") and sends a
   `plugin_installed` event. If `restartNeeded` is `true`, send `restart` when it suits (it is
   refused while a session runs; see `restart`).

**Loading without a restart.** Once the file is in place the device's main task loads it, between
two screen updates (the web server only waits for it). A new plugin is added; a running plugin of
the same name is replaced: the new one is loaded completely first, and only then takes the old
one's place, so a file the loader refuses, or a load cut short by the card or by memory, leaves the
old one running. On a replace the old plugin's settings menus on the device close, its variables
start again from the file's values (its saved settings in `/plugincfg` are applied as at start-up),
and a `pluginEvent` that is running finishes on the old plugin first. With `loaded: true` the reply
also has `unloaded` (a running plugin was replaced). With `loaded: false` the file is installed all
the same and loads at the next restart; `restartNeeded` is `true` and `loadError` says why:

|`loadError`|Why it was not loaded now|
|---|---|
|`low_memory`|Free heap below the floor: 12 KB (kept for Wi-Fi, replies and a recording) + the load's peak, counted as the file's size + 3 times its largest part (a top-level member, or one function or event) + 2 KB; 4 times the file's size + 14 KB if the file is not a JSON object the device can walk. A free block of at least 4 KB, and at least the largest part, is needed too. The reply has `freeHeap` and `heapNeeded` (bytes). With Wi-Fi, a client and a recording running about 45 KB is typical: plugins up to about 15-18 KB load then (about 10 KB for one with a very large function or event), larger ones at the restart. The file was read once to find its parts; nothing was loaded.|
|`in_use`|The running plugin cannot be unloaded safely now: it is a driver plugin with an accessory connected, or it holds the controls lock. Disconnect the accessory or unlock, then install again, or restart.|
|`load_failed`|The loader refused the file (the device log says why), the card failed, or memory ran out while loading. A plugin that was running stays.|
|`session_active`, `updating`|A session or a firmware update started before the load could run.|
|`busy`|The main task did not take the load within 3 s (it is stuck in something else). Nothing was loaded.|
|`pending`|The load had not ended 23 s after it was asked for. It may still end: its result is shown on the device and sent as the `plugin_installed` event (`loaded`). Until it has ended, `pluginInstall` and `pluginRemove` are refused with `busy`.|

The start-up guard (see `pluginList`) also watches a load without a restart: if the device crashes
or is switched off while loading the plugin, it counts as at start-up.

`{"name", "abort": true}` gives up an upload (`aborted` says whether there was one).

The file is put together under another name and takes the plugin's place only when it is
complete: all bytes arrived, the checksum matches, and what was written to the card reads back
the same. Before that it must be one JSON object, well-formed, nested at most 24 levels deep,
and its `"name"` must be the `name` given. Since 2.1.3 its `name`, `version`, `permissions` and `warning_id` may be
there only once, letter case ignored: the device reads the first of two, most other programs the last. A plugin that is loaded is replaced where it was loaded
from; any other goes to `/plugins/<name>/plugin.json`. `name` cannot name a path, so nothing
outside `/plugins` can be written.

Refused with `code`:

|Code|When|
|---|---|
|`session_active`|Automatic or plugin mode is running, or the motor is on. Set manual mode and motor speed 0 first (`setMode`, `setMotor`). Checked for every piece.|
|`updating`, `no_sd`|A firmware update is running; there is no SD card.|
|`invalid_argument`|A missing or malformed argument: the name, a size of 0, data that is not base64 or longer than `chunk`, more data than `size`.|
|`too_large`|`size` is above the limit, which the reply gives as `maxSize`.|
|`no_upload`|A piece for a name no upload was begun for (or one that has ended).|
|`bad_offset`|Not the offset expected; the reply's `next` is. The upload goes on.|
|`invalid_json`|Not a JSON object, not well-formed, nested too deep, or with its `name`, `version`, `permissions` or `warning_id` twice. The upload has ended.|
|`crc_mismatch`, `name_mismatch`|At the end: the checksum differs; the file's `"name"` (in the reply as `pluginName`) is not `name`. The upload has ended.|
|`write_failed`|The card could not be written, or did not hold what was sent. The upload has ended.|
|`failed`|At the begin: the plugin is loaded from a file whose name does not end in `.json`, which cannot be replaced this way.|
|`no_memory`|The device ran short of memory. An upload being begun has ended.|
|`busy`|A plugin is still being loaded after a reply that said `loadError` `pending`. Try again shortly. Or the device is connecting or searching for an accessory. (Both also for `pluginRemove`.)|

Installing over a plugin that was removed (`pluginRemove`) and then installed again deletes the old
`plugin.off`. After an error that ends the upload the plugin that was installed before is still in place.
The device does not check what the plugin does, only that the loader can read it: a plugin runs
with the permissions it asks for, as one copied to the card does.
```json
"pluginInstall": {"name": "smart-lock", "size": 28713, "crc32": 2804096581}
"pluginInstall": {"name": "smart-lock", "offset": 0, "data": "eyJuYW1lIjoic21hcnQtbG9jayIs…"}
```
```json
"pluginInstall": {"name": "smart-lock", "next": 28713, "version": "0.2.0",
                  "path": "/plugins/smart-lock/plugin.json", "replaced": true,
                  "restartNeeded": true, "installed": true, "loaded": false,
                  "loadError": "low_memory", "freeHeap": 46120, "heapNeeded": 63197}
"pluginInstall": {"name": "sensitivity-per-denial", "next": 7922, "version": "0.1.0",
                  "path": "/plugins/sensitivity-per-denial/plugin.json", "replaced": true,
                  "restartNeeded": false, "installed": true, "loaded": true, "unloaded": true}
```

### `pluginRemove`
Since 2.1.1 (`info.features` has `pluginRemove`). Turns a plugin off from the next restart by
renaming its file from `.json` to `.off` (`plugin.json` becomes `plugin.off`). Nothing is deleted:
to have the plugin back, rename the file back on the card, or install it again with
`pluginInstall`. Its settings in `/plugincfg` stay. A running plugin is not stopped; it runs
until the device restarts. While it has the motor the command is refused (`session_active`, below).
Should it take the motor while its file is being renamed, the motor stops as by `stop` (2.1.3+).

`{"name"}`: the plugin's `"name"`, as for `pluginInstall`. Every file the plugin could be loaded
from is renamed: the one it was loaded from, `/plugins/<name>/plugin.json` and
`/plugins/<name>.json`. A `.off` left by an earlier removal is replaced, and a `plugin.prev` left
by an install that was cut short is deleted; while a `plugin.off` is there, the device never puts
a `plugin.prev` back at start-up. An upload of the same plugin that is under way ends.

The reply has `removed: true`, `paths` (the `.off` files on the card) and `restartNeeded` (the
plugin is loaded now, so it runs until a restart). Removing again before the restart answers the
same; nothing more is renamed.

Refused with `code`, like `pluginInstall`: `session_active`, `updating`, `no_sd`, `busy`,
`invalid_argument` (the name), `not_found` (no `.json` or `.off` file of this name; `removed` is
`false`), `write_failed` (a rename failed; sending the command again finishes the job), `no_memory`
(nothing was renamed), `path_too_long` (the file the plugin was loaded from has a path longer than
the device handles here, 127 characters with the mount point; nothing was renamed: rename it on
the card). The name is compared ignoring case, as the card does: removing `Foo` turns off the
loaded plugin `foo`, with `restartNeeded`, and ends an upload of `foo`.

Since 2.1.3, if the loaded plugin is the one whose `lock_controls` last locked the controls, the
controls are unlocked as `setLock` false does (`lock_changed` 0), as when it is turned off. The
plugin still runs until the restart and may lock them again. A lock taken with `setLock`, or by
another plugin after it, stays.
```json
"pluginRemove": {"name": "smart-lock"}
```
```json
"pluginRemove": {"name": "smart-lock", "paths": ["/plugins/smart-lock/plugin.off"],
                 "removed": true, "restartNeeded": true}
```

### `pluginConfig`
Since 2.1.3 (`info.features` has `pluginConfig`). A plugin's settings, as its `config` block
declares them, with their values now: what the device shows in Main Menu > Plugin Settings.
`{"name"}`: the plugin's `"name"`, exactly (letter case counts). Works at any time but during a
firmware update, also while the controls are locked.

The reply has `name`, `displayName` and `settings`, in the order the plugin declares them, each:

|Key|Description|
|---|---|
|key|The setting's name, for `pluginConfigSet` and the plugin's `get_config`|
|label|What the device shows; the key if the plugin gives no label|
|type|`bool`, `int` (a whole number) or `string`. Settings of another type, or with none, are left out|
|value|The value now: the saved one, or the default|
|default|The plugin's default|
|description|Only if the plugin gives one|
|min, max|`int` only, each only if the plugin declares it: the range `pluginConfigSet` and the device's number field take. If the default or the value now lies outside the declared range, the range is widened to include it, as on the device|
|maxLength|`string` only: the longest text `pluginConfigSet` takes, in bytes (128). A longer text from the plugin's own file is shown as it is|

A plugin without settings has `settings: []`. Plugin settings have no secret marking: anything a
plugin keeps in its settings (an address, a key) is readable by every WebSocket client, as the
rest of the API is: the WebSocket has no password. Refused with `code`: `not_found` (no
plugin of this name is loaded), `invalid_argument` (no name, or longer than 32 bytes), `updating`,
`busy`, `timeout`, `no_memory` (see `pluginConfigSet`).
```json
"pluginConfig": {"name": "opensmarttimer-lock"}
```
```json
"pluginConfig": {"name": "opensmarttimer-lock", "displayName": "OpenSmartTimer Lock", "settings": [
    {"key": "enabled", "label": "Enable Smart Lock", "type": "bool", "value": false, "default": false},
    {"key": "host", "label": "Timer Address", "type": "string", "value": "smarttimer.local",
     "default": "smarttimer.local", "maxLength": 128},
    {"key": "lock_min", "label": "Lock Time min (0=no)", "type": "int", "value": 30, "default": 30,
     "min": 0, "max": 240}]}
```

### `pluginConfigSet`
Since 2.1.3 (`info.features` has `pluginConfig`). Changes some of a plugin's settings, as Plugin
Settings on the device does, and saves them to `/plugincfg/<name>.json` on the SD card, where the
device reads them at start-up. `{"name", "values": {<key>: <value>, …}}`: any of the settings
`pluginConfig` lists, by their exact key; a JSON `true`/`false` for a `bool`, a whole number within
`min`..`max` for an `int`, a text of at most 128 bytes for a `string`. A plugin reads its settings
when it uses them, so a change takes effect from then on; nothing restarts. Text settings, which
the device's menu cannot edit (such as a lock plugin's Timer Address (OpenSmartTimer Lock, MagBound Lock)), can be set here.

All or nothing: every value is checked before any is set. If one is refused, nothing changes and
the reply names it in `key`. A value that repeats the one the setting has is no change, so a client
may send back the whole form. The reply has `name` and `changed` (how many settings changed; 0:
nothing to save, nothing written).

- **Control lock**: while the controls are locked (`setLock`, a plugin's `lock_controls`), only
  turning the plugin off is allowed: `enabled` from `true` to `false`, the switch every feature
  plugin of eom3k-community-plugins has. Anything else that would change is refused with `locked`. The
  firmware has no on/off of its own for plugins: a plugin without an `enabled` setting cannot be
  turned off this way (`pluginRemove` turns it off from the next restart).
- **Automatic mode**: allowed, as on the device, where Plugin Settings opens in any mode.
- **Turning off the plugin that has the motor** (`enabled` from `true` to `false` for the plugin
  `getState` names in `pluginControlBy`, the one that took the motor with
  `request_motor_control`) stops the motor exactly as `stop` does: manual mode, motor 0, the hold
  until a user action. The same for a plugin that pulses the motor (`motorPulse`, 2.1.3). It is
  reported as a user stop (`user_stop`, as for `stop`). Turning off a
  plugin that does not have the motor changes nothing else. The same applies to Plugin Settings
  on the device.
- **Turning off the plugin that locked the controls** (`enabled` from `true` to `false` for the
  plugin whose `lock_controls` was the last to lock them) unlocks them as `setLock` false does,
  reported as `lock_changed` 0; `getState` `lock` then says unlocked. A lock taken with `setLock`,
  or by another plugin after this one, stays. The same applies to Plugin Settings on the device.
- The device and the WebSocket change settings one at a time, on the device's main task, while
  none of the plugin's handlers runs (under the plugin's own lock, which the plugin holds while
  it runs): a handler never sees a setting half changed. If the device's menu has a setting open
  while a client changes it, the one saved last wins.
- The settings file is written a moment later by the device's card writer. If that write fails,
  the device shows "Save failed"; the new values are in use until the next restart.

Refused with `code`: `invalid_argument` (no name, or `values` not an object with at least one
member), `not_found`, `no_settings` (the plugin declares none), `unknown_key` (no setting of this
exact name), `duplicate_key` (the same key twice), `wrong_type`, `out_of_range` (the reply adds
the `min` and `max` that apply), `too_long`, `locked`, `updating` (a firmware update is running),
`no_sd` (no SD card: the change would be lost at the next restart), `save_failed` (the save could
not be queued, the card writer being full or out of memory: the settings were put back),
`no_memory`, `busy` (the device is connecting or searching for an accessory, its main task did not get to the request within 0.5 s, or one of
the plugin's handlers kept running for more than 0.1 s: it is not carried out), `timeout` (it got
to it but did not finish within 0.5 s more, which should not happen: read the settings to see).
```json
"pluginConfigSet": {"name": "smart-lock", "values": {"enabled": false, "host": "timer.lan"}}
```
```json
"pluginConfigSet": {"name": "smart-lock", "changed": 2}
```
```json
"pluginConfigSet": {"name": "smart-lock", "key": "lock_min", "min": 0, "max": 240,
                    "error": "lock_min must be from 0 to 240", "code": "out_of_range"}
```

### `logList`
Since 2.1.1 (`info.features` has `logGet`). Lists the recordings on the SD card: the `.csv`
files in its top folder, where the device writes them. Works at any time except during a
firmware update. Files whose name `logGet` would not take are left out: only letters, digits, `-`,
`_` and `.` are allowed, so a copy named `log (1).csv` is not listed.

|Argument|Type|Description|
|---|---|---|
|offset|Numeric|Optional: how many recordings to skip (default 0). Use the `next` of the reply before.|

The reply has `logs`, an array of `{"name", "size"}` (bytes) in the order the card lists them,
with `"recording": true` on the one being written now (or, after a stop, still being saved); `offset` and `count`; and `next` if there
are more (a reply carries about 60). Names sort by date when the device's clock was set.

Refused with `code`: `invalid_argument` (an `offset` that is not a whole number), `updating`,
`no_sd`, `read_failed` (the card's folder could not be read), `no_memory`.
```json
"logList": {"offset": 0, "count": 2, "logs": [
    {"name": "log-20261203-220000.csv", "size": 133826},
    {"name": "log-20261204-093000.csv", "size": 684545, "recording": true}]}
```

### `logGet`
Since 2.1.1. Reads a piece of a recording. `tools/recording_download.py <device-ip>` lists the
recordings and downloads them with this command.

|Argument|Type|Description|
|---|---|---|
|name|String|The file's name as `logList` gives it. A plain `.csv` name: no folders.|
|offset|Numeric|Optional: where to start, in bytes (default 0)|
|length|Numeric|Optional: the most bytes to send, 1 to 2048 (default 2048); with `binary` 1 to 4096 (default 4096)|
|binary|Boolean|Optional, since 2.1.3 (`info.features` has `logGetBinary`): `true` sends the bytes in a frame of their own|
|deflate|Boolean|Optional, with `binary`: `true` lets the device pack them|

The reply has `data` (the bytes in base64), `length` (how many bytes that is), `crc32` (their
CRC-32, as zlib computes it), `size` (the file's size), `offset`, `next` (the offset to ask for
next) and `eof` (true when this piece reaches the end). Each request stands alone, so a download
can stop and go on at any offset. (Since 2.1.3 the device keeps the file open for up to two seconds
between them. Before, it searched the card for it at every piece, which took longer the more
recordings there were.)

With `"binary": true` the bytes come in a binary frame just before the reply, which then has
`"binary": true` in place of `data`. No other binary frame is ever sent, and other messages can come
between the two. With `"deflate": true` as well, the frame has them packed whenever that makes less than
half of them, which it does for nearly every piece (to about 30 %); the reply then has `"deflate": true`.
It is raw deflate (RFC 1951): `DecompressionStream('deflate-raw')` in a browser, `zlib.decompress(data, -15)`
in Python. Each piece is packed by itself. `length` and `crc32` are always those of the file's bytes.

This is the fast way. Keep five requests on their way, as the web page and the tool do; the device answers
them in order.

Refused with `code`: `session_active` (automatic or plugin mode is running or the motor is on),
`recording_active` (a recording is being written, this one or another, or a stopped one is still
being saved; wait until it has ended), `updating`, `no_sd`, `invalid_argument` (the name is not a
plain `.csv` name, or a bad offset or length; for a bad offset or length the reply has `chunk`,
2048, or 4096 with `binary`), `not_found` (`errno` 255), `bad_offset` (past the end; the reply has `size`),
`read_failed`, `no_memory`.
```json
"logGet": {"name": "log-20261203-220000.csv", "offset": 0}
```
```json
"logGet": {"name": "log-20261203-220000.csv", "size": 133826, "offset": 0, "length": 2048,
           "crc32": 1140678851, "next": 2048, "eof": false, "data": "bWlsbGlzLHByZXNzdXJlLGF2…"}
```

### `getDevices`
Since 2.1.0-rc.5. Bluetooth devices currently bound to a driver plugin:
`{"devices": [{"name": "LVS-Hush", "plugin": "lovense-driver", "address": "c0:11:22:33:44:5e"}]}`.
`address` since 2.1.3 (feature `bluetoothScan`), for `bluetoothDisconnect`.
```json
"getDevices": {}
```

### `bluetoothScan`
Since 2.1.3 (`info.features` has `bluetoothScan`; not over Bluetooth Remote, nor are the five commands below). Searches
for Bluetooth toys, as Scan for Devices does on the device. Tried on a device, with two toys.

|Argument|Type|Description|
|---|---|---|
|action|String|`start`: begin a search. It ends by itself after 30 seconds. If one that a client began is running already, it goes on unchanged, and you see its results. `stop`: end it, whoever began it. `status`: change nothing|

Every action has the same reply, at once: how it stands. Ask with `status` about once a second.

|Key|Type|Description|
|---|---|---|
|scanning|Boolean|A search that a client began is running, or begins in a moment|
|ended|String or null|Why the last one ended, see below; `null` while one runs and before the first|
|devices|Array|What the last search found, each with `name` and `address`: only toys that a loaded driver plugin can take, each once, 16 at most. A `name` can change while the search runs, from a shortened one to the whole one, and a toy whose whole name no plugin takes goes from the list: go by `address`. Kept for 5 minutes after the search|
|connection|Object or null|The last `bluetoothConnect`: `name`, `address` and `state`, see there|

|`ended`|Why|
|---|---|
|`done`|The 30 seconds are over|
|`stopped`|`stop`|
|`connecting`|A connection began, from a client or at the device|
|`device_menu`|Somebody began a search in the device's menu. There is one at a time, and the device's goes first|
|`session_active`|Automatic or plugin mode, or the motor, was started. The search ends, not the session|
|`bluetooth_off`, `updating`|Bluetooth was turned off, or a firmware or plugin update began|
|`busy`, `locked`, `failed`|It was accepted, but never began: the device was held up for more than 3 seconds, the controls were locked meanwhile, or the Bluetooth stack refused it|

A client that goes away changes nothing: the search ends after its 30 seconds.

`start` is refused with `code`, and `bluetoothConnect` and the accessory port's two commands in the same way:

|Code|When|
|---|---|
|`updating`|A firmware update is running (`busy` if it began before the command)|
|`locked`|The controls are locked|
|`session_active`|Automatic or plugin mode is running, or the motor is on. Set manual mode and motor speed 0 first|
|`bluetooth_off`|Bluetooth is not running (`getState` `btRunning`). Not for the accessory port|
|`busy`|The device is connecting or searching the accessory port, a search runs in its Bluetooth menu (not for the accessory port), a plugin is being installed, a calibration is measuring, or WiFi Setup is open|
|`invalid_argument`|A missing or unknown `action`, or an `address` that is no text|
|`no_memory`|No memory for the list|

```json
"bluetoothScan": {"action": "start"}
```
**Reply** to a later `{"action": "status"}`:
```json
"bluetoothScan": {"scanning": true, "ended": null,
                  "devices": [{"name": "LVS-Hush", "address": "c0:11:22:33:44:5e"}], "connection": null}
```

### `bluetoothConnect`
Since 2.1.3 (feature `bluetoothScan`). Connects a toy that the last `bluetoothScan` found. `{"address"}`: as in its
`devices` (any letter case). Any other is refused with `not_found`. The reply, `connecting` `true`, says that it was
accepted; a running search ends. `connection` in `bluetoothScan` says how it goes on:

|`state`|Meaning|
|---|---|
|`connecting`|Not done yet|
|`connected`|Connected, and its plugin has it. It stays so here when the toy is gone later: `getDevices` has what is connected now|
|`no_driver`|Connected and dropped again: no driver plugin could take it|
|`already_connected`|It was connected before|
|`still_disconnecting`|Its last connection is not over yet: try again in a moment|
|`phone_slot`|Bluetooth Remote is on and keeps the last connection free for the phone: two toys at most. Mostly said at once, as an error code|
|`failed`|No connection|
|`session_active`, `locked`, `bluetooth_off`, `updating`, `busy`, `no_memory`|It was accepted, but not begun: this came up before the device got to it|

**What the device does meanwhile.** Connecting takes up to about 30 seconds, and up to 12 more if a plugin's HTTPS
request has to end first. As with a connection from the device's menu, its main task waits for it: the
control loop, the screen, the buttons and the knob stand still, the device's STOP button too. So it never
begins during a session, and the device looks again right before it begins. From then until the toy is there
nothing can start the motor:
- `setMotor` above 0 and `setMode` to automatic or plugin control are refused with `busy`, and plugins that ask for the
  motor do not get it. Nothing of it is kept for afterwards. The same while somebody connects a toy or
  searches the port in the device's menu.
- `stop`, `setMotor` 0 and manual mode work and are answered at once. The motor is off already; the `stop` holds
  afterwards as always.
- `recordingStart`, `recordingStop`, `pluginInstall`, `pluginRemove`, `pluginConfig`, `pluginConfigSet` and firmware updates would have to
  wait for the main task, and every client's `stop` behind them: they are refused with `busy`. So is
  `calibrate` `start`, which would begin by itself afterwards.
- What is turned or pressed on the device meanwhile does nothing afterwards. The first turn or press after it
  counts.
- A `stop` sent just before it is told to plugins, toys and accessories first (`user_stop`, `mode_set` 0, speed 0).
- A running recording has a gap, and `getState` `controlGapMaxMs` shows the pause.

Once the toy is connected, its plugin may take the motor, as with one connected at the device.

Refused with `code`: as `bluetoothScan`, and with `not_found` and `phone_slot`.
```json
"bluetoothConnect": {"address": "c0:11:22:33:44:5e"}
```
**Reply:**
```json
"bluetoothConnect": {"connecting": true}
```

### `bluetoothDisconnect`
Since 2.1.3 (feature `bluetoothScan`). Disconnects a toy. `{"address"}`: as in `getDevices`; another is refused with
`not_found`. At any time, also in a session, with the controls locked and while another toy is being connected. The
reply, `disconnecting` `true`, comes at once; the event `device_disconnect` and `getDevices` show when the toy is gone.
Its plugin gets speed 0 first, and the connection ends 0.6 to 1 second later. If its plugin has
the device's motor, that stops.
```json
"bluetoothDisconnect": {"address": "c0:11:22:33:44:5e"}
```
**Reply:**
```json
"bluetoothDisconnect": {"disconnecting": true}
```

### `accessoryScan`
Since 2.1.3 (`info.features` has `accessoryPort`). Searches the accessory port, as Accessory Port does on the
device. Not yet tried on a device. `{"action"}`: `start` or `status`; both reply like `bluetoothScan`, with `scanning`, `ended`,
`devices` and `connection` (of `accessoryConnect`). `address` is the one on the port's bus, such as `"50"`. A chip that
is no accessory shows as `<Unknown 0x3C - 0>`; the device's own one on this bus (Sensor Sensitivity) is left out.

The search is normally over in a moment, and takes about 6 seconds if the bus hangs. It holds the device up like a
connection, and all that [`bluetoothConnect`](#bluetoothconnect) says of that goes for it too. It cannot be stopped.
`ended` is `done`, or why it did not begin; `device_menu` with an empty list means that somebody searched in the
device's menu since: search again. Refused with `code` as `bluetoothScan`.
```json
"accessoryScan": {"action": "start"}
```
**Reply** to a later `{"action": "status"}`:
```json
"accessoryScan": {"scanning": false, "ended": "done",
                  "devices": [{"name": "Mercury 1000", "address": "50"}], "connection": null}
```

### `accessoryConnect`
Since 2.1.3 (feature `accessoryPort`). Takes a wired accessory that the last `accessoryScan` found into use. `{"address"}`: as in its
`devices`; another is refused with `not_found`. The reply is `connecting` `true`, and `connection` in `accessoryScan` has the `state`:
`connecting`, `connected`, `unsupported` (nothing here can drive it), `failed`, or why it did not begin. Refused with
`code` as `bluetoothScan`.

There is no command to disconnect one: unplug it. **An accessory may run on without the cable: `stop` first.**
```json
"accessoryConnect": {"address": "50"}
```
**Reply:**
```json
"accessoryConnect": {"connecting": true}
```

### `accessoryList`
Since 2.1.3 (feature `accessoryPort`). The wired accessories in use, 8 at most: `devices`, each with `name`, `address` and `answers`: whether
it answered when it was last asked. One that was unplugged stays in the list, and works again when it is plugged
back in. Each `accessoryList` has the device ask them again a moment later, every 2 seconds at most and not during a
session, for the **next** reply. Takes `{}`.
```json
"accessoryList": {}
```
**Reply:**
```json
"accessoryList": {"devices": [{"name": "Mercury 1000", "address": "50", "answers": true}]}
```

## Server Responses
Your application should be prepared to handle these messages streamed from the server. The actual data may change as 
this is a printed document and not live documentation. See GitHub for more up-to-date details.


### `configList`
A listing of the current configuration: the reply to `configList`, and, without a `nonce` or
`_filename`, a message to clients subscribed with `streamReadings` each time changed settings
have been saved to the card. That message has `notSaved` (since 2.1.3: `no_sd` or `save_failed`) when
the save did not work; the settings are then in use, but not on the card (see `configSet`).

**Parameters:**

|Parameter|Type|Description|
|---|---|---|
|*|<any>|Current serialized configuration|

**Example:**
```json
"configList": {
    "motor_max_speed": 255,
    "wifi_on": false
}
```
 

### `serialCmd`
The response from a console command (see `serialCmd` under Server Commands for all fields and
error codes).

**Parameters:**

|Parameter|Type|Description|
|---|---|---|
|text|String|Output text from command|
|exit|Numeric|0 if the command succeeded|
|nonce|Numeric|Same as initial request|

**Example:**
```json
"serialCmd": {
    "nonce": 1234,
    "exit": 0,
    "text": "Time: Fri Dec  4 09:30:00 2026\n"
}
```
 

### `wifiStatus`
The current Wi-Fi connection status, sent every 10 seconds to clients subscribed with
`streamReadings`.

**Parameters:**

|Parameter|Type|Description|
|---|---|---|
|ssid|String|The configured network SSID|
|ip|String|Device IP Address (`""` when not connected; always `""` before 2.1.1)|
|rssi|Numeric|RSSI Value (signal strength; `-1` when not connected; always `-1` before 2.1.1)|
|connected|Boolean|Since 2.1.1. Whether the device is connected to the network|

**Example:**
```json
"wifiStatus": {
    "rssi": -56,
    "ssid": "MyNetwork",
    "ip": "192.0.2.50",
    "connected": true
}
```
 

### `readings`
A collection of current readings and device status, for clients subscribed with `streamReadings`.
One frame is built for each sample of the control loop (about 35 a second) and each client gets
as many of them as the rate it asked for allows (15 a second unless it asked for more).

**Parameters:**

|Parameter|Type|Description|
|---|---|---|
|pressure|Numeric|Current pressure reading|
|pavg|Numeric|Rolling pressure average|
|motor|Numeric|Current vibrator speed|
|motorPulse|Numeric|Since 2.1.3 (feature `motorPulse`), only while a plugin pulses the motor output: beats a minute. `motor` is the speed of the time on (`getState`)|
|arousal|Numeric|Current arousal value|
|denials|Numeric|Denials since boot or "Reset Denial Count", as on the device screen (2.1.0-rc.3+)|
|millis|Numeric|Millisecond timestamp of the moment the frame was built (send time)|
|runMode|String|`MANUAL_CONTROL`, `AUTOMAITC_CONTROL` (spelled so) or `PLUGIN_CONTROL`|
|detectState|String|State of the orgasm detector|
|detectBaseline|Numeric|The detector's resting pressure|
|detectPeakCount, detectSustainedMs, detectLastIntervalMs|Numeric|The detector's count of rhythmic peaks, time in a sustained clench, and time between the last two peaks|
|stopLatched|Boolean|A `stop` holds, or the device's STOP button (2.1.3+) (2.1.1-dev.15, `info.features` has `stop`; see `stop`)|

Since 2.1.1 (check `info.features` for `readingsFull`), every frame also says which control
sample it is and carries the rest of what a row of an SD-card recording holds:

|Parameter|Type|Description|
|---|---|---|
|seq|Numeric|Number of the control sample this frame describes, counted from 1 at power-on; one more for every sample the control loop takes. A step of more than 1 between two frames means that many samples minus one were not sent to you (your rate is lower than the sample rate, or the device or network was busy). The same number twice is the same sample sent again. A gap is a sign of dropped frames only when you asked for at least the sample rate; `getState` counts them either way (see "Memory and dropped readings" below).|
|sampleMs|Numeric|Time of that sample, on the same clock as `millis`. `millis` is when the frame was built, a moment later. Rows of a recording are timed by this clock: the recording's `millis` column is `sampleMs` minus the time the recording started.|
|threshold|Numeric|The limit arousal was compared with in that sample: `sensitivity_threshold` plus the offset a plugin has set, never less than 10 and, when `arousal_limit_floor_percent` (Limit Floor) is above 0, never less than that percentage of `sensitivity_threshold`; the floor only holds back an offset that lowers the limit (doc/Configuration.md, "Limit Floor"). This is the recording's `sensitivity_threshold` column. `getState` reports the limit in force without the offset. With Limit Scaling (`cal_enabled`) on, the limit is `sensitivity_threshold` times the calibration scale, before the offset and the floor.|
|detectMode|String|`"R"` if the orgasm detector's last detection was by rhythm, `"S"` if by sustained clench (and before any detection): the recording's `detect_mode_used` column.|
|ctl|String|What automatic mode is doing: `"running"` (motor on, watching the limit), `"cooldown"` (motor stopped after a denial) or `"resuming"` (motor restarted, `arousal_holdoff_ms` not over yet). Only automatic mode changes it; in manual and plugin mode it keeps its last value, so read it together with `runMode`.|
|ctlLeftMs|Numeric|Milliseconds of cooldown left at that sample: `cooldown_delay_ms` plus the random extra time drawn for this cooldown (up to `cooldown_random_ms`), minus the time spent. A squeeze that takes arousal over the limit during the cooldown starts it again. 0 when not in an automatic-mode cooldown. Since 2.1.3 the time also passes in manual mode: automatic mode started before it is over starts in `cooldown` with the rest.|
|trough|Numeric|The low point squeezes are measured from, in pressure units (0-65535): the lowest pressure since the last squeeze that counted (the averaged pressure with `use_average_values`), following the pressure slowly upward if `arousal_drift_follow_s` is set. When the pressure turns down after rising at least `arousal_peak_min_amplitude` above it (a tenth of the limit if that is 0), the height above `trough` is added to arousal. It is not the orgasm detector's `detectBaseline`. Recordings have no column for it.|

`seq`, `sampleMs`, `threshold`, `ctl`, `ctlLeftMs` and `trough` are stored together at the end
of a control sample and read together, so they always describe the same sample. The other values
are read when the frame is built, before the next sample is taken.

**Example:**
```json
"readings": {
    "pressure": 1029,
    "pavg": 1028,
    "motor": 0,
    "arousal": 612,
    "denials": 12,
    "millis": 198455,
    "runMode": "AUTOMAITC_CONTROL",
    "detectState": "IDLE",
    "detectBaseline": 1028,
    "detectPeakCount": 0,
    "detectSustainedMs": 0,
    "detectLastIntervalMs": 0,
    "threshold": 600,
    "detectMode": "S",
    "seq": 7012,
    "sampleMs": 198452,
    "ctl": "cooldown",
    "ctlLeftMs": 1240,
    "trough": 1020
}
```

**Memory and dropped readings.** Since 2.1.1 (feature `readingsDropped`), the device drops
`readings` frames instead of running short of memory. Every frame sent stays in the device's
network stack until your client acknowledges it (since 2.1.3 at its own length plus about 0.1 KB;
before, at about 1.5 KB whatever its length), so a fast stream over a slow or busy Wi-Fi link
holds memory for as long as the link lags. Now:

- A frame due to a connection is not sent while that connection's earlier frames are mostly
  unacknowledged (more than about 2.9 KB of its 5.7 KB TCP send buffer, or 8 segments). That
  holds each connection to about 5 unacknowledged readings, roughly 3.5 KB (8 KB before 2.1.3;
  before this change about 10, 14 KB).
- No frame is built or sent while free heap is below 20480 bytes.
- If a connection takes no readings for 5 seconds because its earlier frames are still not
  acknowledged, it is treated as gone and closed, as before when its send buffer was full.

Dropped frames show as a gap in `seq` and are counted in `getState` (`readingsDropped` for your
connection, `readingsSkipped` for samples no one got). `event` messages and command replies are
never dropped this way. An `event` can be lost in two cases: the connection's send buffer is
completely full at that moment, which keeping readings back makes rare; or the server is busy (with
one of the commands listed under [`stop`](#stop), or loading the page) and four messages for clients
already wait for it, counting all clients together. Of these at most one is a `readings` frame and, since 2.1.3, one a
`knob_light` event, so at least two places are for the others; before, `knob_light` could take all
of them in automatic mode, and denials were lost. The device's log says when an event was not sent. A
client that must not miss a denial compares `denials` in `readings` or `getState`, which counts
them all. If you see `readingsDropped` climb, ask for
a lower `hz`.


 

### `event`
Since 2.1.0-rc.3, sent to clients subscribed with `streamEvents`. Event names match the plugin
event names. `edge_start` (since 2.1.0-rc.5) fires when orgasm detection starts tracking a
sustained clench; it and `orgasm_start` are only sent while orgasm detection is armed. With
`od_mode` 3 (series, experimental, since 2.1.1-dev.17) `orgasm_start` comes only from the
contraction-series detector; see [Configuration.md](Configuration.md#series-mode-od_mode-3-experimental).

**Parameters:**

|Parameter|Type|Description|
|---|---|---|
|name|String|`edge_start`, `orgasm_denial`, `orgasm_permit`, `orgasm_start`, `mode_set`, `lock_changed`, `config_changed`, `user_stop`, `sensor_fault`, `device_connect`, `device_disconnect`, `mark`, `plugin_installed` or `knob_light`|
|value|Numeric|For `mode_set`, the new mode number (0 manual, 1 automatic, 2 plugin). For `lock_changed` and `device_*`, 1 or 0. For `config_changed` and `user_stop`, 0 (send `configList` to read the new settings after `config_changed`). For `mark`, the mark number (1-9). For `plugin_installed`, the file's size in bytes. For `knob_light`, the colour as a number (0xRRGGBB). For the arousal events, the arousal level when the event fired (before 2.1.0-rc.5 this was always 0).|
|millis|Numeric|Millisecond timestamp|
|runMode|String|`mode_set` only: the new run mode (e.g. `MANUAL_CONTROL`)|
|locked, reason|Boolean, String|`lock_changed` only (2.1.0-rc.5+)|
|notSaved|String|`config_changed` (2.1.3+), only when the save did not work: `"no_sd"` or `"save_failed"` (see `configSet`). Plugins receive the event unchanged.|
|reason|String|`orgasm_denial` (2.1.1+, `info.features` has `denialReason`): `"limit"` when arousal was over the limit (`threshold` in `readings`), `"earlyStop"` when it was not yet, and the motor was stopped because the squeeze still rising would take it over (`arousal_early_stop`). Plugins receive the event unchanged.|
|source|String|`orgasm_start` (2.1.1-dev.17+): which rule of the orgasm detector reported: `"rhythm"` (rhythmic contractions), `"sustained"` (a long clench) or `"series"` (`od_mode` 3, experimental). `readings` `detectMode` says `"R"` for a series report too. Plugins receive the event unchanged.|
|source|String|`user_stop` (2.1.1-dev.18+): a user stopped a running session (automatic or plugin control, or the motor on). `"button"`: the device's STOP button (MID on the main screen). `"remote"`: the `stop` command, `setMotor` 0 while in automatic or plugin control, or (2.1.3+) turning off the plugin that has the motor (`pluginConfigSet`, or Plugin Settings on the device). `"link"` (feature `phoneLink`): the device stopped the motor because the phone that drives it went silent or its link was lost ([BLE.md](BLE.md) section 10). Sent after the stop has acted (the stop itself is unchanged); a `stop` that found nothing running, and its resends, send none. A remote stop is reported by the main loop at its next pass. The recording's `events` column gets `user_stop`. Plugins receive it too (`user_stop`, value 0; `ble_driver` plugins since 2.1.3).|
|value|Numeric|`sensor_fault` (2.1.3+): 1 when the pressure sensor has given no reading for about 300 ms and the motor was stopped for it (as by `stop`: manual mode, motor 0, plugins held off until a user action; the recording's `events` column has `sensor_fault` on each step without a reading), once per fault: automatic or plugin control started again before the fault has cleared is stopped again without another event; 0 when it clears (the readings have been back for about 1 s). Nothing restarts at 0. Only the ESP-IDF 6.1 build can detect it. Not reported as `user_stop`. Plugins receive it too (`sensor_fault`, same value).|
|device, plugin|String|`device_connect` / `device_disconnect` only: device name and driver plugin (2.1.0-rc.5+)|
|plugin, version, loaded|String, String, Boolean|`plugin_installed` only (2.1.1+): a plugin file was put on the card with `pluginInstall`; its name and `"version"` (empty if it has none). Sent once the load that follows has ended: `loaded` (2.1.1-dev.17+) is `true` if the plugin runs now, `false` if it loads at the next restart (before dev.17 there is no `loaded` and it always loads at the restart). Not a plugin event.|
|knobLight|String|`knob_light` only (2.1.1-dev.17+, feature `knobLight`): the knob light's new colour, `"#rrggbb"`, as `knobLight` in `getState`. Sent when the colour changes, at most 5 times a second; the latest colour always follows, so the last one received is the light's colour (in automatic mode it follows arousal and can change at every reading). Not in `readings`, whose frames each connection gets at its own rate, so a change could fall in a frame that is not sent. Not a plugin event.|
|recording|Boolean|`mark` only (2.1.1+): the mark was written into an SD-card recording. Sent for marks from the knob and from the `mark` command; a mark is not a plugin event.|

**Example:**
```json
"event": {
    "name": "orgasm_denial",
    "value": 612,
    "millis": 198452,
    "reason": "limit"
}
```
