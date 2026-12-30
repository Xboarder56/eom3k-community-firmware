# Phone Link: control over Bluetooth LE

Users see Phone Link as "Bluetooth Remote", on the device, the web pages and in the other documents.

Protocol version 1.0, in the firmware since 2.1.3. **Experimental:** tested on a computer against a
simulated phone and device, not yet tried on a device with a real phone. This
document is the authoritative contract between the firmware and any phone client (the web page
first). Byte-exact examples: [test/ble_vectors/vectors.json](../test/ble_vectors/vectors.json)
(see its [README](../test/ble_vectors/README.md)). Where this document and the vectors disagree,
fix the one that is wrong; neither wins silently.

Phone Link lets a phone that has been paired with the device control it over Bluetooth LE,
without a Wi-Fi network. The phone sends the same JSON commands as over the WebSocket
([WebSocket.md](WebSocket.md)) and gets the same replies and events. On top of that it has a STOP
that never waits, and a compact live reading ten times a second.

Words used here: the *device* is the Edge-o-Matic (GATT server, LE peripheral). The *phone* is the
client (GATT client, LE central), whatever it runs on. *Must*, *must not*, *should* and *may* are
requirements. Multi-byte numbers are little endian; bit 0 is the least significant bit.

Contents: [1 Overview](#1-overview),
[2 Settings](#2-settings),
[3 Advertising](#3-advertising),
[4 GATT service](#4-gatt-service),
[5 Info characteristic](#5-info-characteristic),
[6 Frames](#6-frames),
[7 Flow control](#7-flow-control),
[8 Stop characteristic](#8-stop-characteristic),
[9 Live characteristic](#9-live-characteristic),
[10 Lease and keepalive](#10-lease-and-keepalive),
[11 JSON over Bluetooth: differences from the WebSocket](#11-json-over-bluetooth-differences-from-the-websocket),
[12 Pairing](#12-pairing),
[13 Firmware requirements](#13-firmware-requirements),
[14 Sequence for a phone](#14-sequence-for-a-phone),
[15 Versioning](#15-versioning).

## 1. Overview

- Both builds have it: ESP-IDF 6.1 (`eom3k-idf61`) and ESP-IDF 4.4 (`eom3k`), both with NimBLE.
  The wire protocol and the behaviour are the same on both.
- Off by default (`phone_link_on`). It needs Bluetooth on (`bt_on`).
- One phone connected at a time; up to two phones paired. While Phone Link is on, one of the
  device's three Bluetooth links is kept for the phone, so at most two toys connect.
- Pairing uses no code ("Just Works", LE Secure Connections) and is accepted on the device: only
  while its **Pair a Phone** screen is open, and only after a click of the knob (section 12).
- The phone client is the device's web page with a Bluetooth transport, hosted over HTTPS (GitHub
  Pages). Web Bluetooth needs a secure context, so the copy the device serves itself over plain
  `http://` cannot use Bluetooth; the HTTPS copy uses Bluetooth only (a browser blocks `ws://` from
  an `https://` page).
- Plugin install and removal (`pluginInstall`, `pluginRemove`), recording download (`logGet`) and
  firmware updates (`firmwareUpload`, `firmwareOnline`) are not offered over Bluetooth; use Wi-Fi.

## 2. Settings

| Setting | Type, range | Default | Meaning |
|---|---|---|---|
| `phone_link_on` | Boolean | `false` | Phone Link on. Applies at once while Bluetooth runs (no restart): on starts advertising, off ends a phone's link and stops advertising. Networking > Phone Link > Enable Phone Link. `configSet` may change it, from either transport; set to `false` over Bluetooth, the link ends after the reply has been sent |
| `phone_link_lease_ms` | Integer, 2000 to 10000 | 3000 | The lease time (section 10). A value outside the range is held to the nearest end. Applies at once. `configSchema` reports `min` 2000 and `max` 10000 |

Requirements that already exist and stay as they are:

- `bt_on` must be on. With Wi-Fi on as well, `bt_on` needs `force_bt_coex`
  ([Configuration.md](Configuration.md), "Settings that need a restart").
- `bt_display_name` (default "Edge-o-Matic 3000") is the advertised name. **People nearby can see
  it** while Phone Link is on.

Bonds (who is paired) are not settings: they live in the device's flash (section 13.6) and are
managed in Networking > Phone Link > Paired Phones.

## 3. Advertising

| Part | Content | Bytes |
|---|---|---|
| Advertising data | Flags `0x06` (LE general discoverable, no BR/EDR) | 3 |
| | Complete list of 128-bit service UUIDs: the Phone Link service | 18 |
| Scan response | Complete Local Name: `bt_display_name`. Longer than 29 bytes: Shortened Local Name, the first 29 bytes, less a UTF-8 character cut in two | 2 + up to 29 |

- Connectable, undirected, general discoverable, the device's public address.
- Interval 100-150 ms for 30 s after advertising starts or a phone disconnects, and while the
  Pair a Phone screen is open; 1000-1285 ms otherwise.
- The device advertises only while all of these hold: Bluetooth runs, `phone_link_on`, no phone is
  connected, a link is free, and the Update menu has not paused Bluetooth.
- A phone finds the device by the service UUID, not by the name.

Vectors: `advertising`.

## 4. GATT service

Base UUID `e9f9xxxx-8f0e-417a-b652-5e3dd62d6f63`.

| Name | UUID | Properties | Value |
|---|---|---|---|
| Service | `e9f90001-8f0e-417a-b652-5e3dd62d6f63` | primary | |
| Info | `e9f90002-8f0e-417a-b652-5e3dd62d6f63` | Read | 16 bytes (section 5) |
| RX | `e9f90003-8f0e-417a-b652-5e3dd62d6f63` | Write, Write Without Response | 0 to 512 bytes a write (section 6) |
| TX | `e9f90004-8f0e-417a-b652-5e3dd62d6f63` | Notify | 2 to 244 bytes a notification (section 6) |
| Stop | `e9f90005-8f0e-417a-b652-5e3dd62d6f63` | Write, Write Without Response | any value (section 8) |
| Live | `e9f90006-8f0e-417a-b652-5e3dd62d6f63` | Notify, Write | 20 bytes notified; 1 or 2 written (section 9) |

The standard GAP and GATT services are present as well (device name, appearance, Service
Changed).

### 4.1 Access rules

Every characteristic needs an **encrypted** link. The pairing is "Just Works", so the key is not
authenticated (no MITM protection); the NimBLE flags are therefore the `*_ENC` ones, never
`*_AUTHEN` (section 13.4). On top of encryption the device keeps its own list of allowed phones,
and every access is checked against it. The **link state** of a connection is one of:

| Link state | Meaning |
|---|---|
| 0 allowed | Encrypted with the bond of a phone on the device's list |
| 1 waiting | Encrypted with a new bond, waiting for the click of the knob on the Pair a Phone screen |
| 2 not allowed | Encrypted, but not allowed and not waiting; the device is closing the link |

What the device answers:

| Situation | Info read | RX, Stop, Live write | TX, Live notifications |
|---|---|---|---|
| Not encrypted, no bond with this phone | ATT error `0x05` (Insufficient Authentication): the phone's system starts pairing | `0x05` | none |
| Not encrypted, the device has a bond with this phone | `0x0F` (Insufficient Encryption): the phone's system starts encryption | `0x0F` | none |
| Link state 1 (waiting) | the value, with link state 1 | `0x80` (application error "not allowed yet") | none |
| Link state 2 (not allowed) | the value, with link state 2 | `0x81` (application error "not allowed") | none |
| Link state 0 (allowed) | the value | handled (sections 6, 8, 9) | sent while subscribed |

- `0x05` and `0x0F` come from NimBLE's own checks; `0x80` and `0x81` from the device's access
  callbacks.
- Info stays readable in states 1 and 2 so that a page can show what is going on: some phone APIs
  (Web Bluetooth) do not report which ATT error a write got.
- A write longer than the characteristic takes is answered `0x0D` (Invalid Attribute Value
  Length). Long writes (Prepare/Execute Write) and long reads are not part of the protocol; a phone
  must not use them.
- Subscriptions (CCCD writes) cannot be refused by the device. A subscription made before the link
  state is 0 is kept, but nothing is notified until it is 0.

## 5. Info characteristic

Read after the link is encrypted, before the first RX write, and again whenever the phone needs
the link state.

| Offset | Size | Field | Value |
|---|---|---|---|
| 0 | 1 | Protocol major | 1. A phone must not continue with a major it does not know |
| 1 | 1 | Protocol minor | 0. Higher minors only add things |
| 2 | 2 | ATT MTU of this link | 23 to 256 on current firmware (the device asks for 256) |
| 4 | 2 | Largest inbound message, bytes | 2048 |
| 6 | 2 | Largest outbound message, bytes | 4096 |
| 8 | 1 | Live formats supported, bit mask | bit 0: format 1 |
| 9 | 1 | Lease time, units of 100 ms | `phone_link_lease_ms` / 100: 20 to 100. 0 is reserved for "no lease" and not sent by 1.0 |
| 10 | 1 | Highest Live rate, Hz | 20 |
| 11 | 1 | Capability bits | bit 0: JSON commands over RX/TX. Always 1 in 1.0 |
| 12 | 1 | Link state | 0 allowed, 1 waiting for the knob, 2 not allowed (section 4.1) |
| 13 | 3 | Reserved | 0 |

A later minor version may append bytes or define reserved ones; a phone ignores what it does not
know. The MTU is reported because some phone APIs (Web Bluetooth) cannot read it. If the MTU
exchange happens after the read the value is too small, never too large: the ATT MTU starts at 23
and is raised at most once per connection.

Vectors: `info`.

## 6. Frames

A **message** is one JSON text, UTF-8, without a terminating zero: exactly what one WebSocket
text frame carries. It travels as one or more **frames**. A frame is one ATT write to RX (phone to
device) or one notification on TX (device to phone).

```
 byte 0                     bytes 1-2 (only if S = 1)       then
+---+---+---------------+  +---------------------------+  +---------------------+
| S | E |  counter 0-63 |  | message length, uint16 LE |  | message bytes       |
+---+---+---------------+  +---------------------------+  +---------------------+
  7   6   5 .......... 0
```

- `S` = 1: the first frame of a message. `E` = 1: the last frame. A message that fits in one frame
  has both.
- `counter`: counts the data frames of one direction, modulo 64. It starts at 0 on every new
  connection and runs on across messages.
- Message length (first frame only): the number of bytes of the whole message, 1 to the limit in
  Info.
- Every data frame carries at least one message byte. So a first frame has at least 4 bytes and
  a continuation frame at least 2.

**Keepalive.** A write to RX of exactly one byte is a keepalive (phone to device only). Phones send
`0x00`; other values are reserved and also count as a keepalive. A keepalive is not a data frame:
it uses no counter value, may come between the frames of a message and does not change the
message in progress. A write of 0 bytes to RX is ignored (it still counts for the lease).

**Frame size.** `F` is the largest frame:

| Direction | F |
|---|---|
| Phone to device | min(MTU − 3, 512). The device asks for MTU 256, so in practice 253 or less |
| Device to phone | min(MTU − 3, 244) |

A sender fills every frame but the last: the first frame carries F − 3 message bytes, each
further frame F − 1.

### 6.1 Receiver rules

The device applies these to RX; a phone applies the same to TX (where it reports nothing back, it
only treats its pending requests as failed). "Drop" means: forget the message in progress and, on
the device, send the error named on TX.

1. **Empty write:** nothing happens. **One-byte write:** keepalive, nothing else happens.
2. **First frame (`S` = 1):**
   1. If a message is in progress, drop it (`ble_frame_error`), then go on with this frame.
   2. Shorter than 4 bytes, or a message length of 0: `ble_frame_error`; nothing starts.
   3. Message length above the inbound limit (2048): `frame_too_large`; nothing starts. Unlike on
      a WebSocket, the link stays up.
   4. More message bytes in the frame than the length: `ble_frame_error`; nothing starts.
   5. `E` = 1: the message is complete if its bytes equal the length, else `ble_frame_error`.
   6. `E` = 0: a message is in progress; the next counter expected is this frame's counter + 1
      (mod 64). The counter of a first frame is not checked.
3. **Continuation frame (`S` = 0):**
   1. No message in progress: ignored, silently (the error, if any, was reported when the message
      was dropped).
   2. Counter not the one expected: drop (`ble_frame_error`). The frames that follow, up to the
      next first frame, are ignored by rule 3.1.
   3. More bytes received than the length: drop (`ble_frame_error`).
   4. `E` = 1: complete if the bytes received equal the length, else drop (`ble_frame_error`).
4. **Timeout:** a message in progress that gets no data frame for 5 s is dropped
   (`ble_frame_error`). Keepalives do not extend it.
5. A complete message is handled as a WebSocket text frame would be (section 11), parse errors
   included (`parse_error`).

After `ble_frame_error` or `frame_too_large` the phone treats every pending request as failed and
may repeat it, minding the rule in WebSocket.md about commands that are not safe to run twice.

### 6.2 Examples

`{"stop":{"nonce":7}}` is 20 bytes. At MTU 247, one frame of 23 bytes:

```
C0 14 00 7B 22 73 74 6F 70 22 3A 7B 22 6E 6F 6E 63 65 22 3A 37 7D 7D
```

At MTU 23 (F = 20), two frames, counters 0 and 1:

```
80 14 00 7B 22 73 74 6F 70 22 3A 7B 22 6E 6F 6E 63 65 22 3A
41 37 7D 7D
```

A 1025-byte reply at MTU 247 takes 5 frames (241 + 3 × 243 + 55 bytes); at MTU 23 it takes 55.
The largest inbound message, 2048 bytes, takes 9 frames at MTU 256.

Vectors: `framing.encode`, `framing.decode` (every rule above has a case), `errors`.

## 7. Flow control

### 7.1 Phone to device

- The device holds at most one message being received, one waiting and one running. A complete
  message that finds the waiting place taken is dropped and answered with
  `{"error":"Busy","code":"ble_busy"}`.
- So a phone sends a command that has a reply only after the reply to the previous one has
  arrived, or after 10 s without one. A message whose commands all have no reply (for example
  `"streamEvents": true`) may be followed at once by the next.
- The frames of a message with more than one frame must be written **with response**: this paces
  the phone to the link. Single-frame messages and keepalives may use either write type.
- The frames of two messages are never mixed.

### 7.2 Device to phone

- Messages on TX are sent one after another, never mixed. Replies go first, then events and other
  broadcasts, each in the order they were made.
- The device hands a frame to the Bluetooth stack only while at least 6 of NimBLE's 12 packet
  buffers are free, and tries again when a notification has gone out or after 20 ms. This keeps
  buffers for the toys' writes.
- A message whose frames cannot all be sent within 5 s is dropped, with every message queued
  behind it. The phone sees an incomplete message (rule 4).
- Broadcasts (events, JSON readings, `wifiStatus`) wait in a queue of 4 messages of at most 512
  bytes each. When it is full the newest is dropped and Live flag bit 5 is set until the next
  `getState` over this link.
- A reply longer than the outbound limit (4096 bytes) is replaced by
  `{"error":"Reply too large for Bluetooth","code":"reply_too_large"}`. The commands in the
  message have run.

### 7.3 Live readings

Never queued. A reading is skipped when fewer than 8 packet buffers are free or the previous one
has not gone out yet. Its sample number (`seq`) shows the gap.

## 8. Stop characteristic

- Any write, with any value (empty included), with or without response, stops the device exactly
  as the `stop` command does ([WebSocket.md](WebSocket.md), `stop`). Recommended value: one byte
  `0x01`.
- Only from a phone in link state 0 (section 4.1). Otherwise the write is refused with the ATT
  error of that section and nothing stops.
- It is handled in the write callback itself: it does not wait for a running command, needs no
  memory, and is not refused during a firmware update or while the controls are locked.
- There is no reply. The result shows in the next Live reading, sent at once (flag bit 0), and as
  the `user_stop` event (source `"remote"`) if events are subscribed and something was running. A
  phone that wants an acknowledged stop writes with response, or also sends the JSON `stop` with a
  nonce.
- A `stop` command in a message that cannot run, because there is no memory for it or no place to
  wait (`no_memory`, `ble_busy`), stops the device in the same way.
- It wins over everything the phone sent before it. A message waiting to run, or still being
  received, is dropped and answered `{"error":"Stopped before it ran","code":"stopped"}` at the top
  level, without its nonce (one reply per dropped message; the phone treats every request it sent
  before the stop and has no reply for as failed). A message already running goes on, but its
  `setMotor` and `setMode` do nothing (`stopped` under the command) and none can end the stop.
- A phone must not put a stop behind other queued writes. Where its API allows one GATT operation
  at a time, the stop goes to the head of the queue; it then waits for one operation at most.

Vectors: `stop`.

## 9. Live characteristic

### 9.1 Notification, format 1 (20 bytes)

One notification describes one control sample. The JSON name is the matching field of `readings`
or `getState` ([WebSocket.md](WebSocket.md)).

| Offset | Size | Field | Encoding | JSON name |
|---|---|---|---|---|
| 0 | 1 | Format | 1 | |
| 1 | 1 | Flags | see below | |
| 2 | 2 | Sample number | low 16 bits of `seq`; wraps | `seq` |
| 4 | 4 | Sample time, ms | low 32 bits of `sampleMs`; wraps after 49.7 days | `sampleMs` |
| 8 | 2 | Pressure | 0 to 65535 | `pressure` |
| 10 | 2 | Arousal | 0 to 65535 | `arousal` |
| 12 | 2 | Limit in force for this sample | held to 0..65535 | `threshold` |
| 14 | 1 | Motor speed | 0 to 255 | `motor` |
| 15 | 1 | State | bits 0-1 run mode: 0 manual, 1 automatic, 2 plugin. Bits 2-3 automatic mode's state: 0 running, 1 cooldown, 2 resuming. Bits 4-7: 0 | `runMode`, `ctl` |
| 16 | 2 | Denials | held to 65535 | `denials` |
| 18 | 2 | Time left in the cooldown, units of 100 ms | `ctlLeftMs` / 100 **rounded up**, held to 65535 | `ctlLeftMs` |

Flags:

| Bit | Meaning | JSON |
|---|---|---|
| 0 | A stop holds | `stopLatched` |
| 1 | The phone drives the motor: the lease applies (section 10) | |
| 2 | An SD-card recording is running | `recording` (`getState`) |
| 3 | The device's buttons and knob are locked | `lock.locked` (`getState`) |
| 4 | The last detection was by rhythm | `detectMode` `"R"` |
| 5 | A broadcast to this phone was dropped since its last `getState`: read `getState` | |
| 6 | The stop that holds was made by the lease or by a lost link (implies bit 0; clears with it) | |
| 7 | Pressure sensor fault | `sensorFault` (`getState`) |

Fields of `readings` that are not here (`pavg`, `trough`, `millis`, the `detect…` fields) come
with JSON readings (section 11.2). A phone ignores notifications whose format byte it does not
know, and flag or state bits it does not know.

### 9.2 Write

| Byte | Field | Values |
|---|---|---|
| 0 | Rate, Hz | 1 to the highest rate in Info (20). 0: the default, 10. Higher values are lowered to 20 |
| 1 (optional) | Format | 1. Any other value is answered with ATT error `0x13` (Value Not Allowed) |

A write of 0 bytes or more than 2 bytes is answered `0x0D`. Readings are sent while the phone is
subscribed and the link state is 0, at the rate set on this connection (10 Hz until written). A
reading is a new control sample: the device never sends a sample twice to reach a rate, so the
rate is also limited by the control loop (about 34 Hz). One extra reading is sent at once after a
stop, a run-mode change and a lease stop. The rate is not kept across connections.

Vectors: `live`, `liveWrite`.

## 10. Lease and keepalive

The device keeps the time of the last write of any kind from the connected phone: an RX write
(frame, keepalive or empty), a Stop or Live write, a subscription.

**The phone drives** from the moment a `setMotor` above 0 arrives over this link (`setMotor`
enters manual mode) until one of:

- the phone sets the motor to 0;
- any stop (Stop characteristic, `stop` from any client, the STOP button, a sensor fault, a lease
  stop);
- a run mode other than manual (`setMode` from any client, the AUTO/MANUAL button, a plugin);
- a speed set at the device: the knob on the main screen, STOP, a menu that stops the motor;
- a motor or mode command from another client (WebSocket, the serial console);
- a plugin taking the motor.

`setMode` manual from the phone itself does not end it. Nor does a button or a turn of the knob
that changes neither the motor nor the mode: one that closes a message, moves in a menu or changes
a setting. Nobody at the device has taken over the motor then, so it must still stop when the phone
is gone.

While the phone drives:

- **nothing written for the lease time** (`phone_link_lease_ms`, default 3 s; Info byte 9): the
  device stops, as with `stop`;
- **the link is lost**: the device stops at once.

Both are the existing latched stop. They are reported as the `user_stop` event with
`"source": "link"` (a new source), get recorded in a recording's `events` column as `user_stop`
like any other, and set Live flag bit 6. The check runs every 250 ms from a timer of its own, not
from the main loop, so a lease stop comes between the lease time and the lease time + 0.25 s after
the last write, also while a menu holds up the main loop.

The device's screen then says "Motor stopped: phone link lost."

Outside "the phone drives" silence and link loss change nothing. **So the motor can run on without
the phone**: an automatic session does, and so does manual mode entered with `setMode` while the
motor was on (automatic, then manual), until somebody stops it or sets a speed from the phone. This
is intended: Phone Link is for control at close range. There is one exception: a control
lock set over this link (`setLock`) is released when the link is lost, so the device is never left
with locked buttons and no remote. An automatic session the phone started carries on when the
phone goes away.

**Keepalive.** A phone sends a keepalive (one byte `0x00` to RX) every second while connected,
whether it drives or not. Hidden browser tabs have their timers slowed down; a page that drives
the motor from a hidden tab therefore loses the lease, which is intended. A page should hold a
screen wake lock while it drives.

**Connection parameters.** After encryption the device asks for interval 30-50 ms, latency 0,
supervision timeout 2 s. The phone may refuse; the lease does not depend on the answer.

Vectors: `lease`, `keepalive`.

## 11. JSON over Bluetooth: differences from the WebSocket

Everything in [WebSocket.md](WebSocket.md) applies unless this section says otherwise: message
shapes, nonces, error objects, the limits on nesting (8), values (256) and commands (16) per
message, `busy` during an update.

### 11.1 Limits and identity

- `info` over this link: `"transport": "ble"`, `"maxFrame": 2048`, `"readingsMaxHz": 2`, the
  feature `"phoneLink"`, and `"ble": {"proto": "1.0", "mtu": 256, "maxReply": 4096,
  "liveMaxHz": 20, "leaseMs": 3000}` (this link's values). `features` leaves out
  `pluginInstall`, `logGet`, `pluginRemove` and `firmwareUpdate`, whose commands are not offered here (11.3).
- Additions on both transports, on builds with the feature: `info.features` has `"phoneLink"`;
  `info.transport` is `"ws"` over a WebSocket; `getState` has
  `"phoneLink": {"on": bool, "running": bool, "connected": bool, "drives": bool, "paired": n}`
  (`on`: the setting; `running`: advertising or connected; `drives`: section 10; `paired`: phones
  on the list, 0 to 2); `clientList` lists the phone with `"transport": "ble"`, `"ip": ""` and
  `"port": 0`, and every WebSocket client with `"transport": "ws"`.
- Below 16 KB of free heap a message is answered with top-level `no_memory` without being parsed.
  The Stop characteristic and Live readings need no heap.

### 11.2 Broadcasts

| Message | Over Bluetooth |
|---|---|
| `event` | After `"streamEvents": true`, as on a WebSocket |
| `readings` | After `streamReadings`, at most 2 Hz: `true` gives 2 Hz, `{"hz": N}` is lowered to 2 and the reply carries the rate used. For a live display use the Live characteristic |
| `wifiStatus` every 10 s | After `streamReadings`, as on a WebSocket |
| `configList` after a save | **Not sent** over Bluetooth (too large for the broadcast queue). Subscribe to events and read `configList` after `config_changed` |

### 11.3 Commands

A command not offered over Bluetooth is answered under its own name with
`{"error":"Not available over Bluetooth","code":"not_over_ble"}` and the nonce, if one was sent;
the other commands of the message run. Unknown commands keep `unknown_command`. The firmware keeps
an allow-list: a command added later is `not_over_ble` until it is added there.

| Command | Over Bluetooth | Note |
|---|---|---|
| `stop` | yes | The Stop characteristic does the same without waiting |
| `info`, `getState`, `time`, `setTime` | yes | The device has no time server without Wi-Fi: send `setTime` after connecting |
| `setMotor`, `setMode` | yes | Start or end "the phone drives" (section 10). `busy` while the device connects a toy or searches the accessory port |
| `streamEvents`, `streamReadings` | yes | Readings at most 2 Hz |
| `resetDenials`, `mark`, `calibrate`, `recordingStart`, `recordingStop`, `logList` | yes | |
| `configList`, `configSet`, `configSave`, `configSchema` | yes | `configList` about 1.9 KB; a `configSchema` page up to 3 KB; `configSave` takes up to 4 s to reply |
| `pluginList`, `pluginConfig`, `pluginConfigSet`, `pluginEvent` | yes | |
| `getDevices`, `getSDStatus`, `getWiFiStatus`, `clientList` | yes | |
| `setLock` | yes | Released when this link is lost |
| `phoneName` | yes, and only here | Names this phone in Paired Phones (section 13.6). Over a WebSocket: `only_over_ble` |
| `restart` | yes | The link drops; the phone reconnects |
| `serialCmd` | yes | Only while Remote Console is on, as on the WebSocket. Output is up to 3072 bytes before JSON escaping; a reply that ends up over 4096 bytes is answered `reply_too_large` |
| `logGet`, `pluginInstall`, `pluginRemove`, `firmwareInfo`, `firmwareOnline`, `firmwareUpload` | no: `not_over_ble` | Use Wi-Fi |
| `bluetoothScan`, `bluetoothConnect`, `bluetoothDisconnect`, `accessoryScan`, `accessoryConnect`, `accessoryList` | no: `not_over_ble` | Use Wi-Fi, or the device's menus |
| `panicTest` (test builds only) | no: `not_over_ble` | |

`configList` sends the Wi-Fi password, as on the WebSocket; here the link is encrypted and only
allowed phones get it.

### 11.4 Error codes added

| Code | Where | Meaning |
|---|---|---|
| `ble_frame_error` | top level | A message was dropped while it was being received (section 6.1) |
| `ble_busy` | top level | A message was dropped because one was already waiting (section 7.1) |
| `reply_too_large` | top level | The reply did not fit in 4096 bytes; the commands ran |
| `not_over_ble` | under the command | The command is not offered over Bluetooth |
| `stopped` | top level, or under `setMotor`/`setMode` | A Stop characteristic write came after this message (section 8): it was dropped, or did nothing |

`frame_too_large` and `no_memory` keep their meaning (over Bluetooth `frame_too_large` does not
close the link). Exact texts: vectors `errors` and `commands`.

## 12. Pairing

### 12.1 How it works for the user

1. On the device: Networking > Phone Link > **Pair a Phone**. The device advertises fast and
   accepts a new phone for 60 s.
2. On the phone: open the page, tap Connect, pick the device. The phone's system asks to pair
   (no code); accept.
3. The device asks **"Allow this phone?"**. Click the knob within 30 s. BACK, or no click, refuses.
4. "Phone paired." From now on the phone connects without any of this.

To remove a phone: Networking > Phone Link > Paired Phones > the phone > Forget (or Forget All).
Also forget the device in the phone's Bluetooth settings. Both sides must forget each other before
the same phone pairs again:

- a phone that was refused, forgotten on the device, or paired with a device that lost its bonds
  still holds a key the device does not know: its next connection fails ("PIN or key missing").
  Forget the device on the phone, then pair again;
- a phone that forgot the device (or was reset) but is still on the device's list cannot pair
  again: the device keeps the old bond and refuses. Forget it on the device (Paired Phones), then
  pair again.

Without a code, the link is encrypted but nobody checked that the phone that paired is the one in
your hand: someone within range who connects during those 60 s could pair instead. The Pair a
Phone screen, the knob click and the 60 s window are the protection. If the device asks "Allow
this phone?" when you did not just tap Connect, press BACK.

### 12.2 Screens (128 × 64, 21 characters a line)

Networking menu, a new entry, shown while Bluetooth is on:

```
+---------------------+      +---------------------+
| Networking          |      | Phone Link          |
| Enable Bluetooth [x]|      |>Enable Phone Link[x]|
| Enable WiFi      [ ]|      | Pair a Phone...     |
| Scan for Devices   >|      | Paired Phones (1)  >|
|>Phone Link         >|      |                     |
+---------------------+      +---------------------+
```

"Pair a Phone..." and "Paired Phones" are shown only while Phone Link is on.

Pair a Phone (a page; the control loop keeps running):

```
+---------------------+      +---------------------+      +---------------------+
| Pair a Phone        |      | Pair a Phone        |      |                     |
| On the phone, open  |      | Allow this phone?   |      |   Phone paired.     |
| the page, tap       | ---> |                     | ---> |                     |
| Connect, then Pair. |      | Click knob: allow   |      |                     |
| Waiting...     52 s |      | BACK: refuse   25 s |      |                     |
| BACK: cancel        |      |                     |      |                     |
+---------------------+      +---------------------+      +---------------------+
```

- The waiting screen closes after 60 s, or with BACK. The "Allow" screen has its own 30 s.
- Only a click of the knob or of ALLOW allows the phone: pushed and let go on this question, once it
  has been on the screen for 0.5 s. A long push, a push that began on another screen or before the
  question, one for another phone's question and one that closes a message do nothing. A long push of
  BACK refuses, as a short one does.
- While the controls are locked no button answers. The screen says "Unlock first.", and the question
  runs out, which refuses.
- Messages (shown for 3 s, or until a click):

| When | Text |
|---|---|
| Pair a Phone with two phones on the list | "Two phones are paired. Forget one first." |
| Pair a Phone while a phone is connected | "A phone is connected. Disconnect it first." |
| Pair a Phone while every link is in use | "No free Bluetooth link. Disconnect a toy first." |
| Refused with BACK, or no click in 30 s | "Not allowed. On the phone, forget the device." |
| Pairing failed or the phone left | "Pairing failed." |
| A phone on the list tried to pair again | "Already paired. Forget it in Paired Phones first." |

- Paired Phones lists the phones in pairing order by name (13.6), such as "Kitchen Tablet" or "Mac", with
  the number if both have the same ("Mac 1", "Mac 2"), or "Phone 1", "Phone 2" without a name. A
  Bluetooth sign stands in front of the one that is connected. Selecting one asks "Forget this
  phone?", with the row "Forget Kitchen Tablet".
- The status bar's Bluetooth icon gets a mark while a phone is connected. No message when a paired
  phone connects or leaves.

### 12.3 On the phone

- Reading Info on an unencrypted link is answered `0x05`; the phone's system then pairs (Android,
  ChromeOS, Windows, macOS show their own dialog). The page retries the read for up to 60 s.
- Info's link state 1: show "Click the knob on the device to allow this phone" and read Info again
  every second. State 2: show "Not allowed"; the device will disconnect.
- Encryption fails with "PIN or key missing", pairing is refused, or the device disconnects at
  once (section 13.2): tell the user to open Pair a Phone on the device, to forget the device in
  the phone's Bluetooth settings, and, if the phone was paired before, to Forget it in Paired
  Phones on the device too.

## 13. Firmware requirements

This section is for the firmware. It is written against NimBLE as shipped with ESP-IDF 4.4.6
(PlatformIO package `framework-espidf@3.40406.240122`) and ESP-IDF 6.1.1 (`framework-espidf`
4.60101.0). Paths below are relative to `components/bt/host/nimble/nimble/nimble/host/` in each.

### 13.1 Why the mechanism is in the application

- NimBLE has **no hook to confirm a Just Works pairing**. With neither side asking for MITM,
  `ble_sm_sc_io_action` picks `BLE_SM_IOACT_NONE` (6.1 `src/ble_sm_sc.c:175-178`; 4.4
  `src/ble_sm_sc.c:100-116`), and `BLE_GAP_EVENT_PASSKEY_ACTION` is raised only for another action
  (6.1 `src/ble_sm.c:1291`, 4.4 `src/ble_sm.c:980`). So "accept with the knob" is an allow-list
  of the device's own, checked after the bond exists.
- `ble_hs_cfg.sm_sec_lvl`, which refuses an incoming Pairing Request at level 1, exists only in
  6.1 (`src/ble_sm.c:2284`, `include/host/ble_hs.h:335`); 4.4's `ble_sm_pair_req_rx`
  (`src/ble_sm.c:1778`) has no such check and its `struct ble_hs_cfg` no such member.
  `BLE_GAP_EVENT_PARING_COMPLETE` and `BLE_GAP_EVENT_AUTHORIZE` are 6.1 only
  (`include/host/ble_gap.h:156, 161`); 4.4's `*_AUTHOR` flags do nothing (`src/ble_att_svr.c`,
  `ble_att_svr_check_perms`: "XXX: Prompt user for authorization").
- The order of key storage and the encryption event differs: 4.4 raises
  `BLE_GAP_EVENT_ENC_CHANGE` (`src/ble_sm.c:976`) **before** it stores the keys and sets the peer's
  identity address (`ble_sm_persist_keys`, `:990`, identity at `:601`); 6.1 stores first
  (`:1277`) and raises the event after (`:1287`).

### 13.2 Gate: who may pair and connect

All of these are required, on both builds:

1. **One GAP callback for the phone link.** The connections made through advertising get their
   events in the callback given to `ble_gap_adv_start`, not in the toys' `blecent_gap_event`. The
   phone link handles its own `CONNECT`, `DISCONNECT`, `ENC_CHANGE`, `REPEAT_PAIRING`, `MTU`,
   `SUBSCRIBE`, `NOTIFY_TX` and `CONN_UPDATE`.
2. **At `BLE_GAP_EVENT_CONNECT`** (peripheral role): with the Pair a Phone window closed, a peer
   whose identity address (`desc.peer_id_addr`) is not on the phone list is disconnected at once
   (`ble_gap_terminate`, reason `0x13`). Host-based privacy is on for the ESP32 in both builds
   (`port/include/esp_nimble_cfg.h`: 4.4 line 601, 6.1 line 969) and resolves a bonded phone's
   private address at connection complete (4.4 `src/ble_hs_hci_evt.c:398`, 6.1 `:1031`); the long
   term key is looked up by the same address (`ble_sm_ltk_req_rx`, 4.4 `src/ble_sm.c:1369`, 6.1
   `:1739`), so a phone this check turns away could not have encrypted either. Also record
   `had_bond` = a bond exists for that address (`ble_store_read_peer_sec`).
3. **Security timer:** a link not encrypted 10 s after connecting is closed (`0x13`); while the
   window is open, when the window closes.
4. **`BLE_GAP_EVENT_REPEAT_PAIRING`** on the phone link: for an identity on the phone list, and with the
   window closed or the link already encrypted, always return `BLE_GAP_REPEAT_PAIRING_IGNORE`; the existing bond stays. (With the window open a
   bond that is on no list is deleted and the pairing goes on as a new one: it gave no rights, and without this
   a computer whose own system had forgotten the EOM could never pair again.) Anyone can send a
   Pairing Request with a paired phone's (or a toy's) address; replacing the bond would delete the
   real phone's key and, after a refused "Allow?", could leave the stranger's key under an address
   on the list. A phone that lost its key is removed with Forget on the device first, then paired
   as new. (The toys' handler in `bluetooth_manager.c` deletes the bond and retries; it must not be
   copied, and it refuses, keeping the bond, an identity on the phone list.)
5. **After encryption, deferred.** On `ENC_CHANGE` with status 0, schedule the check below to run
   after the callback has returned (the 250 ms phone-link timer, or a callout on the host task);
   never in the callback, because 4.4 writes the keys after it (13.1). The check:
   - the link must be encrypted with a 16-byte key and bonded (`ble_gap_conn_find`, `sec_state`),
     and the stored bond must come from LE Secure Connections: `ble_store_read_peer_sec` for the
     identity, `value.sc` set (`struct ble_store_value_sec`, `include/host/ble_store.h`: 4.4
     line 88, 6.1 line 90). Legacy pairing stays enabled for toys (`CONFIG_BT_NIMBLE_SM_LEGACY`),
     but a legacy Just Works key can be recovered by anyone who recorded the pairing, so a phone
     bond without `sc` is refused (link state 2). Every Web Bluetooth platform pairs with Secure
     Connections;
   - `had_bond`, and the identity is on the list: **link state 0**;
   - `had_bond` false and the identity is on the list: **link state 2**. The pairing handed out
     a listed phone's identity: another device claims it. Never asked about, window open or not;
   - otherwise, if this connection created the bond (rule 8 saw it written) or the identity had one that is
     on no list, the window is open and no other phone is waiting: **link state 1**, show "Allow this phone?".
     A left-over bond proves the same device, but only the knob allows it;
   - otherwise: **link state 2**, disconnect.

   In the `DISCONNECT` handler delete the bond **if this connection created it and the phone was
   not allowed on it** (by this check or the knob), never otherwise. List membership does not
   decide it: a listed identity may have been claimed by another device.
6. **The knob click** (link state 1 → 0) writes the identity to the phone list (13.6), then the
   phone gets link state 0 and "Phone paired." shows. BACK or 30 s: link state 2, as above. The
   identity being asked about is kept in NVS (`phone_link/pend`) while the question is shown; if
   the device restarts before the answer, the next Bluetooth start deletes that bond unless the
   identity is on the list (otherwise the phone could never pair again: rule 4).
7. **A turned-away connection stores nothing.** A connection disconnected at `CONNECT` (rule 2, or
   a second phone link) may still finish a pairing before the link is down; rule 8 refuses its
   key writes. `ble_hs_cfg.sm_sec_lvl` is not used: never 2 or more (`src/ble_att_svr.c:3204,
   3414` would then refuse ATT on every unencrypted link, toys included); `sm_sc_only` stays 0
   (6.1 `src/ble_att_svr.c:406` would turn every `*_ENC` check into "authenticated").
8. **Store guard** (`ble_hs_cfg.store_write_cb` and `store_delete_cb`, wrapped after
   `ble_store_config_init`, both builds, and again at every host sync: on 6.1 with
   `CONFIG_BT_NIMBLE_STATIC_TO_DYNAMIC` NimBLE's own start runs `ble_store_config_init` a second time,
   `src/ble_hs_pvcy.c:439` in 6.1.1, which removes the wrap). NimBLE stores a pairing's keys under whatever identity
   address the peer hands out, replacing any record with that address (`ble_sm_persist_keys`,
   which ignores a failed write), and deletes a bond whenever asked. A device that hands out a
   listed phone's identity, pairing as a phone or advertising as a toy that the user connects to
   (the toys' path deletes a bond and pairs again, `plugin_driver` deletes one the peer no longer
   knows, the toy trim deletes the oldest), would otherwise replace that phone's keys and then
   connect as it. So, for `OUR_SEC` and `PEER_SEC`:
   - a write is refused (`BLE_HS_ESTORE_FAIL`) over an existing record (a toy that pairs again
     has its bond deleted first; a phone never pairs again, rule 4), for an identity on the phone
     list (a phone is listed only after its keys are stored), and for a connection turned away
     at `CONNECT` (rule 7). The other device's record stays as it was;
   - a delete is refused for an identity on the phone list, whoever asks. Forget takes the phone
     off the list first, then deletes its bond (13.6);
   - a new `PEER_SEC` record marks its connection as having created a bond (rule 5).

   So a listed phone's keys change only through this gate (a new pairing, before the knob click)
   and Forget. The callbacks run with the host lock held; the lock is recursive on both builds,
   so the guard's own reads (`ble_gap_conn_find`, the store's read callback) are safe there.

### 13.3 Security settings

The phone and the toys share NimBLE's global settings. Both need the same values, which are the
ones `plugin_driver_secure()` writes today: `sm_bonding` 1, `sm_sc` 1, `sm_mitm` 0, `sm_io_cap`
`BLE_HS_IO_NO_INPUT_OUTPUT`, `sm_our_key_dist` and `sm_their_key_dist` `ENC | ID`. One function
writes them; it is called by `plugin_driver_secure()` as now and when Phone Link starts. No code
writes any other value. Effect on toys: while Phone Link is on, these settings also apply to a toy
that asks for encryption by itself before any plugin called `ble_secure` (such a toy now bonds).

### 13.4 Characteristics and notifications

- Flags: Info `READ | READ_ENC`; RX and Stop `WRITE | WRITE_NO_RSP | WRITE_ENC`; Live
  `NOTIFY | WRITE | WRITE_ENC`; TX `NOTIFY`. On 6.1 add `NOTIFY_INDICATE_ENC` to TX and Live
  (`include/host/ble_gatt.h:175`); 4.4 has no such flag. `ble_gatt_chr_flags` is 16 bits on 4.4
  (`include/host/ble_gatt.h:529`) and 32 on 6.1 (`:1094`).
- Every access callback checks the link state (section 4.1) before anything else, and the Stop,
  RX and Live writes refresh the lease timestamp (section 10) whatever the outcome.
- Notifications with `ble_gattc_notify_custom`, which both builds have (4.4
  `include/host/ble_gatt.h:473`, 6.1 `:933`; `ble_gatts_notify_custom` is 6.1 only). Before every
  notification the sender checks: link state 0 and subscribed. Free packet buffers:
  `os_msys_num_free()`.
- Not verified on a device: whether NimBLE delivers a subscription from an unencrypted link on
  4.4. The check before every notification makes the answer irrelevant.

### 13.5 Bond store policy

Replaces `ble_hs_cfg.store_status_cb = ble_store_util_status_rr`. Today's callback deletes the
oldest bond whenever the store overflows (`src/ble_store_util.c`, 4.4 line 251, 6.1 line 465):
with the device advertising, a stranger's pairing could push a toy's or a phone's bond out.

- `MAX_BONDS` 3 → **5**: 2 phones + 3 toys. Change `CONFIG_BT_NIMBLE_MAX_BONDS` and the legacy
  `CONFIG_NIMBLE_MAX_BONDS` in `sdkconfig.defaults` (used by both builds; `sdkconfig.idf61` does
  not override it).
- `MAX_CCCDS` stays 8: two phones × (TX, Live, Service Changed) = 6; toys do not subscribe to the
  device's characteristics.
- Existing bonds: NimBLE's NVS keys are numbered entries (`peer_sec_N`, `our_sec_N`, …) and raising
  the maximum keeps them; `util/ble_bond_purge.c` walks the namespace and is unaffected. Every bond
  present at the first start with Phone Link is a toy's (none is on the phone list). A switch
  between the 4.4 and 6.1 builds still erases all bonds (existing purge): phones pair again.
- **`BLE_STORE_EVENT_FULL`** (raised before a pairing when the store holds `MAX_BONDS` bonds,
  4.4 `src/ble_sm.c:1053`, 6.1 `:1359`; a non-zero return fails the pairing). Its `conn_handle`
  gives the role (`ble_gap_conn_find`):
  - peripheral (a phone): return non-zero. The pairing fails; the Pair a Phone screen shows
    "Pairing failed.";
  - central (a toy): delete the oldest toy bond that is not connected and return 0; if there is
    none, return non-zero.
- **`BLE_STORE_EVENT_OVERFLOW`**: never delete a bond; return non-zero for every object type
  (6.1 also has `PEER_ADDR`, `CSFC`, `LOCAL_IRK`, `RPA_REC`). A CCCD that cannot be stored only
  means the subscription is not remembered; phones subscribe again on every connection anyway.
- **Toy share.** Before a toy pairing starts (`plugin_driver_secure`, for a toy without a bond):
  if 3 toy bonds exist, delete the oldest toy bond that is not connected. The same trim runs after
  a toy's `ENC_CHANGE` (central role, in the toys' GAP callback) when a new bond appeared, deferred
  as in 13.2 rule 5, for toys that start encryption by themselves (13.3). So toys keep the three
  slots they have today, and the two phone slots stay free for phones.
- "Toy bond" means a bond whose identity is not on the phone list and is not the phone waiting
  for its click. "Oldest" is the order of `ble_store_util_bonded_peers()`.

What changes for toys, in short: still three bonds; when a fourth toy pairs, the oldest
unconnected toy loses its bond (today: the oldest bond of any kind, connected or not); a full
store never removes a phone's bond; a CCCD overflow no longer removes anything; with Phone Link on
at most two toys connect at a time (a third is refused with a message); the security settings of
13.3.

### 13.6 Phone list

NVS namespace `phone_link`, at most 2 entries: identity address (type and 6 bytes) and a pairing
number for the menu's order. Written only by the knob click; removed by Forget (which also calls
`ble_gap_unpair`, disconnecting the phone if connected) and Forget All. When Bluetooth starts,
an entry without a NimBLE bond is removed. The store is read and changed only on the host task
(the toy trim of 13.5 included); the NVS writes are the main task's.

Names, for Paired Phones. In this order: the phone's own name, read from it; what its page said
(`phoneName`, 11.3); "Phone 1".

- Once per connection, after link state 0, the device reads the phone's GAP Device Name (`0x2A00`) as a
  GATT client on the same link (Read By Type over all handles). A phone that waits for the knob or is
  refused is not asked. Which phones and computers answer, and with what, is not known yet. An error, an
  empty name, or one that is only "Android", "iPhone" or "iPad" changes nothing.
- Nothing waits for the answer. But NimBLE closes a link on which a GATT client procedure stays
  unanswered for 30 s, as the ATT protocol asks for (then the link-loss rule of section 10 applies). So a phone that let it
  run out once, or whose link ended twice in a row with the question open, is not asked again until it is
  forgotten and paired anew.
- The question takes one of NimBLE's GATT client procedures; there are 5 instead of 4, so that it takes
  none from the toys.
- Neither name is trusted: only what the screen's font has (ASCII and U+00A1 to U+00FF), typographic quotes and
  dashes made plain, at most 32 bytes. The name read from the phone is shown on the screen and kept in the device's flash,
  nowhere else: not in the log, a reply, an event or a recording.
- Kept beside the entry under a key of its own (`n0`, `n1`) with the entry's pairing number: a name
  whose number is not the entry's is not used. The entries (`p0`, `p1`) are as they were before there were
  names, so pairings survive an update and the way back. Written only when something changed, and
  removed with the entry.

### 13.7 Where commands run, and other rules

- Commands from the phone run on the web server's task while Wi-Fi is up (`httpd_queue_work`), and
  on a task of their own (created at the first command, deleted on disconnect) while it is not.
  An API lock taken around each command by both transports covers Wi-Fi coming up or going down
  under a running command. The JSON `stop` takes no lock and never waits behind another command
  (`setMotor` and `setMode` make a stop that came while they ran win). The Stop characteristic
  runs inline on the host task.
- Known limit: a device that connects with a listed phone's address but cannot encrypt is closed
  after 10 s (rule 3), and can connect again at once; while it holds the one phone connection the
  real phone cannot connect. This denies Phone Link only: the device's own controls work, and a
  motor the phone drove has already stopped with the link loss (section 10). A back-off per
  address is not done: a public address is free to copy, so it would lock the real phone out as
  well. The same holds for a device that paired as new and handed out a listed identity: its
  pairing is refused and stores no keys (13.2 rules 5, 8), but host-based privacy keeps a record
  that resolves its private addresses to that identity (`ble_sm_persist_keys`, written outside
  the bond store), so it can connect as that phone again, and fail to encrypt.
- Advertising uses the legacy API (`ble_gap_adv_set_fields`, `ble_gap_adv_rsp_set_fields`,
  `ble_gap_adv_start`), the same on both builds. 6.1 compiles it only without extended
  advertising (`src/ble_gap.c:5329`, `#if NIMBLE_BLE_ADVERTISE && !MYNEWT_VAL(BLE_EXT_ADV)`);
  `CONFIG_BT_NIMBLE_EXT_ADV` must stay off (its default).
- The ATT MTU the device asks for stays 256 (`CONFIG_BT_NIMBLE_ATT_PREFERRED_MTU`).
- No change to radio power or PHY settings.
- Update check (Update menu) pauses Bluetooth: the link drops, with the link-loss rule of
  section 10.

## 14. Sequence for a phone

1. Scan with a filter on the service UUID; connect.
2. Discover the service and its five characteristics.
3. Read Info. On the first connection this fails with `0x05` and the system pairs; read again
   (retry for up to 60 s). Then follow the link state (section 12.3) until it is 0.
4. Check the major version; compute the frame size from the MTU.
5. Subscribe to TX and to Live; optionally write the Live rate.
6. Send `info`, then `getState`, `setTime`, `"streamEvents": true`, one after another. If `features`
   has `phoneName`, send that once too: what the phone is, not its owner's name.
7. Start the keepalive: one byte `0x00` to RX every second.
8. On disconnect every pending request fails. Reconnect and start again at step 2; counters start
   at 0 on every connection, and subscriptions and the Live rate are not kept.
9. A stop whose effect was not seen (Live flag bit 0) before the link was lost should be written
   again as the first write of the next connection, if that comes within a minute and the user has not
   set the motor or the mode since.

Notes for a Web Bluetooth page:

- Only one GATT operation can run at a time: keep one queue for all writes, with a stop at its
  head.
- The page cannot read the MTU or the ATT error code: use Info.
- Timers of a hidden page are slowed down (section 10). Hold a screen wake lock while driving.
- The page must come from an HTTPS origin.
- iPhone: no browser with Web Bluetooth ships with iOS; third-party browsers with their own
  Web Bluetooth (Bluefy, WebBLE) are untested.

## 15. Versioning

- Additions (new Info bytes, new flag or state bits, new commands on the allow-list, new error
  codes) raise the minor version. Phones ignore what they do not know.
- A change to frames, to the meaning of existing fields or to security raises the major version,
  and gets a new service UUID if an old phone could do harm by not noticing.
- A new Live layout is a new format number, chosen by the phone with the Live write; format 1
  stays.
- The JSON API has its own versioning (`apiLevel`, `features`), independent of this one.
- `test/ble_vectors/vectors.json` is regenerated for every change and names the protocol version
  it describes.
