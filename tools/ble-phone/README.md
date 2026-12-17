# Phone Link tools

Bench and publishing tools for Phone Link, the device's Bluetooth LE link to a phone
([doc/BLE.md](../../doc/BLE.md) protocol 1.0; the page: [doc/WebUI.md](../../doc/WebUI.md#phone-link)).

```
python3 tools/ble-phone/ble_check.py --selftest          # the codec against test/ble_vectors; no Bluetooth
python3 tools/ble-phone/ble_check.py --scan              # devices advertising Phone Link
python3 tools/ble-phone/ble_check.py                     # connect, Info, Live, a few commands (changes nothing)
python3 tools/ble-phone/ble_check.py --stop              # also writes the Stop characteristic at the end
python3 tools/ble-phone/ble_check.py --lease --stop      # the lease: runs the motor slowly, then goes quiet
python3 tools/ble-phone/test_publish.py                  # tests of tools/publish_phone_page.sh (local only)
```

| File | What it is |
|---|---|
| `ble_check.py` | Bench check from a computer: scans, connects, reads Info (link state, MTU, lease), subscribes to TX and Live, sends `info`, `getState`, `streamEvents` and `logGet` (must be `not_over_ble`) as framed messages, keeps the link with a keepalive every second and counts Live readings. `--stop` and `--lease` are the only options that act on the motor. `--selftest` checks its own Python codec against the vectors. |
| `test_publish.py` | Tests of `tools/publish_phone_page.sh` against a local git repository standing in for GitHub: the page lands in `phone/`, the update feeds and the replay page stay byte for byte. |

## Install (for ble_check.py on a device)

`--selftest` needs Python 3.9 or later and nothing else. On a device it needs
[bleak](https://pypi.org/project/bleak/) (macOS, Windows, Linux with BlueZ):

```
python3 -m venv ~/ble-venv
~/ble-venv/bin/pip install bleak
~/ble-venv/bin/python tools/ble-phone/ble_check.py --scan
```

On macOS the terminal app must be allowed to use Bluetooth (System Settings > Privacy & Security >
Bluetooth); macOS shows addresses as UUIDs, not MAC addresses, and `--address` takes them as shown.

## Pairing a computer

The device only talks to a paired, allowed phone, and a computer counts as one (two at most):

1. On the device: Networking > Phone Link > Pair a Phone (Phone Link must be on).
2. Run `ble_check.py`. The system's pairing dialog appears on the first read; accept it.
3. When the tool says "Click the knob", click the device's knob.

To remove it: on the device Networking > Phone Link > Paired Phones > Forget, and forget the device
in the computer's Bluetooth settings too.

## The lease test

`--lease --stop` sets the motor to `--speed` (default 20 of 255) over Bluetooth, keeps it for 3 s with
keepalives, then sends nothing. The device must stop the motor between the lease time (Info, default
3 s) and a quarter of a second after it (the tool allows 0.2 s more for the radio), with Live flag 6 ("stopped by the link"). If it does not,
the tool writes Stop itself. Do it with the toy off the body.
