# Building, update channels and dependencies

Back to the [README](../README.md).

## Update channels and test builds

Devices check the address in `remote_update_url` (in `config.json`) for updates:

| Channel | `remote_update_url` | What it offers |
|---|---|---|
| Stable (default) | `https://xboarder56.github.io/eom3k-community-firmware/firmware` | Final releases (`vX.Y.Z` tags) only |
| Beta | `https://xboarder56.github.io/eom3k-community-firmware/firmware/beta` | Every test build and every release, release candidates (`vX.Y.Z-rc.N`) included |

A release candidate goes to the beta channel only (and is a GitHub prerelease); a final release
goes to both. Test builds come from the `Test build` workflow: on every push to a `feature/**`
branch, or on demand from the Actions tab. Each is numbered by its workflow run and sorts after the
release it was built on (`tools/dev_version.py`):

* after `v2.1.0-rc.6`: `2.1.0-rc.6.dev.44`, newer than rc.6 and older than rc.7
* after `v2.1.0`: `2.1.1-dev.44`, newer than 2.1.0 and older than 2.1.1

A channel only moves forward: publishing a version that is not newer than the one already offered
is refused, so devices are never offered an older build (a deliberate rollback needs
`FEED_FORCE=1`). Test builds are not GitHub Releases; the latest test image is hosted next to the
test feed and replaced by the next one. A device with a test build will not be offered an older
stable release when switched back to the stable channel; it moves on at the next release (or flash
a release over USB).

These are addresses for the device, not pages to visit: what is there is a few lines of data.

**The old addresses end at 2.1.3.** Firmware up to 2.1.3-rc.4 asks `https://xboarder56.github.io/eom3k-community-firmware`
and its `/test`. Both offer 2.1.3 for good (`BRIDGE` in `tools/make_feed.py`), and 2.1.3 asks the new address from its
first start on. So **the 2.1.3 release and its image must never be deleted,** and every later version has to move
the address too. A browser that opens the old address goes on to the project's home page.

## The project's web pages

Next to the update channels, on the same GitHub Pages site (branch `gh-pages`):

| Page | What it is | Published by |
|---|---|---|
| [`/start/`](https://xboarder56.github.io/eom3k-community-firmware/start/) | The home page (`web/start/`): what the firmware is, how to install it, and the way to the other two | a final release |
| [`/phone/`](https://xboarder56.github.io/eom3k-community-firmware/phone/) | Bluetooth Remote: the control page over Bluetooth ([WebUI.md](WebUI.md#bluetooth-remote)) | a final release |
| `/phone/test/` | The same for the newest release candidate; its top line says "test version" | a release candidate |
| [`/replay/`](https://xboarder56.github.io/eom3k-community-firmware/replay/), `/replay/test/` | The replay of recordings ([Replay.md](Replay.md#on-github-pages)) | a final release; a test build or release candidate |

- **They come with a release,** so that a page always matches the firmware people have. Tagging `vX.Y.Z`
  publishes `/phone/` and then `/start/`; tagging `vX.Y.Z-rc.N` publishes `/phone/test/` only and
  leaves the other two alone (`release.yml`, job `site-pages`). Test builds do not publish a phone page. The
  phone page's start screen names its firmware version.
- **By hand,** for a wrong text on the home page or a page that failed to publish: Actions, "Phone page
  and home page", "Run workflow", choose the page, tick "publish". Build `/phone/` from the tag of the latest
  final release. Unticked, the run only builds and tests, and keeps the pages as a file to download.
- **The bar at the top** of the three pages comes from one place, `web/site/` (`sitebar.py`, which the three
  builders use). Bluetooth Remote shows it on its start screen only, never next to STOP. The device's own page has none of
  it. Its font, Instrument Sans, is inside each page (licence: `web/site/OFL.txt`).
- **The versions on the home page.** `web/start/build.py` writes them into the page, so that it is right without
  script: the stable one is the release being published or, if that is newer, the one in the site's stable feed; the
  beta comes from the beta feed (`firmware/beta/version.txt`) and is shown only while it is newer. Built by hand from
  any other commit, the feeds alone count. In the browser the page reads the two feeds again. "Not released yet" marks (`data-since="2.1.3"`
  in `web/start/index.html`) go by themselves once that version is the stable one. The pictures
  (`web/start/pictures/`) show the development mock device, never a real session.
- **They cannot change the update channels.** `tools/publish_site_page.sh` (and
  `tools/publish_replay_page.sh` for the replay) writes one `index.html` and compares every other
  file of the site before and after; if one differs it publishes nothing. It takes a test version only for
  `/phone/test/`, and a released one only for `/phone/`, and refuses a home page that would load anything from
  another host (`tools/start_page_check.py`). `python3 tools/test_site_pages.py` tests this against a
  stand-in repository.
- **The plugin list** that the web page's Browse plugins reads is not on this site: the plugin
  repository publishes it on its own ([WebUI.md](WebUI.md#browse-plugins)). Its address is built into the
  firmware (`STORE_URL` in `web/ui/src/js/plugin_store.js`, `PLUGIN_UPDATE_SITE` in
  `include/system/plugin_update.h`), so it must stay.
- To look at them on your computer: `tools/build_site_pages.sh 2.1.3 site` (the version must be a final release,
  or give a checkout of `gh-pages` as a third argument), then
  `python3 -m http.server --directory site` and `http://localhost:8000/start/`. Bluetooth works there
  too (Chrome). `node web/start/test.js` tests the pages together.

## Building

Requirements: git, Python 3.11, about 2 GB of disk for the PlatformIO ESP-IDF 6.1.1 toolchain
(about 2 GB more for the ESP-IDF 4.4.6 one if you also build `eom3k`), and **a checkout path
without spaces** (ESP-IDF 4.4 refuses to build from one, even through a symlink; ESP-IDF 6.1 has
not been tried from one).

```sh
git clone --recurse-submodules https://github.com/Xboarder56/eom3k-community-firmware.git
cd eom3k-community-firmware
python3.11 -m venv .venv
.venv/bin/pip install platformio
.venv/bin/pio run -e eom3k-idf61           # -> .pio/build/eom3k-idf61/firmware.bin (the release image, default env)
.venv/bin/pio run -e eom3k                 # the ESP-IDF 4.4 build (not released since 2.1.3)
.venv/bin/pio device monitor -b 115200     # serial console
```

To install your build, copy `firmware.bin` to the SD card and use the device's SD card update, as
for a release image. `pio run -e <env> -t upload` writes more than the app: the env's
bootloader, the partition table and an empty OTA data partition too (so the device starts the
app in the first slot). For `eom3k-idf61` that bootloader is ESP-IDF 6.1's own, which has not run
on a device yet; releases publish the ESP-IDF 4.4 one (doc/IDF61.md).

The firmware version comes from `git describe` (`bin/pio/build_flags.py`). A build checked out
exactly on its tag (detached, as a release build is) carries the plain version, e.g. `2.1.2`.
Commits after the tag add `+<sha>`, and a branch other than `main` adds its name
(`2.1.2+<sha>.feature.x`). Test builds get their version from `tools/dev_version.py`. Tag your own
releases with a SemVer suffix, e.g. `v2.1.0-rc.1.xb.1`.

Plugins go on the SD card as `/plugins/<name>/plugin.json`, by hand or over the network with
`python3 tools/plugin_install.py <device-ip> plugin.json`; see
[eom3k-community-plugins](https://github.com/Xboarder56/eom3k-community-plugins) and [mt-sdk](https://github.com/MausTec/mt-sdk),
and [doc/PluginHostAPI.md](PluginHostAPI.md) for the functions this fork adds.


## How this fork stays buildable

Upstream (`MausTec/edge-o-matic-3000`) no longer accepts contributions, and its `mt-actions`
plugin runtime submodule was deleted, which left the firmware unbuildable. This fork keeps it
buildable and self-hosted:

* `lib/mt-actions` -> [Xboarder56/mt-actions](https://github.com/Xboarder56/mt-actions): a
  verified reconstruction of the plugin runtime (v1.3.2 in 2.1.0; v1.3.3-xb.2 with thread-safety
  fixes since 2.1.1, plus an ESP-IDF 6.1 build fix since 2.1.2). See that repo for how it was
  validated.
* [eom-hal-dist](https://github.com/Xboarder56/eom-hal-dist) (precompiled HAL): the ESP-IDF 4.4
  build (`lib/eom-hal`) is Maus-Tec's HAL, mirrored and pinned at tag `eom3k-v2.1.0-rc.1`. The
  ESP-IDF 6.1 build, the release image since 2.1.3, uses this fork's HAL builds for ESP-IDF 6.1
  (branch `idf-6.1`, tags `v2.4.1+xb.N.idf61`), pinned by commit in `platformio.ini` (`[idf61]`);
  see [doc/IDF61.md](IDF61.md).
* Other Maus-Tec-hosted dependencies are mirrored, with the pinned commits protected by an
  `eom3k-v2.1.0-rc.1` tag: [ts-code](https://github.com/Xboarder56/ts-code),
  [mt-accessory-common](https://github.com/Xboarder56/mt-accessory-common).
* Third-party submodules (u8g2, semver.c) still point at their upstreams.
* CI builds every push and pull request to `main`, and weekly (to catch a vanished dependency
  early). Tags `v*` publish a GitHub Release with the app image (`eom3k-firmware-<version>.bin`
  since 2.1.0-rc.5, `firmware.bin` before), `bootloader.bin`, `partitions.bin` and
  `plugin-api.json`, and update the update channels (above). The app image is what USB flashing
  writes at `0x10000` and what the on-device updater downloads. Since 2.1.3 it is the ESP-IDF 6.1.1
  build (env `eom3k-idf61`); `bootloader.bin` is still the ESP-IDF 4.4 bootloader every release has
  shipped. The last ESP-IDF 4.4 app image is
  [2.1.2's](https://github.com/Xboarder56/eom3k-community-firmware/releases/tag/v2.1.2).

