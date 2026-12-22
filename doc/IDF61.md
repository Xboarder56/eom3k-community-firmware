# ESP-IDF 6.1 build (env `eom3k-idf61`)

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
  - **No IPv6 and no Wi-Fi access point** in this build.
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
    2.0.x or the stock firmware, install 2.1.1 first and let it start once.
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
- CI builds the env in its own job (`build-idf61` in `.github/workflows/build.yml`), and the
  release and test-build workflows build it as the published image. Each first runs
  `tools/hal_tag_check.sh`, which fails when `hal_tag` is missing from eom-hal-dist, names another
  commit than `hal`, or eom-hal-dist cannot be reached, so the weekly run notices a tag that went
  away or moved and a release never builds against one.
- There is no 6.1 debug env; `eom3k-debug` is 4.4 only.
- `PROJECT_VER` from `bin/pio/build_flags.py` goes to the firmware's own sources only
  (`build_src_flags`): ESP-IDF also defines it for `esp_app_desc.c`, and without `EOM_VERSION` the
  two values differ, which ESP-IDF 6.1 (GCC 15, `-Werror`) refuses.
