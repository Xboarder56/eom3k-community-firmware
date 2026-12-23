# Bluetooth LE phone link: golden test vectors

`vectors.json` holds the byte-exact examples of [doc/BLE.md](../../doc/BLE.md) (protocol 1.0). The
firmware's native tests (C, Unity, `pio test -e native`) and the web page's tests (JS) both read
this one file, so the two sides cannot drift apart.

`gen_vectors.py` writes it. It is the reference implementation of the frame codec, the Live
packet, the Info value and the advertising data. Do not edit `vectors.json` by hand: change
doc/BLE.md, then the script, then run

```
python3 test/ble_vectors/gen_vectors.py          # rewrite vectors.json
python3 test/ble_vectors/gen_vectors.py --check  # exit 1 if vectors.json is out of date (by hand: CI does not run it)
```

## Conventions

- Bytes are lowercase hex strings without spaces (`"c01400..."`). `""` is a write of 0 bytes.
- Messages are JSON texts given as strings, byte for byte what travels (compact, no newline).
- Multi-byte numbers inside the hex are little endian, as everywhere in doc/BLE.md.
- ATT errors are strings such as `"0x13"`.

## Sections

| Key | What | Used by |
|---|---|---|
| `limits` | Message and frame limits, the 5 s frame timeout | both |
| `uuids` | Service and characteristic UUIDs | both |
| `advertising` | Advertising data and scan responses (name cut at 29 bytes, never inside a UTF-8 character) | firmware |
| `info` | Info characteristic values for given MTU, lease and link state | both |
| `framing.encode` | A message, the MTU, the direction (`in`: phone to device, `out`: device to phone) and the counter to start from, and the exact frames; `counterNext` is the counter after the message | both |
| `framing.decode` | A sequence of RX writes (`write`) and pauses (`waitMs`), each with what the receiver outputs at that step, in order: `{"message": text}`, `{"error": code}` or `{"keepalive": true}`. An `error` output on the device means "send that code's JSON from `errors` on TX" | firmware (receiver); the page may use the same cases for its TX receiver, ignoring `keepalive` and the error outputs |
| `errors` | The exact JSON the device sends for each transport error | both |
| `live` | Readings and the exact 20-byte Live notification | firmware (encoder), page (decoder) |
| `liveWrite` | Writes to the Live characteristic and the rate/format chosen, or the ATT error | both |
| `stop` | Writes to the Stop characteristic and their effect | both |
| `lease` | Timelines for the lease logic (`util/phone_lease`): events at times in ms, and whether and when a stop with `source` `"link"` must happen. `notAfterMs` allows for the 250 ms check | firmware |
| `commands` | Requests over BLE that are refused and the exact reply | both |

Lease events: `phoneSetMotor` (a `setMotor` over this link), `phoneSetMode`, `write` (any write
by the phone: RX frame or keepalive, Live, a subscription), `linkLost`, `deviceSetMotor` and
`deviceSetMode` (a speed or a run mode set with the device's knob and buttons), `deviceInput` (a
button or knob turn on the device that sets neither: it closes a message, moves in a menu),
`otherSetMotor` (a motor command from a WebSocket client), `stop` (any stop).

## Reading it from C

The native tests already vendor cJSON (`test/vendor/cjson`). Open the file relative to the test
source, so the working directory does not matter:

```c
#include "../vendor/cjson/cJSON.h"
static char* read_vectors(void) {
    char path[512];
    snprintf(path, sizeof path, "%s/../ble_vectors/vectors.json", TEST_DIR);  /* see below */
    FILE* f = fopen(path, "rb");
    /* ... read all, cJSON_Parse ... */
}
```

with `TEST_DIR` taken from `__FILE__` (strip the file name), or passed as `-D` in the native
env. Hex strings decode with a ten-line helper.

## Reading it from JS

`import vectors from '../../test/ble_vectors/vectors.json'` (or `fs.readFileSync` in Node), and
`Uint8Array.from(hex.match(/../g) ?? [], h => parseInt(h, 16))`.
