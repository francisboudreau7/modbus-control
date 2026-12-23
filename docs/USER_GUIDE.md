# Modbus Control user guide

Read online: [https://francisboudreau7.github.io/modbus-control/guide/](https://francisboudreau7.github.io/modbus-control/guide/)

New to the app? Do the [Quick Start](QUICK_START.md) first. En français :
[Guide de l'utilisateur](fr/GUIDE_UTILISATEUR.md).

Formulas, tables and file formats are in the [Reference](REFERENCE.md). To practise without hardware, use
the [test server](TEST_SERVER.md) or the [Loop simulator](LOOP_SIMULATOR.md).

## Window and installation

### Window layout

| Area | Where | What it holds |
|---|---|---|
| Connection bar | top | Host, port, unit, timeout, period, status light, **Connect** / **Disconnect**. |
| Trend | centre | The live graph and its buttons. |
| **Tags** | bottom | The tag table. |
| **Write log** | bottom, a tab next to Tags | Every write sent to the device. |
| **Cursors** | right | Cursor times and values. |
| **Quick write** | right | One button for each preset value. |
| **Analysis** | right | Step test, tuning, closed loop, ultimate test. |
| **Setpoints** | right | Setpoint markers and their table. |
| Status bar | bottom edge | Messages, the **Tags locked** label and the connection state. |

The menus are File, Export, View, Simulation, Options and Help. To reopen a closed panel, use the
**View** menu. The window size and layout are remembered.

![The main window after a step test: trend, Analysis panel and tag table](images/en/main-window.png)

**Help > Quick Start** and **Help > User Guide** open the guides online, or the installed copy when the
browser cannot be opened.

### Language

Choose **Options > Language**: **System language** (the default: French on a French Windows, otherwise
English), **English** or **Français**. The change applies the next time the application starts. The Loop
Simulator follows the same setting. This guide shows the English labels.

Files are written in English with a point as the decimal mark, whatever the language. When you type a
number, a decimal comma is also accepted. A thousands separator is not.

### Portable version

The release has a zip, `ModbusControl-<version>-portable.zip`, that runs without installing.

1. Right-click the zip, choose **Properties**, tick **Unblock** and click **OK**.
2. Extract it anywhere.
3. Run `bin\modbus_control.exe`.

Settings are saved in `bin\settings`. On a read-only folder they go to the Windows registry instead. The
portable version has no file association and no Start menu entries. Delete the folder to remove it.

## Connect

### Connect to a device

1. Fill in the connection bar.
2. Click **Connect**, or press Enter in **Host**.
3. To stop, click **Disconnect**.

| Field | What to enter |
|---|---|
| Host | An IPv4 address or `localhost`. Other host names are refused. |
| Port | 1 to 65535. |
| Unit | The Modbus unit id, 0 to 247. |
| Timeout | How long to wait for an answer: 100 to 60000 ms. |
| Period | Time between two readings of all tags: 100 to 60000 ms. |

The fields are read-only while connected. The last values you used are remembered.

The arrow of the Host field lists the last 10 servers you connected to, with their port and unit. Choose
one to fill in the three fields. `localhost` and `127.x.x.x` are not listed. **Clear list** empties the list.

The status light shows the state. Point at it to see why the last attempt failed.

| Colour | State |
|---|---|
| Grey | Disconnected. |
| Yellow | Connecting. |
| Green | Connected and reading. |
| Orange | Reconnecting. The application retries until you click **Disconnect**. |

While the connection is down, tags show the quality **Disconnected** and the trend has a gap.

For an ABB controller, see [Using an ABB CM50 controller](CM50.md).

### Loading a simulation

A simulation is a ready-made process loop. One command loads its tags, starts the Loop Simulator and
connects.

1. Choose **Simulation > Load simulation...**.
2. Pick a level, flow or temperature loop. Each entry has a short description.
3. Click **Load**. Answer the save question if the project has unsaved changes.

![The Load simulation window](images/en/load-simulation.png)

The application waits up to 10 s for the simulator to listen, then connects by itself. If a simulator it
opened is still running, it asks whether to restart it. If another program already uses the simulator's
port, close that program and try again. Closing Modbus Control closes the simulator that it opened, never
one you started yourself.

![The Loop Simulator: the tank and the faceplate of the controller](images/en/simulator.png)

## Tags

A tag is one value the application reads: a register, a coil or a discrete input. Each row of the tag
table is one tag.

To add a tag:

1. Click **Add**.
2. Choose the **Area** and type the **Address**.
3. Click **Add** in the dialog.

The table starts in compact view. To show a hidden column, right-click a column header.

| Column | What you set or read |
|---|---|
| Name | Shown in the table, the legend and the cursor panel. |
| Area | Holding register, input register, coil or discrete input. |
| Address | 0 to 65535. With 1-based numbers on, the column is **Register**: 1 to 65536. |
| Type | `int16`, `uint16` (one register); `int32`, `uint32`, `float32` (two). Coils and inputs are `bool`. |
| Byte order | Order of the two registers: `ABCD`, `CDAB`, `BADC`, `DCBA`. |
| Gain, Offset | Value = raw x gain + offset. Gain cannot be 0. |
| Unit | Shown in the legend and the CSV header. |
| Writable | Allows writes. Holding registers and coils only. |
| Plot, Axis, Color | Show the curve, on the left or right Y axis, in this colour. |
| Raw | The register as read. |
| Value | The scaled value. Double-click it to write. |
| Min, Max | Lowest and highest value you may write. Empty means no limit. |
| Quick A, Quick B | Preset values for one-click writes. |
| Quality | **Good**, or why the last read failed. Point at it to see a failed write. |

A write outside **Min** and **Max** is refused, also when those columns are hidden. Set them to the range
your controller accepts.

While connected, you cannot change **Area**, **Address**, **Type**, **Byte order** or **Writable**.
Disconnect first.

### Add a tag

The **Add** button of the dialog stays disabled until the area and the address are valid and the tag does
not share a register with another tag. A red line names the tag it overlaps. A blank name becomes
`Tag <number>`.

While connected, the dialog can read the register for you:

1. Click **Read** to see the raw value and what it means as a 16-bit value and as `float32`.
2. Click **Detect encoding** to choose between a 16-bit value and a `float32`. It may move the address one
   register back, to the start of the float.
3. Check the type and byte order, then click **Add**.

A register that reads 0 cannot be told apart. Try again when the value is not 0, or choose the type
yourself. When you are not connected, the tag is added as you set it and checked at the next connection.

### 32-bit values and byte order

`int32`, `uint32` and `float32` use two registers: **Address** and the next one. The highest address for
such a tag is 65534. **Byte order** says how the four bytes are arranged in the two registers. `ABCD` is
the Modbus default.

If a 32-bit value looks wrong (far too large or small, or jumping around), try `CDAB` first, then the
others. The [byte order table](REFERENCE.md#byte-order) shows each arrangement.

### Register numbering

Modbus counts addresses from 0. Many device manuals count from 1.

- Tick **Options > Use 1-based register numbers** to type and read numbers as the manual prints them. The
  **Address** column becomes **Register**. The device receives the same request.
- The setting is saved in the project. It cannot be changed while connected.
- Read error messages in the status bar always show addresses counted from 0.

A number copied from a manual can point one register off. After you connect, if a tag is refused but its
neighbour answers, one message asks what to do. The check only reads.

| Button | Effect |
|---|---|
| **Use 1-based numbers** (or **Use 0-based numbers**) | Moves every tag by one register and switches the numbering, so you still see the numbers you typed. Offered only when no tag has read Good. |
| **Move these tags** | Moves only the listed tags by one register. |
| **Keep** | The default. Nothing changes. |

A tag that moves loses **Writable**. When the tags are locked, the message only informs you.

### Coils and discrete inputs

A coil is a bit you can read and write. A discrete input is a bit you can only read. Both show `ON` or
`OFF`. They have no gain, offset or byte order, and their curve is a step curve. They cannot be used as
PV, CO or SP in the Analysis panel.

### Edit and hide columns

- Double-click a cell, or press F2, to edit it.
- **Duplicate** copies the selected rows. **Remove**, or the Delete key, removes them.
- **Write selected...** writes several tags at once (see [Write several values](#write-several-values)).
- Right-click a column header to tick or untick columns, choose **Show all columns**, or choose
  **Compact view**. Hidden columns still apply. The choice is saved in the project.

## Encoding detection

### Why and when it runs

A 32-bit value can be read in 12 ways: three types in four byte orders. With the wrong one, the value you
read is nonsense, and a value you write reaches the device as a different number. The device accepts it.

The application compares the readings with the 12 ways:

- **A new or moved 32-bit tag** shows a warning icon until it is confirmed. After three good readings, the
  application confirms the tag, changes it, or asks you. A tag it changed by itself keeps the warning:
  compare its value with the device before you write.
- **When you connect**, a 32-bit tag that reads implausible values is listed in a message. Click
  **Review...** to check each one, or **Close**.

### Choose the encoding

1. Right-click the tag and choose **Detect encoding...**.
2. Type the number from the device's display in **Value shown on the device (optional)**, for example
   `52.3`. This is the surest way to decide.
3. Select the row that fits. After you type a value, only a row that matches it can be applied.
4. Click **Apply**. This sets the type and byte order and confirms the tag.

If the registers are 0, or hold a small whole number, several rows can fit: use the display value. The
dialog may offer **Also use** the same byte order **for the other unconfirmed 32-bit tags**. Untick it if
those tags differ.

### A 16-bit tag on half of a float32

A `float32` uses two registers. A 16-bit tag on one of them reads an ordinary-looking number. A 16-bit
write there replaces half of the float, and the device then holds a wrong number.

The application checks 16-bit tags when you add or move them, and once when you connect. A suspect tag
shows the warning icon, and a prompt offers:

- **Change to float32 CDAB at HR 110** (with your tag's order and register): the tag becomes the float.
  Its gain, offset and quick values are reset. Its limits are kept.
- **Keep int16**: the tag really is 16-bit. The answer is saved in the project.
- **Decide later**: the tag stays flagged.

Some controllers, such as the ABB CM50, refuse to read one register of a float. The **Detect encoding**
dialog then opens and says that the register cannot be read alone. Type the display value and click
**Apply**. **Cancel** leaves the tag flagged. If the register cannot be read as part of a float either,
check the register number.

The check is not complete. It can flag two real 16-bit registers, and it misses some floats and all
`int32` halves. See [the limits of the check](REFERENCE.md#the-16-bit-check).

### Writes to an unconfirmed tag

A write to a tag with the warning icon asks first:

- **Confirm and continue**: the encoding shown is right (for a flagged 16-bit tag: it really is 16-bit).
- **Detect encoding...**: nothing is written.
- **Cancel** (the default): nothing is written.

## Write to the device

Only holding registers and coils with **Writable** ticked can be written. Without a connection, nothing is
sent.

### Write one value

1. Connect.
2. Double-click the **Value** cell and type the value in scaled units, not the raw number.
3. Read the question. It shows the **Current value**, the **New value**, the **Limits** and, in small type,
   the register and raw value.
4. If the current value is what you expect, confirm.

The application rounds to the nearest raw integer. A value outside the range of the type is refused. A
32-bit value is sent in one request (FC16), so the controller never holds half of it. A device that does
not accept FC16 rejects the request and nothing is written. Such a device cannot take 32-bit or
multi-register writes.

The status bar shows **Write OK** or **Write failed** with the reason. The **Value** column changes when
the next reading returns the new value.

### Write several values

1. Select two or more rows with Ctrl or Shift. They must be writable holding registers, or writable coils,
   with consecutive addresses.
2. Click **Write selected...**.
3. Edit the values.
4. Check the table of current and new values, then confirm.

The group is sent in one request: at most 123 registers, or 1968 coils. Registers and coils cannot be
mixed.

### Write a coil

1. Tick **Writable** on the coil. It gets **Quick A** = `ON` and **Quick B** = `OFF` if it had no preset.
2. Connect, double-click its **Value** cell and choose `ON` or `OFF`.
3. Confirm.

A coil has no **Min** or **Max**. Some devices do not accept the request for several coils (FC15). The
application says so.

### Quick writes

Quick writes send a preset value with one click, for example a setpoint you change often.

1. Type values in **Quick A** and **Quick B** of a writable tag. A value outside the limits is refused.
2. Open the **Quick write** panel. It shows the buttons for each tag, such as **A: 50**.
3. Click a button and confirm. The buttons are disabled while not connected.

For 16-bit tags and coils, the question has a box **Don't ask again this session**. After you tick it, all
quick writes to 16-bit tags and coils are sent without asking until you restart. Unticking
**Options > Confirm quick writes** does the same. To ask again, tick that option. It is ticked at start.

Quick writes to 32-bit tags always ask. So do writes from the **Value** column and **Write selected...**.

### Write safety

Before a write is sent, the application checks:

| Check | Result when it fails |
|---|---|
| Connected | Nothing is sent. |
| Value within **Min** and **Max** | Refused. |
| 32-bit tag has a **Good** reading | Refused. |
| Tag read since it was made writable | Refused. Also applies again to every writable tag after each new connection. |
| Encoding confirmed | Asks first (see [Writes to an unconfirmed tag](#writes-to-an-unconfirmed-tag)). |
| Value fits the type | Refused. |
| Current `float32` value is believable | Asks **Write anyway**. **Cancel** is the default. |

A strange current value usually means a wrong byte order or register number. Do not write through it.

Limits are a safety net. They do not replace the controller's own ranges.

Before you write to a real device, try the same tag on the [test server](TEST_SERVER.md) started with
`--log-writes`. It prints each write it receives, with the value in each byte order. The installed server
is in the Start menu as **Modbus Test Server**, and the program is `bin\modbus_test_server.exe`.

### Classroom safety

These settings prevent accidents on a shared setup. They do not stop a deliberate change.

**Locked while connected.** **Area**, **Address**, **Type**, **Byte order**, **Writable** and the 1-based
option cannot change. You can still add tags, run **Detect encoding...**, and edit name, unit, gain,
offset, plot settings, limits and presets.

**Teacher lock.**

1. Choose **Options > Lock tag configuration**. The status bar shows **Tags locked**.
2. Save the project. The lock is stored in the file.

While locked, you cannot add, duplicate or remove tags, or change register settings, gain, offset,
**Writable**, **Min**, **Max**, **Quick A** or **Quick B**. Writes within the limits still work. To unlock,
untick the option and click **Unlock**. The project file is plain text, so the lock is not security.

**Writable.** Ticking **Writable** asks **Make 'name' writable?** and shows the register. If that number was
an input register before, the question warns that the holding register with the same number can hold a
different value. Check it on the controller's display.

If the area, address, type or byte order of a writable tag changes, **Writable** is cleared and a message
shows the old and new register. Tick it again when you have checked.

### Write log

The **Write log** panel lists the writes sent to the device in this session: time, tag, register, old and
new value, raw data and result. Failures are red.

- Only writes that were sent are listed. Refused and cancelled writes are not.
- A write with no answer because the connection was lost shows **No reply (disconnected)**.
- Each write is also added to a daily file in `Documents\Modbus Control\Write logs`. **Open folder** opens it.
- **Clear list** empties the panel, not the files.
- If the file cannot be written, the application says **Write log not saved**. Writing is not blocked.

If a PV suddenly reads -25 % on a 4-20 mA input, the current is probably 0 mA (broken wire or no power).
The application did not write it: check the Write log. See [the CM50 notes](CM50.md#a-pv-that-reads--25-).

## Watch and record

### Trend

Each plotted tag is one curve. The X axis is time in seconds since the first connection.

- The list above the trend sets how much time you see: **60 s**, **5 min**, **30 min** or **All**.
- **Pause** freezes the view. Recording continues. **Run** returns to the newest data.
- **Fit Y** fits both Y axes to the visible data and sets them to Auto.
- **Clear data** asks, then discards the recording and the cursors. Time restarts at 0.
- Click a name in the legend to hide or show its curve.

Tags with **Axis** set to `Right` use a second Y axis, for example for a temperature next to a valve
position. Zooming and panning pause the trend (see [mouse actions](REFERENCE.md#mouse-actions-on-the-trend)).
A gap in a curve means missing data.

### Y-axis ranges

Each Y axis is **Auto** (it follows the data) or fixed. Right-click the axis, or use the **Y axes** button,
and choose:

- **Set range...** for your own minimum and maximum.
- **0 to 100** for a value in percent.
- **Auto** to follow the data again.

Fixed ranges are saved in the project.

### Cursors

Up to six cursors, **C1** to **C6**, mark times on the trend. The Analysis panel uses **C1** and **C2**.

1. Click **Place cursors**.
2. Click on the trend. The first two clicks place C1 and C2. After that, each use of the button places one
   more cursor.
3. Press Esc to stop.

To move a cursor, drag its line. Remove one with its button in the **Cursors** panel, or all of them with
**Clear cursors**. Placing or moving a cursor pauses the trend.

The panel shows each time, then for the pair you choose (C1 and C2 by default) `Δt` and `1/Δt`. Its table
gives each tag's value at each cursor (the last sample at or before it) and the change `ΔY`. A dash means
there is no value.

### Recording

Every reading of all tags is recorded, plotted or not. The application keeps 72 000 readings, about 2 hours
at a 100 ms period, then drops the oldest. Disconnecting and reconnecting continues the same recording. Use
**Clear data** to start a new one. To keep a recording, [save a session](#sessions).

## Measure a step test

### Analysis (step response)

Tuning a loop usually takes three steps:

| Step | What you do | Where |
|---|---|---|
| Identify | Controller in **manual**: step its output and measure the process. | **Open loop** |
| Tune | Turn the measurement into PID settings. | **Open loop** (or **Ultimate test**) |
| Evaluate | Controller in **Auto**: change the setpoint and measure the response. | **Closed loop** |

Open the panel with **View > Analysis** and choose the area with its button. Results update from the data
between C1 and C2. Point at a result to see its formula with your numbers.

**Choose the signals (group 1. Signals).**

- **Process value (PV)**: the signal that responds, for example a temperature.
- **Controller output (CO)**: the signal you stepped. To type the step yourself, choose **Typed ΔCO**.
  Without a step size there is no gain K.
- **Setpoint (SP)**: used only in the Closed loop area.
- **Ranges for %/% gains** (optional): **PV min**, **PV max** and the CO range. With them, gains are also
  shown in percent of range, and the proportional band can be used.

**Place the cursors (group 2. Cursors).**

- **C1** goes just before the step, while the PV still has its starting value.
- **C2** goes after the PV has settled.

For a step already recorded, zoom the trend to it and click **Find step**. It places C1 and C2 around the
largest step of the CO. Check the cursors afterwards. **Find step** is only for open-loop steps.

### Guided step test

**Step test...** follows a new test with you. It needs a connection, a PV and a CO. It never writes without
the usual confirmation, and it never places C2 by itself.

1. Put the controller in manual.
2. Click **Step test...**. Wait until the strip says the PV is steady.
3. Type the **New output** and click **Write the step...**. If the CO is not writable, change the output on
   the controller: the strip sees the change.
4. Watch the PV respond. The application places C1 just before the step. If the PV has not moved after
   60 s, check the loop and the size of the step.
5. When the curve looks settled, check it and click **Place C2 here**.
6. Read the results, then click **Write the previous output back...**.

![The guided step test, before the step is written](images/en/step-prepare.png)

![The guided step test, when the PV looks settled](images/en/step-settled.png)

**Stop** ends the test and leaves the output where it is. So does a lost connection or a change of PV or CO.
If a write gets no reply, check the output on the controller: the device may have applied it.
If the PV was already drifting, the strip may never say that it has settled. Judge it yourself.

### What K, L and T mean

For a process that settles at a new level, the panel fits a simple model with three numbers. You can read
them from the curve.

| Number | Meaning | How to read it |
|---|---|---|
| **K**, process gain | How much the PV moves for one unit of CO. | Change of the PV (ΔPV) divided by the size of the step (ΔCO). |
| **L**, dead time (s) | The delay before the PV starts to respond. | Time from the step until the PV begins to move. |
| **T**, time constant (s) | How fast the PV follows after the delay. | Time after L to cover 63.2 % of ΔPV. |

A large K means a sensitive process. A large L compared with T makes the loop hard to control: the panel
shows **L/T**. Below 0.3 is easy. Above 1, the delay dominates.

![K, L and T in the Analysis panel](images/en/results.png)

### The model (group 3. Model)

1. Keep **Process type** on **Self-regulating** if the PV settles. Choose **Integrating** if it keeps
   ramping.
2. Keep **Method** on **Smith**, the default, unless your course asks for another.
3. Tick **Show model curve** and compare it with the measured curve.
4. Read the **Fit error**: **Good** is below 3 %, **Acceptable** below 8 %, **Poor** otherwise.
5. Read the checks under the results. [What the checks mean](REFERENCE.md#what-the-checks-mean).

| Method | Use it when |
|---|---|
| Smith (28.3 % / 63.2 %) | Most cases. It is not much affected by noise or small extra lags. |
| 0 % / 63.2 % (two points) | The response is clean and truly first order. |
| Tangent (steepest slope) | Your course uses the textbook construction. It needs a clean or smoothed curve. |
| Sundaresan-Krishnaswamy, Custom | You want other points on the curve. |

With 0 % / 63.2 %, L is often too short, because the first movement of the PV comes before the real delay
is over. Ziegler-Nichols and Cohen-Coon then give a gain that can be above the stability limit of the loop.

**Compare with** shows L, T and the fit of other methods on the same data. Only the selected method is used
for tuning. The formulas are in the [Reference](REFERENCE.md#model-methods).

### Integrating process

A tank with a pumped outlet has no level of its own: after a step, the level keeps ramping until the tank
is full or empty. Choose **Integrating** in **Process type**.

The model has two numbers:

| Number | Meaning | How to read it |
|---|---|---|
| **Kv**, integrating gain | How much the slope of the PV changes for one unit of CO. | (Slope after - slope before) / ΔCO, for example in %/s per %. |
| **L**, dead time (s) | The delay before the slope changes. | Draw the straight line before and after the step. L is the time from the step to where they cross. |

- Put C1 while the PV is steady, or ramping at a constant rate, before the step.
- Put C2 well after the ramp is straight.
- To keep the tank from running away, do a **pulse test**: step the CO, then return it to its first value.
  Put C2 after the output is back. The panel recognises the pulse.

A balanced start (level steady before the step) gives a better Kv.

### Keep and compare results

A real process is rarely the same everywhere. To compare steps at other levels, up and down:

1. After each test, click **Keep this result**.
2. Double-click a **Label** to name it. **Remove** deletes rows.
3. Read the checks and the small plot of gain against PV. A flat line means a linear process.

If the gain varies by more than 20 %, tune at the operating point with the **highest** gain, the safest
one. If steps up and down differ, check the valve. Kept results are saved in the project (at most 50).

## Tune

### Tune from the step test

1. In **Controller**, choose what your controller's faceplate shows, in the three lists: the form (**Ideal
   (ISA)**, **Series (interacting)** or **Parallel**), the gain (**Kp** or **PB (%)**) and the integral
   (**Time** or **Repeats/min**). The panel converts for you, so you can type the values straight into the controller.
2. In **4. Tuning**, choose a **Rule**.
3. For IMC / lambda or SIMC, set **λ**. **Auto (= L)** uses λ = L. A larger λ gives a gentler controller.
4. Read the row for P, PI or PID. Tick **Ti, Td in minutes** if your controller uses minutes.

| Rule | Character | Rows |
|---|---|---|
| Ziegler-Nichols (open loop) | Lively. The classic classroom rule. | P, PI, PID |
| Cohen-Coon | Lively, adjusted for dead time. Not for integrating processes. | P, PI, PID |
| IMC / lambda | You choose the speed. | PI, PID (integrating: P, PI) |
| SIMC | You choose the speed. | P, PI |

A negative **Kp** means the controller must be **direct acting**. An empty table means K, L or T is missing,
or L is zero or negative.

On an integrating process, a PI controller overshoots a setpoint step a lot, even when it rejects
disturbances well. A larger λ reduces it.

The rules are a starting point. Test the settings on the loop (see [Closed loop](#closed-loop)) before you
rely on them. The formulas are in the [Reference](REFERENCE.md#tuning-rules).

### Ultimate test

Here you tune from the response of an oscillating loop, with no model.

| Number | Meaning | How to read it |
|---|---|---|
| **Ku**, ultimate gain | The controller gain at which the loop oscillates steadily. | The gain you set, or a relay estimate. |
| **Pu**, ultimate period (s) | The period of that oscillation. | Time from one peak of the PV to the next. |

Choose the **Ultimate test** area, then one of two tests.

**Sustained oscillation.** This test drives the loop to the limit of stability. Watch the output limits and
the process.

1. Set the controller to P only (no integral, no derivative), in Auto.
2. Make a small setpoint change.
3. Raise the gain in **small** steps until the PV oscillates with a constant amplitude.
4. Type that gain in **Gain in use**.

**Relay test.** An on-off output replaces the controller and makes the loop oscillate with a small
amplitude. The Loop Simulator has one on its faceplate (see [The relay test](LOOP_SIMULATOR.md#the-relay-test)).

1. Run the relay.
2. Leave **Relay amplitude d** at **From the CO**, or type it.
3. Type **Hysteresis h** if your relay has one.

Then, for both tests:

1. Put C1 and C2 around at least three full cycles, where the amplitude is constant.
2. Read **Ku**, **Pu** and **Amplitude trend**. It must say **Sustained**.
3. Choose a **Rule**: **Ziegler-Nichols (closed loop)** (lively), or **Tyreus-Luyben**, **Some overshoot** or
   **No overshoot** (gentler).

The relay value of Ku is approximate. For a slow process such as a tank level it is typically 10 to 20 %
low, which makes the settings a little gentler. For a direct-acting loop, set the controller action to
direct and use the values as shown.

### Setpoint markers

The **Setpoints** panel marks the times at which a curve reaches a share of its step, for example 63.2 %.

1. In **Show setpoints on**, tick the curves.
2. In **Setpoints (%)**, add or remove percentages (up to 20). The default is 0, 28.3 and 63.2.
3. Read the markers on the trend and the table: target, measured value, time and time after C1.

For a noisy signal, set **Reference** to **Mean before cursor**. **Smoothing** helps find the times, but it
makes the dead time look shorter: keep it small compared with L.

## Closed loop

Use this area for a loop in Auto, to see how good the control is.

### Run the test

1. Choose the **Closed loop** area.
2. In **3. Test**, choose **Setpoint step** or **Disturbance** (the setpoint stays, a load changes).
3. Choose the SP tag in step 1, or choose **Typed** and type the setpoints.
4. Choose the **Settling band**: 2 % or 5 %.
5. Change the setpoint, or disturb the process, and wait until the PV settles.
6. Put C1 at the change and C2 after the PV has settled.

### Read the performance

| Look at | It tells you |
|---|---|
| **Overshoot** (or **Max deviation** for a disturbance) | How far the PV goes past, or away. |
| **Settling time** | When the PV stays inside the band. |
| **Rise time** | How fast the loop reacts. |
| **Decay ratio** | How fast an oscillation dies out. Smaller is better damped; 0.25 is a quarter decay. |
| **Steady-state error** | What remains at the end. Integral action should remove it. |
| **IAE**, **ISE**, **ITAE** | The whole error in one number. Smaller is better, on the same test. |
| **Output travel**, **Output min**, **Output max** | What the response costs the valve. |

No single number is best. If a check says that the output reached its limit, do not judge the tuning from
that response: use a smaller step. See [all the definitions](REFERENCE.md#closed-loop-numbers).

### Predict from the model

The panel can simulate the loop before you try it, then show **Predicted** beside **Measured**.

1. Tick **Predict from the open-loop model**.
2. Check the **Model** line. When you first switch to Closed loop with a valid open-loop result, it is
   copied from it. It then stays, so you can move the cursors. To replace it, click **Use the open-loop
   model**, or type the values.
3. Choose P, PI or PID and click **Use** to take the tuning rule's settings, or type your own.
4. For a disturbance, set **Load step (CO units)**. A load that takes something away, such as a bigger
   outlet, is negative.

The prediction has no noise and no valve or transmitter lag. It differs more for aggressive settings.

## Report and export

### Lab report (PDF)

A one-file PDF that a student can hand in.

1. Show the Analysis area you want reported and place the cursors.
2. Choose **Export > Lab report (PDF)...**.
3. Fill in **Students**, **Group**, **Title** and **Comments**. Choose the sections and the page size
   (**Letter** or **A4**).
4. Click **Export PDF...** and choose the file.

The report has a header, your comments, the graph, the sections of the area (settings, results, checks,
tuning, and performance or kept results), and the writes sent between C1 and C2 (all writes if the two
cursors are not placed).

### Graph image

1. Zoom and pan the trend as you want the image.
2. Choose **Export > Graph image...** (Ctrl+E).
3. Choose a `.png`, `.svg` or `.pdf` file. You can add a title, the legend, the cursors, the cursor readout
   and the Analysis results.

### CSV data

Choose **Export > Data (CSV)...** (Ctrl+Shift+E). Export everything, or only **Between cursors**. All
recorded tags are included, also those not plotted.

### Analysis results

- **Copy results** copies the tables of the shown area. Paste them into Excel or Word.
- Ctrl+C copies the selected cells of a table.
- **Export > Analysis results (CSV)...** holds only self-regulating open-loop results. Use **Copy results**
  for the others.

## Save your work

### Projects

A project (`.mbproj`) holds the connection, the numbering, the tags, the Y ranges and the Analysis settings,
with its kept results. It does not hold the recording or the cursors.

- **File > Save** (Ctrl+S) and **File > Open...** (Ctrl+O). `*` in the title means unsaved changes.
- The application starts with an empty project.
- **File > Open example...** opens the examples: `demo.mbproj` for the test server, `cm50.mbproj` for an ABB
  CM50, and `loop101.mbproj`, `flow201.mbproj` and `temp301.mbproj` for the Loop Simulator.
- **File > Open recent** lists the last 8 projects and sessions you opened or saved. Examples are not listed.
  A file that no longer exists is removed when you choose it. **Clear list** empties the list.

### Sessions

A session (`.mbsession`) keeps the project, the recording and the cursors, to study a lab later.

1. At the lab, choose **File > Save session...**.
2. At home, choose **File > Open session...**.

The trend, cursors, Analysis and exports then work without a device. Nothing can be written until you
connect. When you connect, choose **Continue this recording**, **Start a new recording** or **Cancel**.

### Unsaved and recovered recordings

The application asks **Save**, **Discard** or **Cancel** before it loses a recording of at least 30 s that
is not saved. A CSV export does not count as saving. **File > New** and **File > Open...** also start an
empty recording, because the old one belongs to the tags of the previous project.

While a recording is not saved, a copy is written every minute. After a crash or power failure, the next
start offers **Restore** or **Discard**. Restored data is not saved yet: save it as a session.

## Limits

- One server at a time.
- Modbus TCP only. No serial (RTU) connections.
- Recording is held in memory: save a session to keep it.

The numeric limits are in the [Reference](REFERENCE.md#limits).
