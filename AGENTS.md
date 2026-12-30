# AGENTS.md

Notes for coding agents and human contributors: what the code and the user documentation
([README.md](README.md), [doc/](doc)) do not show at a glance. Reviewers: [AUDIT.md](AUDIT.md).

This is the community firmware for the Maus-Tec Edge-o-Matic 3000: a classic ESP32 (two cores, no
PSRAM) that reads a pressure sensor and drives a motor, Bluetooth toys and wired accessories on a
person. A bug here can leave a motor running on someone. A change that makes a stop slower or
less certain is wrong, even when every test passes.

## Layout

| Path | What |
|---|---|
| `src/orgasm_control.c`, `src/orgasm_detection.c`, `src/vibration_modes/` | The control step: arousal, the limit, the modes, every stop |
| `src/system/motor_output.c`, `motor_watchdog.c`, `panic_motor_stop.c` | The only writer of the motor; motor off when the loop stalls or the firmware crashes |
| `src/main.c` | Start-up, the `MAIN` task (control step, screen, buttons) and the `PLUGIN` task |
| `src/api/`, `src/system/websocket_handler.c`, `src/system/http_server.c` | The WebSocket commands, and the one server task that runs them |
| `src/system/phone_link.c`, `src/bluetooth_manager.c`, `src/drivers/plugin_driver.c` | Bluetooth: a phone that controls the device, and toys the device controls |
| `src/system/accessory_link.c` | Searching for and connecting toys and wired accessories, for the menus and the WebSocket. It blocks the main task and holds the motor off meanwhile |
| `src/actions/`, `src/system/action_manager.c`, `lib/mt-actions` | Plugins: host functions, loading, the runtime (a submodule) |
| `src/menus/`, `src/pages/`, `src/ui/` | The device's screen, buttons and knob |
| `src/config.c`, `src/config_defs.c`, `include/assets/config_help.h` | Settings: the list with defaults, ranges and migrations, help texts |
| `src/util/`, `include/util/` | Logic with no device in it. Put rules here: it is what the host tests can reach |
| `web/ui/` | The device's web page (`src/`), its builder, a mock device (`dev/`) and tests |
| `web/start/`, `web/site/` | The project's home page, and the bar it shares with phone control and the replay (never in the device's page) |
| `tools/` | The checks CI runs, `replay/`, `ui-render/`, publishing scripts, bench tools that need a device |
| `test/test_native/`, `test/ble_vectors/` | Host tests (Unity), and the Bluetooth protocol's test vectors |

## Commands

`pio` is PlatformIO, in a Python 3.11 venv ([doc/Building.md](doc/Building.md)). All of these are in
`.github/workflows/build.yml`, except `tools/test_flags_check.sh` (release and test builds only).

```sh
python3 tools/motor_owner_check.py --self-test && python3 tools/motor_owner_check.py
python3 tools/ws-stress/doc_check.py           # doc/WebSocket.md against the code
python3 tools/radio_lock.py                    # after a build also: --built eom3k-idf61
tools/test_flags_check.sh                      # no bench-test switch left in platformio.ini
python3 tools/release_notes.py --self-test; python3 tools/ble-phone/ble_check.py --selftest
python3 tools/test_release_feeds.py; python3 tools/test_recording_download.py; python3 tools/test_site_pages.py
pio test -e native                             # host tests; needs no submodules
python3 web/ui/build_page.py --out /tmp/ui     # the page; fails over its size budget or on a forbidden request
node web/ui/tests/build_test.js && node web/ui/tests/ble_proto_test.js
PLAYWRIGHT=<playwright package> PYTHON=<python with websockets> node web/ui/tests/page_test.js
#   the same for live_test, phone_test, store_test, update_test, ble_page_test and web/start/test.js
tools/sd-format-test/run.sh                    # Format SD Card on card images; cc and an installed ESP-IDF, not in CI
tools/ui-render/build.sh --check               # every device menu drawn and pressed (cc; submodules, or --deps DIR)
python3 web/ui/dev/fixtures/make_fixture.py --check     # cc and the submodules
python3 tools/replay/test_replay.py; python3 tools/replay/test_pages.py   # cc, a git checkout with its tags
REPLAY_WEB_REQUIRE=1 python3 tools/replay/test_web.py   # clang and wasm-ld
pio run -e eom3k-idf61                         # ESP-IDF 6.1.1, the release image (first build: about 2 GB)
pio run -e eom3k                               # ESP-IDF 4.4.6: must keep building, is not published
```

None of these contacts or flashes a device; the page tests use a mock on this computer. Two traps:
`test_web.py` without `REPLAY_WEB_REQUIRE=1` skips everything when `wasm-ld` is missing and still
ends with "OK". And after a change to `sdkconfig.idf61`, delete the generated
`sdkconfig.eom3k-idf61`: the old file wins without a word, and your build is not the one CI makes.

**Never contact or flash a real device unless the owner asks for it in that task.** A device may
be on a person. That covers `pio run -t upload`, `pio device monitor`, `pio test -e test_esp32`,
`tools/ws-stress/` (all but `doc_check.py`), `tools/plugin-tests/`, `tools/plugin_install.py`,
`tools/recording_download.py`, `tools/ble-phone/ble_check.py` without `--selftest`, and anything
else that takes a device's address or a serial port.

## Safety rules

- **One writer of the motor.** Only `src/system/motor_output.c` calls `eom_hal_set_motor_speed`, and
  only `src/orgasm_control.c` calls the "For the sources" half of `include/system/motor_output.h`.
  `tools/motor_owner_check.py` fails every build otherwise. Do not add an exception to the check.
- **STOP wins and never waits.** `orgasm_control_stop()` runs on any task: plain stores and one motor
  write under a spinlock. Keep mutexes, events, logging, allocation, the card and the radio out of
  it; the control task does the slow part on its next pass. While the stop holds, only 0 reaches
  the motor, and only what `include/util/stop_latch.h` lists ends the hold. A new way to set a
  speed or a mode must ask the latch, or a command that was already queued undoes a stop.
- **Say "at once" only where it is true.** The device's STOP button acts as it goes down. A
  WebSocket `stop` waits for whatever the one server task is doing; `doc/WebSocket.md` lists each
  wait under `stop`. A command that keeps that task busy makes STOP slower for every client: move
  the work to another task, or bound it and add it to that list.
- **Automatic mode stops at the limit** (`_over_limit()` in `src/orgasm_control.c`; a mode's
  `on_edge` returns 0). Enhancement is the one mode that does not, and the docs say so in bold.
  Whatever hands the motor back to automatic mode must leave the limit in force.
- **Fail to motor off.** No sensor readings, a stalled loop, a plugin that is gone or keeps failing,
  a phone that drove the motor and is lost, a crash, a firmware update: each ends with the motor at
  0, and nothing restarts by itself. A new failure path ends the same way. The watchdog and the
  crash handler reach only the device's own motor. A toy keeps its last speed until the loop runs
  again, and after a crash, where the device halts, until its link ends. Never write otherwise.
- **What a plugin sets for a session ends with the plugin.** The controls lock, a raised limit, a
  lowered speed and pulses all end when their plugin is turned off or removed
  (`doc/PluginHostAPI.md` has each list). Anything new that a plugin can set needs such an end.
- **Nothing blocks the main loop.** `MAIN` runs the control step, the screen and the buttons in one
  loop. While it waits, nothing watches arousal and the STOP button is dead. A menu action that
  must wait calls `menu_stop_before_wait()` first (`include/menus/common.h`).
- **Card writes stay off the main loop.** Use `system/config_saver.h` or `system/sd_writer.h`. The
  screen shares its SPI bus with the SD card, and a lock is taken around every single card command
  (`include/system/sd_display_bus.h`). Never hold it for longer: every client's `stop` would wait
  behind it. A task that writes in the background marks each file (`sd_display_bus_writing`); what
  waits for one with a time limit says so (`sd_display_bus_hurry`), or its pauses use the time up.

## Memory and platform

- **No PSRAM, and little free heap.** The limits in force are in the docs, not here (`low_memory`
  in `doc/WebSocket.md`, the notes in `doc/IDF61.md`). On a device, `getState` gives `freeHeap`,
  `minFreeHeap`, `largestFreeBlock` and `stacks`: a claim about memory is such a number, or an estimate.
- **Stacks are fixed and small.** `MAIN` and `PLUGIN` have static stacks (`src/main.c`; the comments
  say what overflowed before): no large local buffers or deep recursion there or on the server
  task. A new task gets its core, priority and stack on purpose, with a comment that says why: a
  task made without a core is placed by the scheduler, and ESP-IDF 4.4 and 6.1 place it differently.
- **Both ESP-IDF versions must build.** Differences go behind `ESP_IDF_VERSION_MAJOR` or into
  `include/util/idf_compat.h`. A new library under `lib/` must be added to `lib_deps` of
  `eom3k-idf61`. The 6.1 build has no FreeRTOS software timers (`xTimerCreate` does not link): use
  `esp_timer`. Its failed assertions print an address, not their text: keep the ELF of every image.
- **WPA3 stays on** (`CONFIG_ESP32_WIFI_ENABLE_WPA3_SAE` in `sdkconfig.defaults`). Turning it off
  frees memory, so it keeps being proposed. The answer is no. No check enforces it.
- **The radio settings are locked** (`tools/radio-config.lock`, `tools/radio_lock.py`): transmit
  power and PHY settings as Maus-Tec ships them, and no call that sets power, country or protocol
  while running. Do not change them for range, and do not weaken the check.
- **The network API only grows:** nothing is removed or renamed, and no type changes. The local
  network needs no password, by the owner's decision: read `AUDIT.md` before you "fix" that. The
  page must not read the query of its URL (the top of `web/ui/build_page.py` says why).

## Licence limits

- The code is MIT since 2026-02-26 ([RELICENSING.md](RELICENSING.md)). Do not copy code from the
  GPL-3.0 versions (tag `v1.3.0-GPL` and older, and forks of them), also not to bring back a
  feature they had. Look at what it did, then write it new.
- The hardware layer (`lib/eom-hal`; its ESP-IDF 6.1 build is pinned in `platformio.ini`) is closed
  and precompiled. Use it through `eom-hal.h`; add neither its source nor code taken out of the binary.

## Things that must change together

- **A setting:** `include/config.h`, `src/config.c` (default), `src/config_defs.c` (range; a
  migration for a rename), its help text (`include/assets/config_help.h`, listed in
  `src/util/config_schema.c`), `doc/Configuration.md`, and three lists:
  `web/ui/dev/fixtures/device.json` (`make_fixture.py` writes it), `tools/replay/web/example/`
  (`tools/replay/web/build.py --make-example`) and `examples/config.json` (by hand; nothing checks
  it). One that the control code reads also goes into `RECORDING_SETTINGS`
  (`include/util/recording_settings.h`), or recordings do not hold it. Then follow the value to the code that reads it: settings were saved and not used before.
- **The device's menus and the page's Settings tree:** a row in `src/menus/` and in `TREE`
  (`web/ui/src/js/settings_meta.js`). `tools/ui-render/build.sh` writes the device's tree (`MENUS.md`).
- **A command, reply field, event or error code:** `src/api/` and `doc/WebSocket.md`;
  `doc_check.py` compares them. A feature name goes into `feature_list` (`src/api/system.c`) and the
  doc's `info` example, in the same order. Over Bluetooth a command is refused until it is in
  `ALLOWED` (`src/util/phone_policy.c`) and in `doc/BLE.md` 11.3. If the page uses it, the mocks
  need it too (`web/ui/dev/mock_device.py`, `web/ui/dev/demo_device.js`).
- **The Bluetooth protocol:** `doc/BLE.md`, then `test/ble_vectors/gen_vectors.py`, which writes
  `vectors.json`. Never edit that file. No workflow runs `gen_vectors.py --check`: run it yourself.
- **A host test:** `test/test_native/` is one program with one `main()`, in `test_math.c`. Declare a
  new test there and add its `RUN_TEST` line: a test that is not listed never runs, and nothing warns.
- **A plugin function:** `src/actions/` and `doc/PluginHostAPI.md`. The build writes
  `plugin-api.json`; the plugin repository keeps a copy for each release (`api/` there).
- **The plugin runtime (`lib/mt-actions`):** push its commit to its own repository before the
  firmware commit that points to it, and check after a merge that the pointer did not move back.
  The plugin repository's `tools/plugin_memory/build.sh` names the same commit and `MTA_` switches.
- **The update address:** `REMOTE_UPDATE_SITE` and `REMOTE_UPDATE_URL` (`include/config.h`), `tools/make_feed.py` with
  `BRIDGE`, `examples/config.json`, `doc/Building.md`, `doc/UserGuide.md` and the fixture above. Devices up to
  2.1.3-rc.4 ask the old address, which offers the 2.1.3 release for good: never delete that release, and keep
  `config_move_update_address()` in every later version.
- **The HAL for ESP-IDF 6.1:** `[idf61] hal` (a commit) and `hal_tag` in `platformio.ini`, together.
  CI compares them with the HAL's repository (`tools/hal_tag_check.sh`, which needs the network).
- **Every change a user can notice:** an entry in the details page of the version in preparation
  (`doc/changes/<version>.md`; the top section of `CHANGELOG.md` links to it), and the docs that
  describe it. What a user must do or check also goes into the short page in `CHANGELOG.md`
  ([doc/ReleaseTemplate.md](doc/ReleaseTemplate.md)). A doc that says more than the code does is a bug.

## What a push publishes

- Agents commit locally. Do not push, tag or open a pull request unless the owner asks.
- **A push to a `feature/**` branch publishes a test build** (`.github/workflows/test-build.yml`):
  devices on the beta channel are offered it. Use another branch prefix for unfinished work.
- **A `v*` tag publishes a release** (`release.yml`): `-rc.N` to the beta channel, a final version
  to both channels and the web pages. Its text is the block between the `<!-- release-notes -->`
  marks in `CHANGELOG.md` ([doc/ReleaseTemplate.md](doc/ReleaseTemplate.md)): write it before the tag.
- Releases are few. Finished work goes into the version in preparation, not into a new one.

## What only a device can prove

Host tests, the mock device, `ui-render` and the replay run the firmware's own code on a computer.
They cannot show: how long anything takes on the device (a stop from a phone, the gap between
control steps), free heap and stack in use, which core a task runs on and what it starves, Wi-Fi
and Bluetooth with real routers, phones and toys, a slow or failing SD card, an update and its
rollback, the motor off after a crash, and anything behind `eom-hal.h` (the tests replace it).

Say which it was, in the changelog, the docs and your report, in the words used there: "tried on
a device" (which build, what was done), "tested on a computer", "calculated, not measured", "not
yet tried on a device". Never write "works" or "verified" for what only ran on a computer.

## Do not commit

- Addresses, host names and serial numbers of real devices, Wi-Fi names and passwords, Bluetooth
  addresses, people's names and mail addresses. The docs use made-up ones (`192.168.1.20`).
- Real recordings of sessions, or text that names, dates, quotes or charts one: they are private.
  Describe what was learned by its mechanism. Test data is synthetic (`tools/replay/make_fixture.py`).
- Build output, the generated `sdkconfig.eom3k*`, firmware images, certificates and keys.
