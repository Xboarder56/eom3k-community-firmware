# Configuration: every setting

Every setting of the firmware, with its default, its range and what to know before you change it.
How to use a feature step by step is in the [user guide](UserGuide.md); this page is the reference.

**To find one setting, search this page for its name:** each has one row in a table. The name is the
one in `config.json`; the row gives the menu name where there is one. "*2.1.3*" marks what needs
firmware 2.1.3 or later.

| Looking for | Section |
|---|---|
| How to change a setting, and the rules of the file | [Changing a setting](#changing-a-setting) |
| When the motor stops and how it runs: Arousal Limit, speeds, ramp, cooldown, vibration mode | [Arousal and motor](#arousal-and-motor), [Vibration modes](#vibration-modes-vibration_mode), [Timing](#timing-what-seconds-mean) |
| A limit that fits you | [Calibrating your limit](#calibrating-your-limit), [Pressure calibration](#pressure-calibration-cal_enabled), [Inflation check](#inflation-check-inflation_target_percent) |
| A stop earlier in the squeeze | [Early Stop](#early-stop-arousal_early_stop) |
| How far a plugin may lower the limit | [Limit Floor](#limit-floor-arousal_limit_floor_percent) |
| Orgasm detection | [Orgasm detector](#orgasm-detector) |
| Recordings, their names and marks | [Recording](#recording) |
| Screen, knob light, denial count, data on the USB port | [Screen, knob light and other settings](#screen-knob-light-and-other-settings) |
| Wi-Fi, the device's name and port, HTTPS, Bluetooth, language | [Network settings](#network-settings), [Settings that need a restart](#settings-that-need-a-restart), [HTTPS](#https-use_ssl) |
| Reading the card's files over the network | [Remote Console](#remote-console) |
| A phone or computer as a remote, over Bluetooth | [Bluetooth Remote](#bluetooth-remote-experimental) |
| The update channel | [Updates](#updates) |
| Debugging, and how the card is written | [For developers](#for-developers) |

## Changing a setting

Ways to change a setting:

- the on-device settings menu (the common ones; the help text there matches this page);
- the control page's Settings ([WebUI.md](WebUI.md)), or the WebSocket `configSet` command it uses
  ([WebSocket.md](WebSocket.md)), which saves to the SD card (every setting but
  `remote_console_enabled`, see "Remote Console" below);
- editing `config.json` on the SD card and restarting.

### The file config.json

Settings live in `config.json` at the root of the SD card. [`examples/config.json`](../examples/config.json)
lists the settings at their firmware defaults, except that Wi-Fi is on, with a placeholder name and
password. You only need the keys you want to change: missing keys keep their default, and an
out-of-range value becomes the nearest one allowed, with a warning in the serial log. A value the
setting cannot hold at all is ignored instead: a text for a number, or anything outside 0-255 for
`motor_max_speed`, `motor_min_speed`, `sensor_sensitivity`, `led_brightness` and
`pressure_smoothing`. In the file the setting then has its default; over `configSet` it stays as it
was.

A card without a settings file gets one at the start (*2.1.3*), with every setting at its default. None
is written while a `config.json`, `config.json.bak` or `config.json.bad` is there, readable or not. So to
go back to the defaults, delete `config.json` and `config.json.bak`: with the second one left, it is
loaded instead.

`$version` is the config file format. Leave it as it is: the firmware upgrades older files itself.
From 1.2.0 or older (*2.1.3*), `edge_delay`, `max_additional_delay`, `minimum_on_time` and
`motor_start_speed` become `cooldown_delay_ms`, `cooldown_random_ms`, `arousal_holdoff_ms` and
`motor_min_speed`, unless the file already has those.

## How edging works

Two separate parts of the firmware read the pressure sensor:

1. **Arousal** drives the motor. Each squeeze (a pressure rise that falls back) adds its height to
   an arousal value, and arousal fades over time. In automatic mode, when arousal reaches
   `sensitivity_threshold` (the Arousal Limit), the motor stops: that is a denial. After the
   cooldown the motor starts again.
2. **The orgasm detector** (`od_*` settings) watches for an actual orgasm: a long clench or a
   regular series of contractions. It sends events (`EVT_EDGE_START`, `EVT_ORGASM_START`) to the SD
   card log, to plugins and to WebSocket clients. It does **not** stop or start the motor, unless
   `od_clench_arousal_boost` is on.

## Arousal and motor

| Setting | Default | Meaning |
|---|---|---|
| `sensitivity_threshold` | 600 | The Arousal Limit: arousal at which the motor stops. Lower stops sooner. 10-2048 from the menu and the main-screen knob; up to 65535 in the config file or over the API. |
| `motor_min_speed`, `motor_max_speed` | 10, 128 | Speed range of the automatic ramp (0-255). |
| `motor_ramp_time_s` | 30 | See the timing table. |
| `cooldown_delay_ms` | 1000 | Pause after a denial before the motor restarts. *2.1.3* It goes on by the clock in manual mode: STOP or MANUAL and then AUTO starts automatic mode in what is left of it, with the motor off. |
| `cooldown_random_ms` | 1000 | Up to this much random time added to each cooldown. 0 for none. |
| `arousal_holdoff_ms` | 1000 | After the motor starts, arousal is not checked against the limit for this long, so the motor does not stop at the limit in that time. 0-30000; *2.1.3* a higher value is lowered to 30000 (30 s, the menu's top) however it is set. |
| `vibration_mode` | 1 | How the motor runs in automatic mode, 0-8: 1 Ramp/Stop, 2 Depletion, 3 Enhancement (**it does not stop at the limit**), 4 Pattern, and *2.1.3* 5 Tide, 6 Staircase, 7 Heartbeat, 8 Surge (experimental). See "Vibration modes" below. |
| `pressure_smoothing` | 5 | Number of readings averaged, 1-255. A change over `configSet`, or from a plugin applies on the next control tick, without a restart. |
| `use_average_values` | false | Use the averaged pressure for arousal (smoother, slower). Squeezes then read smaller, more so with a higher `pressure_smoothing`: at 30 and up, normal squeezes no longer reached a limit of 300 in simulation, so the motor did not stop. |
| `sensor_sensitivity` | 128 | Sensor Sensitivity (Edging Settings > Sensor & Scaling), the gain of the pressure sensor, 0-255; the sensor has 128 steps, so neighbouring values can be the same. Higher makes the resting pressure and every squeeze read larger. Aim for a resting pressure of about 60 to 70 % of the range when inflated, so that a squeeze still has room above it. Squeezes change size with it: set the Arousal Limit again afterwards (Calibrate Limit). |
| `arousal_decay_rate`, `arousal_decay_mode` | 60, 0 | See the timing table. |
| `arousal_peak_min_amplitude` | 0 | Optional. Smallest squeeze height that adds to arousal. 0: one tenth of the Arousal Limit. Coming from 0.x or 1.0.1 and older: there a small dip in the pressure started the measurement of a squeeze again, so the same squeezes add more arousal now, and the limit needs setting again. 0-4095. |
| `arousal_early_stop` | false | Early Stop. Stop as soon as the squeeze in progress would take arousal over the limit, instead of at its peak. See "Early Stop" below. |
| `cal_enabled` | false | Limit Scaling (opt-in): Calibrate Limit measures how hard you clench today and scales the limit to match a reference clench. With false nothing changes anywhere. Edging Settings > Sensor & Scaling: "Limit Scaling". See "Pressure calibration" below. |
| `cal_ref_clench` | 0 | The reference clench size, sensor counts (0: none yet). Set by the first applied pressure calibration and by "Set Reference". 0-4095. |
| `cal_clench` | 0 | The clench size of the last applied pressure calibration, sensor counts. Kept across restarts. 0-4095. |
| `cal_rest` | 0 | Resting pressure of the last applied pressure calibration (for information). 0-4095. |
| `cal_noise` | 0 | Resting noise (peak to peak) of the last applied pressure calibration (for information). 0-4095. |
| `inflation_target_percent` | 0 | Inflation check (Edging Settings: "Inflation Target"). The resting pressure you want, as a percentage of the sensor's full scale; the main screen shows the at-rest pressure with a check (within 2 points), an arrow up (inflate a little) or down (let some out). 0 off; otherwise 50-95. Display only. See "Inflation check" below. |
| `calibrate_limit_percent` | 100 | "Calibrate Limit" (Edging Settings) suggests an Arousal Limit of this percentage of your measured squeeze. 25-300. Config file and API only, not in the menu. See "Calibrating your limit" below. |
| `arousal_limit_floor_percent` | 0 | Limit Floor (Edging Settings > Arousal Tuning). How far a plugin may lower the limit for a session: never below this percentage of the Arousal Limit. 0-100; 0 is off. See "Limit Floor" below. |
| `arousal_drift_follow_s` | 0 | Optional. The low point squeezes are measured from slowly follows the pressure upward over this many seconds, so a slow drift (a plug settling) is not counted as a squeeze. 0 off; otherwise 5 to 3600. |

### Vibration modes (`vibration_mode`)

| Value | Mode | What the motor does |
|---|---|---|
| 1 | Ramp/Stop | Ramps up and stops at the limit. The default. |
| 2 | Depletion | Ramps up too, but eases off as arousal rises. 0 (`global_sync`) is accepted but has no controller of its own: it runs as Depletion. |
| 3 | Enhancement | The motor speeds up with arousal. **It does not stop at the limit**: there it goes to `motor_max_speed` and stays, with no denial and no cooldown. |
| 4 | Pattern | A smooth wave from `motor_min_speed` to `motor_max_speed` and back, one wave every 10 s, starting at the minimum. It stops at the limit like Ramp/Stop and starts again at the minimum after the cooldown. Before 2.1.1 the motor stayed off in this mode. |
| 5 | Tide | Slow swells, a mix of an 11 s and a 29 s wave, never under 40 % of the ramp. |
| 6 | Staircase | 12 levels, a step every 8 s, four up and one back, about 2 min 15 s to the top; `motor_ramp_time_s` does not change it. |
| 7 | Heartbeat | Two 0.13 s pulses at the ramp's height and a rest at 35 % of it, a beat every 1.2 s at the start of the ramp and every 0.6 s at its top. |
| 8 | Surge | 30 % of the ramp, and every 6 to 18 s a burst to the ramp's height for 1.5 to 3 s, at random. |

Modes 5 to 8 are new in 2.1.3 and experimental: tried on a device, without a person. All four stay between
`motor_min_speed` and `motor_max_speed`, stop at the limit like Ramp/Stop and start again from the
beginning after the cooldown; with `motor_ramp_time_s` 0 Tide, Heartbeat and Surge start at full height
at once. Heartbeat and Surge change speed fast, and the motor's vibration shows in the pressure
reading, so they may stop sooner. 2.1.2 and older read 5 to 8 as 4 (Pattern).

### Timing: what "seconds" mean

The control loop is set up for `update_frequency_hz` 50 (50 steps a second), but it really runs
about 35 steps a second (one step about every 28.4 ms, measured on a device). Every profile has
been tuned on that real speed, so this firmware keeps the effect of the settings below and times
them by the clock: a profile tuned on 2.1.0 feels the same, and a busy moment (screen on, Wi-Fi,
SD logging) no longer stretches them.

| Setting | What the number means in practice |
|---|---|
| `motor_ramp_time_s` | The ramp from `motor_min_speed` to `motor_max_speed` takes about **1.4 times** this value: 60 takes about 85 s. *2.1.3* 0 is no ramp: Ramp/Stop and Depletion go to `motor_max_speed` at once, at the start and after every cooldown (up to 2.1.2 they stayed at `motor_min_speed`). |
| `arousal_decay_rate` | Percentage of arousal kept per 1.42 s, about two thirds per second at the default 60. At low arousal it fades at least about **35 points per second**, whatever the value, so high values behave much alike. 1-99; 0 works as 1 and 100 as 99. |
| `arousal_decay_mode` | `0` (default): the decay described above. `1`: plain exponential; the rate is exactly the percentage kept per second, with no minimum loss. Which is faster depends on the height: from 600, arousal is down to a tenth after 4.5 s with mode 1 and 5.2 s with mode 0; from 172, after 4.5 s and 3.4 s (simulated, rate 60). So it needs re-tuning. |
| `od_clench_arousal_boost_amount` | Points added per loop step while a clench is detected, about 35 times per second. |
| `update_frequency_hz` | How often the control step runs, reading the pressure and updating arousal (default 50; 10-100; *2.1.3* lower values are raised to 10). At 50 it really runs about 35 times a second. Decay, ramp and the detector's timing do not change with it, but the height of a squeeze is read less exactly with fewer readings: at 10 arousal is about 3 % lower than at 50, at 100 about the same (simulated). |

Settings in milliseconds (`cooldown_delay_ms`, `arousal_holdoff_ms`, all `od_*_ms`) were always real
time and are unchanged.

### Early Stop (`arousal_early_stop`)

A squeeze adds its height to arousal only when the pressure turns down again. So a squeeze that
takes arousal over the limit stops the motor at its peak, and the motor runs at full speed while
the squeeze builds. With `arousal_early_stop` on (Edging Settings > Arousal Tuning: "Early Stop"), the motor
stops as soon as arousal plus the rise so far is over the limit. Off by default.

- A single squeeze is never stopped later: the old test (arousal over the limit) still applies
  at every step, and the new test is added to it. In simulation the first stop of a session was
  never later (20 of 20 runs) and a single squeeze never stopped later (18 of 18). Over a whole
  session, stops come sooner and there can be a few more; see the last point below.

- Only the decision to stop, and to stay stopped, changes. The arousal value itself (on the
  display, in recordings and in events) and the orgasm detector are worked out as before.
- In simulation a single squeeze from rest stopped the motor 0.19 to 0.44 seconds sooner: for a
  squeeze just over the limit, 0.13 s instead of 0.33 s after it began (fast squeeze) or 0.54 s
  instead of 0.77 s (slow squeeze). It has not been tried on a person.
- It adds stops. Arousal fades while a squeeze builds, so a squeeze can pass the test on its way
  up and still end just under the limit. Expect a few more denials, for squeezes that would only
  just have been let through.
- The rise counts only from the size that would be added at the peak
  (`arousal_peak_min_amplitude`, or a tenth of the limit), so small ripples do not stop the
  motor.
- The cooldown does not run out while a squeeze in progress is still over the limit by this test.
  If the pressure reading is stuck at its maximum after a rise, the motor therefore stays off until
  the pressure comes down.
- The arousal value in a denial event (`EVT_ORGASM_DENIAL`, `orgasm_denial`) and on the denial's
  row of a recording can be **below** the limit: it is the stored arousal, without the rise in
  progress.
- In Enhancement mode the response at the limit comes sooner in the same way.
- A stop earlier in a session moves the restart and the hold-off after it
  (`arousal_holdoff_ms`, during which arousal is not checked). A later squeeze can therefore
  fall into a hold-off that it would have missed, as it can with the setting off.

### Calibrating your limit

The Arousal Limit is in sensor counts, and how many counts a squeeze makes depends on the
person, the plug, how far it is inflated and `sensor_sensitivity`. **Calibrate Limit** (Edging
Settings, below Motor Max Speed) measures that and suggests a limit. It changes nothing
unless you press APPLY at the end.

The screens one by one, what to do before you start, and how to run it from the web page:
[UserGuide.md](UserGuide.md#calibrate-limit). It needs manual mode and the motor off, and BACK leaves
on every screen and changes nothing. What each step measures:

- **Rest** (8 seconds): the resting pressure and the noise (the spread of the readings, leaving out
  the top and bottom 5 %).
- **Three squeezes.** A squeeze is a rise of at least four times the noise (and at least 15 counts)
  that comes back down. "Rise 180 (needs 24)" on the screen is the rise right now and the smallest
  one that counts. Each must come within 15 seconds. The squeeze size is the middle one of the three
  heights.
- **Motor check** (optional). RUN turns the motor on at `motor_max_speed` for 3 seconds, to measure
  the noise it adds to the sensor; SKIP goes on without it. While the motor runs, all three buttons
  read STOP: any button going down stops the motor at once, also while a message is on screen (the
  same press then dismisses the message, if it can be dismissed). It also stops if an app or plugin
  locks the controls, since a locked screen ignores the buttons. The motor is never started without
  that press of RUN.
- **Result.** A list; turn the knob to see all of it:
  - "Suggested limit" = squeeze size x `calibrate_limit_percent` / 100, kept within 10 to 2048,
    and "Limit now". With the default 100, one firm squeeze from rest reaches the limit. APPLY
    makes it the Arousal Limit, saves it, and returns to Edging Settings on the "Arousal Limit"
    row with the message "Arousal Limit set to N."; BACK keeps the current one.
  - "! Squeezes do not count" (*2.1.3*): the squeeze is smaller than `arousal_peak_min_amplitude`, so
    such squeezes add nothing to arousal and **the motor would never stop**, whatever the limit.
    Lower that setting, or put it back to 0, before you use the limit.
  - "! Sensor near its top": three squeezes on top of the resting pressure do not fit in the
    sensor's range (4095). Let some air out or lower `sensor_sensitivity`.
  - "! Noise high for limit": the noise is more than half of the smallest rise that counts at
    that limit (`arousal_peak_min_amplitude`, or a tenth of the limit), so noise could add
    arousal.
  - "! Detector not idle": after eight seconds at rest the orgasm detector should be idle. If
    it is not, its baseline is stuck (see `od_auto_rezero_ms` below).
  - Squeeze size, resting pressure, noise at rest and with the motor, and headroom (counts
    between rest and the top of the sensor range).

What to know:

- The factor is a starting point, not a finding. Nobody has yet shown how a deliberate squeeze
  compares with the squeezes near an edge, and it will differ between people. Use the knob from
  there, and lower `calibrate_limit_percent` if the motor stops too late for you.
- The motor check stops by itself after 3 seconds, and at once if the mode is changed, the motor
  is given another speed, or an update starts (from a WebSocket client or a plugin as well). It
  always ends with the motor off.
- If a WebSocket client or a plugin changes the mode or turns the motor on during the other
  steps, calibration stops and says why. It does not touch a motor speed that it did not set.
- The squeezes are real squeezes to the rest of the firmware: arousal rises, and the orgasm
  detector and plugins see them.
- The numbers are written to the log, and `getState` reports the last result as `calibration`.
- *2.1.3* The web page's Live page and other clients (`calibrate`, doc/WebSocket.md) can run it too,
  without the motor check. Any button on the device stops a run started that way.

### Pressure calibration (`cal_enabled`)

The same squeeze reads differently from day to day: how far the plug is inflated, how it sits,
how tired you are. **Limit Scaling** (Edging Settings > Sensor & Scaling, `cal_enabled`, off by default) keeps your
Arousal Limit meaning the same thing: once a session, run Calibrate Limit, and the limit is scaled
by how today's clench compares with a reference clench.

- **Off by default. With it off nothing changes:** Calibrate Limit works as described above, and
  the limit, the peak gate and the detector are exactly as before.
- With it on, **Calibrate Limit** becomes the pressure calibration: 20 s at rest (rest pressure
  and noise), then three firm clenches, one at a time (the median is "your clench"). The screen
  says "Clench now", then "Relax" until the next may start. A clench counts only if it starts at
  least 2 s after the one before and none starts within 2 s after it: quick squeezes in a row add
  up to a higher peak than one clench, so they are not counted ("Too fast") and you are asked
  again. After three separate such runs, or one that goes on until the step's 15 s are up, the
  calibration fails (`too_fast`) and the old one stays. The motor
  stays off the whole time and there is no motor check. **Any button stops it**, also under a message, and so
  does locking the controls, a plugin install, a mode change or a motor start. It needs manual
  mode, the motor off, unlocked controls and no plugin install under way.
- The result screen shows the scale ("Scale x1.12"), what your limit acts as, your clench and the
  reference. **APPLY** stores the clench (`cal_clench`, `cal_rest`, `cal_noise`) and saves; the
  first one applied also becomes the reference (`cal_ref_clench`). BACK changes nothing.
- A result is **not used** (APPLY is not offered, and the screen says why) when: a squeeze reached
  within 32 counts of the top of the sensor ("sensor top"); the median squeeze is under 50 counts
  ("too small"); the rest noise is more than a fifth of the squeeze ("too noisy"); the largest
  squeeze is more than twice the smallest ("uneven"); or the scale would be outside x0.5..x2
  ("x0.5-2 only"). The last good calibration stays in effect.
- If every calibration is refused as "x0.5-2 only" (a different plug, or a reference taken from
  a bad run), the reference no longer fits. "Set Reference" cannot help then, because it uses the
  last calibration that was applied. Set `cal_ref_clench` (Reference Clench) to 0 instead, in the
  web page's settings or the config file: the next calibration applied becomes the new reference,
  at x1. Check the Arousal Limit afterwards, since it now means that new clench.
- **The scale** s = `cal_clench` / `cal_ref_clench`, held to 0.5..2 (1 while either is 0). With
  `cal_enabled` on, the limit in force is s x Arousal Limit, and the limit in use is that plus a
  plugin's offset, held at Limit Floor (a percentage of the limit in force). The peak gate `arousal_peak_min_amplitude` is s x its value (when it is 0 the gate is a tenth
  of the scaled limit, as before). The detector's arousal gate (`od_arousal_gate_percent`) follows
  the scaled limit too (a plugin's offset can lower it, never raise it: see
  `od_arousal_gate_percent`). The detector's settings in sensor counts are scaled by s as well:
  `od_sustained_threshold`, `od_peak_min_amplitude` and `od_relax_gate_counts` (rounded, a setting
  of 0 stays 0, `od_relax_gate_counts` at most 500). The other `od_*` settings are times, a
  percentage of the limit, or arousal points, and are not scaled.
- **"Set Reference"** (Edging Settings > Sensor & Scaling) makes the last applied clench the reference: the scale
  goes back to x1 and your Arousal Limit means "today's clench" from then on. Use it after you
  change the Arousal Limit to suit a new plug or inflation.
- The values are saved, so the last scale stays in effect across restarts until the next applied
  calibration. Turning Limit Scaling off ends scaling at once (and on again brings the last scale
  back); the stored values are kept.
- **Plugins and clients:** `get_arousal_threshold` and `getState`'s `threshold` give the limit in
  force (s x Arousal Limit, without a plugin's offset), so a plugin compares arousal with the limit
  the device uses. An offset (`set_arousal_threshold_offset`) is in the same counts: it is added to
  the limit in force, not scaled. A plugin's `set_arousal_threshold` and
  `increment_arousal_threshold` take the same counts as well: the saved Arousal Limit becomes the
  value divided by s, so a plugin that writes back what `get_arousal_threshold()` gave it changes
  nothing. **The menu, the knob and `configSet` write the Arousal Limit as saved (unscaled)**: a
  client that writes `getState`'s `threshold` back with `configSet` changes the saved limit by
  the factor s; it should read and write `configList`'s `sensitivity_threshold`, which is the
  setting as saved. The device's own checks (motor stop, detector,
  readings' `threshold`, the recording's `sensitivity_threshold` column) use the scaled limit.
  With Limit Scaling off, or at x1, all of these are exactly the Arousal Limit as before.
- When a calibration is applied during a recording, the next row gets `calibration` in its
  `events` column. `getState` reports the stored values as `calScale`; a WebSocket client can run
  the calibration with `calibrate` (doc/WebSocket.md).
- The rejection limits are fixed engineering margins, not measurements of anyone's body: no
  defaults were set from a recording.

### Inflation check (`inflation_target_percent`)

Off by default (0). With a target of 50 to 95 set, the main screen shows the resting pressure as a
percentage of full scale and a mark against the target; `getState` reports it as `inflation`
(doc/WebSocket.md). It changes nothing else.

- **Percent** = resting pressure x 100 / 4095, rounded. The resting pressure is the control loop's
  averaged reading (`pressure_smoothing`), smoothed again with a 2 s time constant, taken only
  while the motor is off and has been off for 1 s: manual mode with the motor off, automatic
  mode before the motor starts, and the cooldown after a stop. Each new rest starts from the
  reading, not from the last one (the plug may have been pumped meanwhile).
- **Status**: within 2 points of the target (inclusive) ok, below low ("inflate a little"), above
  high. The 2-point margin is fixed; it is not taken from anyone's data.
- While the motor runs, and for 1 s after it stops, the main screen hides it and `getState` says
  `motor` with the last at-rest percent. Only the device's own motor counts; an accessory driven
  by a plugin is not seen.
- A squeeze at rest raises the reading like any pressure; a clench of a third of a second moves
  it by less than the margin.
- With Limit Scaling on, calibrate and APPLY again after changing the target or the inflation:
  the scale compares clenches, which depend on the inflation.

### Limit Floor (`arousal_limit_floor_percent`)

A plugin can move the limit for the length of a session without changing your setting: it gives
an offset, and the motor stops at the Arousal Limit plus that offset (the plugin function
`set_arousal_threshold_offset`). The offset is never saved and goes back to 0 on the return to
manual. Since 2.1.3 an offset that raises the limit also ends when its plugin is turned off, removed or
keeps failing. Until now the only lower end was 10, whatever your Arousal Limit.

`arousal_limit_floor_percent` (Edging Settings > Arousal Tuning: "Limit Floor", in steps of 5) sets a lower end
that follows your own setting: the limit in use never goes below that percentage of the Arousal
Limit. With an Arousal Limit of 600 and a floor of 50, a plugin can bring the limit down to 300
and no further, whatever offset it asks for. 100 means a plugin cannot lower it at all.

- **Off (0) by default.** With 0 everything is as before: same limit for every offset.
- It only holds an offset back from *lowering* the limit. An offset that raises the limit is not
  limited by it.
- It does not hold back changes to the Arousal Limit itself: the knob, the menu, the API, and a
  plugin that changes the saved limit (`set_arousal_threshold`, `increment_arousal_threshold`) work
  as before. The floor is a percentage of whatever the Arousal Limit is at the moment.
- It is a guard against a plugin that goes further than you meant, not against one written to get
  round it: a plugin with the permission to write system settings can change this setting too.
- Why have one: with a very low limit the motor stops at the first small squeeze and can stay
  stopped, because arousal no longer gets back under the limit. In the control simulation (four
  synthetic six-minute sessions replayed, not a person), a limit of 285 lowered by 250 stopped the
  motor once at the start of each session and never started it again. Held at 50 % (142), the
  motor ran for 58 % of the time with 89 stops; with no offset it ran 84 % with 61 stops.
- Set it before you enable a plugin that lowers the limit by itself. 50 is a reasonable start.

## Orgasm detector

How the detector works, what it changes (and that it does not decide denials), each menu item
with when to change it, and a tuned example: [UserGuide.md](UserGuide.md), "How orgasm detection
works". The keys:

| Setting | Default | Meaning |
|---|---|---|
| `od_detection_armed` | true | Send detector events (`edge_start`, `orgasm_start`) to recordings, plugins and apps. Off: the detector's columns are still recorded, nothing is reported. |
| `od_mode` | 0 | 0 Auto (rhythmic first, then sustained), 1 rhythmic only, 2 sustained only, 3 series (experimental, see "Series mode" below). |
| `od_arousal_gate_percent` | 70 | A clench wakes the detector only while arousal is at least this percentage of the Arousal Limit. It is checked again when an orgasm is reported: the same level for a long clench (see "The long-clench rule and the arousal gate" below), half of it for a rhythm or a series. 0-100; 0 for always. The limit is the one in use, with a plugin's offset (`set_arousal_threshold_offset`) only when it lowers the limit: an offset that raises the limit does not raise the gate, so a plugin that lets arousal go higher still gets orgasm reports. |
| `od_sustained_threshold` | 200 | Pressure above the resting baseline that counts as a clench. |
| `od_sustained_fallback_ms` | 5000 | A clench this long counts as an orgasm (sustained path), if arousal is still at `od_arousal_gate_percent` then. With the default gate a steady hold is not reported; see below. |
| `od_sustained_dropout_ms` | 500 | Pressure below the threshold this long resets to idle. See the note below before raising it. |
| `od_peak_min_amplitude` | 40 | Smallest contraction counted on the rhythmic path. |
| `od_rhythmic_min_peaks` | 4 | Contractions in a regular series before it counts (2-8; *2.1.3* 1 is raised to 2, and the menu keeps to this range). The rhythm rule needs at least 3, so 2 works as 3 there; in series mode 2 is two contractions. |
| `od_rhythmic_interval_min_ms`, `_max_ms` | 500, 1200 | Allowed time between contractions. The minimum may not be above the maximum: *2.1.3* the menu lowers the minimum to the maximum and says so; over `configSet` and in the file the maximum is raised to the minimum. |
| `od_rhythmic_interval_variance_ms` | 200 | How regular the series must be. |
| `od_rhythmic_timeout_ms` | 1500 | No contraction for this long: back to the sustained path. |
| `od_relax_gate` | false | Relaxation rule (opt-in, for testing): a contraction counts toward the rhythm only if the pressure came back below the baseline + `od_relax_gate_counts` since the contraction counted before it. Orgasm Detection > Extras: "Relax Gate". |
| `od_relax_gate_counts` | 50 | The level for `od_relax_gate`, in sensor counts above the baseline (0-500, the range the menu offers). Orgasm Detection > Extras: "Relax Gate Level". |
| `od_episode_tracking` | false | Episode tracking (opt-in, for testing): a clench also lasts while contractions keep coming, and the contraction that starts it is counted. See "Episode tracking" below. Orgasm Detection > Extras: "Episode Tracking". |
| `od_recovery_ms` | 3000 | Time back at the baseline after a detection before the detector is idle again. |
| `od_auto_rezero_ms` | 0 | Auto Re-zero: un-stick the detector, see below. 0 off; otherwise 30000 or more. Orgasm Detection > Extras: "Auto Re-zero" (Off, 1 min, 2 min, 5 min). |
| `od_auto_rezero_before_orgasm` | false | Also re-zero before an orgasm has been reported. |
| `od_clench_arousal_boost` | false | While a clench is detected, add to arousal (so a clench brings the stop sooner). This is the only way the detector affects the motor. *2.1.3* It ends once the clench has lasted `od_sustained_fallback_ms`, in every `od_mode`, until the next clench. Edging Settings > Arousal Tuning: "Clench Boost". |
| `od_clench_arousal_boost_amount` | 5 | 0-50. See the timing table. |
| `od_series_min_rise` | 0 | Series mode only: the smallest rise that counts as one contraction, in sensor counts above the lowest reading of the last 2.5 s (0-4095). 0 uses `od_peak_min_amplitude`. Scaled by Limit Scaling. Orgasm Detection > Series (exp.): "Series Min Rise". |
| `od_series_max_width_ms` | 1000 | Series mode only: the widest a contraction may be at half its height (200-2000 ms). Orgasm Detection > Series (exp.): "Series Max Width". |
| `od_series_context_gate` | false | Series mode only: report only while automatic mode or a plugin has had the motor on within the last 15 s (manual mode does not count). Orgasm Detection > Series (exp.): "Series Gate". |

### The long-clench rule and the arousal gate

The long-clench rule needs two things: the clench has lasted `od_sustained_fallback_ms`, and arousal
is at `od_arousal_gate_percent` of the limit at that moment, not only when the clench began. A
squeeze adds to arousal when it lets go, so while you only hold, arousal fades: over 5 seconds at
the default decay to a sixth or less. **At the default settings (gate 70 %) a clench that is simply held
is therefore not reported**, however long it lasts. It is reported if arousal reaches the gate again
while the clench is still held, for example through squeezes on top of it.

In simulation (three squeezes, then a hold of 10 seconds, in Auto and in sustained only) a gate of
70 or 50 was never reported, 20 was at limits of 172 and 300, and 10 also at a limit of 600. To have
held clenches reported, lower `od_arousal_gate_percent` (which also lets the detector start at low
arousal) or turn on `od_clench_arousal_boost`, which keeps arousal up during the clench (and stops
the motor sooner). Stock 2.0.4 behaves the same.

### Raising `od_sustained_dropout_ms`

A long clench counts as an orgasm once the pressure has been above `od_sustained_threshold` for
`od_sustained_fallback_ms` (5 seconds) and arousal is at the gate (see above). `od_sustained_dropout_ms` is how long the pressure may dip
below the threshold in that time without the count starting again.

Above about 1000, the gaps between separate squeezes are bridged as well: steady, deliberate
squeezing (one squeeze a second or so, each taller than the threshold) then counts as one long
clench, the squeezes keep arousal up, and after 5 seconds the detector reports an orgasm
(`EVT_ORGASM_START`) although there was none. In simulation, six squeezes of 300 counts, one a second, were reported as an orgasm in 8 of
8 runs with 1300 and in none with 500. Keep that in mind if a plugin acts on orgasm events. The
event itself does not change the motor; `od_clench_arousal_boost`, if on, adds arousal during the
clench as it does for any long clench.

### Episode tracking (`od_episode_tracking`)

Off by default. With it off, nothing in the detector changes.

The problem it addresses: in IDLE the baseline follows the pressure, so a slow rise of the resting
pressure in the seconds before an edge lifts the baseline. Contractions that follow are then
measured from a baseline that is too high: in one recorded session they rose 156 to 361 counts
above their own low points but only 118 to 281 above the baseline, mostly under
`od_sustained_threshold` (200). Each clench ended after `od_sustained_dropout_ms`, and the count
started again before `od_rhythmic_min_peaks` was reached. Also, the contraction whose rise starts
a clench is never counted, because the low point is taken at the moment the clench starts, part
way up that rise.

With it on:

- **A clench also lasts while contractions keep coming.** A contraction is a rise of at least
  `od_peak_min_amplitude` above the low point since the last peak, measured from that low point,
  not from the baseline. The clench ends when neither the threshold rule nor a contraction has
  been seen for `od_sustained_dropout_ms`. Each contraction is noticed twice: once when its rise
  reaches `od_peak_min_amplitude`, and again at its peak, so contractions a little further apart
  than `od_sustained_dropout_ms` peak to peak still keep it going.
- **The contraction that starts a clench is counted.** In IDLE the detector keeps the lowest
  reading of about the last `od_rhythmic_interval_max_ms`; when a clench starts, its first peak
  is measured from that low point.
- **The long-clench rule is unchanged in what it needs.** `od_sustained_fallback_ms` counts only
  time in which the clench would also have lasted with the setting off; time kept going by
  contractions alone starts that count again. After the rhythm is lost (`od_rhythmic_timeout_ms`)
  the count starts again too.

Costs, in simulation of a few real recordings (not tested on a device):

- Not every orgasm is reported: one whose first contraction never reaches the threshold above the
  baseline (for example right after a clench has ended) is missed.
- A long deliberate hold can be reported as an orgasm (its wobbles counted as a rhythm once the
  first one counted). `od_relax_gate` on as well prevents that; `od_rhythmic_min_peaks` 3 reports
  more orgasms but also more holds and single clenches.
- Deliberate trains of squeezes about a second apart are reported, as they are with it off.
- A report can come about a second later than with it off, or not at all with `od_relax_gate`
  also on.
- Denials did not change in these recordings. `od_clench_arousal_boost`, if on, can apply for longer,
  as the clench lasts longer.

### Series mode (`od_mode` 3, experimental)

Off unless selected (Orgasm Detection > Detection Mode > "Series (exp.)"). With any other mode the
settings below are not read and the detector behaves exactly as before.

A second detector that looks only for a **series of short contractions with relaxation in
between**, the pattern published for orgasm (Bohlen 1980: contractions starting about 0.6 s apart,
the intervals lengthening, complete relaxation between them). It needs no resting baseline, so a
resting pressure that a slow rise or a held clench has moved does not hide the contractions. Per
control step:

- **Contraction:** a rise of at least `od_series_min_rise` (or `od_peak_min_amplitude`) above the
  lowest reading of the last 2.5 s, which falls back to half its height while it is at most
  `od_series_max_width_ms` wide at half height. Wider is a squeeze or a single firm clench and does
  not count. A rise that stays up more than twice that long is a hold: its level becomes the new
  low point, so contractions made on top of a held clench still count.
- **Relaxed:** the low point before a contraction is at most `od_relax_gate_counts` above the low
  point before the previous one.
- **Series:** `od_rhythmic_min_peaks` relaxed contractions in a row, each
  `od_rhythmic_interval_min_ms` to `od_rhythmic_interval_max_ms` after the one before. One report
  (`orgasm_start`) per series; nothing more until the detector is back at rest for `od_recovery_ms`.
- **Gates:** half of `od_arousal_gate_percent`, as for a report by rhythm; with
  `od_series_context_gate`, also the motor on in the last 15 s, in automatic mode or under a
  plugin's control (not in manual mode).
- Times are measured on the readings' own clock: a gap in the readings (a busy main loop) inside a
  rise makes it at least as wide as the gap, so a gap longer than `od_series_max_width_ms` cannot
  turn a hold into a contraction.

A series report keeps `R` in the recording's `detect_mode_used` column and in the WebSocket
`readings` `detectMode`, as a report by rhythm, so tools that read R or S are unaffected. It is
told apart where that adds nothing old tools read: the recording's `events` column says
`orgasm|series`, the WebSocket `orgasm_start` event has `"source": "series"` (`"rhythm"` or
`"sustained"` for the other reports), and `getState` `detection` has `"mode": "series"` and, after a
series detection, `"source": "series"`.

In series mode the rest of the detector still runs: its states (clench, rhythm) are shown and
recorded as before, `edge_start` is sent when a clench starts, and Clench Boost (`od_clench_arousal_boost`) adds
arousal while the state is clench or rhythm. Its own two orgasm reports, the long-clench fallback
and the rhythm confirmation, are left out: only a series is reported. So a clench or rhythm can
last longer than in Auto, which those reports would have ended, or end sooner, at a series report
(see below).

**What it changes.** Only the reports: the recording's events, the WebSocket `orgasm_start`
event and plugins. It never stops or starts the motor itself; denials are arousal against the
limit as in every mode. With Clench Boost off (the default) it does not affect the motor
at all: the motor and every stop are the same as in Auto. With the boost on, arousal rises while
the detector's state is "clench" or "rhythm", but for `od_sustained_fallback_ms` from the start of
the clench at most. Series mode changes how long that state lasts: longer, because the long-clench
fallback and the rhythm confirmation that end it in Auto are left out, and shorter, because a
series report ends it. Arousal, and so when the motor stops, can then differ from Auto.

*2.1.3* The time limit on the boost is new in series and rhythmic-only mode. Before, a resting
pressure that rose and stayed up (air added) kept the boost on, arousal over the limit and the motor
off for good. After such a rise the boost stays off until the pressure has been back near the old
rest or Auto Re-zero has taken the new one (with `od_auto_rezero_before_orgasm`, if nothing was
reported).

**Its values are not fitted to anyone's recordings.** The interval bounds, the count and the
relaxation level are the existing rhythm settings; the width limit is from published measurements
(Shafik 1998: a contraction of about 0.8 s); the rise defaults to `od_peak_min_amplitude`. A
person whose contractions come more than `od_rhythmic_interval_max_ms` apart (default 1200 ms)
needs a higher value there; small movements counting as contractions need a higher
`od_series_min_rise`. Set them from your own recordings (`tools/replay`, `--od-mode series`).

**Known limits:**

- **A deliberate run of quick squeezes about 1 s apart is reported**, as it is by every other
  mode. `od_series_context_gate` stops that for squeezes made at rest or in manual mode, but also
  stops a report of a real orgasm in manual mode. While a plugin runs the motor the gate is open,
  as in automatic mode, so such squeezes are reported then. A plugin acting on `orgasm_start` must expect
  such reports.
- Contractions made as one held clench without relaxation between them are not found; such
  patterns are published (Carmichael 1994: orgasms with and without a quiet period between the
  contractions).
- With the default rise (`od_peak_min_amplitude`, 40) it reports more often than at a rise fitted
  to a person; tested on one person's recordings only.
- `od_series_max_width_ms` is measured on the last 96 readings (2.7 s at the default rate). At a
  high `update_frequency_hz` a rise wider than that window never counts.
- Firmware before 2.1.1 does not know mode 3: its config check turns it into 2 (sustained
  only).

### A stuck detector and `od_auto_rezero_ms`

The detector measures clenches against your **resting pressure** (its zero point). While nothing is
happening, that zero point slowly follows the pressure up and down. Once the detector thinks a
clench has started, it holds the zero point (it may only move down), so that a long clench is not
mistaken for the new resting level.

If the resting pressure itself rises at that moment and stays up (the plug re-inflated, a change of
position, the plug settling), every later reading looks like a clench. The detector reports an
orgasm and then waits for the pressure to return to the old zero point, which never happens: it
stays in its detected state for the rest of the session and reports nothing more. Like a kitchen
scale zeroed with a light bowl that then gets a heavier one: it shows "weight added" forever.

This does not affect arousal, the motor or edging, unless `od_clench_arousal_boost` is on. It
silences the detector's events and its columns in recordings.

With `od_auto_rezero_ms` set (120000, two minutes, is a good value), once the pressure has stayed
off the old zero point that long **and** has been steady for 10 seconds (or `od_recovery_ms` plus
1 second, if longer), the detector re-zeroes on the current pressure and starts watching again. A
real orgasm does not stay steady for 10 seconds; a new resting level does.

Side effect when on: if a single orgasm lasts longer than that time, and its contractions pause
for about 10 seconds and then resume, the detector reports them as a new event (extra
`EVT_EDGE_START`, possibly a second `EVT_ORGASM_START`). A longer value makes that less likely.
Leave it off if a plugin counts orgasm events.

On the device it is **Auto Re-zero** in Orgasm Detection > Extras, after "Recovery Time": Off, 1 min,
2 min or 5 min. Any other time set in the config file or over the API (90000, say) stays as it
is: the input then opens on an extra row, "Keep 90 s", and the value only changes if you pick one
of the other rows. `od_auto_rezero_before_orgasm` is not in the menu.

## Recording

| Setting | Default | Meaning |
|---|---|---|
| `record_auto_sessions` | false | Start an SD-card recording (CSV, `log-<date>-<time>.csv` at the SD root) each time automatic mode starts from manual, and end it three minutes after the return to manual (see "Automatic recordings" below). A recording started or stopped by hand from the Edging menu is left alone. |
| `record_knob_marks` | false | While a recording is running, a click of the knob on the main screen writes a mark into it (see below) instead of opening the main menu. Holding the knob for half a second opens the main menu. Without a recording, a click opens the menu as usual. |
| `time_zone` | `UTC0` | The time zone of recording names, as a POSIX TZ string (see "Recording names" below). Not in the menu: the web page (Device > Clock), `config.json`, `configSet` or the WebSocket `setTime`. |

A recording holds up to 15 seconds of readings in memory between writes to the card.

### Recording names

A recording is named by the local time it starts: `log-YYYYMMDD-HHMMSS.csv`. The device's clock
is set from the internet (SNTP) once Wi-Fi is connected (*2.1.3* within about 5 seconds of that; before,
half a minute after the start or later), or by an app with the WebSocket `setTime`
command if the network has no internet. Until then the clock reads 1970, and a recording is named
`log-boot<N>-<SSSSSS>.csv` instead: `N` counts the device's starts, `SSSSSS` is the seconds since
this start (`log-boot12-000345.csv`). If a name is already on the card, `-1` to `-9` is added
(`log-20261204-184909-1.csv`), so a recording never replaces another.

The web page sets `time_zone` from your browser (since 2.1.3): Device > Clock > **Use my time zone**, or **Set
from this browser** while the clock is not set. By hand it is a POSIX TZ string: the standard zone's name and its offset **west** of UTC, then
optionally the summer-time name and the rules for when it starts and ends. Examples:

| Where | `time_zone` |
|---|---|
| UTC (the default) | `UTC0` |
| US Pacific | `PST8PDT,M3.2.0,M11.1.0` |
| US Eastern | `EST5EDT,M3.2.0,M11.1.0` |
| UK | `GMT0BST,M3.5.0/1,M10.5.0` |
| Central Europe | `CET-1CEST,M3.5.0,M10.5.0/3` |
| India | `IST-5:30` |
| Sydney | `AEST-10AEDT,M10.1.0,M4.1.0/3` |

Names are 3 to 10 letters, or 3 to 10 letters, digits, `+` and `-` in `<...>` (`<+0530>-5:30`).
Offsets are `[+-]hh[:mm[:ss]]`, hours up to 24; a rule's time after `/` has no sign, hours up
to 167. At most 63 characters. A `configSet` or `setTime` with anything else is refused; in
`config.json` it is replaced by `UTC0`, with a warning in the serial log.

### Automatic recordings

With `record_auto_sessions` on:

- A recording starts when you switch from manual to automatic, if none is running. A switch to
  plugin control in between keeps it running; plugin control alone never starts one.
- When you return to manual it **keeps running for three minutes** and then ends by itself, so
  that what follows the stop is in the file too (an orgasm can last about two minutes). If you
  switch back to automatic within those three minutes, the same recording continues, and the
  next return to manual gets three minutes again. Plugin control during the three minutes
  neither ends nor extends it.
- "Stop Recording" in the Edging menu ends it at once, at any time. So does the device's STOP button pressed
  twice within a second (since 2.1.3), unless an app has taken the recording over with `recordingStart`.
- Otherwise it starts and ends without a message; the record icon in the status bar shows it. A message
  appears only if something fails (no card, write error).
- Before switching the device off, wait for the record icon to go out or use "Stop Recording":
  up to 15 seconds of readings are still in memory.

A recording has one row per control step (about 35 a second). Its last column, `events`, names
what happened in that step, joined with `|`: `edge`, `orgasm`, `denial`, `permit`, `mode_manual`,
`mode_auto`, `mode_plugin`, the marks `mark1` to `mark9`, `calibration` (a pressure
calibration was applied; see "Pressure calibration"), `series` (with `orgasm`: reported by
Series mode), `user_stop` (the device's STOP button or a client stopped a
running session; WebSocket event `user_stop`) and `sensor_fault` (since 2.1.3: the pressure
sensor gave no reading at that step; `pressure` and `avg_pressure` repeat the last good reading,
which the control step did not use).

While a plugin pulses the motor output (`set_motor_pulse`, since 2.1.3), `motor_speed` is the speed of
the time on, and `events` names the rhythm: `pulse=100/50` is 100 beats a minute with the output on
for 50 % of each. It is written when the pulses begin or change, at most once a second, and
`pulse=0` when they end.

The first row of a recording also names the firmware that wrote it:
`recording_start=<version>`, for instance `mode_auto|recording_start=2.1.2`, after the
other names of that row. Only it and `pulse` have a value (after `=`); the version keeps letters,
digits and `. + - _`, any other character is written as `_`. Recordings from firmware before
2.1.1 do not have it. A tool that reads the column should skip names it does not know, and
can compare the version with its own to warn about a recording from another firmware.

Since 2.1.3 a recording also holds the settings it was made with, in the same column, so that a
[replay](Replay.md) needs no `config.json`:

- `settings=<n>` on the first row: how many settings the list has.
- `set:<key>=<value>`, n of them, several a row, on that row and the next ones (eight or nine rows in all):
  the values at the start, as whole numbers, 1 and 0 for on and off. A reader that finds fewer has a
  very short recording, or a damaged one.
- Any later `set:<key>=<value>` is a change: it counts from the control step of its row. One made in
  the first quarter of a second, while the list is written, stands behind the list. If settings
  change faster than the card takes them, some values in between are left out, never the last (unless the recording ends at that moment).
- `plugin:<name>=<version>` for each plugin that is loaded, after the list. Characters other than
  letters, digits and `. + - _` are written as `_`.

These are the settings that decide what the device does in a session, and those needed to read the
rows: the limit, arousal, the motor and the pauses, the vibration mode, the detector, Sensor
Sensitivity and the calibration. Only numbers and on/off settings can be in the list: no network
name, password, address or other text.

### Marks

A mark is a note in the recording that says "this moment matters". There are two ways to set one:

- **The knob**, with `record_knob_marks` on (Edging menu: "Knob Marks"): each click writes
  `mark1`. The mark lands when the knob is released, in the next control step. The knob LED goes
  white for a moment (not in plugin control). Clicks are not counted on the device: if you use two
  or three clicks to mean different things, count them afterwards from the rows. A message on
  screen takes the click first, as it does for every button, and no mark is written; so does the
  control lock.
- **The WebSocket `mark` command** ([WebSocket.md](WebSocket.md)), with a number from 1 to 9.

A recording that `record_auto_sessions` starts shows no "Recording started" message, so the first
click of a session is a mark and not the dismissal of that message.

## Screen, knob light and other settings

| Setting | Default | Meaning |
|---|---|---|
| `screen_dim_seconds` | 0 | Screen Dim Delay (UI Settings): dim the screen after this many seconds without a button press or knob turn. 0 off. |
| `screen_timeout_seconds` | 0 | Screen Timeout: turn the screen off after this many seconds. 0 off. |
| `enable_screensaver` | false | Screensaver: show one at the dim level when Screen Timeout runs out, instead of turning the screen off. |
| `led_brightness` | 128 | LED Brightness, the knob's light: 0-255. |
| `denial_count_mode` | 0 | Denial Display, how the main screen writes the denial count: 0 decimal, 1 "8-Bit" (000 to 255, then 000 again), 2 hex (00 to FF, then 00 again). |
| `reverse_menu_scroll` | false | Reverse Scroll: turn the knob the other way in menus. |
| `force_bt_coex` | true (*2.1.3*; false before, and a saved false stays) | Let Bluetooth and Wi-Fi be on at the same time. Without it, Bluetooth is turned off while Wi-Fi is on. There may be too little memory for both: at the start Bluetooth is skipped ("Bluetooth off: low memory") unless 66 KB are free, which leaves room for the network that is joined after it (*2.1.3*; 50 KB with Wi-Fi off, and before 2.1.3 with the network already joined). The Networking menu asks the same when it turns Bluetooth on, and 28 KB before it turns Wi-Fi on beside Bluetooth. No menu item. |
| `classic_serial` | false | Send a line of data over the USB serial port at every control step, for other software: the average pressure, arousal, motor speed, limit in use, then the detector's state, mode, baseline, sustained time, contraction count and last interval. The raw pressure, the first column in 0.x, is not sent. No menu item. |

## Network settings

| Setting | Default | Meaning |
|---|---|---|
| `wifi_on` | false | Wi-Fi, the control page and the WebSocket. Turned off from the page, only the device's Networking menu or the file turns it on again. |
| `wifi_ssid`, `wifi_key` | empty | Name and password of your Wi-Fi network. |
| `hostname` | `eom3k` | The device's name on the network. |
| `mdns_enabled` | true | Announce the device on the local network, so that `<hostname>.local` opens it. |
| `websocket_port` | 80 | Port of the page and the WebSocket, 0-65535. With `use_ssl`, 80 means 443 (*2.1.3*; before, HTTPS was always on 443). |
| `use_ssl` | false | HTTPS. Needs a certificate and its key on the SD card; without them no web server starts, and the screen says so. See "HTTPS" below. |
| `ssl_cacert_path`, `ssl_prvtkey_path` | not set | The certificate and the key on the SD card. Not set: `cert.pem` and `key.pem`. |
| `bt_on`, `bt_display_name` | false, `Edge-o-Matic 3000` | Bluetooth, and the device's Bluetooth name. |
| `language_file_name` | empty | Language file on the SD card for the device's screen (UI Settings). Empty is English. |

## Settings that need a restart

Every setting above applies at once. The settings below are read only when the device starts (the
network ones also when Wi-Fi connects). A change from `configSet` or a plugin is
stored and saved, but does nothing until the device restarts. `configSchema` marks them
`"restart": true`, `configSet` replies with `restartNeeded` and `restartKeys`, and a plugin's
`set_system_config` returns 1.

| Setting | Needs restart | Also applied by |
|---|---|---|
| `wifi_on` | yes | the Networking menu's Wi-Fi switch |
| `wifi_ssid`, `wifi_key`, `hostname`, `mdns_enabled`, `websocket_port`, `use_ssl`, `ssl_cacert_path`, `ssl_prvtkey_path` | yes | a Wi-Fi reconnect from the Networking menu |
| `bt_on` | yes | the Networking menu's Bluetooth switch |
| `bt_display_name` | yes | (the mDNS instance name also on a Wi-Fi reconnect) |
| `language_file_name` | yes | the language menu. Clearing it back to English applies at once |

`bt_on` turned on while Wi-Fi is on is put back to off unless `force_bt_coex` is set; that is no
change, so no restart is asked for. `store_command_history` and `console_basic_mode` are read when
the serial console starts, which this firmware does not do, so they have no effect either way.
They are left out of `configSchema` (and so of the web settings page); they still
load from and save to config.json, `configList` lists them and `configSet` accepts them.

### HTTPS (`use_ssl`)

`use_ssl` makes the device's web page and WebSocket use HTTPS (`https://`, `wss://`). It needs a certificate
and its private key on the SD card, as PEM files: `cert.pem` and `key.pem` in the card's root, or the
names in `ssl_cacert_path` and `ssl_prvtkey_path` (the key without a password). Browsers warn about a certificate you made
yourself. HTTPS takes a lot of the device's memory.

- **Port** (since 2.1.3): `websocket_port`, except that 80, its default, means 443. Before, it was always 443.
- **Turning it on needs the files** (since 2.1.3): `configSet` (the web page's Settings too) leaves
  `use_ssl` out, and names it in `ignored`, if the certificate or the key is missing from the card or is not a
  PEM file. File names sent in the same message count. While HTTPS is on, new file names are left out
  the same way if those files cannot be used. Copy the files to the card first. A `config.json` edited by hand is
  checked only at the start.
- **HTTPS or nothing:** if `use_ssl` is on and HTTPS cannot start (a file is gone, too little memory),
  the device starts **no web server** and says so on its screen; the log has the reason. It never uses plain HTTP
  instead: what goes over the connection includes the Wi-Fi password. It tries again at the next
  Wi-Fi connect. The device's own STOP button, its menus and Bluetooth toys work without the web page.

**Turning HTTPS off without the web page**, if it does not start, or the browser cannot use the
certificate (expired, or not the key's; the device does not notice that):

1. Turn the device off, take the SD card out and put it in a computer.
2. Open `config.json` in the card's top folder with a text editor, change `"use_ssl": true` to
   `"use_ssl": false` (keep the comma) and save it as plain text.
3. Put the card back and turn the device on. The page is at `http://<name>/` again.

HTTPS encrypts the connection. It adds no password: anyone who can reach the device can still use the page.
Without it everything is readable to others on the same network, the Wi-Fi password in
`configList` and `configSet` included.

## Remote Console

| Setting | Default | Meaning |
|---|---|---|
| `remote_console_enabled` | false | Lets a program on your network run a few read-only console commands over the WebSocket (`serialCmd`): list the SD card, read text files on it, show the settings, tasks and memory. Networking menu: "Remote Console". |

It is off unless you turn it on, and it can only be changed **at the device**:

- in the menu: Networking > Remote Console; or
- in `config.json` on the SD card, read when the device starts:

```json
{
    "remote_console_enabled": true
}
```

  Add the line to the file you have (the other keys stay; mind the comma between entries). A
  file without the key means off. Set it to `false`, or remove the line, to turn it off again.

It cannot be changed over the WebSocket (`configSet` refuses it) or by a plugin: otherwise
anyone on your network could turn it on and the switch would protect nothing. Without an SD
card the menu changes it until the device is switched off.

What it allows, and what it does not:

- Only reading. No command that is reachable changes a setting, a file or the device; the
  commands that do, and the I2C commands, are refused. The full list is in
  [WebSocket.md](WebSocket.md), `serialCmd`.
- The WebSocket has no password, so while it is on, **anyone on your network can read the text
  files on the SD card** (32 KB or smaller): plugin files, notes, old copies of `config.json`.
- The Wi-Fi password is never sent: it shows as `********`, also inside a file. A file with a
  private key in it (the HTTPS server's key) and files that are not text are not sent at all.
- Recordings are too large for it; download those with `tools/recording_download.py`.

Leave it off when you do not need it.

## Bluetooth Remote (experimental)

| Setting | Default | Meaning |
|---|---|---|
| `phone_link_on` | false | Control from a phone or computer over Bluetooth LE: the device advertises and a paired one can connect. Applies at once while Bluetooth runs (no restart): off ends a phone's link and stops advertising. Networking > Bluetooth Remote > Enable Remote. |
| `phone_link_lease_ms` | 3000 | While the phone drives the motor (it set the motor in manual mode), the device stops the motor if the phone sends nothing for this long, or at once if its link is lost. 2000 to 10000; a value outside is held to the nearest end. Applies at once. There is no menu item for it. |

Since 2.1.3; tried with Chrome on a Mac, not yet with an Android phone or on Windows. An automatic session the phone started keeps running when
the phone goes quiet or leaves, and so does a motor left running by switching from Automatic to Manual on
the phone ([UserGuide.md](UserGuide.md#bluetooth-remote-experimental)). While
Bluetooth Remote is on, one of the device's three Bluetooth links is kept for the phone, so at most two
toys connect. The protocol, pairing and limits are in [BLE.md](BLE.md).

## Updates

| Setting | Default | Meaning |
|---|---|---|
| `remote_update_url` | stable channel | Where "Check for Updates" looks. **Beta Updates** (Update menu, or Device > Firmware on the page) switches it between the stable and the beta channel. A web page that is not the device's own and plugins cannot change it. Test builds: add `/test` (see [Building.md](Building.md#update-channels-and-test-builds)). The address before 2.1.1 (`https://xboarder56.github.io/edge-o-matic-3000`, or with `/test`) is changed to the new one on the first start (config file version 6). |

## For developers

One setting for debugging, and how the firmware writes to the SD card. Nothing here is needed to use the device.

### Serial log of WebSocket commands

| Setting | Default | Meaning |
|---|---|---|
| `log_ws_commands` | false | Write every WebSocket command and reply to the USB serial log. Slows every command; for debugging over USB. Web page: Settings > System Info. |

Each byte written to the serial port at 115200 baud takes about 0.1 ms, and the server answers
nothing else meanwhile: with it on, a `logGet` of a 2 KB piece of a recording takes about 25 ms
longer. Long commands and replies are logged by size and their first 96 characters, and anything
naming the Wi-Fi password by size only. Warnings and errors are logged whether it is on or off.
It applies at once, without a restart. There is no menu item for it.

### Writing to the SD card

The control loop (arousal, the motor, stops, the screen and the buttons) never writes to the SD
card itself. Each kind of write has a task of its own at the lowest priority, which runs while the
loop sleeps and then mostly waits for the card:

| What | Task |
|---|---|
| `config.json` (menus, the knob, `configSet`, plugins) | CFGSAVE |
| Recordings | RECWRITER |
| A plugin's settings from its menu (`/plugincfg/<name>.json`) and the MENU+BACK screenshot | SDWRITE |
| Format SD Card (*2.1.3*), and nothing else then: commands of all other tasks to the card fail | SDFORMAT |

One of these tasks at a time has a file under way. The card shares its SPI bus with the screen, and
while a command to the card runs, the screen skips its updates (and catches up afterwards) instead of
the loop waiting. Up to 2.1.2 the screen stood still until the whole file was written. Since 2.1.3 the
task pauses between two commands when a picture waits, so the screen stands still for about 0.1 s at a
time. It does not pause while somebody waits for it: a client's command, a restart, or a recording
whose rows have waited for a second. Nor on a slow card (one that took 0.1 s for a command within the
last 20 s), where a recording would lose rows: there the screen stands still as before. (Calculated on
a computer, not yet tried on a device.)

**A slow or pulled card.** ESP-IDF 4.4.6 gives each card command up to 1 s, a write's busy time up
to 5 s (`SDMMC_DEFAULT_CMD_TIMEOUT_MS`, `SDMMC_WRITE_CMD_TIMEOUT_MS`), and one file write is
several commands, so a failing card can hold a task for many seconds. Only that task waits, and the
screen does not update meanwhile; the motor and stops go on. The SD writer keeps up to 4 files
waiting. With all 4 waiting (a card that hangs) a new one is refused at once: "Save failed" or
"Screenshot failed." A write that fails later is shown when it ends. For `config.json` that is "Not
saved: check the SD card." (since 2.1.3): after every change in a menu, but only once for changes from
the knob, a client or a plugin, until a save works again. The new value is in use until the restart.

**A card taken out while the device runs** (*2.1.3*) is noticed at the next write to it: a settings
save, a recording (every 15 seconds at the latest), a screenshot. The card's icon goes out, the
screen says "SD card is gone: put it in and restart.", and `getState` `sdCard` is false. The card is
read in at power-on only, so one that was put back works again after a restart. The card is not
checked at other times: each check would hold up the screen for a second or more once it is gone.

**Saving again while a save runs.** A newer version of a file that is still waiting replaces it
(the latest settings are written once). A file being written is never changed under the writer:
the newer version is written after it. Each file has one writer: `config.json` only CFGSAVE (a
`configSet` and a menu change both queue a save of the whole settings), `/plugincfg` only SDWRITE;
no WebSocket command writes `/plugincfg`.

**A power cut during a save.** `config.json` is renamed to `config.json.bak` first and the start
falls back to it (as before). A plugin's settings file is written as `<name>.json.tmp` and then put
in place; loading reads `<name>.json`, or `<name>.json.tmp` if the cut came between the two. Before
2.1.1 a cut while it was written left the file empty and the plugin on its defaults. A
screenshot cut short is just a broken picture.

**Screenshots** (MENU+BACK) are now 1-bit BMP files of about 1 KB (128 x 64), saved the right
way up. The 24-bit files before took about 48 KB of memory to make and, going by the code, were
stored upside down.

**What still uses the card on the control loop** (all reads, none periodic):

- loading a plugin installed over the WebSocket (`pluginInstall`): its file is read a part at a
  time, and its `/plugincfg` file;
- opening the Language menu, which reads every `.json` file on the card to find the languages (up to
  two folders deep), and choosing one: not in a session, the limit is not checked meanwhile;
- installing an update from the card (the Update menu; the device does nothing else then);
- a restart from the Update menu waits up to 3 s for saves still running;
- every settings change from a menu asks the HAL whether a card is there
  (`eom_hal_get_sd_size_bytes`), which answers with what it read at power-on and does not touch it.

How long these take was not measured on a device. A settings save on the control loop, before it
moved to CFGSAVE, paused it for about 100 ms (measured 2026-12-04); a card that fails can make
any of them take up to the timeouts above.
