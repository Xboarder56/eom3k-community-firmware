# ESP-IDF 6.1 build (env `eom3k-idf61`)

On this page: [Building](#building), [What the env is made of](#what-the-env-is-made-of), [Tasks and cores](#tasks-and-cores), [A local HAL build](#a-local-hal-build), [ESP-IDF changes the source handles](#esp-idf-changes-the-source-handles), [Updates and the flash](#updates-and-the-flash), [Switching between 4.4 and 6.1 on a device](#switching-between-44-and-61-on-a-device), [Checks](#checks).

The firmware builds for two ESP-IDF versions:

| Env | ESP-IDF | PlatformIO platform | Compiler | Status |
|---|---|---|---|---|
| `eom3k-idf61` (default) | 6.1.1 | espressif32 9.0.0 | GCC 15.2 | **the release image since 2.1.3** (GitHub releases, stable and test update channels) |
| `eom3k` | 4.4.6 | espressif32 5.3.0 | GCC 8.4 | built by CI only, so merges from upstream (which builds on 4.4) keep compiling; not published since 2.1.3. The last 4.4 release image is 2.1.2's |

The 6.1 env changes nothing in the 4.4 build: every IDF 6 difference in the source sits behind
`ESP_IDF_VERSION_MAJOR` checks or in `include/util/idf_compat.h`, which defines nothing that changes
the 4.4 code, and every 6.1-only setting is in `sdkconfig.idf61`.

Before 2.1.3 the 6.1 build ran on a bench unit only (Wi-Fi, web page, recordings, restarts, crash
handling, a Lovense Domi paired and driven through its plugin).

**Bootloader.** A release's `bootloader.bin` is the ESP-IDF 4.4 bootloader (built by the
`bootloader-idf44` job in `.github/workflows/release.yml`, checked against the SHA-256 of the one
every earlier release shipped), not the one the 6.1 build makes. Online and SD card updates write
only the app, so every device keeps the bootloader it was flashed with over USB, and the 4.4
bootloader is the only one that has started a 6.1 app on hardware. ESP-IDF 6.1's own bootloader
has not run on a device; `pio run -e eom3k-idf61 -t upload` writes it (with the partition table,
which is the same for both builds). Devices whose bootloader predates 2.0.1 (the stock 2.0.0 and
1.3.0 firmware turned rollback off) start a new image without the automatic rollback described
below.

## Building

```
pio run -e eom3k-idf61
```

The first build downloads the espressif32 9.0.0 platform (ESP-IDF 6.1.1 and its toolchain, about
1.7 GB unpacked) and the components ESP-IDF 6 no longer ships (cJSON and mDNS, from the component registry,
into `managed_components/`, which git ignores).

## What the env is made of

- **sdkconfig:** `sdkconfig.defaults` (the 4.4 file; ESP-IDF migrates renamed keys itself) and then
  `sdkconfig.idf61`, which holds only what 6.1 needs on top: the 100 Hz FreeRTOS tick the HAL is
  built for, the NimBLE and Wi-Fi buffer settings that bring free heap close to 4.4's, and new
  6.x defaults that 4.4 did not have and the firmware does not use, turned off (server events,
  NimBLE sample GATT services and test mode, mDNS console and browsing, mbedTLS self tests, OWE,
  SAE-PK, soft-AP SAE): about 25 KB less flash.
  Two of them were added for 2.1.3:
  - **Wi-Fi dynamic RX buffers: at most 10** (4.4 and the 6.1 port before 2.1.3: 16). A burst of
    mDNS packets from the LAN fills every dynamic RX buffer (about 1.7 KB each) until the mdns task
    frees them a few milliseconds later. With 16 that is about 27 KB, and 6.1 starts with about
    6 KB less free heap than 4.4, so a recording's lowest free heap fell to about 20 KB (4.4: about
    27 KB). With 10 a burst holds about 10 KB less. The AMPDU RX window stays 4 (it must not exceed
    the dynamic buffer count or twice the 4 static ones; ESP-IDF checks both when it compiles).
  - **Inter-processor call (ipc) task stacks: 1536 bytes** (default 1024). After 60 s idle, ipc0 had
    192 bytes of 1024 left on 6.1 (4.4: 584), and flash writes (updates, NVS) go through it. It
    costs 2 x 512 bytes of heap.

  Also for 2.1.3: settings that give back memory nothing used, each explained in `sdkconfig.idf61`
  with what it saves, and a few in the top-level `CMakeLists.txt` where ESP-IDF has no setting. Of
  these, a developer should know:
  - **No FreeRTOS software timers** (`xTimerCreate` does not link): use `esp_timer`. The first one
    would bring back a task of its own (2.4 KB).
  - **A failed assertion prints its address, not its text** (`assert failed: 0x...` and the
    backtrace). `xtensa-esp32-elf-addr2line -pfiaC -e firmware.elf <addresses>` with the ELF of
    the same build gives file and line, so keep the ELF of every image you hand out.
  - **No IPv6** in this build. The Wi-Fi access point is in, for WiFi Setup only (51 KB of flash with its DHCP server).
  - **lwIP:** `port/lwip/lwipopts.h` changes one option on top of ESP-IDF's, so that a small TCP
    segment waits for its acknowledgement in a buffer of its own size. PlatformIO does not rebuild
    lwIP when only that folder's place in the include path changes; build from scratch then.

  The generated config is `sdkconfig.eom3k-idf61`. An existing generated file wins over a changed
  defaults file, so **delete `sdkconfig.eom3k-idf61` after you change `sdkconfig.idf61`** (PlatformIO
  only notices a change to `sdkconfig.defaults`).
- **Components from the registry:** `components-idf6/eom_idf6_deps/idf_component.yml` asks for
  `espressif/cjson` and `espressif/mdns`; the versions are pinned in `dependencies.idf61.lock`. Only
  an ESP-IDF 6 build adds `components-idf6` (top-level `CMakeLists.txt`); the 4.4 build keeps
  `dependencies.lock`.
- **The HAL:** `lib/eom-hal` is the 4.4 build of the HAL. The 6.1 env takes the 6.1 build of the
  same HAL from eom-hal-dist (branch `idf-6.1`), pinned in `[idf61] hal` in `platformio.ini` to the
  commit of tag `v2.4.1+xb.3.idf61` (`313dce0`), because a tag can be moved and a commit cannot;
  `[idf61] hal_tag` names the tag. For a new HAL release change both. Both packages are called
  `eom-hal-dist`, so the env turns the Library Dependency Finder off (`lib_ldf_mode = off`) and
  lists its libraries in `lib_deps`. **A new library under `lib/` must be added to that list** or
  the 6.1 build does not see it.
- **Compiler:** GCC 15 reports a const array passed to a non-const array parameter as
  `-Wdiscarded-array-qualifiers` (three `SelectInputValues` tables in `src/menus`); the env keeps it
  a warning, as GCC 8 does under its older name. No other warning is turned off.
- **Wi-Fi country:** ESP-IDF 6.1 starts in world-safe mode (`"01"`: channels 1-11 scanned
  actively, 12-13 only passively, so a network on 12 or 13 is joined only once its beacon is heard),
  where 4.4 started as `"CN"` (1-13 active). The firmware keeps the 6.1 default and does not call
  `esp_wifi_set_country` (owner decision, 2026-12-07). It is not a Kconfig key, so
  `tools/radio_lock.py` does not see it.
- **Updates over the internet (6.1.1):** `esp_https_ota` refuses an image URL that is not https
  (`ESP_ERR_INVALID_ARG`, the Update menu shows "Failed"), unless `CONFIG_ESP_HTTPS_OTA_ALLOW_HTTP`
  is set, which it is not. The default update URL and the release feed are https. The version
  check and the feed are read with `esp_http_client` and still accept http. 4.4 and 6.1.0 would
  download an image over plain http.
- **New in 6.1.1, kept at the default:** stricter NimBLE re-pairing (`SMP_HARDENED_REPAIRING`,
  bond removed after a failed pairing as central), connection events deferred until connected,
  and certificate-bundle checks of cross-signed roots (`CERTIFICATE_BUNDLE_CROSS_SIGNED_VERIFY`,
  about 1 KB more heap during a TLS handshake).

## Tasks and cores

The ESP32 has two cores. The control side has core 1, the radios and the network have core 0:

| Core | Tasks (priority) | Where it is named |
|---|---|---|
| 1 | `MAIN` (1): the control loop, the buttons and the knob, the screen and the menus. `PLUGIN` (0, the idle priority): the handlers of a toy's plugin, and the toys' writes | `src/main.c`, `CONTROL_CORE` |
| 0 | `httpd` (5): the web server, which runs the WebSocket commands. `PHONE` (5): Bluetooth Remote's commands while no web server runs. `ws_restart` (2). The tasks that write to the SD card (1, `SD_WRITER_PRIORITY`): `RECWRITER` a recording, `CFGSAVE` the settings, `SDWRITE` plugin settings and screenshots, `SDFORMAT` Format SD Card | `src/system/http_server.c`, `src/system/phone_link.c`, `src/api/system.c`; `include/system/sd_display_bus.h` |
| 0 | ESP-IDF's own: Wi-Fi (23), the Bluetooth controller (23) and host (21), `esp_timer` (22: the motor's pulse edges, the motor watchdog, the Wi-Fi retry), the event loop (20), mDNS (1), the start-up task (1) | the build's settings; the event loop in ESP-IDF's code |
| either | lwIP's task (18), as in every release: it runs for a fraction of a millisecond at a time. The helpers of the idle priority, which never interrupt the main task: a plugin's HTTP request, `serialCmd` | |

**Why this is written down.** A task that names no core is placed by the scheduler, and ESP-IDF 4.4 and 6.x
do that differently. 4.4 started the main task on core 1, which was idle. 6.x starts a new task on the core
of the task that makes it, so the first 6.1 builds (up to 2.1.3-rc.1) ran the control loop on core 0, behind
Wi-Fi, Bluetooth and the web server. On both versions a task's first float instruction also binds it to the
core it runs on at that moment, for good: that is how the plugin task got its core, by chance, once a toy
connected. So every task above the idle priority names its core, and only `MAIN` and `PLUGIN` name core 1.

What it is worth, by a model and not by a measurement (ESP-IDF's own scheduler code, run on a computer with
the firmware's tasks as amounts of work): with the control loop on core 0, the time between two control
steps, 0.03 s, grew to as much as 0.12 s while a page was loaded and 0.39 s while a network was joined. With
the cores as in the table it stays 0.03 s.

**A task of the idle priority is slow at the SD card.** The SD driver waits for an interrupt at every
512 bytes, written or read. ESP-IDF's idle task does not yield to its equals (`configIDLE_SHOULD_YIELD` 0, 4.4 and 6.1), and an
interrupt does not switch to a task of the same priority: such a task goes on at the next tick or the one after,
10 to 20 ms later, unless something else runs on the core meanwhile. Formatting a card at the idle priority took
28 ms for every 512 bytes written and read back (measured on a device, 2026-12-29); a model of the scheduler gives 30,
and about 1 with priority 1. So since 2.1.3 every task that writes to the card has priority 1, on core 0: below everything of the network
there, and away from the control loop. (Before, they had the idle priority on either core.)
- **A stop never waits for them.** It takes no lock of the card (`orgasm_control_stop()`), the web server that carries
  a client's `stop` out has priority 5 on that core, and the control loop with the STOP button runs on the other one. As before,
  a client's `stop` waits behind another command that is itself waiting for a save ([WebSocket.md](WebSocket.md), `stop`).
- **They sleep** in each of those waits. While a card is busy the driver asks it again and again instead, for a few
  milliseconds as a rule and 5 s at most (then the write fails). Only the idle task of core 0 stands still for that long.
  After every command of 0.1 s or more the writer sleeps for a tick, so that it gets a turn: a card that hangs for 5 s in one
  command can bring the task watchdog's message in the log, which does nothing else (`CONFIG_ESP_TASK_WDT_PANIC` is off).
- mDNS has the same priority there and takes turns with them, tick by tick.

**The plugin task is on the main task's core** because the main task waits for it: a toy plugin's handler
runs under that plugin's lock, on either task. On core 0 the plugin task would stand still behind a page
that is loaded or a network that is joined (for up to 0.4 s in that model), and with it the toys' writes, a
stop among them, and a main task that waits for the lock. On core 1 it runs whenever the main task sleeps,
which is once in every pass of its loop, and it takes turns with the idle task there: in that model it has
a pass about every 30 ms, and never more than 61 ms apart, whatever the network does. Left to the scheduler
it was alone on core 1 in most runs of 2.1.3-rc.1 (54 of 60), with a pass every 20 ms: a toy's write now
leaves about 5 ms later on average. With ESP-IDF 4.4, and with a 6.1 that names a core for the main task
only, it was on core 0 in most runs (11 of 12, 55 of 60).

The price is that the plugin task now depends on the main task's free time. The model's main task is busy
for 55 % of its core; devices showed 25 to 32 %. With half the model's work a pass came every 19 ms (at most
40 ms apart), with 1.4 times the work every 30 ms (at most 60), and with 1.75 times, where the loop no longer
keeps its pace, every 52 ms (at most 157). `getState` has `pluginGapMaxMs` for it, the longest time between
two passes: if a device shows much more than 60 ms there after a session with toys, a page and plugins, the
main task's loop is too full for this arrangement, and the plugin task belongs back on either core
(`tskNO_AFFINITY` in `src/main.c`, and `ON_CORE_1` in the check below).

**What the two sides share,** and why none of it needed one core:
- The motor: one module writes it (`src/system/motor_output.c`), under a spinlock that the control step
  (core 1), the pulse edges and the watchdog (`esp_timer`, core 0) and a stop from any task all take. The
  stop's latch and the motor's owner are changed under it too.
- A crash on either core stops the other one first and then switches the motor's pin off by its registers
  (`src/system/panic_motor_stop.c`): no lock.
- Buttons and knob: the main task reads them itself, once per pass; no queue hands them over. A stop from
  elsewhere (a page, the phone, the watchdog) is a counter the main task compares.
- A recording: a ring with one writer (the control step) and one reader (the writer task), with atomic
  indices; its requests under a spinlock.
- The screen and the card share one SPI bus: a mutex around every single command to the card, whoever sends
  it. While a file is written in the background the screen only tries it, and the writer pauses for a waiting
  frame (not on a slow card); at other times the screen waits for two ticks at most
  (`src/system/sd_display_bus.c`).
- A toy's write: the main task queues it under the connection's mutex, the plugin task sends it, and the
  Bluetooth host's callbacks (core 0) set their flags under a spinlock.
- Nothing in `src/` turns interrupts off or suspends the scheduler to keep another task out, and nothing
  waits for another task without sleeping.

One thing does depend on core 0: a task that sleeps for a number of ticks wakes when core 0 has counted
the tick. Core 1 looks at its own tick, a moment later; if core 0 is late then (interrupts off, another
interrupt), the main task sleeps one tick (10 ms) longer. ESP-IDF 4.4 worked the same way.

**Checks:**
- `python3 tools/task_cores_check.py` (CI): a task above the idle priority that names no core, a task
  other than `MAIN` and `PLUGIN` on core 1, or a web server without its core fails. With `--built <env>`
  it also reads the build's `sdkconfig.h` for ESP-IDF's own tasks.
- `getState` has `cores`: `{"main": 1, "plugin": 1, "httpd": 0}` on a device that is right; the web page
  shows it under Device > Diagnostics, and `tools/ws-stress/ws_contract.py` checks it. The main task also
  logs its core when it starts.
- `getState` has `controlGapMaxMs` and `pluginGapMaxMs`: the longest time between two control steps, and
  between two passes of the plugin task. The page shows both.

**At every ESP-IDF upgrade,** before the image goes on a device:
1. Run the check with `--built`. A setting that was renamed fails there: find its new name.
2. Read how the new kernel places a task that names no core, and what binds a task later (`tasks.c`,
   `prvAddNewTaskToReadyList`; the coprocessor exception in the port's `portasm.S`).
3. Look for tasks that ESP-IDF or a component now makes itself, and on which core: nothing above priority 1
   belongs on core 1, but for lwIP's task.
4. On the device: `getState` `cores` as above, and `controlGapMaxMs` and `pluginGapMaxMs` after a session
   with a page open and a toy connected (about 30 to 60 ms is normal for both).

## A local HAL build

To try a HAL package that is not tagged yet (for example one made with the HAL's `make_dist.py`),
point `[idf61] hal` at it in an untracked `platformio_override.ini` next to `platformio.ini`
(git ignores the file; `platformio.ini` reads it when it exists):

```
[idf61]
hal = eom-hal-dist=symlink://../hal-idf61
```

The path is relative to the project folder. Delete the file to go back to the pinned commit;
PlatformIO then rebuilds every env once, because the project configuration changed.

## ESP-IDF changes the source handles

| ESP-IDF 6.1 | Where |
|---|---|
| mbedTLS 4: one-shot SHA-256 and `mbedtls_md_hmac` are private; PSA Crypto instead | `src/actions/bytes.c` |
| `nimble_port_init()` also starts the controller and HCI; `esp_nimble_hci_*` are gone | `src/bluetooth_manager.c` |
| UART VFS: `uart_vfs_dev_*` in `driver/uart_vfs.h` | `src/console.c` |
| `esp_https_ota()` takes an `esp_https_ota_config_t` | `src/update_manager.c` |
| SNTP: `esp_sntp_*` in `esp_sntp.h` | `src/wifi_manager.c` |
| HTTPS server: the server certificate goes in `servercert` (`cacert_pem` is now for client certificates) | `src/system/http_server.c`, `include/util/idf_compat.h` |
| picolibc instead of newlib: no `asiprintf` / `sniprintf` | `include/util/idf_compat.h` |
| `portTICK_RATE_MS` removed | `portTICK_PERIOD_MS` everywhere (same value) |
| Headers no longer included indirectly (`time.h`, `esp_chip_info.h`, `esp_timer.h`, `esp_random.h`) | the files that use them |
| GCC 10+ `-fno-common`: the event names are declared `extern` in the header | `include/system/event_manager.h` |
| The SD card driver waits before every command until the card's answer line (GPIO 19) is high, for up to 40 ms; nothing on the board holds it high while the card is not selected | `src/main.c` turns on the pin's pull-up before the HAL sets up the bus |
| A new task that names no core starts on its maker's core | [Tasks and cores](#tasks-and-cores) |

## Updates and the flash

A flash chip erases a block of 64 KB in one go, several times as fast as the block's 16 sectors one after
the other, and ESP-IDF uses that for whatever begins at a block's beginning and is a whole block long
(`esp_flash_erase_region`). Each of the three updates erases so:

- from the SD card: `esp_ota_begin()` with the file's size erases its room in one go;
- online: `esp_https_ota` with `bulk_flash_erase` does the same in its first `esp_https_ota_perform()`
  (6.1 erases as much as the image is long, 4.4 the whole partition);
- from the web page: the room is erased a block ahead of the pieces, so that the web server's task is
  held up for one block at a time (`src/util/firmware_job.c`). ESP-IDF has no call for that. The upload
  begins with `esp_ota_begin()` and the size of the first block, and erases the others itself with
  `esp_partition_erase_range()`, which refuses anything past the partition's end
  (`src/api/firmware.c`).

The last relies on two things that ESP-IDF does not promise in so many words: a begin with a size erases
that much and no more, and `esp_ota_write()` erases nothing after such a begin (`need_erase` in
`components/app_update/esp_ota_ops.c`; so in 4.4.6 and 6.1.1). If a later version erased more, uploads
would only be slower; if it refused to write past the size of the begin, they would fail at 64 KB, with
the running firmware untouched. And one thing that 6.1 does: when the erase in `esp_ota_begin()` fails,
it keeps the partition as "being written" and refuses every later begin, so the upload ends such a
begin with `esp_ota_abort()`.

**At every ESP-IDF upgrade:** read these two functions again, and send a firmware file from the web page
to a device (Device > Firmware > Install a file): it must end with that version running.

## Switching between 4.4 and 6.1 on a device

- **Keep a 4.4 image on the SD card** before you install a 6.1 image (2.1.3 or later): the
  release `.bin` of the version you came from, or
  [2.1.2's](https://github.com/Xboarder56/eom3k-community-firmware/releases/tag/v2.1.2)
  (`eom3k-firmware-2.1.2.bin`, the last 4.4 release image). It is the way back if the 6.1 image
  misbehaves after it has been marked valid: install it from the SD card like any update. On a
  device whose bootloader predates 2.0.1 it is the only way back (no automatic rollback).
- **Marked valid means little.** An update is confirmed (and the rollback to the previous image
  cancelled) after 30 s of main-loop activity (`src/main.c`). That proves the main loop ran for
  30 s, not that Bluetooth, Wi-Fi, the web page, plugins or a session work. Check those yourself
  before relying on the 6.1 image.
- **Bluetooth bonds (`ble_secure`) do not carry over.** A bond record in NVS (`nimble_bond`) is
  80 bytes on 4.4 and 88 on 6.1. 6.1 refuses a record of the wrong size; 4.4 reads it into an
  80-byte stack buffer and overruns it each time Bluetooth starts. So at every start, before
  Bluetooth starts, both builds check the record sizes (`src/util/ble_bond_purge.c`) and, if any is
  wrong, erase the whole `nimble_bond` namespace and log how many were stale. Nothing else in NVS is
  touched. Pair again in each plugin that uses `ble_secure`. The build fails if a checked size
  changes in a new ESP-IDF.
  - **Going back from 6.1:** safe to 2.1.1 or later (the re-released 2.1.0 too). To go back to
    2.0.x or the stock firmware, install 2.1.2 first and let it start once: its start clears the
    records. The re-released 2.1.1 and 2.1.0 do the same, but a file of 2.1.1 or 2.1.0 from before
    their re-release (2026-12-07) does not. So 2.1.2 is the one to name.
  - **Not covered:** an original (not re-released) 2.1.0 or 2.1.1 that installs a 6.1 image, pairs
    a `ble_secure` accessory in the 30 s before the update is confirmed, and then rolls back. Install
    the re-released 2.1.1 before trying 6.1.
- **Testing the clean-up without a Bluetooth accessory.** Build with
  `PLATFORMIO_BUILD_FLAGS=-DEOM_BOND_PURGE_TEST` (never for a release image; the compiler warns
  "test build, not for release"). **It clears every bond on the device.** Before the clean-up, that
  build writes four records with index 99, which NimBLE never reads (it keeps 5 bonds and 8
  CCCDs): `peer_sec_99` and `our_sec_99` with the other ESP-IDF's size (stale), `cccd_sec_99` with
  this build's size and `peer_sec99` (not a NimBLE key), plus a canary in a separate namespace,
  `eom_bpt`. After it, it checks that all four are gone and the canary is still there, removes the
  canary, and shows "Bond purge test: PASS" (or FAIL) on the screen at the end of start-up. Run
  it on both builds; afterwards install the normal image again.

## Checks

- `python3 tools/radio_lock.py --built eom3k-idf61` checks the 6.1 build's radio settings against
  `tools/radio-config.lock`, as for `eom3k`.
- `python3 tools/task_cores_check.py --built eom3k-idf61` checks that every task names its core and that
  ESP-IDF's own tasks are on core 0 in that build ([Tasks and cores](#tasks-and-cores)).
- CI builds the env in its own job (`build-idf61` in `.github/workflows/build.yml`), and the
  release and test-build workflows build it as the published image. Each first runs
  `tools/hal_tag_check.sh`, which fails when `hal_tag` is missing from eom-hal-dist, names another
  commit than `hal`, or eom-hal-dist cannot be reached, so the weekly run notices a tag that went
  away or moved and a release never builds against one.
- There is no 6.1 debug env; `eom3k-debug` is 4.4 only.
- `PROJECT_VER` from `bin/pio/build_flags.py` goes to the firmware's own sources only
  (`build_src_flags`): ESP-IDF also defines it for `esp_app_desc.c`, and without `EOM_VERSION` the
  two values differ, which ESP-IDF 6.1 (GCC 15, `-Werror`) refuses.
