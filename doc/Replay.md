# Replay: try settings on a recording

`tools/replay` runs the device's own control code on your computer, over a recording you made on
the SD card. It answers one question: **with this pressure, what would the device have done with
other settings?** Where it would have stopped the motor, where it would have reported an orgasm,
and how that sits next to your marks.

It is the firmware's real code (arousal, the limit, the cooldown, the orgasm detector, Limit
Scaling), compiled for your computer, not a copy of it. Before it answers a what-if, it can prove
that it reproduces what your device recorded, row by row.

Read [What a replay cannot tell you](#what-a-replay-cannot-tell-you) before you change a setting
because of it.

## Two ways to use it

| Way | For whom | Read |
|---|---|---|
| **In a browser.** Open the page, choose your recording, move a slider. Nothing to install. | Everybody | [In a browser](#in-a-browser-change-a-setting-and-watch) |
| **On the command line.** The same replay, with a check, tables over many values and a report file. Needs macOS or Linux and a C compiler. | Who wants more than the page gives | [On the command line](#on-the-command-line) |

Both run the same control code and give the same rows. What neither can tell you:
[What a replay cannot tell you](#what-a-replay-cannot-tell-you).

<a name="the-web-page"></a>

## In a browser: change a setting and watch

The same replay as a web page: open your recording, move a slider, and the
charts and the list of stops follow at once. It is the same control code, compiled for the browser
(WebAssembly) from the same files as the command line tool, and it gives the same rows: the tests
compare the two byte for byte.

The project publishes the page: [the replay page](https://xboarder56.github.io/eom3k-community-firmware/replay/)
matches the stable release, and the same address with `test/` at its end the newest test build
([On GitHub Pages](#on-github-pages)). You can also build it yourself and open it from your disk:
[Building the page yourself](#building-the-page-yourself).

**Your files stay in the browser.** The page reads the recording you choose from your disk and
never sends it anywhere: it has no server, and its first lines tell the browser to refuse every
network connection the page might try (`connect-src 'none'`). It stores nothing, so closing the
tab forgets everything. You can check this: your browser's developer tools show no request after
the page itself, and the page works with the network switched off. The file holds no recording
except a made-up example ("Load example", about nine minutes of automatic mode with six stops, one limit change and the contractions at the end; the page marks it "Example data" while it is open). The example is `tools/replay/web/example/log-example.csv`, made by `make_fixture.py --variant example` with a fixed seed; `python3 tools/replay/web/build.py --make-example` makes it again, and `test_web.py` fails if the checked-in file differs from a fresh making.

What is on the page, from top to bottom:

- **Recording:** before a file is open, the three steps (open a recording, check the replay, try
  other settings) and one picker, for the recording. You can also drop it anywhere on the page. Once
  open, the card lists its length, modes, recorded events, and the settings that changed while it ran.
  A recording made before 2.1.3 does not hold its settings: it opens with this firmware's defaults, a
  note says so, and you can set the sliders as your device was set. The check then fails unless your
  device had the defaults; `replay.py` can take the `config.json`. For a recording in an older format the page asks for
  the mode. A damaged recording is read with repairs, as `replay.py run` reads it (see
  [Damaged recordings](#damaged-recordings)): a banner says what was skipped or repaired, "Details"
  lists it, and it can be dismissed. Breaks are hatched on the charts. The check on the page reads
  a damaged file the same way; `replay.py check` refuses it.
- **The check,** as in [step 1](#1-check-does-the-replay-reproduce-your-recording): PASS, PASS
  with the recorded limit, or FAIL with the usual causes, each with a sentence on what it means.
  "What was compared" lists the same lines `replay.py check` prints. The check is always of the
  recording as it is, whatever you change further down. "Settings changed during the recording"
  (only for a recording that does not hold all its settings) takes what `--at` takes, one
  `seconds:setting=value` a line; these describe the recording, so the check uses them too.
- **Counts and chart:** above the chart, the stops and orgasm reports of the replay (in colour)
  next to the recording's (grey), marked when they differ, and how long the motor ran in automatic
  mode. The chart has the pressure (with the detector's resting baseline), arousal against the
  limit, and the motor; the replay in colour over the recording in grey. Above them a lane of
  events: stops (S), orgasm reports (O), clench starts and your marks, the replay's on the upper
  line and the recording's on the lower. "What the chart shows" is the legend. Drag across to zoom
  in, double-click for the whole recording; on a touch screen use two fingers; with the chart
  focused, the arrow keys, + and -, and 0. The line under the chart gives the values at the
  pointer. On a phone the counts and the chart stay at the top while the settings scroll under
  them.
- **Try other settings:** sliders and switches for the settings the control code reads, under
  their menu names with a line of help and the setting's name, in groups (arousal and the
  limit, Limit Scaling, the orgasm detector, motor and cooldown, motor speed). Every change
  replays the whole recording.
  - A setting is shown only while it can change the replay: Boost Amount with Clench Boost on,
    the calibration values with Limit Scaling on, the rhythm settings outside sustained mode, the
    sustained fallback in auto and sustained mode or with Clench Boost on, the series settings in series mode, Relax Gate
    Level with Relax Gate on (or in series mode), Pressure Smoothing with averaged pressure on,
    the Limit Floor while the limit is taken from the recording. A setting changed on the page
    stays shown.
  - Motor Max Speed, Min Speed and Ramp Time sit apart: with the recorded pressure, they change
    only the motor line, not when the device stops or reports an orgasm (unless Max Speed is 0:
    the motor then never runs and nothing is stopped).
  - Drift follow and Auto Re-zero have a lowest value other than 0 on the device (5 s; 30000 ms, or more with Re-zero
    before an orgasm and a long Sustained Fallback). The replay takes a lower one as typed, and the page
    says what the device would use.
  - `update_frequency_hz` (the replay steps once per recorded row) and
    `inflation_target_percent` (the inflation check on the screen) are not offered. A changed setting is marked and shows a button that puts it back;
  "Undo all changes" puts back all of them. The box above the groups lists what is changed.
  - "Take the limit from the recording" is `--follow-limit`. It is on when the recording's limit
    is not the one its settings give (a plugin's offset, or the knob before 2.1.3); turn it off to try one limit for the
    whole recording.
  - "Automatic mode for the whole recording" is `--all-auto`.
- **What the replay did:** the numbers and the table of stops that `replay.py run` prints, and a
  button to save the replayed rows as a CSV file (made in the page; it contains your recording).

The page has no `sweep`; use the command line for a table over many values. A made-up recording
of five hours was tried on a computer, where each change replays it in under a second; a
recording that long may be too much for a phone's memory. Everything under
[What a replay cannot tell you](#what-a-replay-cannot-tell-you) applies to the page as it does
to the command line: it shows what these settings do with one recording, and is not advice on
what anybody's settings should be.

A page is built for one firmware version, named at its top and bottom (the version and the control
code id, as `replay.py version` prints them). For another version, build the page from that
version's source.

### Building the page yourself

```
python3 tools/replay/web/build.py
```

writes one file, `tools/replay/build/web/index.html`. Building it needs, besides [what the command line needs](#what-you-need), LLVM's
`clang` and its linker `wasm-ld` (Debian or Ubuntu: `sudo apt install clang lld`; macOS:
`brew install llvm lld`), and no other tools or downloads. Using it needs only a browser from the
last few years.

To use it, either

- open `index.html` from your disk (double-click it), or
- serve the folder with any web server, for instance to use it from a phone on your own network:
  `python3 -m http.server --directory tools/replay/build/web 8000`, then open
  `http://<that computer>:8000/`. The folder is plain static files: copy `index.html` to any web
  space you have and it works there too. Whoever opens it there still only reads their own files
  in their own browser.

## On the command line

### What you need

- macOS or Linux, Python 3.8 or later, and a C compiler (`cc`).
  - macOS: `xcode-select --install`
  - Debian or Ubuntu: `sudo apt install build-essential python3`
- This source tree, at the version your device runs (see
  [Which firmware it matches](#which-firmware-it-matches)). You do not need PlatformIO, the
  ESP-IDF or the device.
- A recording (`log-....csv`) from the SD card's top folder. Since 2.1.3 it holds the settings it was
  made with. For an older one you also need the `config.json` from the card, as it was when you
  recorded. See "Recording" in the [User Guide](UserGuide.md) for how to record; "Auto CSV
  Record" and "Knob Marks" make recordings that are easy to replay.

Nothing leaves your computer: the tool opens no network connection and writes only the files you
ask for. A `config.json` holds your Wi-Fi password (a recording never does); the tool does not use or
print it, but mind who you give the file to.

### Try it first on a made-up recording

```
python3 tools/replay/make_fixture.py demo.csv
python3 tools/replay/replay.py check demo.csv
```

The first command writes a synthetic recording (single squeezes, two holds, a train of quick
squeezes and a series of contractions; no person's data), with its settings in it. The first run of
`replay.py` compiles the control code, which takes a few seconds.

### 1. Check: does the replay reproduce your recording?

```
python3 tools/replay/replay.py check log-20270101-203000.csv
```

```
Recording: demo.csv
  9595 rows, 4:40.0, 34.3 rows a second
  modes: auto 0:00.0-3:40.2, manual 3:40.2-4:40.0
  recorded events: 2 denial, 2 edge, 2 mark1, 1 orgasm
Settings: in the recording
Control code: this source tree (...), id ...

Check: does the replay give what the device recorded?
  ok    limit: the same in all 9595 rows
  ok    detector state: 0 of 9595 rows differ
  ok    detector baseline: largest difference 1
  ok    events: 5 recorded, 5 replayed at the same row
  ok    arousal: largest difference 1 (75 of 9595 rows differ; 1 or 2 is rounding)
  ok    motor in automatic mode: largest difference 1 (16 of 7541 rows differ)
  ok    cooldowns: 2 restart(s) taken from the recording, all within the cooldown settings

PASS: the replay reproduces this recording. What-if runs start from a replay that is known to be right.
```

**Settings.** The recording's own are used, and a setting changed while it ran changes in the replay at
the same row; the tool lists those changes. A recording made before 2.1.3 does not hold them: give its
`config.json` after it (`check log-....csv config.json`). Without one, or for the settings a cut-off
file lacks, the firmware's defaults are used, and one line says so. A `config.json` never replaces what
the recording says; if the two differ, one line names the settings.

The replay feeds every row's pressure to the control code at that row's time and compares what
comes out with the other columns of the row.

| Line | What is compared | Passes when |
|---|---|---|
| limit | `sensitivity_threshold` column | every row is the same |
| detector state | `detect_state` column | every row is the same; a change one or two rows early or late is counted and allowed |
| detector baseline | `baseline` column | within 2 |
| events | `edge`, `orgasm`, `denial`, `permit` in the `events` column | each is replayed, at the same row or at most two rows off |
| arousal | `arousal` column | within 3 |
| motor | `motor_speed` column, in automatic mode | within 1 |
| cooldowns | where the motor restarted after each stop | each cooldown is one the cooldown settings allow |

Small differences are expected: the file has whole milliseconds and whole numbers, the device
works in microseconds and fractions.

A detector state change one row late can still fail the arousal line. The detector reads the clock
again after the arousal and motor updates, so on the device its time can be a millisecond later
than the row's. When a timed rule ends exactly on a row (for example the pressure has been under
`od_sustained_threshold` for exactly `od_sustained_dropout_ms`), the device may leave SUSTAINED one
row before the replay does, and the replay adds one more Clench Arousal Boost step. Arousal then
differs by about the boost for a second or two. If every event matches and the arousal difference
starts at that one late state change, check it by moving the rule by 1 ms around that row: for a
change at 100.0 s, `--at 99.9:od_sustained_dropout_ms=1299 --at 100.1:od_sustained_dropout_ms=1300`.
The check should then pass, and what-if runs can be compared with and without these options.

The exit code is 0 for PASS, 1 for FAIL and 2 when a file or option could not be used.

**If it fails**, do not use what-if results for that recording. The usual causes, most likely
first:

- **The settings are not the ones the recording was made with** (one made before 2.1.3). The tool tells you what it can
  see: a limit that differs from the recorded one, a motor faster than `motor_max_speed`, a
  cooldown the cooldown settings do not allow. Put the old value back for the replay with
  `--set name=value`, or, if you changed it during the recording, `--at SECONDS:name=value`.
- **The limit is not the settings'** (a plugin's offset; before 2.1.3 also the knob or an app). The check
  then runs a second time with the limit taken from the recording, and passes "with the recorded
  limit" if that explains it. Use `--follow-limit` from then on.
- **The recording was made by another firmware version** whose control code behaves differently.
  See below.
- Rows are missing or the file was edited.

**"The first ... are not checked."** A recording does not begin at power-on, and what the device
did before the first row is not in the file. Two things can be out of step at the start: the
orgasm detector, until the recording first shows it at rest, and arousal left over from before
the first row, until it has decayed (30 seconds at most). The check says how long that was and
leaves those rows out. A recording that Auto CSV Record started with the session has no such
stretch.

### 2. Run: what would the device have done?

```
python3 tools/replay/replay.py run demo.csv --limit 350 --gate 30
```

```
What if: sensitivity_threshold 500 -> 350, arousal_peak_min_amplitude 0 -> 30

Stops (denials): 4 in the replay, 2 in the recording
  #  time    arousal / limit  motor  nearest mark                   nearest recorded stop          nearest recorded orgasm
  -  ------  ---------------  -----  -----------------------------  -----------------------------  ------------------------------
  1  0:44.3  356 / 350        200    131.6 s before mark1 (2:56.0)  41.9 s before denial (1:26.2)  139.1 s before orgasm (3:03.5)
  2  1:25.2  397 / 350        200    90.8 s before mark1 (2:56.0)   1.0 s before denial (1:26.2)   98.3 s before orgasm (3:03.5)
  3  2:30.4  435 / 350        200    25.6 s before mark1 (2:56.0)   30.6 s before denial (3:01.0)  33.1 s before orgasm (3:03.5)
  4  3:00.3  493 / 350        167    4.3 s after mark1 (2:56.0)     0.7 s before denial (3:01.0)   3.2 s before orgasm (3:03.5)
Orgasm reports (orgasm_start): 2 in the replay at 0:47.3 (hold), 3:03.5 (rhythm), 1 in the recording at 3:03.5
Clench starts (edge_start): 4
Motor on for 82% of the 3:40.0 in automatic mode
```

- **Times** are the recording's `millis` column, as minutes:seconds.
- **Stops** are the moments the device would have stopped the motor (`denial` events). Each is
  set against the nearest mark, the nearest stop the device really made and the nearest orgasm it
  really reported. "4.3 s after mark1" means the stop came 4.3 seconds after the mark.
- **Orgasm reports** are the detector's `orgasm_start` events, with the path that reported them:
  "rhythm" (a regular series of contractions), "hold" (pressure held up long enough) or "series"
  (`--od-mode series`, experimental; the row is marked `orgasm|series`).
- **Clench starts** are `edge_start` events.

Settings are changed with `--set name=value`, by the names in
[Configuration.md](Configuration.md) (`replay.py settings` lists the ones the control code
reads). A setting you give stays as given for the whole recording, whatever it was changed to while it
ran. Short forms for the common ones:

| Option | Setting |
|---|---|
| `--limit N` | `sensitivity_threshold` (Arousal Limit) |
| `--gate N` | `arousal_peak_min_amplitude` |
| `--boost on` / `off` | `od_clench_arousal_boost` |
| `--od-mode auto` / `rhythmic` / `sustained` / `series` | `od_mode` |
| `--vibration-mode ramp_stop` / `depletion` / `enhancement` / `pattern` / `tide` / `staircase` / `heartbeat` / `surge` | `vibration_mode` |

Other options:

- `--all-auto` replays the whole recording in automatic mode, whatever mode it was in. Use it to
  ask what automatic mode would have done with a recording made in manual mode.
- `--rows FILE` also writes every replayed row to a CSV file (the recording's columns, the control
  state, and the recorded arousal, motor and events beside them).
- `--jitter MS` gives every cooldown that random part. By default a cooldown the recording also
  has ends where the recording's motor restarted (the device does not record the random part, so
  the replay works it out), and any other cooldown gets half of `cooldown_random_ms`. When the
  shortest and the longest random part would give another number of stops, `run` says so, and
  `sweep` shows it as `3 (2-3)`.

Values are used as you give them. The device refuses or adjusts some values that are out of
range (Configuration.md says which); the replay only checks that a value fits its setting.

### 3. Sweep: try a range of values

```
python3 tools/replay/replay.py sweep demo.csv --vary sensitivity_threshold=300:700:100
```

```
In the recording: stops 2, orgasm reports 1, marks 2

sensitivity_threshold  stops  as recorded  first stop  orgasm reports  at              clench starts  motor on
---------------------  -----  -----------  ----------  --------------  --------------  -------------  --------
300                    5      0            0:42.9      2               0:47.3, 3:03.5  12             76%
400                    3      1            1:26.2      1               3:03.5          3              86%
500                    2      2            1:26.2      1               3:03.5          2              89%
600                    2      1            1:29.3      1               3:03.5          1              92%
700                    1      0            3:01.7      0               -               8              94%
```

`--vary name=first:last:step` or `--vary name=a,b,c`. Give `--vary` twice to run every
combination of two settings. "As recorded" counts the stops that fall where the device really
stopped. Below the summary, each value gets the table of its stops as in `run` (`--no-details`
leaves those out), and `--csv FILE` writes every stop and orgasm report of every run to a file.
`--set` and the short forms fix a setting for all runs.

### A page with charts

```
python3 tools/replay/replay.py report demo.csv --limit 350 -o report.html
```

One HTML file with nothing loaded from the network: pressure, arousal against the limit, and the
motor over the whole recording, the replay in colour and the recording in grey, with stops, orgasm
reports and marks drawn through all three, and the table of stops. Without a what-if option it
shows the check instead. The page contains your recording; keep it as private as the recording.

## What a replay cannot tell you

- **It is open loop.** The pressure is the recorded one. If the replay stops the motor where your
  device did not, your body would have answered differently from then on, and the rest of the
  replay shows what the device would have done with the old pressure, not what would have
  happened. The first stop that differs is the most meaningful one.
- **Cooldowns have a random part** (`cooldown_random_ms`) that nobody can replay for a stop the
  device did not make. The replay uses half of it and tells you when the shortest or longest
  would change the number of stops; the times of later stops can still move.
- **The motor's effect is not simulated.** The replay cannot say how a motor setting (speed, ramp,
  vibration mode) would have felt, or how fast arousal would have come back after a stop. Nor does
  it add the motor's own vibration to the pressure, which fast-changing modes (Heartbeat, Surge)
  would on a device. Surge's random times come from a fixed sequence of the replay's own, not
  from the device's.
- **It is one recording.** One person, one day, one position and one inflation. A setting that
  looks right on one recording can be wrong on the next. Nothing this tool prints is advice on
  what the settings should be, and one person's recordings are no basis for anybody's defaults.
- **Plugins are not run.** A plugin's effect on the limit is in the recording (`--follow-limit`);
  what a plugin would have done with other settings is not known. In plugin control mode the
  motor is taken from the recording.
- **A followed limit is taken as a changed Arousal Limit.** Since 2.1.3 a recording names a limit
  changed with the knob, the menu or an app, and needs no `--follow-limit` for it; what is left is a
  plugin's session offset (`set_arousal_threshold_offset`). Older ones cannot tell the two apart. `--follow-limit` replays every recorded limit
  as a changed Arousal Limit (with Limit Scaling on, a few counts left over by the rounding go
  into the offset; with Limit Floor at or near 100 % as well, the gates can then be a count or
  two lower than on the device). The detector's arousal gates (`od_arousal_gate_percent`) follow a changed
  limit but not an offset that raises it, so for a recording in which a plugin raised the limit
  the gates are replayed too high, and the replay can miss orgasm reports the device made. A
  plugin offset that lowered the limit replays as on the device.
- **The start of a recording** that began in the middle of things is not checked (see above).
- **Events the device recorded are its own.** An `orgasm` in the `events` column is what the
  detector reported, not what happened. Your marks are the only record of that.

## Which firmware it matches

The tool always runs the control code of the source tree it sits in: it compiles it on every
run, so it cannot drift from it. `replay.py version` names it: the git version, the firmware
version as that tree's firmware names itself, and an id that changes whenever one of the compiled
firmware files changes.

The web page is built once, so it matches one firmware: it says which in its header, "Built from
firmware <version> (<commit>)". The published pages are rebuilt with each feed (see
[On GitHub Pages](#on-github-pages)): `/replay/` matches the stable release, `/replay/test/` the
newest test build. For any other version, build the page from that version's source.

Recordings from 2.1.1 on name the firmware that made them, in their first row
(`recording_start=<version>` in the events column; it is not an event and is never replayed). A
plugin's pulses (`pulse=<beats>/<percent>`, since 2.1.3) are not replayed either: the motor column has
the speed of their time on. The settings (`settings=`, `set:`) are used as said above; the plugins
(`plugin:`) are only named.
When the version differs from the tool's or the page's own version, they say so once: "Recorded with
firmware X; this replay runs Y. Results may differ." (the page in its banner above the work
area). When they match, or for older recordings, nothing is said. Older recordings do not say
which firmware made them. Either way the check is the test: if it passes, this
control code behaves as your device did for that recording. If it fails and your device runs
another version, check out that version's source and run the tool from there, if that version
has it. A recording from an older version often still passes, because most releases do not
change how the control code behaves with the settings you had.

Settings that a recording or a `config.json` does not have (it is from an older firmware) take this
firmware's defaults, as the device does when it loads the file, and the tool lists them. Settings and events
it does not know (a newer firmware) are listed and left out.

### Older recordings

- **2.1.3 and later:** the recording holds its settings.
- **2.1.0-rc.6 and later** (13 columns, ending in `events`): fully supported, with the `config.json` of
  that day.
- **A first row with a time near 4294967295** (some 2.1.1 test builds, in a recording started
  over the network): read as a time just before 0.
- **Recordings without the `events` column, or with only the first six columns** (before
  2.1.0-rc.6, and upstream firmware): the file does not say when automatic mode was on. The tool
  refuses it unless you say `--assume-mode auto` or `--assume-mode manual` for the whole file, and
  then checks the columns the file has. This has been tried on made-up files only.
- A last line cut short (power removed while writing) is left out with a note.
- **Rows marked `sensor_fault`** (2.1.3: the pressure sensor gave no reading at that step) reach
  the control code as the sensor fault value, as on the device: the reading is left out, and
  faults lasting about 300 ms stop the motor. Their `pressure` columns (the last good reading)
  are not used.

### Damaged recordings

A card that lost power, a file copied twice into one, a device that restarted during the
recording: `run`, `sweep`, `report` and the web page read such a file **with repairs** instead of
refusing it, and say what they did ("Read with repairs": rows read, lines skipped by reason with
the first line numbers, restarts and gaps). `check` and anything with `--strict` read the file as
before and stop at the first damaged line, naming it.

| Found in the file | What is done |
|---|---|
| Empty lines; a header written again where the time carries on | skipped |
| The last line cut short | skipped |
| A row with too few or too many fields, a field that is not a whole number, a value outside what the device writes, an unknown `detect_mode_used` letter | the row is skipped |
| NUL or 0xFF bytes (a card's unwritten space) | stripped at the ends of a line; a line with them in the middle, or only them, is skipped |
| A row written twice (one row or a block) | the repeat is skipped |
| A single row whose time is far off, between rows that carry on | skipped |
| CRLF line ends, a byte order mark, commas at the end of a line, spaces around fields | repaired |
| The time going backwards (the device restarted) | a new part begins, drawn 2 s after the last one |
| The time jumping ahead by more than 5 s | a new part begins, at its real time |
| A header written again where the time starts over (another recording appended) | a new part begins |
| A header of another format mid-file | the rest of the file is skipped |
| The header's columns in another order or case, or extra columns | read by name; extra columns are ignored with a note |
| No header, rows of 6, 12 or 13 numbers | read as the device's first 6, 12 or 13 columns, with a warning |

Each part is replayed **from a fresh start**, as if it were its own file: the replay does not
carry the detector's or the motor's state across a break, so the rows after a break are less
reliable (on a real recording with a restart made by hand: arousal for 2 s, the motor's ramp for
about a minute), and so are rows next to skipped lines. The results say so. The
chart and the report draw each break as a hatched band with what it was ("device restarted",
"gap 12 s", "another recording appended"). A part that names no mode at its first row takes the
mode in force before it, with a note.

Refused, with a reason: a file larger than 32 MB (about six hours of recording); a file that is not
text; a CSV from the monitor or an app that lacks the recording's column names (the message names
the missing ones; the tool does not guess other names); a file in which fewer than two rows can be
read. A file without damage reads exactly as with `--strict`.

## For developers

### On GitHub Pages

A fork that publishes update feeds on GitHub Pages (see [Building.md](Building.md#update-channels-and-test-builds)) carries the
page on the same site, next to each feed, built from the same commit as that feed's firmware:

| Page | Matches | Published by |
|---|---|---|
| `https://<owner>.github.io/<repo>/replay/` | the stable channel: the latest final release tag | `release.yml`, after the feeds |
| `https://<owner>.github.io/<repo>/replay/test/` | the test channel: the newest test build or release candidate | `test-build.yml` after the test feed, or `release.yml` for a release candidate |

- Each is a job of its own that runs after the feed is published, so it never holds up or changes
  the feed: if it fails, the feed is published all the same. It runs the replay's tests first.
  The build and tests (with npm and Playwright, pinned to one version) run with read access only;
  a second job, the only one with write access, downloads the page they built and runs
  `tools/publish_replay_page.sh` on it and nothing else. No checkout keeps the token on disk.
- The workflow **Replay page** (`.github/workflows/replay-page.yml`) is the fallback, by hand:
  Actions, "Replay page", "Run workflow", choose the branch or tag to build from, and tick
  "publish" (it writes `/replay/`). Unticked, it builds and tests the page and keeps it as a file
  of the run that you can download.
- On that site the page has the bar of the project's website at the top, which leads to the home page, `/start/`
  ([Building.md](Building.md#the-projects-web-pages)), and has the button for light and dark; the choice is kept in
  the browser, for all pages of the site. A copy opened from a disk has no bar and follows the system.
- It cannot change the update feeds. `tools/publish_replay_page.sh` writes `replay/index.html`
  or `replay/test/index.html` of the `gh-pages` branch and nothing else; it compares every other
  file of the site before and after and publishes nothing if one differs. Feeds published later
  keep both pages, and each page keeps the other. `python3 tools/replay/test_pages.py` tests this
  against a stand-in repository.
- Every push to `main` and every pull request also runs the replay's and the page's tests
  (`build.yml`), so a firmware change that breaks them fails there.
- To take a page away, delete its `index.html` from the `gh-pages` branch.
- For visitors nothing changes about their files: they are read in the browser and go nowhere.
  As with any web page, GitHub's servers see that the page was fetched. To avoid that as well,
  save the page once (or build it) and open it from your disk.

### Tests

```
python3 tools/replay/test_replay.py
```

runs the tool on synthetic recordings: the check on a whole session, on recordings started late,
on recordings made with other settings (other vibration modes, Limit Scaling, Early Stop and so
on), with a limit or motor setting changed during the recording, on recordings that hold their settings and
ones that do not or not all, what-if runs, a sweep, the
report, older formats, the files it must refuse, and each kind of damage the reading with repairs
handles (`make_damaged.py` makes the damaged copies of a synthetic recording).

```
python3 tools/replay/test_web.py
```

tests the web page: that the control code compiled for the browser gives byte for byte the rows
of the command line tool, on every one of those recordings and with a range of settings; that the
page's own code reads files, checks and lists stops as `replay.py` does; that the built page is
one file with nothing in it that could reach the network; and, in a real browser, that it opens
files, replays on a change and asks the network for nothing. It needs Node.js and the compiler
above, and for the browser part Playwright with its Chromium; a part whose tools are missing is
skipped and says so.

The replay computes `expf`, `logf` and `powf` itself (`tools/replay/replay_math.c`) instead of
with the C library, so that every computer and every browser gives the same rows.
