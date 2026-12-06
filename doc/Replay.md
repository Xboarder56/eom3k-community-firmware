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

## What you need

- macOS or Linux, Python 3.8 or later, and a C compiler (`cc`).
  - macOS: `xcode-select --install`
  - Debian or Ubuntu: `sudo apt install build-essential python3`
- This source tree, at the version your device runs (see
  [Which firmware it matches](#which-firmware-it-matches)). You do not need PlatformIO, the
  ESP-IDF or the device.
- A recording (`log-....csv`) and the `config.json` from the SD card's top folder, as it was when
  you recorded. See "Recording" in the [User Guide](UserGuide.md) for how to record; "Auto CSV
  Record" and "Knob Marks" make recordings that are easy to replay.

Nothing leaves your computer: the tool opens no network connection and writes only the files you
ask for. Your `config.json` holds your Wi-Fi password; the tool does not use or print it, but
mind who you give the file to.

## Try it first on a made-up recording

```
python3 tools/replay/make_fixture.py demo.csv demo-config.json
python3 tools/replay/replay.py check demo.csv demo-config.json
```

The first command writes a synthetic recording (single squeezes, two holds, a train of quick
squeezes and a series of contractions; no person's data) and its settings. The first run of
`replay.py` compiles the control code, which takes a few seconds.

## 1. Check: does the replay reproduce your recording?

```
python3 tools/replay/replay.py check log-20270101-203000.csv config.json
```

```
Recording: demo.csv
  9595 rows, 4:40.0, 34.3 rows a second
  modes: auto 0:00.0-3:40.2, manual 3:40.2-4:40.0
  recorded events: 2 denial, 2 edge, 2 mark1, 1 orgasm
Settings: demo-config.json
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

The exit code is 0 for PASS, 1 for FAIL and 2 when a file or option could not be used.

**If it fails**, do not use what-if results for that recording. The usual causes, most likely
first:

- **The settings are not the ones the recording was made with.** The tool tells you what it can
  see: a limit that differs from the recorded one, a motor faster than `motor_max_speed`, a
  cooldown the cooldown settings do not allow. Put the old value back for the replay with
  `--set name=value`, or, if you changed it during the recording, `--at SECONDS:name=value`.
- **The limit changed during the recording** (the knob, an app, or a plugin's offset). The check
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

## 2. Run: what would the device have done?

```
python3 tools/replay/replay.py run demo.csv demo-config.json --limit 350 --gate 30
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
reads). Short forms for the common ones:

| Option | Setting |
|---|---|
| `--limit N` | `sensitivity_threshold` (Arousal Limit) |
| `--gate N` | `arousal_peak_min_amplitude` |
| `--boost on` / `off` | `od_clench_arousal_boost` |
| `--od-mode auto` / `rhythmic` / `sustained` / `series` | `od_mode` |
| `--vibration-mode ramp_stop` / `depletion` / `enhancement` / `pattern` | `vibration_mode` |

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

## 3. Sweep: try a range of values

```
python3 tools/replay/replay.py sweep demo.csv demo-config.json --vary sensitivity_threshold=300:700:100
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

## A page with charts

```
python3 tools/replay/replay.py report demo.csv demo-config.json --limit 350 -o report.html
```

One HTML file with nothing loaded from the network: pressure, arousal against the limit, and the
motor over the whole recording, the replay in colour and the recording in grey, with stops, orgasm
reports and marks drawn through all three, and the table of stops. Without a what-if option it
shows the check instead. The page contains your recording; keep it as private as the recording.

## Which firmware it matches

The tool always runs the control code of the source tree it sits in. `replay.py version` names it:
the git version, and an id that changes whenever one of the compiled firmware files changes.

A recording does not say which firmware made it. The check is the test: if it passes, this
control code behaves as your device did for that recording. If it fails and your device runs
another version, check out that version's source and run the tool from there, if that version
has it. A recording from an older version often still passes, because most releases do not
change how the control code behaves with the settings you had.

Settings that a `config.json` does not have (it is from an older firmware) take this firmware's
defaults, as the device does when it loads the file, and the tool lists them. Settings and events
it does not know (a newer firmware) are listed and left out.

### Older recordings

- **2.1.0-rc.6 and later** (13 columns, ending in `events`): fully supported.
- **A first row with a time near 4294967295** (some 2.1.1 test builds, in a recording started
  over the network): read as a time just before 0.
- **Recordings without the `events` column, or with only the first six columns** (before
  2.1.0-rc.6, and upstream firmware): the file does not say when automatic mode was on. The tool
  refuses it unless you say `--assume-mode auto` or `--assume-mode manual` for the whole file, and
  then checks the columns the file has. This has been tried on made-up files only.
- A last line cut short (power removed while writing) is left out with a note. Any other damaged
  line is an error that names the line.

## What a replay cannot tell you

- **It is open loop.** The pressure is the recorded one. If the replay stops the motor where your
  device did not, your body would have answered differently from then on, and the rest of the
  replay shows what the device would have done with the old pressure, not what would have
  happened. The first stop that differs is the most meaningful one.
- **Cooldowns have a random part** (`cooldown_random_ms`) that nobody can replay for a stop the
  device did not make. The replay uses half of it and tells you when the shortest or longest
  would change the number of stops; the times of later stops can still move.
- **The motor's effect is not simulated.** The replay cannot say how a motor setting (speed, ramp,
  vibration mode) would have felt, or how fast arousal would have come back after a stop.
- **It is one recording.** One person, one day, one position and one inflation. A setting that
  looks right on one recording can be wrong on the next. Nothing this tool prints is advice on
  what the settings should be, and one person's recordings are no basis for anybody's defaults.
- **Plugins are not run.** A plugin's effect on the limit is in the recording (`--follow-limit`);
  what a plugin would have done with other settings is not known. In plugin control mode the
  motor is taken from the recording.
- **The start of a recording** that began in the middle of things is not checked (see above).
- **Events the device recorded are its own.** An `orgasm` in the `events` column is what the
  detector reported, not what happened. Your marks are the only record of that.

## Tests

```
python3 tools/replay/test_replay.py
```

runs the tool on synthetic recordings: the check on a whole session, on recordings started late,
on recordings made with other settings (other vibration modes, Limit Scaling, Early Stop and so
on), with a limit or motor setting changed during the recording, what-if runs, a sweep, the
report, older formats, and the files it must refuse.
