# Modbus Control reference

Read online: [https://francisboudreau7.github.io/modbus-control/reference/](https://francisboudreau7.github.io/modbus-control/reference/)

Facts to look up. To learn how to do something, see the [User Guide](USER_GUIDE.md).

## Menus and shortcuts

| Menu item | Shortcut | Action |
|---|---|---|
| File > New | Ctrl+N | Empty project. |
| File > Open... | Ctrl+O | Open a `.mbproj` file. |
| File > Open example... | - | Open an example project. |
| File > Open recent | - | Recent projects and sessions. |
| File > Save | Ctrl+S | Save the project. |
| File > Save As... | Ctrl+Shift+S | Save under another name. |
| File > Save session... | - | Project, recording and cursors. |
| File > Open session... | - | Open a session, offline. |
| File > Quit | Ctrl+Q | Close. |
| Export > Graph image... | Ctrl+E | PNG, SVG or PDF of the trend. |
| Export > Data (CSV)... | Ctrl+Shift+E | Recorded values. |
| Export > Analysis results (CSV)... | - | Self-regulating open-loop results. |
| Export > Lab report (PDF)... | - | Report of the shown Analysis area. |
| View | - | Show or hide each panel. |
| Simulation > Load simulation... | - | Load a simulation. |
| Options > Use 1-based register numbers | - | Numbering of registers. |
| Options > Confirm quick writes | - | Ask before 16-bit quick writes. Coils and 32-bit tags always ask. |
| Options > Lock tag configuration | - | Teacher lock. |
| Options > Language | - | System, English or French. |
| Help | - | Quick Start, User Guide, About. |

A project path can be given on the command line: `modbus_control.exe my.mbproj`. The installed program is
in the `bin` folder.

| Key | Where | Effect |
|---|---|---|
| Enter | Host field | Connect. |
| F2 | Tag table | Edit the cell. |
| Delete | Tag table | Remove the selected rows. |
| Ctrl+C | Analysis tables | Copy the selected cells, or the whole table. |
| Esc | Trend | Stop placing cursors. |

### Mouse actions on the trend

| Action | Effect |
|---|---|
| Wheel over the plot | Zoom the time axis. |
| Shift + wheel | Zoom both Y axes and fix them. |
| Wheel over a Y axis | Zoom that axis around the pointer and fix it. |
| Right-button drag | Pan. A fixed Y range moves too. |
| Right-click a Y axis | Range menu. |
| Drag a cursor line (within 5 pixels) | Move the cursor. With two lines close together, the higher number moves. |

## Connection and quality

Default port in a new project: 1502. After a failed or lost connection, retries wait 0.5, 1, 2, 4 and 8 s,
then 10 s each time.

| Quality | Meaning |
|---|---|
| Unknown | Not read yet, or the connection was closed. |
| Good | The last read succeeded. |
| Timeout | No answer within the timeout. |
| Exception | The device answered with a Modbus error, for example illegal data address. |
| Disconnected | No connection. |
| Error | Any other failure. |

| Area | Register text | Read | Write |
|---|---|---|---|
| Holding register | `HR 100` | FC03 | FC06, FC16 |
| Input register | `IR 3` | FC04 | - |
| Coil | `CO 12` | FC01 | FC05, FC15 |
| Discrete input | `DI 5` | FC02 | - |

## Files

### Project file

A `.mbproj` file is JSON text. A missing optional key keeps the default.

| Key | Content |
|---|---|
| `format`, `version` | `"modbus-control-project"`, 1. |
| `connection` | `host`, `port`, `unitId`, `timeoutMs`, `pollPeriodMs`. |
| `addressBase` | 0, or 1 for 1-based numbering. |
| `locked` | `true` for the teacher lock. |
| `nextTagId` | Number for the next tag. |
| `tags` | List of tags (below). |
| `yAxes` | `left` and `right`: `"auto"` or `[min, max]`. |
| `hiddenColumns` | Hidden columns of the tag table. |
| `analysis` | Analysis settings (below). |

| Tag key | Values (default) |
|---|---|
| `id`, `name` | Number from 1, text. |
| `area` | `holding`, `input`, `coil`, `discrete`. |
| `address` | 0 to 65535, counted from 0. |
| `type` | `int16`, `uint16`, `int32`, `uint32`, `float32`, `bool` (bit areas only). |
| `byteOrder` | `ABCD`, `CDAB`, `BADC`, `DCBA` (`ABCD`). |
| `gain`, `offset`, `unit` | Numbers and text (1, 0, empty). |
| `color`, `plotted`, `axis` | `"#RRGGBB"`, true or false, `left` or `right`. |
| `writable` | true or false (false). |
| `writeMin`, `writeMax`, `quickA`, `quickB` | Numbers, written only when set. |
| `encodingVerified` | `false` for an unconfirmed tag. |
| `confirmed16Bit` | `true` after **Keep int16**. |

| Analysis keys | Values (default) |
|---|---|
| `mode` | `open`, `closed`, `ultimate`. |
| `pvTag`, `deltaCoTag`, `deltaCo`, `spTag` | Tag ids; typed step; 0 means none or typed. |
| `processType` | `self-regulating`, `integrating`. |
| `method` | `0-63.2`, `smith` (new projects), `sundaresan`, `tangent`, `custom`. |
| `modelPercents` | Two points for Custom. |
| `tangentT632`, `compareMethods` | Tangent variant; methods compared. |
| `percents`, `setpointTags` | Setpoint percentages (up to 20) and curves. |
| `reference`, `referenceWindowS`, `smoothingS` | `cursor` or `mean`; up to 3600 s. |
| `pvRange`, `coRange` | `[min, max]` (CO: 0 to 100). |
| `showModel`, `modelColor`, `guideLines`, `detailedLabels` | Plot options. |
| `tuningRule`, `lambdaS`, `timeUnit` | `zn`, `cohen-coon`, `imc`, `simc`; seconds; `s` or `min`. |
| `controller` | `form`: `ideal`, `series`, `parallel`; `gain`: `kp`, `pb`; `integral`: `time`, `repeats`. |
| `closedLoop` | `test` (`setpoint`, `disturbance`), `spBefore`, `spAfter`, `band`, `loadStep`, `prediction` (`show`, `kp`, `ti`, `td`), `model` (`set`, `k`, `l`, `t`, `source`, `integrating`). |
| `ultimate` | `test` (`sustained`, `relay`), `ku`, `relayD`, `relayH`, `rule` (`zn`, `tyreus-luyben`, `some-overshoot`, `no-overshoot`). |
| `kept` | Up to 50 kept results. |

### Session file and settings

A `.mbsession` file is JSON text with the project, the recording and the trend cursors. Two hours at 100 ms
with 20 tags is about 14 MB. The portable version keeps settings in `bin\settings` when the file
`bin\portable.txt` exists and the folder can be written. Delete `portable.txt` to use the registry.

### Write log file

One file per day: `Documents\Modbus Control\Write logs\writes-YYYY-MM-DD.csv`. UTF-8 with a byte order
mark, commas, one header line. Columns: `time`, `tag`, `tag_id`, `registers`, `function_code`, `old_value`,
`new_value`, `raw`, `source` (`table`, `selection`, `quick`), `result`, `server`.

### Data CSV

UTF-8, CRLF line ends. The delimiter is a comma or a semicolon (the default when Windows uses a decimal
comma). Header: `timestamp,elapsed_s,<name> [<unit>],...`. `timestamp` is local time with milliseconds and
UTC offset; `elapsed_s` has 3 decimals. Numbers use a point. A missing value is an empty cell.

### Analysis CSV

Two sections separated by an empty line:

- one row per setpoint: `tag,percent,target,measured,time_s,time_from_c1_s`;
- one row per tag: `tag,c1_s,c2_s,y0,y100,delta_pv,delta_co,step_time_s,gain_k,dead_time_l_s,time_constant_t_s,fit_rms,fit_rms_percent,note`.

A value that does not exist is empty. For an invalid result, `note` says why.

### Graph image

Width and height 16 to 20000 pixels, resolution 36 to 1200 dpi (default 96). The readout box goes below the
graph (default) or in a corner of the plot.

## Encoding rules

### Byte order

For `0x42F6E979` (`float32` 123.456). A is the most significant byte.

| Byte order | Register n | Register n + 1 | Meaning |
|---|---|---|---|
| `ABCD` | `0x42F6` | `0xE979` | Big endian, the Modbus default. |
| `CDAB` | `0xE979` | `0x42F6` | Words swapped. Common in PLCs and meters. |
| `BADC` | `0xF642` | `0x79E9` | Bytes swapped in each register. |
| `DCBA` | `0x79E9` | `0xF642` | Little endian. |

The **Raw** column shows the 32-bit value after the byte order is applied.

### Detection results

| Result | What happens |
|---|---|
| Clear, the tag's own encoding | Confirmed. |
| Clear, another one, and the current value is nonsense | Tag changed, still unconfirmed. |
| Several believable | The dialog asks. |
| All read the same (for example 0) | Waits for other readings. |

The display value matches when it differs by no more than half of its last typed digit, or 0.5 %.

A tag is confirmed by **Apply**, by **Confirm and continue**, by choosing its **Byte order** yourself, or by
readings that fit its encoding. A flagged 16-bit tag is also cleared by **Change to float32...** or
**Keep int16**.

### The 16-bit check

A tag is suspect when its register and a neighbour read as a short, ordinary `float32` (such as 52.3 or
1013.25) in `ABCD` or `CDAB` order. A register that reads 0 is never flagged, and registers used by other
tags are ignored.

It misses full-precision floats (such as 23.456789), byte-swapped floats and `int32` halves. It flags about
7 % of 16-bit values next to an empty register, and about 0.5 % of raw analog values from 0 to 27648.

## Step response formulas

### Model methods

Times are measured from the step of the CO. ta and tb are the times at which the PV reaches the two points.

| Method | Points | T | L |
|---|---|---|---|
| 0 % / 63.2 % | 0, 63.2 | t63.2 - t0 | t0 |
| Smith | 28.3, 63.2 | 1.5 (t63.2 - t28.3) | t63.2 - T |
| Sundaresan-Krishnaswamy | 35.3, 85.3 | 0.67 (t85.3 - t35.3) | 1.3 t35.3 - 0.29 t85.3 |
| Tangent | steepest slope | ΔPV / slope | where the tangent crosses the starting level |
| Custom | a, b | (tb - ta) / (ln(1 - a) - ln(1 - b)) | ta + T ln(1 - a) |

- K = ΔPV / ΔCO. K (%/%) = K x CO span / PV span.
- Tangent: the slope is taken on the smoothed signal. **T from the 63.2 % point** uses T = t63.2 - L instead.
- Fit error: RMS difference between model and PV, also as a percentage of ΔPV.

### How the times are found

1. The first sample past 50 % of the change is found.
2. For 50 % or more, the search goes forward to the first sample past the level. Below 50 %, it goes back to
   the last sample before the level.
3. The time is interpolated between the two samples.

The search stays between the cursors. Missing samples are skipped. 0 % is at C1. A level never reached shows
a dash. **Mean before cursor** takes each level as the mean of the window W before the cursor.

### Find step

It takes the largest jump of the CO in the visible time range. C1 goes up to 5 s before it. C2 goes where the
PV stays within 2 % of its final change, plus 20 % of the settling time; if it never does, at the end of the
range.

### Integrating process

- Model: a straight line before the step and another after it, meeting L seconds after the step.
- Kv = (slope after - slope before) / ΔCO.
- The slope after is taken on the last 40 % of the time from the step to the end. The end is C2, or the return
  of the output for a pulse test.
- The slope before is taken from C1 to the step. With fewer than 3 samples it is 0.
- A pulse test is a CO that returns to within 20 % of the first jump.

### Kept results

Compared only between results of the same type. The non-linear warning appears when the largest gain is more
than 1.2 times the smallest. The up and down warning compares steps started within 10 % of the PV range of
each other.

## Controller forms

The panel calculates in the ideal form: u = Kp (e + 1/Ti ∫e dt + Td de/dt). With r = 1 - 4 Td / Ti:

| Shown as | From the ideal form |
|---|---|
| Series (interacting) | Kc' = Kp (1 + √r) / 2, Ti' = Ti (1 + √r) / 2, Td' = Ti (1 - √r) / 2. Impossible when Ti < 4 Td. |
| Parallel | Kp, Ki = Kp / Ti, Kd = Kp x Td. |
| PB (%) | 100 / Kp(%/%), with Kp(%/%) = Kp x PV span / CO span. Needs both ranges. |
| Repeats/min | 60 / Ti, Ti in seconds. |

## Tuning rules

Kp is in the CO unit per PV unit, times in seconds, r = L / T.

### Self-regulating process

| Rule | Type | Kp | Ti | Td |
|---|---|---|---|---|
| Ziegler-Nichols | P | T / (K L) | - | - |
| | PI | 0.9 T / (K L) | L / 0.3 | - |
| | PID | 1.2 T / (K L) | 2 L | 0.5 L |
| Cohen-Coon | P | (T / (K L)) (1 + r/3) | - | - |
| | PI | (T / (K L)) (0.9 + r/12) | L (30 + 3r) / (9 + 20r) | - |
| | PID | (T / (K L)) (4/3 + r/4) | L (32 + 6r) / (13 + 8r) | 4 L / (11 + 2r) |
| IMC / lambda | PI | T / (K (λ + L)) | T | - |
| | PID | (T + L/2) / (K (λ + L/2)) | T + L/2 | T L / (2T + L) |
| SIMC | P | T / (K (λ + L)) | - | - |
| | PI | T / (K (λ + L)) | min(T, 4 (λ + L)) | - |

### Integrating process

| Rule | Type | Kp | Ti | Td |
|---|---|---|---|---|
| Ziegler-Nichols | P | 1 / (Kv L) | - | - |
| | PI | 0.9 / (Kv L) | L / 0.3 | - |
| | PID | 1.2 / (Kv L) | 2 L | 0.5 L |
| IMC / lambda (λ = arrest time) | P | 1 / (Kv (λ + L)) | - | - |
| | PI | (2λ + L) / (Kv (λ + L)²) | 2λ + L | - |
| SIMC | P | 1 / (Kv (λ + L)) | - | - |
| | PI | 1 / (Kv (λ + L)) | 4 (λ + L) | - |

### Ultimate test

| Rule | Type | Kp | Ti | Td |
|---|---|---|---|---|
| Ziegler-Nichols (closed loop) | P | 0.5 Ku | - | - |
| | PI | 0.45 Ku | Pu / 1.2 | - |
| | PID | 0.6 Ku | Pu / 2 | Pu / 8 |
| Tyreus-Luyben | PI | Ku / 3.2 | 2.2 Pu | - |
| | PID | Ku / 2.2 | 2.2 Pu | Pu / 6.3 |
| Some overshoot | PID | 0.33 Ku | Pu / 2 | Pu / 3 |
| No overshoot | PID | 0.2 Ku | Pu / 2 | Pu / 3 |

## Closed-loop numbers

e = SP - PV. Times count from the setpoint change (from C1 for a disturbance).

| Number | Definition |
|---|---|
| Overshoot | Farthest the PV passes the new setpoint, also as % of the step. |
| Peak time | Time of that peak. |
| Rise time (10-90 %) | From 10 % to 90 % of the step. |
| Max deviation, its time | Largest e after a disturbance. |
| Settling time | When the PV enters the band (2 % or 5 % of the step or of the max deviation) for good. |
| Decay ratio, Period | Second peak of e divided by the first; time between them. |
| Steady-state error | SP minus the mean PV over the last 10 %. |
| IAE, ISE, ITAE | ∫\|e\| dt, ∫e² dt, ∫t \|e\| dt. |
| Output min, max, travel | Range of the CO, and the sum of its movements. |

The prediction simulates the model with a PID in the ideal form, with the output limited to the CO range.

## Ultimate test numbers

- Peaks are found on the raw PV. A peak counts once the PV has moved back from it by the larger of 5 % of its
  swing and three times the noise, at most 30 % of the swing.
- Pu is the mean time between successive maxima and between successive minima.
- a is half of the mean peak-to-peak swing. Cycles = maxima - 1; at least 3 are needed.
- Amplitude trend: last swing / first swing. Sustained from 0.85 to 1.15.
- Sustained oscillation: Ku = the gain in use. Relay: Ku = 4 d / (π a). With hysteresis h < a:
  Ku = 4 d / (π √(a² - h²)).
- **From the CO**: d is half of the CO maximum minus minimum between the cursors.

## What the checks mean

| Check (short) | Cause | Do this |
|---|---|---|
| K or Kv: choose CO | No step size | Choose CO or type ΔCO |
| CO does not change | Cursors miss step | Move cursors |
| No L and T | Points not reached | C2 later, other method |
| L negative | C1 too late | C1 earlier |
| PV moving at C2 | Not settled | C2 later |
| Step small vs noise | Weak signal | Larger step |
| L/T > 1 | Dead time dominates | IMC / lambda, SIMC |
| L at first movement | 0 % method | Smith, IMC, SIMC |
| Tangent on noisy data | Slope uncertain | Smooth, or Smith |
| Fit error > 8 % | Model mismatch | Check cursors |
| Integrating process? | Still ramping | **Integrating**, or wait |
| Self-regulating? | Ramp levels off | **Self-regulating** |
| Ramping before step | Unbalanced start | Start balanced |
| Same slope before and after | No response seen | Move cursors |
| CO changes after step | Loop in Auto | Manual, or **Closed loop** |
| Gain varies > 20 % | Non-linear | Tune at highest gain |
| Up and down differ | Valve | Check valve |
| Setpoint does not change | Wrong test | **Disturbance**, or move C1 |
| Setpoint changes | Wrong test | **Setpoint step** |
| Outside settling band | Not settled | C2 later |
| Output limit (closed loop) | Saturation | Smaller step |
| Noise above band | Times unreliable | 5 % band |
| No output rows | No CO | Choose CO |
| Under three cycles | Pu uncertain | More cycles |
| Amplitude grows or decays | Gain not Ku, or relay unsettled | Adjust gain, move cursors |
| Output limit (ultimate) | Clipped | Smaller d or gain |
| Not symmetric | Offset or valve | Adjust bias |
| d unknown | CO still, no d | Choose CO or type d |
| h too large | Wrong h | Type the relay's h |

## Limits

| Item | Limit |
|---|---|
| Servers at a time | 1, Modbus TCP only |
| Recording | 72 000 readings (2 h at 100 ms) |
| Write selected | 123 registers or 1968 coils |
| Addresses | 0 to 65535; 65534 for 32-bit tags |
| Cursors | 6 |
| Setpoint percentages | 20 |
| Kept results | 50 |
| Recent files, recent hosts | 8, 10 |
| Timeout and period | 100 to 60000 ms |
