# ui-render

Draws every on-device menu as images, on the host, with the firmware's own UI code. There is no
device and no ESP-IDF. Use it to see what a menu change looks like before flashing, or to review one.

`build.sh` does the following:

1. Compiles `src/ui/*.c`, every `src/menus/*.c`, `src/pages/*.c`, `src/util/*.c` and a few helpers
   against a u8g2 128x64 frame buffer and the stubs in `stubs/`.
2. Presses the buttons:
   - From the main screen it presses MENU and BACK.
   - In every menu that opens, it moves the knob one row at a time and presses OK on each row.
   - It records what happened: an input screen (left with BACK, so nothing is saved), a submenu
     (walked in turn), a page, or a message.
   - Menus that nothing reaches (any `DYNAMIC_MENU` in `src/menus/*.c`) are opened directly.
3. Repeats the walk in a few other device states (`states[]` in `render.c`: recording, Wi-Fi on,
   Wi-Fi connected, Bluetooth on, two pretend plugins). A menu is drawn again only if its rows
   differ from the default state.

There are no lists of menus or items to keep up to date. The layout is the release build (no
`EOM_BETA`).

## Running it

```sh
tools/ui-render/build.sh                 # images to build/ui-render/
tools/ui-render/build.sh --out /some/dir # images elsewhere
tools/ui-render/build.sh --check         # render everything, write nothing (about 2 s)
tools/ui-render/build.sh --tree ../other-checkout
tools/ui-render/build.sh --tree ../worktree --deps .   # worktree without submodules: take lib/, components/u8g2 from here
```

You need a C compiler (cc), python3 and sh. No Python packages are needed.

With `UIRENDER_WIFI_FRAMES=DIR` in the environment it also writes the WiFi Setup screens one by one
to DIR, as PBM files (DIR must exist): the frames of the clickable preview,
`tools/wifi-setup/preview.py`.

Build files go to `$TMPDIR/ui-render-<n>/`. u8g2 is compiled once per u8g2 version and cached there.

## What it writes

Output goes to `--out`, or to `build/ui-render/` by default:

- `sheets/<menu>.png`: every screen of one menu, two per row, about 1100 px wide.
  - Other states use a prefix, for example `wifi-on-networking.png`.
  - `main-screen.png` shows the main screen in manual mode, after turning the knob, in automatic
    mode and after STOP.
- `shots/<menu>-NN.png`: each screen at 4x, with a caption.
- `MENUS.md`, which lists:
  - the menu tree, with each row's config key, input range or choices, and the submenu or page it opens;
  - rows per menu;
  - dead rows (no handler);
  - rows inside `#if` blocks;
  - labels that scroll or are cut off. A plain row fits 19 characters; a toggle row fits 18.
  - (a problem, also with `--check`) a row that opens a submenu whose label runs into its ">"
    (`UI_MENU_MARKER_X` in `include/ui/menu.h`).
- `rows.tsv`, `roots.tsv`, `shots/index.tsv`: the raw data behind `MENUS.md`.

To compare two renders side by side (each menu's first screen):

```sh
python3 tools/ui-render/sheet.py --compare <before-out> <after-out> <file.png> \
    [--labels before after] [--pair "Title after=Title before"]...
```

It also checks the main screen's STOP button (`check_stop_button()` in `render.c`): a very short tap,
a press and a hold must each stop the motor as the button goes down, with and without a message up.
And that a button let go on another screen than the one it was pushed on does nothing
(`check_press_screen()`): BACK and OK together in a menu, or a message that comes up meanwhile.
And that two buttons caught together on a dark screen only wake it (`check_dark_grab()`).
And that the idle main screen draws what changes (`check_idle_screen()`): the pressure, the inflation
check and messages, also with arousal and motor standing still.
And that it shows no pressure during a pressure sensor fault, and says why AUTO is refused then
(`check_sensor_fault()`).
And that holding a button does what pressing it does, except where that could start the motor
(`check_hold()`).
And that STOP pressed twice quickly ends an automatic recording and no other (`check_double_stop()`).
And that messages close by themselves while the controls are locked (`check_locked_message()`).
And that the pause after a stop is shown (`check_pause()`).
And that the right button's label is what it does in plugin control (`check_right_label()`).
And that the bars stay full above full scale (`check_bars()`).
And that Networking's Wi-Fi row says and does what fits the link (`check_wifi_row()`).
And that only a click that began on "Allow this device?" allows a phone (`check_phone_question()`).
And that Paired Devices and its Forget row name the phones (`check_paired_phones()`).
And that Language offers only files the fonts can show and survives odd ones (`check_languages()`), and
that a failed settings save takes "Saved!" back (`check_save_message()`).
And that long texts are shown whole and messages say what is so (`check_texts()`).
And the two inputs that apply each turn of the knob at once, Sensor Sensitivity and LED Brightness
(`check_input_preview()`): however they close, the saved value is in use (the new one after SAVE), also if a settings change
from elsewhere wrote the hardware meanwhile.
And that Check for Updates says so when the online check failed (`check_update_messages()`).
And that Update Plugins ends no session and no recording, says why an update is not made, and how it ended
(`check_update_plugins()`).
And that Format SD Card is refused while something runs, and that no double click, no waiting and no push from before the
question erases; that it says so when the settings in use are not the card's; and that a restart that is called off gives only
the lock it holds (`check_sd_format()`).
And the rows that make the device wait, Check for Updates, Connect to ... (`check_menu_wait()`) and the
Accessory Port's Start Scan (`check_port_scan()`):
toys and wired accessories must have been sent speed 0 before the wait begins.

## Exit status

| Status | Meaning |
|---|---|
| 0 | OK |
| 1 | A screen was blank, the walk lost its way in a menu, STOP did not stop the motor, a button acted on the wrong screen, a change was not drawn, a text was wrong or cut off, or an input left without SAVE kept its trial value |
| 2 | A file under `src/ui` or `src/menus` did not compile, or the link failed |
| 3 | The render timed out (120 s) |

A file under `src/pages` or `src/util` that does not compile on the host is left out and listed.
It does not stop the render.

## When the firmware changes

**A new `#include` that the host does not have** (an ESP-IDF or NimBLE header):
1. Add a header with that name under `stubs/include/`. Use the same path, for example `stubs/include/esp_foo.h`.
2. Put in it only the types and macros the firmware's headers use.
3. Use `static inline` for small functions.

Headers already in the tree are never copied. The real ones are used.

**A new call into a subsystem** (control loop, radio, HAL, ...):
- Nothing to do. `build.sh` gives every undefined symbol a stub that returns 0, and lists them as
  "auto-stubbed".
- If 0 is wrong for a screen (it shows a value, or 0 means "failed"), add a stub to the file in
  `stubs/` for that subsystem, marked `WEAK`:
  - `hal.c`: display, buttons, knob, readings, clock
  - `freertos.c`
  - `device.c`: control loop, recording, update mode
  - `radio.c`: Wi-Fi, Bluetooth, HTTP
  - `system.c`: events, translations, updates
  - `plugins.c`: pretend plugins
- Real code in the tree always wins over a weak stub.

**A new device state worth drawing**: add a line to `states[]` in `render.c`.
- A state can set config keys (`key=value`, as in `src/config.c`) and `host:recording`,
  `host:wifi` or `host:plugins`.
- If a key is missing from the tree, that state is skipped.

## Files

| File | What it does |
|---|---|
| `build.sh` | Compiles, links and runs the render, then writes the sheets and `MENUS.md` |
| `render.c` | Drives the UI and walks the menus |
| `ui_access.c` | Compiles the tree's `ui.c` with four read-only accessors |
| `gen.py` | Writes the config defaults and key table, the `DYNAMIC_MENU` list and the fonts used, from the tree |
| `sheet.py` | Writes the PNGs (pure Python), and `--compare` |
| `mkmenus.py` | Writes `MENUS.md` |
| `stubs/` | The pretend device |
