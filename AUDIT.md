# AUDIT.md

How to review this firmware: one change, a release, or the whole tree. [AGENTS.md](AGENTS.md) has
the rules for writing code and the commands. This file says what to look for, what was decided on
purpose and is not a finding, and how to prove and report one.

The device drives a motor, Bluetooth toys and wired accessories on a person. Safety comes before
security, and both before everything else.

## What must never happen

In order of harm:

1. A motor, toy or accessory keeps running after a stop, or a stop does not arrive.
2. Automatic mode runs without its limit, or with another limit than the one the user set and sees.
3. A motor starts by itself: after a stop, a restart, a reconnect, an update, or from a command
   that was sent before the stop.
4. The control step does not run while the motor is on, for longer than the watchdog allows.
5. A stranger in Bluetooth range controls the device without a click on the device.
6. A web page from elsewhere replaces the firmware, or changes where updates come from.
7. A plugin does what it has no permission for, reads the Wi-Fi password, or changes where updates
   come from.
8. An update leaves a device that does not start and has no way back.
9. The documentation tells a user that the device does something for their safety, and it does not.

## Who can reach what

| Who | Reaches | Held back by |
|---|---|---|
| Hands on the device | Everything: buttons, the SD card (settings, plugins, a firmware file, a replacement web page in `www/`), USB flashing | Nothing, by design. Firmware images are not signed |
| Any program on the local network | Every WebSocket command, with no password: motor, modes, settings, plugins, recordings, the controls lock, firmware updates | Limits on frame size, nesting and memory. Remote Console (reading files) is off by default and can be turned on only at the device |
| A web page from elsewhere, open in a browser on that network | The same commands: the WebSocket does not check where a page came from | Firmware updates and `remote_update_url` are taken from the device's own page only (`src/util/web_origin.c`). DNS rebinding is not kept out |
| A phone over Bluetooth (Phone Link, off by default) | Stop, live control, and the commands in `ALLOWED` (`src/util/phone_policy.c`) | A Secure Connections bond, then a click on the device: [doc/BLE.md](doc/BLE.md) 13 |
| A toy, or a device that claims to be one | Its driver plugin's handlers, and the bond store | The user picks it from a scan. The store guard keeps it from taking a phone's bond (BLE.md 13.2) |
| A plugin | Motor, limit offset, controls lock, toys, HTTP(S) to any host, the settings | Its declared permissions, the stop latch, the cap on `delay`. It cannot read `wifi_key` or set `remote_update_url` and `remote_console_enabled` ([doc/PluginHostAPI.md](doc/PluginHostAPI.md)) |
| The update address and the plugin list | Which firmware and plugins a device is offered | An image and the plugin list come over HTTPS, checked against the certificate bundle; a feed over plain HTTP is still read ([doc/IDF61.md](doc/IDF61.md)). Nothing proves who built an image. A plugin update that asks for more, or has a new warning, is left for the user |

## Decided on purpose

These are known and intended: the owner's decisions, or the original firmware's design that this
fork keeps. Do not report them as findings. If you have a new fact, ask.

- **No password, token or confirmation for the local network.** Any program there can do everything
  a user can. The Origin check for firmware updates keeps out other web pages, not programs.
- **Firmware images are not signed.** The check before an install proves the format, not the author.
- **A Wi-Fi network without a password can be joined.** The docs warn what that means.
- **STOP is the middle button of the main screen,** not of every screen. While the controls are
  locked the device ignores it, as the lock is meant to. Holding the left and right button for 5
  seconds always unlocks, and the lock does not hold back a `stop` from the page or an app.
- **The knob works while the screen is off.**
- **A lost connection does not stop a session.** Automatic mode goes on when Wi-Fi drops, the page
  closes or the phone is gone. Only a speed that a phone set over Bluetooth ends with its link
  (`doc/BLE.md` 10).
- **Enhancement mode does not stop at the limit.** It is the original firmware's mode; the docs say
  so in bold.
- **WPA3 stays on, and the radio settings are locked,** whatever they cost in memory or range. The
  Wi-Fi country stays ESP-IDF's default.
- **The USB serial port takes no commands.** The console is never started there.
- **Releases publish the ESP-IDF 4.4 bootloader.** The 6.1 one has not run on a device.
- **A plugin with a permission may use it fully.** One with `motor:write` can run the motor at full
  speed. Browse plugins shows permissions and warnings before an install.

Known and not decided: `configList` sends the Wi-Fi password in plain text to every client on the
network, in the reply and in the message after each change. `configSchema` only marks it as
secret. Plugins and the Remote Console do not get it.

## Before you start

- Review the tree that will be released, after every merge. Merges have broken what each branch had
  right (a submodule pointer that moved back).
- Check that each submodule points where it should (`git submodule status`, and the last commit
  that moved it), and that a generated `sdkconfig.eom3k-idf61` is not older than `sdkconfig.idf61`.
- Run the commands in `AGENTS.md` first, so that the review does not repeat what CI finds.

## Checklist by area

Work down the list: the first areas can hurt someone.

1. **The motor and every stop.** `src/system/motor_output.c`, `src/orgasm_control.c` (`_stop`,
   `_apply_stop`, every write of a speed), `include/util/stop_latch.h`, `include/util/input_gate.h`,
   `include/util/stop_grab.h`, `src/ui/ui.c`, `src/system/motor_watchdog.c`,
   `src/system/panic_motor_stop.c`. Is every decision about who has the motor made under the motor's
   lock, in one step with the write? Can anything that passed its check before a stop act after it:
   a command, a control step under way, a timer, a button let go, a knob turn read late? What ends
   the hold, and can a plugin or queued input do it?
2. **Automatic mode and its limit.** `src/orgasm_control.c`, `src/orgasm_detection.c`,
   `src/vibration_modes/`, `include/util/arousal_limit.h`, `src/calibration.c`. Is the limit the one
   the user set, after scaling, a plugin's offset and the floor? Does every return to automatic mode
   check it at once? `tools/replay` runs this code on a computer.
3. **Toys and wired accessories.** `src/drivers/plugin_driver.c`, `src/util/ble_tx_queue.c`,
   `src/util/ble_tx_retry.c`, `src/accessory_driver.c`, `include/util/accessory_halt.h`,
   `src/bluetooth_manager.c`. Does every stop reach every output of every toy, also when 0 was the
   last speed sent? What does a toy do when its link drops, and what do the docs say it does?
4. **Plugins.** `src/system/action_manager.c`, `src/actions/`, `lib/mt-actions`,
   `src/system/plugin_install.c`, `src/system/plugin_update.c`, `src/system/plugin_lock.c`. For each
   host function: its permission, what it leaves behind, and who clears that when the plugin is
   turned off, removed, replaced, loses its toy or keeps failing. Can a plugin end a stop's hold?
   The plugins are in their own repository; its `AGENTS.md` has a list for reviewing one.
5. **The main loop and the tasks.** `src/main.c`, `src/menus/`, `src/ui/`, `src/data_logger.c`,
   `src/system/config_saver.c`, `src/system/sd_writer.c`, `src/system/sd_display_bus.c`. What can
   make `MAIN` wait: the card, the radio, a menu, a plugin? Which lock does each task take, and in
   what order? On which core does each task run, with what priority?
6. **The network API.** `src/system/websocket_handler.c`, `src/system/http_server.c`, `src/api/`,
   `src/util/web_origin.c`, `src/util/console_policy.c`, `src/util/redact.c`. One task serves every
   client, so the longest command is the longest wait for a `stop`. Is every length, depth, count
   and path from the client bounded and checked? Does every error path free what it took?
7. **Phone Link.** `src/system/phone_link.c`, `src/util/phone_policy.c`, `src/util/phone_frame.c`,
   `src/util/phone_lease.c`. Check it against `doc/BLE.md` 13, rule by rule.
8. **Updates.** `src/update_manager.c`, `src/api/firmware.c`, `src/util/firmware_image.c`,
   `src/update_mode.c`, `src/update_session.c`, `.github/workflows/release.yml`,
   `tools/publish_release_feeds.sh`. Can an update start in a session? What is written before the
   image is known to be whole? What does a device with an old bootloader do?
9. **Settings.** `src/config.c`, `src/config_defs.c`, `src/util/config_recovery.c`, `src/menus/`,
   `web/ui/src/js/page_settings.js`. For each input: is the value used after SAVE, restored after
   BACK, and is a failed save shown?
10. **The web page.** `web/ui/src/`, `web/ui/build_page.py`. Does it show the device's state or its
    own guess? What does STOP do while the page is not connected?
11. **The build and what it publishes.** `platformio.ini`, `sdkconfig.defaults`, `sdkconfig.idf61`,
    `.github/workflows/`, `tools/radio_lock.py`, `tools/test_flags_check.sh`. What does a push, a
    tag or a manual run publish, and to which devices?
12. **The docs.** `doc/`, `README.md`, `CHANGELOG.md`. Read every sentence about a stop, a limit or
    a lock against the code. Words like "always", "never", "at once" and "cannot" are claims.

## Failure kinds found before

Each of these has shipped or nearly shipped here. Look for the kind, not only the old case.

- **A lost STOP, or a lost motor 0, in a race.** A stop that acted only on one kind of press. A stop
  undone by a command that had passed its check before it, or by a button let go after it. A motor
  0 lost when a plugin took the motor in the middle of a control step. Look for a check and an act
  that are not one locked step, and for input that is handled later than it was read.
- **A toy left on.** A toy with two motors got one of its two stops, because a queue kept one
  write. A stop was not sent again because 0 was the last speed sent. A menu began a long wait with
  a toy running. Look at queues, at "send only what changed", and at every wait on `MAIN`.
- **A value saved but not used, or shown but not saved.** An input left with BACK kept its trial
  value in the hardware. The page did not send a value that was changed back. "Saved!" came after a
  save that failed. Look at every way an input closes, and compare what is shown with `configList`.
- **Session state that outlives its plugin.** A controls lock, a raised limit, a lowered speed or
  pulses stayed after the plugin was gone. Look at every host function that sets something for a
  session, and at each way a plugin ends.
- **Work repeated for every piece, or that grows with the user's files.** A download searched the
  card for its recording again for each piece, so it got slower with every recording on the card.
  On the one server task that is time a `stop` waits. Look inside handlers that run per piece, and
  at loops over a folder.
- **A task on another core after an ESP-IDF upgrade.** A task made without a core runs where the
  scheduler puts it, and that changed between ESP-IDF 4.4 and 6.1. It can then share a core with
  the radio and the server. List every `xTaskCreate` and `xTaskCreateStatic`, and ask for a check
  on a device after each upgrade.
- **Docs that say what the code does not do.** "A stop never waits", "STOP always stops". Also the
  other way round: a limit in the code that no document mentions.
- **A check that did not run.** A local build was made from a stale generated config and was not
  what CI builds. The same kind, possible today: a host test that is not listed in `test_math.c`,
  and a test that skips without its tool and still passes.

## How to prove a finding

- Name the whole path: file and function for each step from the input to the harm, at a commit.
  Say what you read and what you assumed.
- Show it on a computer where that is possible: a host test that fails (`test/test_native`), a
  check in `tools/ui-render`, a page test against the mock device, a replay. For logic that is proof.
- For a race, name the two tasks, the order of their steps and the lock each holds, and say how
  wide the window is.
- A verdict of "harmless" needs two different methods, for example a reading and a test. Each
  method has blind spots: name them.
- On a device only when the owner asks. Then name the build (version and commit), what was done,
  and what `getState` showed: `controlGapMaxMs`, `minFreeHeap`, `stacks`, `resetReason`.

## How to report

- Order by harm, as in the list at the top, not by file.
- For each finding: what happens to the user, where (file and line), how to reach it, how sure you
  are ("shown by a test", "read only", "needs a device"), the smallest fix, and what that fix could
  break.
- Keep three lists apart: findings, decided items you would reopen (with the new fact), and what you
  could not check.
- No addresses, serial numbers, names or recordings in a report that leaves the owner's computer.
- There is no SECURITY.md yet. Ask the owner before you publish a problem that puts users at risk.

## What a review cannot tell without a device

- Time: how long a stop takes from a phone or a page, the gap between control steps under load,
  whether the watchdog fires when it should.
- Memory: free heap at its lowest, fragmentation, how much of each stack is used.
- Tasks: the core each one runs on, and what starves when the radio is busy.
- Radios: Wi-Fi with real routers, Bluetooth with real phones and toys, and what a toy does when
  its link drops.
- The SD card when it is slow, full, failing or pulled out.
- Updates: the restart, the rollback, and devices with an old bootloader.
- The motor pin in a crash and at power-on, and everything else inside the closed HAL.

Write these down as open, with what to measure. Do not write "verified" for them.
