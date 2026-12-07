# ESP-IDF 6.1 build (env `eom3k-idf61`)

The firmware builds for two ESP-IDF versions:

| Env | ESP-IDF | PlatformIO platform | Compiler | Status |
|---|---|---|---|---|
| `eom3k` (default) | 4.4.6 | espressif32 5.3.0 | GCC 8.4 | the release image |
| `eom3k-idf61` | 6.1.1 | espressif32 9.0.0 | GCC 15.2 | builds; **not yet run on a device** |

The 6.1 env changes nothing in the 4.4 build: every IDF 6 difference in the source sits behind
`ESP_IDF_VERSION_MAJOR` checks or in `include/util/idf_compat.h`, which defines nothing that changes
the 4.4 code. Do not flash a 6.1 image as a release until the hardware checklist in the port report
has been worked through.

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
  The generated config is `sdkconfig.eom3k-idf61`. An existing generated file wins over a changed
  defaults file, so **delete `sdkconfig.eom3k-idf61` after you change `sdkconfig.idf61`** (PlatformIO
  only notices a change to `sdkconfig.defaults`).
- **Components from the registry:** `components-idf6/eom_idf6_deps/idf_component.yml` asks for
  `espressif/cjson` and `espressif/mdns`; the versions are pinned in `dependencies.idf61.lock`. Only
  an ESP-IDF 6 build adds `components-idf6` (top-level `CMakeLists.txt`); the 4.4 build keeps
  `dependencies.lock`.
- **The HAL:** `lib/eom-hal` is the 4.4 build of the HAL. The 6.1 env takes the 6.1 build of the
  same HAL from eom-hal-dist (branch `idf-6.1`), pinned in `[idf61] hal` in `platformio.ini` to the
  commit of tag `v2.4.1+xb.2.idf61` (`c647c1b`), because a tag can be moved and a commit cannot;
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

- **Keep a 4.4 image on the SD card** (the release `.bin` of the version you came from) before you
  install a 6.1 image. It is the way back if the 6.1 image misbehaves after it has been marked
  valid: install it from the SD card like any update.
- **Marked valid means little.** An update is confirmed (and the rollback to the previous image
  cancelled) after 30 s of main-loop activity (`src/main.c`). That proves the main loop ran for
  30 s, not that Bluetooth, Wi-Fi, the web page, plugins or a session work. Check those yourself
  before relying on the 6.1 image.
- **Bluetooth bonds (`ble_secure`) do not carry over.** NimBLE keeps each bond in NVS (namespace
  `nimble_bond`, keys `peer_sec_N` and `our_sec_N`) as a `struct ble_store_value_sec`: 80 bytes on
  4.4, 88 bytes on 6.1 (6.1 added `bond_count` and `sign_counter`; measured with each version's
  compiler). After a switch, pair again in each plugin that uses `ble_secure`.
  - 6.1 checks the size and refuses records of another size ("NVS data size mismatch",
    `ble_store_nvs.c` `get_nvs_db_value`). 4.4 does not: it reads each record whole into an
    80-byte union on the stack (`populate_db_from_nvs`, at Bluetooth start-up), so an 88-byte 6.1
    record writes 8 bytes past it at every start with Bluetooth on.
  - So at every start, before Bluetooth starts (on or off in Config), both builds look for bond
    records whose size is not the size that build uses for that key (`src/util/ble_bond_purge.c`;
    keys `peer_sec_N`, `our_sec_N`, `cccd_sec_N`, on 6.1 also `csfc_sec_N`, `local_irk_N`,
    `rpa_rec_N`). If there is one, they erase the whole `nimble_bond` namespace: **all bonds are
    cleared**, so a peer's other records (its CCCDs, `p_dev_rec_N`) do not stay behind without
    their bond. Nothing else in NVS is touched: not the HAL's settings, not the configuration. The
    log says how many stale records were found. `p_dev_rec_N` (host-based privacy, on in both
    builds) is not checked itself: it is 44 bytes on both. The build fails if any of these sizes
    changes in a new ESP-IDF, rather than clearing valid bonds at every start.
  - **Going back from 6.1 is safe with 2.1.1 or later** (2.1.1 as re-released with this clean-up).
    **To go back to 2.0.x or the stock firmware, install 2.1.1 first and let it start once**: it
    clears the 6.1 records, which those versions would overflow on.
  - **Not covered: a rollback to an original 2.1.0 or 2.1.1.** A device on a 2.1.0 or 2.1.1 from
    before the re-release that installs a 6.1 image, pairs a `ble_secure` accessory within the
    30 s before the update is confirmed, and then rolls back to that original image runs it with
    an 88-byte bond record and no clean-up. Install the re-released 2.1.1 before trying 6.1.
- **Testing the clean-up without a Bluetooth accessory.** Build with
  `PLATFORMIO_BUILD_FLAGS=-DEOM_BOND_PURGE_TEST` (never for a release image; the compiler warns
  "test build, not for release"). **It clears every bond on the device.** Before the clean-up, that
  build writes four records with index 99, which NimBLE never reads (it keeps 3 bonds and 8
  CCCDs): `peer_sec_99` and `our_sec_99` with the other ESP-IDF's size (stale), `cccd_sec_99` with
  this build's size and `peer_sec99` (not a NimBLE key), plus a canary in a separate namespace,
  `eom_bpt`. After it, it checks that all four are gone and the canary is still there, removes the
  canary, and shows "Bond purge test: PASS" (or FAIL) on the screen at the end of start-up. Run
  it on both builds; afterwards install the normal image again.

## Checks

- `python3 tools/radio_lock.py --built eom3k-idf61` checks the 6.1 build's radio settings against
  `tools/radio-config.lock`, as for `eom3k`.
- CI builds the env in its own job (`build-idf61` in `.github/workflows/build.yml`). The job fails
  when `hal_tag` is missing from eom-hal-dist, names another commit than `hal`, or eom-hal-dist
  cannot be reached, so the weekly run notices a tag that went away or moved.
- `PROJECT_VER` from `bin/pio/build_flags.py` goes to the firmware's own sources only
  (`build_src_flags`): ESP-IDF also defines it for `esp_app_desc.c`, and without `EOM_VERSION` the
  two values differ, which ESP-IDF 6.1 (GCC 15, `-Werror`) refuses.
