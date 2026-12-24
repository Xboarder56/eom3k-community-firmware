# WiFi Setup on a computer

WiFi Setup lets a new user put the device onto Wi-Fi from any phone: the device opens a network of
its own for a few minutes, shows a QR code that makes the phone join it, and serves one small page
that takes the home network's name and password. **It has not yet been tried on a device.** This
folder is how its code runs on a computer instead.

It is offered once at the first start of a device that never had a network (not when `config.json`
names one), and it is in Networking > WiFi Setup at any time: with Wi-Fi on or off, with Bluetooth
on or off, and with a network saved that is out of reach. The device keeps one network; the saved
one is replaced only once another has joined.

## What runs where

| Part | File | On a computer |
|---|---|---|
| The rules: states, time limits, every ending, what a scan's records mean, when the offer is due | `src/util/wifi_setup_core.c` | unit tests |
| The page's requests and the answers | `src/util/wifi_setup_http.c` | unit tests, fuzz, page test |
| The name (DNS) answers | `src/util/dns_catch.c` | unit tests, fuzz, page test |
| The QR codes | `src/util/qr_small.c` | unit tests, `qr_check.py` |
| Where the two tasks meet | `src/system/wifi_setup.c` | unit tests, page test, ui-render |
| The sockets | `src/system/wifi_setup_net.c` | page test (macOS, and once on Linux by hand) |
| The page | `web/setup/index.html` | page test |
| The device's screens | `src/menus/wifi_setup_menu.c` | ui-render (drawn and pressed) |
| **The ESP-IDF calls** | `src/system/wifi_setup_hw.c` | **compiled only** |
| **Joining without a restart** | `wifi_manager_try_connect`, `wifi_manager_set_trial` in `src/wifi_manager.c` | **compiled only** |

The sockets file is the same for both: BSD sockets, with lwIP's names under `ESP_PLATFORM`. Those
few lines (the includes, `lwip_close`, `lwip_select`) are compiled only, too.

## Running it

```sh
pio test -e native                # the unit tests (test/test_native/test_wifi_setup*.c, test_dns_catch.c, test_qr_small.c)
tools/wifi-setup/check.sh         # the page is the firmware's, the fuzz, the page test
tools/ui-render/build.sh --check  # the device's screens, with the rules behind them
uv run --no-project --with qrcode --with zxing-cpp --with pillow python tools/wifi-setup/qr_check.py
```

`check.sh` needs a C compiler, python3, node and Playwright (`PLAYWRIGHT`, `CHROMIUM` as for
`web/ui/tests`). Everything listens on and asks 127.0.0.1 only.

- `build.sh [DIR]` builds `sim`, and `sim-checked` and `fuzz-checked` with the address and
  undefined-behaviour checkers.
- `sim HTTP_PORT DNS_PORT [--demo] [--strict]` is the device's code behind real sockets, with a
  pretended device that is steered by lines on its input (`begin`, `phones 1`, `sta up`,
  `sta fail 5`, `skip 8000`, `motor 40`, ...; see `command()` in `sim.c`). With `--demo` it begins
  by itself: open `http://127.0.0.1:HTTP_PORT/` in a browser. The network "Home" takes the password
  "correct horse". An open network of the same name, with the stronger signal, is in the air
  beside it: it is never listed in place of "Home", and "Home" without a password is not tried.
  `saved NAME` gives the device a network before the setup, `scan lost` makes the next look for
  networks fail, `nets many` puts more access points in the air than the device reads.
- `fuzz.c` gives the three readers 620,000 broken inputs, each in a block of exactly its size.
- `web/setup/test.js` starts `sim-checked` and checks the answers over plain sockets, then the
  page in a browser: the good way (with a saved network that is replaced, and Bluetooth coming
  back), a wrong password, the phone losing the network and coming back, lists, a look for
  networks that fails, more networks than the device reads, an open network, no password for a
  network that has one, Cancel, an ending on the device, and requests from another web site.
- `page.py` packs `web/setup/index.html` into `include/assets/setup_page.h`. Run it after a change
  to the page; `--check` says whether the header is the page's.
- `qr_check.py` compares the firmware's QR encoder with a second encoder and reads the codes back
  with a decoder.
- `preview.py` writes the clickable preview (an iPhone or an Android phone beside the device's
  screen) from the page, the control page's demo build, and the device's screens as
  `tools/ui-render` draws them. In the preview the device is a model written in JavaScript
  (`preview/shell.html`), not the firmware's code, and the phone's own windows are drawn.
  `preview/shots.js` plays every case with both phones and keeps the pictures:

  ```sh
  UIRENDER_WIFI_FRAMES=DIR tools/ui-render/build.sh --check
  python3 tools/wifi-setup/preview.py --frames DIR --out preview.html
  node tools/wifi-setup/preview/shots.js preview.html OUTDIR
  ```

## What a scan's records mean

The device's side only fetches them (`hw_scan_take`: the strongest 48, and whether those were
all). The rules decide, and are tested:

- One row per name. Where a name is heard with a password and without, the one with the password
  stands, whatever the signals; without a password such a name is not joined.
- A name once heard with a password keeps that for the whole setup, also when "Look again" no
  longer hears it.
- A result that cannot be had (the driver's event says the scan failed, no memory, a driver
  error): the list from before stays, and the page says that the look failed.
- More access points than were fetched, or more protected names than are remembered (48): no
  network without a password is listed or joined, and the page says so.
- Before a look has brought a result, nothing is joined without a password.

A warning before joining a network without a password remains the last line; a network made to
look like another can never be ruled out completely.

## Another way in, later

The rules do not know how a request arrives. `wifi_setup_post()` takes a `ws_ask_t` (page, read,
scan, join with name and password, end) and `wifi_setup_view()` gives the state, the list, the
result and the address; the setup's web server is one caller. A command over Phone Link, for an
app, would be a second one. What belongs to the device's own network only is named at the top of
`include/util/wifi_setup_core.h`.

## What to look at first on a device

Nothing below has run. Each line names what would be wrong if it fails.

1. Networking > WiFi Setup: "Looking for networks...", then the code within about 3 seconds
   (`hw_scan_start`, `hw_scan_take`, `hw_ap_open`).
2. A phone that scans the code joins and gets an address in 192.168.71.x (`hw_ap_open`: the
   address is set with the DHCP server stopped, before the access point first starts). The screen
   changes to "Phone joined." (`hw_phones`).
3. The page opens by itself on an iPhone and on an Android phone (`hw_serve_start`: the sockets
   are bound to the access point's address; the name answers and the redirect).
4. Join the home network. Does the phone stay on the setup network while the device joins
   (the channel changes if the home network is on another one)? The device's screen shows the
   result either way (`wifi_manager_try_connect`: the station joins without being restarted).
5. A wrong password: the reason within about 10 seconds, and a second try without scanning again.
6. Joined: the setup network is gone, the control page opens at the address shown, and by name
   (`wifi_manager_set_trial(false)`: the usual web server and mDNS start for the address).
7. BACK at each step: the setup network is gone from the phone's list, the saved network is joined
   again, and Bluetooth is back if it was on (`hw_sta_restore`, `hw_bt_restore`).
   The same started with the saved network out of reach, while the device is still trying it:
   "Looking for networks..." may take up to 3 seconds longer (the driver does not scan until an
   attempt has been let go), and the phone must not lose the setup network every few seconds
   (`hw_sta_idle`: the station's own attempts stop for the setup).
8. Free memory: `http://192.168.71.1/status` has `heap_low_kb`, the least seen during the setup.
   `WS_MIN_HEAP` and `WS_BT_HEAP` (`include/util/wifi_setup_core.h`) are estimates until then.
9. The same with Bluetooth on and a toy connected, and with large plugins loaded. With Bluetooth
   With WiFi on, Bluetooth is back about 2 seconds after the setup network has closed, or the
   device says "Bluetooth off: low memory." (`hw_bt_restore`: the web server starts first, then
   `bluetooth_manager_start` and its own check).
10. A card whose `config.json` names a network: no offer at the first start. No card: no offer.
    (`storage_init` in `src/main.c`, `hw_offer_spent`.)
