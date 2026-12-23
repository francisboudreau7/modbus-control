# Modbus Control user guide

Read online: [https://francisboudreau7.github.io/modbus-control/guide/](https://francisboudreau7.github.io/modbus-control/guide/)

New to the app? Start with the [Quick Start](QUICK_START.md). En français :
[Guide de l'utilisateur](fr/GUIDE_UTILISATEUR.md).

This guide describes the application as built from this repository. For building, see the
[README](../README.md). For the test server, see [TEST_SERVER.md](TEST_SERVER.md). For a simulated level loop to practise step
tests on, see the [Loop simulator](LOOP_SIMULATOR.md).

## Window layout

- **Connection bar** (top): host, port, unit, timeout and period fields, a status LED, and the Connect / Disconnect button.
- **Trend** (centre): the live graph with its controls above it.
- **Tags** (bottom dock): the tag table with Add, Duplicate, Remove and Write selected buttons.
- **Cursors** (right dock): cursor times and the readout table of the Trend.
- **Quick write** (right dock, tabbed with Cursors and Analysis): one button per preset value of the writable
  tags (see [Quick writes](#quick-writes)).
- **Analysis** (right dock, tabbed with Cursors and Quick write): the step-response analysis of the
  Trend (see [Analysis](#analysis-step-response)).
- **Setpoints** (right dock, tabbed after Analysis): which curves show setpoint markers, the
  setpoint percentages, references, smoothing and the setpoint table (see
  [Setpoints and options](#setpoints-and-options)).
- **Write log** (bottom dock, tabbed with Tags): every write sent to the device in this session (see
  [Write log](#write-log)).
- **Menus**: File, Export, View, Simulation, Options and Help. Options includes **Lock tag
  configuration** (see [Teacher lock](#teacher-lock)) and **Language** (see
  [Language](#language)). **Help > Quick Start** and **Help > User Guide**
  open these guides online (in the language of the interface), or the copy installed with the
  application when the browser cannot be opened.
- **Status bar**: short messages (left), the **Tags locked** label when the tag configuration is locked,
  and the connection state (right).

Docks can be closed and reopened from the View menu. Window size and dock layout are remembered.

## Language

The interface is available in English and in French. Choose it in **Options > Language**:

| Choice | Meaning |
|---|---|
| **System language** | Follows the Windows display language: French if it is French, otherwise English. This is the default. |
| **English** | Always English. |
| **Français** | Always French. |

The choice is saved and applied the next time Modbus Control starts. A message says so when you pick
a language that differs from the current one. The Loop Simulator follows the same setting when it
starts. **Help > Quick Start** and **Help > User Guide** open the guides in the language of the
interface.

Only the interface changes. The test server and the command-line help stay in English. Files do not
depend on the language: projects, CSV exports, the write log and the other files are written in
English, and numbers keep the point as decimal mark whatever the language (a decimal comma is still
accepted when you type). The one exception is the error text of a failed write in the write log, which
follows the interface language. This guide shows the English labels; the French labels are in the
French guide.

## Portable version

The release also has a portable zip, `ModbusControl-<version>-portable.zip`. It holds the same program folder as
the installer, without installing: extract it anywhere and run `bin\modbus_control.exe`. Unblock the zip before
extracting it (right-click it, choose **Properties**, tick **Unblock**, then click **OK**).

Settings are saved in the `settings` folder inside `bin` (`bin\settings`), next to the programs, instead of the
Windows registry. This happens because the file `bin\portable.txt` is there. The Loop Simulator does the same. The
folder must be writable: on a read-only folder the programs use the registry. To use the registry again, delete
`bin\portable.txt`; the settings saved in `bin\settings` are then ignored.

The portable version has no `.mbproj` file association, no Start menu entries and no uninstaller. Delete the
folder to remove it.

## Connecting

Fill in the fields, then click **Connect** (or press Enter in the Host field). Click **Disconnect**
to stop. While connecting or connected, the fields are read-only.

| Field | Range | Notes |
|---|---|---|
| Host | IPv4 address, or `localhost` | Host names other than `localhost` are rejected, and Connect stays disabled. Use a lower-case `localhost`. |
| Port | 1..65535 | Default 1502. |
| Unit | 0..247 | Modbus unit id. |
| Timeout | 100..60000 ms | How long to wait for each response. |
| Period | 100..60000 ms | Time from one poll cycle to the next. A cycle that takes longer than the period starts the next one at once. |

The last values you connected with are remembered and used the next time the application starts.

The arrow of the Host field lists the last 10 servers you connected to, with their port and unit. Choose
one to fill in the three fields. `localhost` and `127.x.x.x` are not listed. **Clear list** empties the list.

### Status LED

| Colour | State | Meaning |
|---|---|---|
| Grey | Disconnected | Not connected. Fields are editable. |
| Yellow | Connecting | First connection attempt in progress. |
| Green | Connected | Polling the server. |
| Orange | Reconnecting | The connection was lost, or the connection attempt failed. The application retries. |

Hover over the LED to see the reason for the last failure and the time until the next retry.

When the connection is lost or a connection attempt fails, the state becomes **Reconnecting**.
Retries follow a back-off of 0.5 s, 1 s, 2 s, 4 s and 8 s, then every 10 s. Each failed attempt
is reported in the status bar. Press **Disconnect** to stop retrying. Tags show quality
*Disconnected* while the connection is down, and the trend shows a gap.

## Tags

Each row is one register value, or one coil or discrete input, that the application reads. Columns:

| Column | Meaning |
|---|---|
| Name | Name shown in the table, trend legend and cursor panel. Cannot be empty. |
| Area | One of four areas, listed with their function codes: `Holding register (FC03/FC06/FC16)`, `Input register (FC04)`, `Coil (FC01/FC05/FC15)` or `Discrete input (FC02)`. The table cell shows the short name (`Holding`, `Input`, `Coil`, `Discrete`). See [Coils and discrete inputs](#coils-and-discrete-inputs). |
| Address | Zero-based Modbus address, 0..65535 (HR 100 is address 100). With Options > Use 1-based register numbers the column is headed **Register** and shows and accepts the number as printed in device manuals (1..65536; 1..65535 for 32-bit tags). See 1-based register numbers. |
| Type | `int16` (signed) or `uint16` (unsigned), one register. `int32` (signed), `uint32` (unsigned) and `float32` (IEEE-754 single precision), two consecutive registers. See 32-bit values. Coils and discrete inputs are always `bool`. |
| Byte order | `ABCD`, `CDAB`, `BADC` or `DCBA`: how the two registers of a 32-bit value are arranged. Shows `—` for 16-bit types and for coils and discrete inputs, where it has no effect. See 32-bit values. |
| Gain | Multiplier applied to the raw value. Cannot be 0. Shows `—` for coils and discrete inputs. |
| Offset | Added after the gain. Shows `—` for coils and discrete inputs. |
| Unit | Shown after the name in the legend and the CSV header. Optional. |
| Writable | Allows writes from the Value column. Holding registers (of any type) and coils. The box is disabled for input registers and discrete inputs, and changing Area to one of them clears it. |
| Plot | Shows the tag in the trend. Unticked tags are still polled and recorded. |
| Axis | `Left` or `Right`: the Y axis the tag's curve uses on the Trend. See [Trend](#trend). |
| Color | Trend colour. Double-click the cell, or press F2 or Enter, to open the colour picker. |
| Raw | The register value as read. 16-bit types show hex and decimal (`0x00AB (171)`); 32-bit types show the 32-bit value in hex (`0x42F6E979`); coils and discrete inputs show `1` or `0`. Read-only. |
| Value | Scaled value: `raw * gain + offset`, with 6 significant digits (7 for `float32`). Coils and discrete inputs show `ON` or `OFF` instead. Read-only, except for writable tags (see Writing values). |
| Min, Max | Write limits, in scaled units: the lowest and highest value that may be written. Empty means no limit. Editable only for writable tags; Min cannot be above Max. Every write, including quick writes, is refused outside the limits. Coils have no limits (the cells show `—`). See [Write safety](#write-safety). |
| Quick A, Quick B | Preset values for the Quick write dock, in scaled units. Empty means no button. Only writable tags can have them, and a preset must be within the Min and Max limits. For a coil a preset is `ON` or `OFF`. See [Quick writes](#quick-writes). |
| Quality | State of the last read. Read-only. |

Quality values:

| Quality | Meaning |
|---|---|
| Unknown | Not read yet, or the connection was closed. |
| Good | The last read succeeded. |
| Timeout | No response within the Timeout setting. |
| Exception | The server returned a Modbus exception, for example illegal data address. |
| Disconnected | No connection to the server. |
| Error | Any other failure. |

Hover over a Quality cell to see the last failed write for that tag. The tooltip is cleared by the
next successful write. Read errors are reported in the status bar only.

### Showing and hiding columns

Right-click any column header of the tag table to choose the columns to show: tick or untick a
column in the menu. **Name** is always shown. **Show all columns** shows everything again, and
**Compact view** hides the columns that are only needed while setting tags up: Raw, Gain, Offset,
Byte order, Axis, Color, Min, Max, Quick A and Quick B. Hidden columns keep their values and still
apply (for example, write limits still protect writes when Min and Max are hidden).

The choice is saved in the project. A new project, and a project saved by an older version, opens
in the compact view. The example projects keep the columns they rely on visible: Quick A/B in the
demo, Byte order, Min and Max in the CM50 example.

### 32-bit values

`int32`, `uint32` and `float32` tags read two consecutive registers, starting at **Address**. The
second register is Address + 1, so a 32-bit tag at address 65535 would need a register past the end
of the address space and is rejected. Use 65534 or lower.

The two registers are combined according to **Byte order**. A, B, C and D are the four bytes of the
value, from most to least significant. The table shows what is in each register for the value
`0x42F6E979` (`float32` 123.456):

| Byte order | Register at Address (n) | Register at Address + 1 | Typical use |
|---|---|---|---|
| `ABCD` | `0x42F6` (A B) | `0xE979` (C D) | Big endian. The Modbus default. |
| `CDAB` | `0xE979` (C D) | `0x42F6` (A B) | Word swap. Common in PLCs and meters. |
| `BADC` | `0xF642` (B A) | `0x79E9` (D C) | Byte swap within each register. |
| `DCBA` | `0x79E9` (D C) | `0xF642` (B A) | Little endian. |

If a 32-bit value looks wrong (a float that is far too large or small, or an integer that jumps
around), the byte order is usually wrong. Try `CDAB` first, then the others.

The Raw column shows the 32-bit value after the byte order has been applied, as ABCD. If the byte
order matches the server, Raw shows the value the server meant, and Value is the scaled result.

32-bit holding tags can be written like 16-bit ones (see Writing values). Their Raw and Value cells
are updated by polling like any other tag.

### 1-based register numbers

Modbus itself addresses registers from 0, but many device manuals number them from 1 (the first
holding register is "40001" or "register 1"). Tick **Options > Use 1-based register numbers** to
type and read numbers as the manual prints them. The Address column header changes to **Register**,
and its cells, the write confirmations ("Write ... to HR 6639-6640") and the Write selected dialog
all use the 1-based numbers. Nothing else changes: tags are stored with zero-based protocol
addresses, so register 5009 is stored and sent as address 5008.

The setting is saved in the project file (`addressBase`) and restored when the project is opened.
Toggling it marks the project as modified. File > New returns to 0-based numbering. Status
messages about failed reads still show protocol (zero-based) addresses.

### Off-by-one check on connect

A number copied from a manual can point one register off: the device refuses the register that was
typed, and the next one answers. After you connect, the application checks for this. For each tag
that the device refuses with "illegal data address", it reads the same area and count one register
away, in the direction of the usual mistake: address − 1 when the numbering is 0-based, address + 1
when it is 1-based. The probe only reads. It runs once per tag for each connection. For a 16-bit tag,
it runs only after the check for a 32-bit pair (see
[A 16-bit tag on half of a 32-bit value](#a-16-bit-tag-on-half-of-a-32-bit-value)) found that
neither register pair answers. A probe that would leave the 0..65535 address range, or overlap
another tag, is skipped.

When one or more probes answer, one message asks about all these tags together:

- Headline: "Some registers may be numbered from 1." (0-based numbering) or "Some registers may be
  numbered from 0." (1-based numbering).
- One line per tag, for example `'Setpoint': HR 5009-5010 is refused, but HR 5008-5009 answers.`
- "Device manuals often count registers from 1 (or from 0): a number copied from the manual then
  points one register off."

The buttons:

| Button | What it does |
|---|---|
| **Use 1-based numbers** (or **Use 0-based numbers**) | Moves every tag by one register, so the numbers shown are still the ones you typed, and switches the numbering (see [1-based register numbers](#1-based-register-numbers)). Offered only when no tag has read Good on this connection. It is not offered when a tag would leave the address range. Writable tags lose Writable, as for any register change (see [Writable turned off when a register changes](#writable-turned-off-when-a-register-changes)). |
| **Move these tags** | Moves only the listed tags by one register. The numbering stays as it is. |
| **Keep** | The default (also Esc). Nothing changes, and the check is asked again on the next connection. |

While the tag configuration is locked (see [Teacher lock](#teacher-lock)), the message is replaced by
"<n> tags may be numbered one register off; the tag configuration is locked (Options > Lock tag
configuration)." Nothing moves.

### Coils and discrete inputs

Besides registers, the application reads bits. A **coil** is a read/write bit; a **discrete input** is
a read-only bit. Controllers and PLCs often use them for alarm states, run/stop commands and
Auto/Manual modes. The four areas are listed in the **Area** combo of the table and of the Add tag
dialog, with their function codes:

| Area | Function codes | Writable | Register text |
|---|---|---|---|
| Holding register (FC03/FC06/FC16) | FC03 read, FC06 and FC16 write | yes | `HR 100` |
| Input register (FC04) | FC04 read | no | `IR 3` |
| Coil (FC01/FC05/FC15) | FC01 read, FC05 (one coil) and FC15 (several) write | yes | `CO 12` |
| Discrete input (FC02) | FC02 read | no | `DI 5` |

How a coil or discrete input tag differs from a register tag:

- **Type** is `bool` and cannot be anything else, and a register area cannot take `bool`. When you
  change the Area between a register area and a coil or discrete input area, the type follows (`bool`,
  or `int16` going back to registers) and Gain, Offset, Byte order, Min, Max, Quick A and Quick B go
  back to their defaults.
- **Value** shows `ON` or `OFF` (Raw shows `1` or `0`). There is no gain, offset or byte order: those
  cells show `—`. There are no encoding checks either (no 32-bit detection, no warning icon), because
  a bit has no encoding.
- The register text in messages, the Write log and the table follows **Options > Use 1-based register
  numbers**, like registers: `CO 12` is coil number 12 in the numbering in force. The protocol address
  is stored zero-based, as for registers.
- The [off-by-one check on connect](#off-by-one-check-on-connect) applies to bit tags: a coil or
  discrete input that the device refuses with "illegal data address" is probed one address away.
- On the Trend, the curve of a bit tag is a **step curve**: it stays flat and jumps when the bit
  changes, instead of sloping between samples. The [cursors](#cursors) read `ON` or `OFF`.
- Bit tags cannot be chosen as the process variable (PV) or the controller output (CO) in the
  [Analysis](#analysis-step-response), nor as a setpoint tag.

Writing a coil follows the same classroom rules as writing a holding register (see
[Writing a coil](#writing-a-coil) and [Classroom safety](#classroom-safety)): ticking **Writable**
asks for confirmation, the register settings are locked while connected, the teacher lock applies and
every write goes to the Write log. Discrete inputs can never be written.

### Editing the table

- Edit a cell by double-clicking it or pressing F2.
- **Add** opens the Add tag dialog (see below). Nothing is guessed: you choose the area and the
  address yourself.
- **Duplicate** copies every selected row. The copy's name gets " (copy)".
- **Remove**, or the Delete key, removes the selected rows. You are asked to confirm when more
  than one row is selected.
- **Write selected...** is enabled when two or more rows are selected and all of them are
  writable holding registers, or all of them writable coils. See Writing values.

Tag edits mark the project as modified. Live values do not.

Numbers can be typed with a point or a decimal comma: `72.3` and `72,3` are both accepted, in the
table, in the dialogs and in every number box. Numbers are always shown with a point. A thousands
separator is not accepted: a single point or comma is the decimal mark, so `1,234.5` is refused.

### Add tag dialog

Choose the **Area** (holding register, input register, coil or discrete input) and type the **Address**, in the numbering the
Options menu shows. The area is empty and the address is blank when the dialog opens. The **Add**
button stays disabled until both are valid and the tag does not share a register with an existing
tag. A red line names the tag it overlaps. Name, type, byte order, unit and Writable are optional.
For a coil or a discrete input the type is fixed to `bool` and there is no byte order.
A blank name becomes `Tag <id>`.

While connected, the dialog reads the register for you:

- **Read** shows the raw register and its neighbours (as hex), and what they mean as a 16-bit
  value and as float32 in both directions. It also runs by itself shortly after you change the
  area or the address, or when you connect. Neighbours that belong to another tag are not read.
- For a coil or discrete input, **Read** shows the state as `ON` or `OFF`, and **Detect encoding**
  is disabled: a bit has no encoding to detect.
- **Detect encoding** decides between a 16-bit value and a float32, at the address or one register
  earlier. If it looks like a float32, the encoding dialog opens (see Encoding detection). When you
  apply it, the dialog sets the type, the byte order and, if needed, the address one register
  earlier. Some devices refuse to read a single register of a 32-bit value. Detect then reads the
  pair instead and says so. A register that reads 0 cannot be told apart: try again when the value
  is not 0. If a neighbour cannot be read, Detect can't rule out a float32 and says so: choose the
  type yourself.
- A tag added with Detect's answer is confirmed, as long as you did not change the area, address,
  type or byte order afterwards. You do not get the encoding dialog a second time. Otherwise the
  tag is checked like any other new tag.

When you are not connected, the dialog cannot read anything: it adds the tag as you set it. The tag
is checked when you connect, like any other new tag. Cancel adds nothing. The new row is selected.

## Writing values

Writes go to the server between poll cycles. Only holding-register tags and coil tags with
**Writable** ticked can be written. Holding registers can be of any type (16-bit or 32-bit); coils
are covered in [Writing a coil](#writing-a-coil).

### One register

1. Connect first. Without a connection the status bar says "Not connected" and nothing is sent.
2. Double-click the **Value** cell of a writable tag and type a value in scaled units (not the raw
   number).
3. Confirm the question. Its headline is "Write to 'Setpoint'?" and it lists the **Current value**
   (or "unknown"), the **New value** in bold and, when the tag has limits, the **Limits**. A small
   note at the bottom gives the register, the type and the raw value, for example "HR 100 · int16 ·
   raw 125". The unit is shown too, when the tag has one.

The value is converted to a raw integer with the inverse of gain and offset, and rounded to the
nearest integer. If the raw value is outside the type's range (-32768..32767 for `int16`,
0..65535 for `uint16`; the finite `float32` range, and the `int32` and `uint32` ranges, for 32-bit
types), a warning is shown and nothing is sent. A write of one 16-bit register uses FC06 (Write Single Register).

For a 32-bit tag the value is encoded into two registers using the tag's byte order, and the
confirmation names the registers, type and byte order in its note, for example "HR 6639-6640 ·
float32 ABCD · raw 0x42480000". Both registers are sent in one FC16
(Write Multiple Registers) request, so the controller never sees half a value. Everything longer
than one 16-bit register (every 32-bit value, and Write selected with several registers) is sent
that way. If a device rejects the request with Modbus exception 1 ("Illegal function"), it does not
accept FC16. The app then shows a warning, "The device rejected the write of ...", saying so and
that nothing was written. Such a device cannot be used for 32-bit values or multi-register writes.

The status bar shows "Writing ...", then "Write OK: <name>" or "Write failed: <reason>". A failure
also sets the reason as the tooltip of the tag's Quality cell. The Value column keeps showing the
polled value, so it changes only when the next read returns the new value.

### Several registers

1. Select two or more rows. Use Ctrl or Shift to select rows.
2. Click **Write selected...**. The rows must all be writable holding registers with consecutive
   addresses and no duplicates. At most 123 registers can be written at once.
3. Edit the value for each register. Each field starts with the current value. Both `72.3` and
   `72,3` are accepted.
4. Confirm "Write N tags?". A table shows each tag with its current and new value, and a note gives
   the registers (for example "HR 100-103 · FC16"). The whole group is sent in one FC16 request.
   16-bit and 32-bit tags can be mixed; the 123-register limit counts registers, not tags.

### Writing a coil

A coil is written like a register, but its value is `ON` or `OFF`:

1. Tick **Writable** on the coil tag (the question is the same as for a holding register, see
   [Making a tag writable](#making-a-tag-writable)). A coil that has no presets then gets
   **Quick A** = `ON` and **Quick B** = `OFF`, which you can change or clear.
2. Connect. Double-click the **Value** cell and choose `ON` or `OFF`. The cell also accepts `1` and
   `0`, and `true` and `false`.
3. Confirm the question, for example "Switch 'Pump' ON?". It lists the **Current state** (or
   "unknown") and the **New state**, and its note gives the coil, for example "CO 12 · FC05".

A coil write uses FC05 (Write Single Coil). The same checks as for a register apply: a connection,
and a Good reading since the tag was made writable (the first write is refused until then). There
are no Min/Max limits and no encoding checks for a coil.

**Write selected...** also works for two or more writable coils with consecutive addresses (up to
1968 at once). Registers and coils cannot be mixed in one selection. Each coil gets an `ON`/`OFF`
choice, and the whole group is sent in one FC15 (Write Multiple Coils) request. If a device does
not accept FC15, the application says so.

The Write log shows `FC05` or `FC15` for coil writes, the old and new state as `ON`/`OFF`, and `1` or
`0` for each coil in the Raw column.

### Quick writes

Quick writes are one-click writes of preset values, for setpoints you change often (for example
a "run" and a "stop" value).

1. Set the presets in the tag table: type a value in the **Quick A** and/or **Quick B** cell of a
   writable tag, in scaled units. Clear the cell to remove the preset. Quick A and Quick B are
   read-only for tags that are not writable. A preset outside the tag's **Min**/**Max** limits is
   refused when you type it.
2. Open the **Quick write** dock (right side, tabbed with Cursors and Analysis; reopen it from the View menu).
   It lists each writable tag that has a preset, with its name, live value and one button per
   preset: **A: <value>** and **B: <value>** (**A: ON** and **B: OFF** for a coil). The buttons are
   disabled while not connected.
3. Click a button. A question asks for confirmation, for example "Write 1000 to HR 100
   'Setpoint'?". The write is then sent like a write of one tag (range check; a 32-bit tag is sent in
   one FC16 request).

For 16-bit tags the confirmation has a check box **Don't ask again this session**. Ticking it and
confirming sends the write, and later quick writes to 16-bit tags go without a question until the
application is restarted. To ask again, tick **Options > Confirm quick writes**, which is ticked when
the application starts. Unticking that option sends 16-bit quick writes without asking.

Quick writes to **32-bit** tags (`int32`, `uint32`, `float32`) always ask for confirmation, whatever
the Options setting; the check box is not shown for them.

Writes from the Value column and **Write selected...** always ask for confirmation. The
**Don't ask again** check box does not affect them.

### Write safety

Before a write is sent, the application runs these checks, in this order. A failed check shows a
warning and nothing is sent:

1. **Connected.** Without a connection nothing is sent.
2. **Limits.** If the tag has a **Min** and/or **Max**, the value must lie within them. The warning
   names the value, the tag and its limits, for example "150 °C is outside the limits of 'Setpoint'."
   followed by "'Setpoint' accepts 0 to 100 °C. Nothing was written."
3. **Valid reading (32-bit tags only).** A 32-bit write needs a current good reading of that tag. If
   the last read was not Good, or there is none yet, the write is refused ("No valid reading of
   'Setpoint' yet."). The warning lists what to check: the connection, the register number, and the
   type and byte order. A wrong setting usually makes reads fail or look wrong.
4. **Range.** The value must fit the tag's type (for example -32768..32767 for `int16`).
5. **Plausibility (float32 only).** If the current value of a `float32` tag is implausible (not a
   finite number, larger than 1e9 in size, or smaller than 1e-6 but not zero), an extra warning
   appears. It explains that the byte order or the register number is probably wrong, and the write
   goes ahead only if you click **Write anyway**. Cancel is the default button. A wrong byte order
   or register makes the reading look absurd, so this warning often catches the mistake before a
   write.

Then the confirmation shows the **Current value** (the last good reading, or "unknown") and the
**New value**. When the tag has limits, it also shows **Limits**, for example "0 to 2000". Read the current value before you confirm: if it is not what you expect, click **No**.

**Checking writes before using a real device.** Start the test server with `--log-writes` (see
the Test server guide): it prints every write it receives, with the registers in hex and the
value decoded in each byte order. Add a writable float32 holding tag at address 110 with the byte
order you plan to use, write a value, and check that the log shows that value under the same byte
order, that refused writes (outside the limits, no reading) produce no line.

Limits are a safety net, not a substitute for checking the controller's own ranges. Set them to the
ranges your controller accepts for that parameter (see the CM50 section below).

The settings that keep a shared setup from being changed by mistake (locked register settings, the
teacher lock, the warnings for writable tags and the write log) are described in
[Classroom safety](#classroom-safety).

## Classroom safety

These settings prevent accidents on a shared setup, for example a student who changes the register
of a tag, or makes an input register writable, without meaning to. They do not stop a deliberate
change by someone who knows the application.

### Register settings locked while connected

While connected, the register settings of an existing tag cannot be changed: **Area**, **Address**,
**Type**, **Byte order** and **Writable**. Their cells are greyed out, and hovering over one says
"Disconnect to change the register settings". Disconnect to change them.

Changing the register of a tag while it is being read and written changes what the trend shows and
where writes go, so the change is made while the connection is off.

These still work while connected:

- **Add** a tag. The Add tag dialog works as usual, and the new tag is checked like any other.
- **Detect encoding...** on a 32-bit tag. Applying its answer may change the register settings. If
  the tag was writable, **Writable** is then cleared (see [Writable turned off](#writable-turned-off-when-a-register-changes)).
- **Name**, **Unit**, **Gain**, **Offset**, **Plot**, **Axis**, **Color**, **Min**, **Max**, **Quick A**
  and **Quick B**.

The **Options > Use 1-based register numbers** option is disabled while connected. Change it after
you disconnect.

### Teacher lock

The teacher can lock the tag configuration, so that the registers and the writable settings cannot
be changed from the application.

1. Choose **Options > Lock tag configuration**. The option is ticked, and the status bar shows the
   **Tags locked** label while the lock is on.
2. Save the project (**File > Save**). The lock is stored in the project file, as `"locked": true`, and is
   applied when the project is opened. A lock that is not saved is not in the file: save the project
   after you lock it.

While the tag configuration is locked:

- **Area**, **Address**, **Type**, **Byte order**, **Gain**, **Offset**, **Writable**, **Min**, **Max**,
  **Quick A** and **Quick B** cannot be changed. Their tooltip reads "The tag configuration is locked
  (Options > Lock tag configuration)".
- **Add**, **Duplicate** and **Remove** are disabled, and the Add tag dialog does not open.
- Applying an answer from **Detect encoding...** is refused. You can still open the dialog to read
  the encoding.
- **Options > Use 1-based register numbers** is disabled.

These still work: writes to writable tags within their **Min** and **Max** limits, **Name**, **Unit**,
**Plot**, **Axis** and **Color**, hiding columns, the cursors and the analysis.

To unlock, untick **Options > Lock tag configuration**. The question "Unlock the tag configuration?
Students can then change registers and make tags writable." asks for confirmation. Click **Unlock**
to unlock, or **Cancel** (the default button) to keep the lock.

The lock prevents accidents. It does not prevent a deliberate change: a `.mbproj` project file is plain
JSON text, and anyone can open it in a text editor and change `"locked"`. Do not treat the lock as
security.

### Writable turned off when a register changes

If a writable tag's **Area**, **Address**, **Type** or **Byte order** changes, the tag is no longer
writable. **Writable** is cleared at the same time, and a message box shows the old and the new
register:

> 'Setpoint' is no longer writable.
> Was: HR 6639-6640 · float32 ABCD
> Now: HR 5009-5010 · float32 ABCD
> Tick Writable again to write to the new register.

This keeps a writable tag from silently writing to a different register after it has been moved.
The warning appears when you edit the table and when you apply **Detect encoding...**.

### Making a tag writable

Ticking **Writable** asks first. The question is "Make 'Setpoint' writable?" and it gives the
register, for example "HR 5009-5010 · float32 ABCD", and reminds you that values typed in its Value cell
are then written to the device. Click **Make writable** to continue. **Cancel** is the default button.
Adding a tag with **Writable** ticked in the Add tag dialog asks the same question.

If the tag was an input register earlier in the same session (or, in the Add tag dialog, an input
tag already uses that number), the question also says: "This tag was an
input register (IR 5009-5010). The holding register with the same number can be a different value in
the device." Check the value on the controller's display before you write.

A writable tag also needs a valid reading before its first write, 16-bit tags included. After you tick
**Writable** on a tag, the first write is refused until the tag has had a Good reading at its current
register: "No valid reading of 'Setpoint' since it was made writable." The message says that nothing was
written and lists what to check: the register number, the area and the type. Connect, wait for a Good
reading, then write. The same applies to every writable tag after each new connection, because it may
reach another device: writes wait for the first Good reading (usually within one poll period).

### Write log

**View > Write log** shows the Write log dock at the bottom, tabbed with Tags. It lists every write sent
to the device in this session. The newest write is at the bottom, and the table scrolls to it unless you
have scrolled up to read older rows.

| Column | Meaning |
|---|---|
| Time | When the request was sent (hours, minutes, seconds and milliseconds). |
| Tag | The tag's name. |
| Register | The register numbers, with the numbering of **Options** (for example `HR 5009-5010`). |
| FC | `FC06` (one register) or `FC16`; `FC05` (one coil) or `FC15` for coils. |
| Old → New | The value before the write and the value written, with the unit; `ON` or `OFF` for a coil. |
| Raw | The registers sent, in hex; `1` or `0` for each coil. |
| Result | `OK`, or the error, for example "Exception 2: Illegal data address" or "Timeout". Failures are shown in red. |

Point at a row to see its date, its source (table edit, selection, or quick write) and the server.

Only writes that were actually sent are logged. A refused write (outside the limits, no reading, or a
cancelled confirmation) is not logged. A write that got no reply because the connection was lost is
logged with the result "No reply (disconnected)".

Each write is also added at once to a file for its day, in
`Documents\Modbus Control\Write logs\writes-YYYY-MM-DD.csv` (for example `writes-2026-10-31.csv`). The
file is UTF-8 with a byte order mark, uses commas, and starts with one header line. It can be opened in
Excel. Its columns, in order, are:

`time`, `tag`, `tag_id`, `registers`, `function_code`, `old_value`, `new_value`, `raw`, `source`,
`result`, `server`.

- **Open folder** opens the `Write logs` folder.
- **Clear list** empties the table in the dock. The files are not touched, and the dock shows only this
  session's writes. Every day's writes stay in the files.

If a file cannot be written, the status bar shows "Write log not saved" once in the session, and the
dock shows the error in red. Writes are not blocked by a logging error.

### A PV that reads -25 %

On a 4-20 mA input, 4 mA is 0 % and 20 mA is 100 %. A current of 0 mA (for example a broken wire, or a
transmitter without power) therefore scales to exactly -25 % of the range. This is the typical cause
of a PV that suddenly reads -25 %, and it is not a write.

Whether the controller reports the problem depends on its settings. On an ABB CM50, look at the
analog input's **Fault Detect** level (a tolerance, in % of the engineering range) and its **Broken
Sensor** setting (**None**, **Automatic**, **Upscale** or **Downscale**). With **Broken Sensor** set to
**None**, or with a **Fault Detect** level of 25 % or more, the controller may not raise a fault for
0 mA, and the PV just shows -25 %. When it does raise one, the controller shows the diagnostic
**PV 1 Failed**.

To find out whether the application wrote anything, open the Write log and look at the time of the
reading. A write to the controller is listed there. If there is no write to that tag, this application
did not write the value.

## Encoding detection

A 32-bit value can be read in 12 ways: `int32`, `uint32` or `float32`, each with one of four byte
orders. If the type or byte order is wrong, the value is nonsense. A float read as an integer is a
large random number, and a float with its words swapped is usually of the wrong size.

A write has the same problem in reverse. A value written with the wrong encoding reaches the device
as a different number, and the device accepts it. Encoding detection compares the device's readings
with the 12 encodings and works out which one fits. It decides by itself in the clear cases and asks
you when the answer is not clear. It also checks 16-bit tags that may be half of a 32-bit value (see
[A 16-bit tag on half of a 32-bit value](#a-16-bit-tag-on-half-of-a-32-bit-value)).

The Add tag dialog has its own **Detect encoding** button. It decides before the tag exists, so
the new tag starts confirmed (see Add tag dialog).

### Automatic detection

When you add a 32-bit tag, make a tag 32-bit, or change a 32-bit tag's register number, the tag is
**not confirmed** until detection has a result: its Name cell shows a warning icon, and writes to it
ask first (see Writes to an unconfirmed tag). While the application is connected, it waits for
three good readings of the tag and then ranks the 12 encodings. The result is one of these:

- **Clear, and it is the encoding the tag already has.** The readings confirm it: the warning icon
  goes away.
- **Clear, and another encoding fits while the tag's own encoding reads nonsense.** The tag is
  changed to the encoding that fits, for example `float32 CDAB`, and the status bar says so. The
  change is applied but stays **not confirmed**. Check the value against the device before you
  write.
- **Clear, but the tag's own encoding also reads a sensible value**, or **ambiguous.** The Detect
  encoding dialog opens, so you decide (see below). For example, `int32` 17000 is also `float32`
  58.0 in another byte order: only you know which one the device sends.
- **Undecidable.** The app keeps the latest three readings and waits for a result that is clear or
  ambiguous. The tag stays not confirmed meanwhile.

Changing only the type, or only the byte order, of a 32-bit tag does not start detection.
Choosing another byte order yourself confirms the encoding; changing the type keeps the tag's
confirmation as it was.

### The Detect encoding dialog

Right-click the tag in the tag table and choose **Detect encoding...**. The item is available for
every tag. For a 32-bit tag it opens this dialog. For a 16-bit tag it runs the check for half of a
32-bit value (see [A 16-bit tag on half of a 32-bit value](#a-16-bit-tag-on-half-of-a-32-bit-value)),
or, when the device refuses to read the register alone, the check in
[A device that refuses to read half of a 32-bit value](#a-device-that-refuses-to-read-half-of-a-32-bit-value).
The dialog has these parts:

- **The latest registers**, in hex and with their register numbers, for example
  `HR 110-111: 0x3333 0x4251`.
- **Value shown on the device (optional).** Type the number shown on the device's display, for
  example `52.3`. A unit after the number (`52.3 °C`), spaces and a thousands separator
  (`1,013.25`) are fine. The dialog then marks the encodings that give that value. A match allows
  for the last digit you typed, or 0.5 % of the value, whichever is larger. Typing the display
  value is the surest way to decide. If the text is not a number, the dialog says so.
- **The verdict**, one sentence, for example "float32 CDAB fits best." or "Several encodings are
  possible: type the value shown on the device to decide."
- **The table.** One row per group of encodings that read the same values, best first. The columns
  are **Encoding** (the encoding to use; the tooltip lists the others that read the same),
  **Value** (the latest reading), **Plausibility** (Good, Possible, Unlikely or Implausible) and
  **Match** (a check mark or No, once you have typed a display value).

Select a row and click **Apply**. Apply sets the tag's type and byte order and confirms the
encoding. When you typed a display value, only a row that matches it can be applied. If other
32-bit tags are not confirmed yet and use a different byte order, the dialog also offers **Also use
<order> for the other unconfirmed 32-bit tags**, which is ticked by default. That check box changes
only their byte order, not their types, and they stay not confirmed. Tags you set or confirmed are
never changed by it.

### When the result cannot be decided

Some readings do not tell the encodings apart:

- **Registers at 0.** Every encoding reads 0. Wait for a value, or type the value shown on the
  device.
- **Small integers.** The same two registers can mean two different numbers. As an example, the
  test server holds `int32` 100 at HR 120-121 in `ABCD` order (registers `0x0000`, `0x0064`). Read
  in `BADC` order, the same registers give 25600. If the app cannot tell which is right, the
  dialog lists both and asks for the display value. Type 100, and only the `int32 ABCD` row
  matches (`uint32 ABCD` reads the same value and is listed with it).

### The check on connect

When you connect, the app checks the 32-bit tags that have enough good readings. If a tag's current
encoding gives implausible values and another encoding fits far better, the tag is marked **not
confirmed**. One message lists these tags, with two buttons: **Review...** opens the dialog for each
listed tag in turn, and **Close** leaves them as they are. Tags that never read good are skipped.

### A 16-bit tag on half of a 32-bit value

A 16-bit tag can sit on half of a 32-bit value, and then it reads ordinary-looking numbers. The test
server holds `float32` 52.3 in `CDAB` order at HR 110-111: register HR 110 is `0x3333` and HR 111 is
`0x4251`. A tag left at `int16` on HR 110 reads 13107, and one on HR 111 reads 16977. Neither looks
wrong.

A write to such a tag is the real problem. A 16-bit write replaces half of the float, and the device
then holds a different number. For example, writing 50 to HR 111 leaves `0x3333` in HR 110 and
`0x0032` in HR 111. The device reads those two registers in `CDAB` order as `float32` 4.6e-39, which
is practically zero.

The app checks a 16-bit tag in these cases:

- when you add it, or change its register number, on its first good reading while connected;
- once for every 16-bit tag when you connect. This pass runs once per tag for as long as the tag
  list stays the same (until you open or start another project): reconnecting does not check the
  same tags again.

Each check reads the register below and the register above the tag, once. It does not repeat on
every poll. A neighbouring register that another tag of the project uses is ignored: it is mapped as
something else, and a change there would make one tag overwrite another. A tag whose own register
reads 0 is never flagged. If the device does not answer one of these reads (a timeout, or the
connection drops), the app stops checking 16-bit tags until you open or start another project, and
says so in the status bar. Some devices drop the connection on reads outside their register map.

The check looks for a "clean" float32: two neighbouring registers that read, in `ABCD` or `CDAB`
order, as a float of a sensible size with at most 5 significant digits, or 6 with at most 2
decimals, such as 52.3, 0.5, 100 or 1013.25.

When the check finds one, the tag is flagged. Its Name cell shows the warning icon, and its tooltip
names the 32-bit reading, for example "HR 110-111 read as float32 CDAB give 52.3". The app then asks
what to do:

- **Change to float32 CDAB at HR 110** moves the tag to HR 110 and makes it a `float32` in `CDAB`
  order, in one step. The change is confirmed. Gain and offset go back to 1 and 0 and the quick
  values are cleared, because they were meant for the 16-bit reading; the write limits are kept.
  The prompt says so when the tag has a gain, an offset or quick values.
- **Keep int16** confirms that the tag really is 16-bit, and clears the flag. The app remembers the
  answer in the project: the tag is not checked again on its own, unless you change its register
  number, its area or its type. **Detect encoding...** still checks it.
- **Decide later** leaves the tag flagged.

On connect, the flagged 16-bit tags are listed in one message, with **Review...** and **Close**.
**Review...** opens the prompt for each listed tag in turn. If another prompt or a Detect encoding
dialog is open at that moment, the message waits and appears when it closes.

Writes to a flagged 16-bit tag ask first, as writes to an unconfirmed 32-bit tag do (see Writes to an
unconfirmed tag). In that prompt, **Confirm and continue** means the tag really is 16-bit.

To check a flagged tag again, right-click it and choose **Detect encoding...**. This works only while
the application is connected. If the new check finds no float32, the tag stays flagged and a prompt
says so, with **Keep int16** and **Decide later**: choose **Keep int16** when the tag is 16-bit. A
check that runs on its own (when you connect, or after you move the tag) and finds nothing clears a
flag that has no 32-bit reading behind it, for example on a tag you moved away from the pair.

The check has limits:

- Two separate 16-bit registers can form a clean float by chance. For example, 16384 and 0 read as
  `float32` 2.0. The weak spot is a value next to an empty register: a value between roughly 15000
  and 20000 (or a status word such as `0x4000`) often reads as a clean float, because 17000 next to
  0 reads as 58.0. Over all 16-bit values next to an empty register, about 7 % read as a clean float
  (measured on the test data). Ordinary small values and typical raw analog values are almost never
  flagged (about 0.5 % for raw values 0 to 27648). If that happens, choose **Keep int16** once: the
  app remembers it in the project.
- A float that is a full-precision measurement, such as 23.456789, is not clean, so it is not
  detected.
- Halves of an `int32` value cannot be told apart from two separate 16-bit registers, so they are
  not detected.
- Only the word orders `ABCD` and `CDAB` are checked. With the byte-swapped orders (`BADC`, `DCBA`),
  ordinary small numbers next to an empty register would read as clean floats (63 and 0 read as
  0.5), so a device that byte-swaps its floats is not checked.

Tags that were never checked write normally.

To try it with the test server:

1. Start the test server and connect the application to it.
2. Add a **Holding** tag at address 110 with type `int16`. The app flags it: the Name cell shows the
   warning icon, and the tooltip reads "HR 110-111 read as float32 CDAB give 52.3". A prompt opens.
3. Choose **Change to float32 CDAB at HR 110**. The tag becomes `float32` `CDAB` at HR 110 and reads
   52.3.
4. To see the move, delete that tag (its registers HR 110-111 would otherwise be used by it), then
   add an `int16` tag at address 111, or do this in a new project. Choose **Change to float32 CDAB
   at HR 110** in its prompt. The tag is moved to HR 110.

### A device that refuses to read half of a 32-bit value

Some controllers, such as the ABB CM50, refuse to read one register of a 32-bit value. They answer a
read of that register alone with "Illegal data address". A 16-bit tag placed on a float32 then never
reads, so the check above cannot see its value. The app then tries to read the register as the
first and as the second half of a 32-bit value: for a tag at HR 110, it reads HR 110-111, then
HR 109-110.
Before that it reads the tag's register alone once more and continues only if the device answers
"Illegal data address". When one tag is refused, the tags next to it keep reading: polling falls
back to reading the tags of a failing group one by one.

- If one of these reads works, the tag is flagged (its Name cell shows the warning icon). The
  Detect encoding dialog opens, with a line that explains why: "'Setpoint' (HR 110, int16) can't be
  read alone." and the device's "Illegal data address" answer. Type the value shown on the device
  in **Value shown on the device (optional)** to pick the encoding, then click **Apply**. The tag is
  moved to the start of the 32-bit value, its type is changed and the encoding is confirmed. Gain,
  offset and quick values are reset, as in the section above.
- **Cancel** leaves the tag flagged. Writes to it ask first.
- If neither read works, the register probably does not exist. Nothing changes. Detect encoding...
  then reports that the register can't be read alone or as part of a 32-bit value, and asks you to
  check the register number.

The check runs when you add or move a 16-bit tag, once per session on connect, and when you choose
**Detect encoding...** from the right-click menu, which works on every tag.

To try it with the test server, start it with `--strict-32bit`, for example
`build\msvc-debug\bin\modbus_test_server.exe --port 1502 --strict-32bit`,
and connect the application to it. Add a **Holding** tag at address 110 with type `int16`. The read
of HR 110 alone is refused, the read of HR 110-111 works, and the Detect encoding dialog opens with
the explanation. Type `52.3` in **Value shown on the device**, select the `float32 CDAB` row, and
click **Apply**. The tag becomes `float32` `CDAB` at HR 110 and reads 52.3.

### Writes to an unconfirmed tag

Before a write to a 32-bit tag whose encoding is not confirmed, the application asks first. The
prompt says, for example, "The encoding of 'Setpoint' is not confirmed." and shows what the tag
reads (52.3 °C) and the encoding it reads it as (float32 CDAB, HR 110-111), then warns that a write
would send a wrong value if the encoding is wrong. It has three buttons:

- **Confirm and continue** confirms the encoding and carries on with the other write checks and the
  usual confirmation.
- **Detect encoding...** opens the dialog. Nothing is written.
- **Cancel** is the default. Nothing is written.

If you write several tags at once and some of them are unconfirmed, one prompt lists them all, and
**Confirm and continue** confirms all of them.

### What confirms an encoding

An encoding is confirmed when:

- you click **Apply** in the Detect encoding dialog;
- you click **Confirm and continue** in the write prompt;
- you choose another **Byte order** for the tag yourself;
- automatic detection finds that the readings fit the encoding the tag already has;
- for a flagged 16-bit tag, you click **Change to float32 CDAB at HR 110** or **Keep int16** in its
  prompt (**Keep int16** is also saved in the project).

A tag that automatic detection changed stays unconfirmed, with its warning icon, until one of these
happens.

### Try it with the test server

1. Start the test server and connect the application to it.
2. Add a **Holding** tag at address 110 with type `float32` and byte order `ABCD`. The test server
   holds `float32` 52.3 in `CDAB` order at HR 110-111.
3. After three readings the app detects `float32 CDAB`, changes the tag to it, and shows the warning
   icon on the Name cell.
4. Right-click the tag, choose **Detect encoding...**, type `52.3` in **Value shown on the device**,
   and click **Apply**. The float32 CDAB row matches, and the warning icon goes away.

If you choose `CDAB` yourself instead, your choice confirms the encoding and detection stops for
that tag. The dialog is still available from the right-click menu, and typing 52.3 shows the same
match.

## Trend

The trend shows each plotted tag as one curve, in the tag's colour. The X axis is time in seconds,
since the first connection in this run (see Recording). The left Y axis shows the scaled value of
the tags with **Axis** set to `Left`.

### Right Y axis

Tags with **Axis** set to `Right` (tag table) are drawn against a second Y axis on the right of the
plot. Use it for a tag whose unit or range differs from the others, for example a temperature next
to a valve position.

- The two Y axes scale separately. Each one fits only its own curves, so a tag on the right does not
  change the left axis, and the reverse.
- Each axis title lists the units of its tags. The right axis is shown only while at least one
  plotted tag uses it.
- **Fit Y** fits each axis to its own tags.

You can also fix the range of each axis: see [Y-axis ranges](#y-axis-ranges).

Controls above the plot:

- **Window**: 60 s (default), 5 min, 30 min or All. In a time window, the view follows the newest
  data. All shows everything in memory.
- **Pause** / **Run**: Pause freezes the view while recording continues. Run returns to the newest
  data. A Y axis with a fixed range keeps it; an Auto axis keeps auto-scaling.
- **Place cursors**, **Clear cursors**: see Cursors.
- **Y axes**: a menu to set the range of the left or the right Y axis (see [Y-axis ranges](#y-axis-ranges)).
- **Fit Y**: fits both Y axes to the visible data and sets both back to Auto, so they keep fitting
  while the view follows the data.
- **Clear data**: discards all recorded data (after a confirmation when there is any), clears the
  cursors, and restarts the time axis at 0. The connection stays as it is.

Mouse:

| Action | Effect |
|---|---|
| Mouse wheel | Zooms the time (X) axis. |
| Mouse wheel over a Y axis | Zooms that axis only, around the value under the pointer, and fixes its range. |
| Shift + mouse wheel | Zooms both Y axes and fixes them. Only the left axis changes when no plotted tag uses the right axis. |
| Right-button drag | Pans. A fixed Y range is moved too. |
| Right-click on a Y axis | Opens the axis menu (see [Y-axis ranges](#y-axis-ranges)). |

Zooming and panning pause the trend. Press Fit Y to auto-scale the Y axes again.

Click a tag name in the legend below the plot to hide or show its curve. The legend shows names as
`name [unit]`.

When data is missing (disconnected, a failed read, or bad quality) the line breaks.

### Y-axis ranges

Each Y axis is either **Auto** or **fixed**. An Auto axis fits the visible data and follows it as it
moves. A fixed axis keeps the range you gave it, whatever the data does, so a level that moves
between 40 and 60 % stays in a stable frame (for example 0 to 100 %). Only the time axis scrolls.

To set a range:

- Right-click a Y axis, or open the **Y axes** button above the plot and choose **Left** or
  **Right**. The two submenus have the same items. **Right** is disabled while no plotted tag uses
  the right axis.
- **Set range...** asks for a minimum and a maximum, filled with the range now visible. OK is
  accepted only when the minimum is less than the maximum.
- **0 to 100** fixes the axis at 0 to 100, for a value in percent.
- **Auto** returns the axis to auto-scaling.

You can also use the mouse. The wheel over a Y axis zooms that axis around the value under the
pointer and fixes it at the new range. Shift + wheel over the plot does the same for both Y axes.
The right-button drag pans a fixed range too. Plain wheel over the plot still zooms the time axis.

**Fit Y** fits both axes to the visible data and sets both to Auto. **Run** keeps the fixed ranges.
Changing the tags does not change them either.

The ranges are saved in the project (see [Projects](#projects)), so they are back the next time you
open it.

## Cursors

Up to six vertical cursors, **C1** (red) to **C6**, mark times on the trend. **C1** and **C2** keep
their roles: the [Analysis](#analysis-step-response) panel uses them, and the Cursors panel compares
C1 with C2 by default. **C3** to **C6** are extra cursors for reading more times. Their colours are
green (C3), purple (C4), orange (C5) and brown (C6).

- **Place cursors** (toggle on the Trend): each click puts the next free cursor at that time. With no
  cursor placed, or with only C1 or C2, the clicks place C1 and then C2, and placing stops. With C1
  and C2 both placed, one click adds the next free cursor (C3, then C4, up to C6) and placing stops.
  Press Esc, or click **Place cursors** again, to stop placing. When all six are placed, placing does
  nothing.
- **Move a cursor**: press the left button within 5 pixels of a cursor line and drag. This works
  while zoomed or paused. When two lines are within 5 pixels, the higher-numbered one moves.
- **Remove a cursor**: use the remove button of that cursor in the [Cursors panel](#cursors-panel).
- **Clear cursors**: removes all the cursors.

Placing or moving a cursor pauses the trend, so the cursor stays where you put it.

### Cursors panel

- One line for each cursor, for example `C1  12.300 s`, with the name in the cursor's colour. Each
  line has a remove button (tooltip "Remove C1", and so on) that removes that cursor.
- The compared pair: two drop-down lists, the first and the second cursor, with C1 and C2 by
  default. If a cursor you chose is removed, the pair falls back to the two lowest existing cursors.
  Below them, `Δt = 3.500 s` is the time of the second cursor minus the time of the first, and
  `1/Δt = 0.2857 Hz`. Δt is negative when the second cursor is earlier, and 1/Δt is shown as a
  positive frequency. A dash (—) means the pair is incomplete, or Δt is 0 for 1/Δt.
- With no cursor, the panel says "No cursors. Use Place cursors on the Trend to place them."
- Table: one row per plotted tag, with one `Y@Cn` column for each cursor (in the cursor's colour),
  then `ΔY C1→C2` for the compared pair (the column is left out when the pair is incomplete). Each Y
  value is the last recorded sample at or before the cursor time. A dash means there is no such
  sample, or the sample was missing.
- The text readout (used by the graph image) lists the same values.

## Export

### Graph image

Export > Graph image... (Ctrl+E).

- **File**: type a name ending in `.png`, `.svg` or `.pdf`. Browse... adds the extension for you.
  Other extensions are rejected.
- **Width** and **Height**: 16..20000 px. The default is the current size of the plot.
- **Resolution**: 36..1200 dpi, default 96. It sets the PNG metadata and the SVG resolution, and
  the PDF page size is the pixel size divided by the resolution.
- **Title**: text drawn in bold above the plot. Empty (the default) means no title.
- **Include legend**: ticked by default. Unticked leaves the legend out of the image.
- **Include cursors**: available when a cursor is set. Unticked hides the cursor lines. The image
  draws all the cursors that are placed (up to C6).
- **Include cursor readout**: available when a cursor is set. Draws the Cursors panel text in a box.
  It is ticked by default.
- **Include Analysis results**: available when the Analysis panel has a valid result. Draws the
  analysis summary (K, L, T and the fit error, or Kv and L for an integrating process, or the closed-loop numbers when the Closed loop area is shown, or Ku and Pu when the Ultimate test area is shown; see [Analysis](#analysis-step-response)) in the same
  box, after the cursor text, separated by an empty line. It is ticked by default.
- **Readout position**: where the box goes. **Below the graph** is the default: the image grows by
  the height of the box, so nothing covers the curves. The other choices are **Top left**, **Top
  right**, **Bottom left** and **Bottom right**, which draw the box inside the plot, in that corner.
  The box is disabled when neither readout is included.

The choices (except the file name and the size) are remembered for the next export.

The image shows the plot as it is on screen, including the current zoom and pan.

### Data (CSV)

Export > Data (CSV)... (Ctrl+Shift+E).

- **Scope**: All recorded data (default), or Between cursors. Between cursors is available when
  both cursors are set. It includes rows whose time is between the two cursor times, inclusive.
- **Delimiter**: comma or semicolon. The default is semicolon when the Windows decimal separator is
  a comma, and comma otherwise. Your choice is remembered.
- **File**: default `trend.csv` in your Documents folder. `.csv` is added when missing.

The file has one column per tag that has recorded data, including tags with Plot unticked. The
header is `timestamp,elapsed_s,<name> [<unit>],...` (the unit part is omitted when empty).

- Encoding UTF-8, CRLF line endings.
- `timestamp` is local time with milliseconds and the UTC offset, for example
  `2026-10-09T14:03:12.250-04:00`.
- `elapsed_s` is seconds since the time base started, with 3 decimals.
- Values are the scaled values, with `.` as the decimal point. A missing sample is an empty cell.

### Lab report (PDF)

Export > Lab report (PDF)... makes a one-file PDF that a student can hand in. It is always enabled.
It reports on the Analysis area that is shown (Open loop, Closed loop or Ultimate test), so choose the
area and place the cursors first. A dialog asks what to put in it:

- **Students** (one or more names), **Group**, **Title** (the default is "Lab report") and **Comments**
  (free text; a blank line starts a new paragraph).
- Which sections to include. A section that the shown area does not have is disabled, and its tooltip
  says why.
- The page size, **Letter** or **A4**.

Press OK (**Export PDF...**), then give a file name. The default is the project name followed by
"lab report.pdf", in the folder of your last lab report (Documents the first time). The choices are
remembered for the next report, except the comments. If the graph cannot be drawn, the report says so
in place of the graph.

The report has, in this order:

- A header with the title, the students, the group, the date, the project name, the server (host, port
  and unit from the connection bar), the version of Modbus Control and the Analysis area.
- The comments.
- The **graph**: the Trend as the graph image export draws it, with the cursors, the analysis overlays
  and the readout box.
- The sections of the shown area: **Settings** (signals, cursors, method or test settings),
  **Results** (the results table), **Checks** (the warnings, or "No problems found."), **Tuning** (the tuning
  table, in the form chosen in the Controller group), and **Performance** (the measured and predicted
  table, Closed loop only) or **Kept results** (the kept steps, Open loop only).
- The **write log**: the writes sent to the device between C1 and C2, with the time, the tag, the value
  and the result. Without both cursors, it lists all the writes of the session. It shows what the
  student did during the test.

The page is portrait, with 15 mm margins, and the texts are in the language of the interface. A message
box shows an error, for example when the file cannot be written. On success the status bar says "Lab
report saved:" and the path.

## Analysis (step response)

The Analysis panel measures a response on the Trend plot, between the two cursors C1 and C2. It has three
areas. Two of them follow the cycle of three steps that tuning a loop usually is:

1. **Identify.** With the controller in manual, step the controller output and measure the process: its
   gain K, its dead time L and its time constant T. This is an *open-loop* test.
2. **Tune.** Turn K, L and T into PID settings with a tuning rule.
3. **Evaluate.** Put the controller in Auto with those settings, change the setpoint (or disturb the
   process) and measure how the loop behaves: overshoot, settling time, error. This is a *closed-loop*
   test. The panel can also predict this response from the model, so you can compare the prediction
   with what the loop really did.

The **Open loop** area covers steps 1 and 2. The **Closed loop** area covers step 3. The third area,
**Ultimate test**, is another way to do steps 1 and 2: instead of a step in manual, you bring the loop
to a steady oscillation (or let a relay do it) and tune from the ultimate gain and period. See
[Ultimate test](#ultimate-test). Switch between the areas with the **Open loop**, **Closed loop** and
**Ultimate test** buttons, below the Controller group. The panel keeps all its settings and results when
you switch, and the overlays on the Trend follow the area that is shown.

Open the panel with **View > Analysis**. It is the **Analysis** dock on the right side, tabbed with
**Cursors** and **Quick write**. Its controls are in numbered groups, one for each step. Three groups
are shared by both areas and sit at the top:

1. **Signals**: the process value, the controller output, the setpoint and the optional ranges.
2. **Cursors**: where C1 and C2 are, and **Find step**.
3. **Controller**: the form of the PID settings (it has no number).

Below them, the area you chose shows its own groups:

- **Open loop**: 3. **Model** (the method, the results, the model curve and the checks) and
  4. **Tuning** (the PID settings).
- **Closed loop**: 3. **Test** (the kind of test), 4. **Performance** (the measured numbers and their
  checks) and 5. **Prediction** (the response predicted from the model).
- **Ultimate test**: 3. **Test** (sustained oscillation or relay), 4. **Results** (Ku, Pu and their
  checks) and 5. **Tuning** (the PID settings).

The setpoint options and the setpoint table are in their own **Setpoints** tab, next to Analysis (see
[Setpoints and options](#setpoints-and-options)). Hover over any value to see how it was calculated
(see [Tooltips](#tooltips)).

The overlays are drawn on the Trend plot, and the graph image export includes them. The setpoint
markers and guide lines are shown in both areas. The model curve, the tangent and the compared model
curves are shown in the Open loop area. The settling band, the overshoot marker and the predicted
curves are shown in the Closed loop area. The markers on the peaks and the line of the period are
shown in the Ultimate test area.

### 1. Signals

- **Process value (PV)**: the measured signal that responds to the step, for example a temperature.
  Choose it in the list. It shows **Choose...** until you choose a tag. Choosing a PV also shows its
  setpoints (see [Setpoints and options](#setpoints-and-options)).
- **Controller output (CO)**: the signal that was stepped, for example a setpoint or a valve position.
  Its change between the cursors is **ΔCO**. Choose the CO tag in the list. To type the step yourself,
  choose **Typed ΔCO** and enter the step, in the output's units, in the box next to it. A typed ΔCO
  has no unit in the results.
- **Setpoint (SP)**: the setpoint of the control loop. Only the Closed loop area uses it. Choose the
  SP tag in the list, or choose **Typed** to enter the setpoints in the Closed loop area. The PV is not
  offered in this list.

Without a ΔCO the panel cannot compute K. L and T are still computed.

**Ranges for %/% gains** (optional). Type the **PV min** and **PV max** of the process value, and the
**CO min** and **CO max** of the controller output (default 0 and 100). The panel then also shows the
gains in percent of the ranges, **K (%/%)** and **Kp (%/%)**, and it can show the gain as a
proportional band (see [Controller](#controller)):

- K (%/%) = K × CO span / PV span, where the span is max − min.
- The PV range is used only when both PV boxes are filled in. An empty box means no range.
- A span of 0 counts as no range. This includes a range whose min and max are equal: it is ignored,
  and a project saved with such a range still opens.

Tags of type coil or discrete input are not offered in these lists.

### 2. Cursors

C1 and C2 are the first two cursors of the Trend (see [Cursors](#cursors)). The **C1 = …, C2 = …** line in
this group shows their times. A dash (—) means that cursor is not placed. Cursors C3 to C6 do not
take part in the analysis.

- **C1** goes just before the step, while the PV still has its starting value.
- **C2** goes after the PV has settled.

The hint line below the buttons tells you what is still missing:

- "Choose the process value (PV) in step 1." The PV is not chosen yet.
- "Place C1 just before the step and C2 after the PV has settled, or click Find step." A cursor is
  missing.
- Otherwise, the reason why there is no result, if there is one (for example "No change between C1
  and C2").

**Step test...** guides you through a new test. See [Guided step test](#guided-step-test).

**Find step** places C1 and C2 for you in a recording that already has a step. It needs a PV and a CO in step 1. When it is disabled, its
tooltip says what is missing. It looks at the visible time range of the Trend (the whole recording if
nothing is visible), so zoom or scroll to the step first. It then:

- finds the largest change of the controller output in that range. That change is the step;
- puts C1 5 s before the step, or halfway back to the previous change of the output when that is
  closer. C1 is never later than the last recorded sample of the output before the step, so with a
  slow poll period ΔCO between the cursors is the whole step;
- puts C2 after the PV has settled: at the settling time plus 20 % of the time the settling took.
  If the PV does not settle before the end of the range (for example because of noise), C2 goes to
  the end of the range, and the check **The PV is still moving at C2** appears. It disappears when
  you move a cursor yourself or change the PV or CO.

If no step is found, the hint line says "No step found in the controller output in the visible
range." Find step is a starting point. Check the cursors on the Trend afterwards. Find step looks for
a jump of the controller output, so it suits the Open loop area. For a closed-loop test, place the
cursors yourself (see [4. Performance](#4-performance)). In the Ultimate test area Find step is
disabled and the hint line says "Place C1 and C2 around at least three full oscillations."

#### Guided step test

**Step test...** (Open loop area) opens a strip that follows the test with you. It needs a connection, a PV
and a CO. It tells you what it sees, but you decide: it never writes without the usual confirmation, and
it never places C2 by itself.

1. **Prepare.** The strip says whether the PV is steady. If it is still moving, wait: the result will be
   better. Type the **New output** and click **Write the step...** If the CO is not writable, change the
   output on the controller instead; the strip sees the change.
2. **Watch.** C1 is placed just before the step. The strip shows how long the PV has been responding.
   After 60 s without any movement it suggests checking the loop and the size of the step.
3. **Place C2.** When the PV looks settled, the strip says so. Check the curve, then click **Place C2 here**.
   You may also click it earlier. For an [integrating process](#integrating-process) the PV never settles:
   the strip says when the ramp is long enough.
4. **Finish.** Read the results below. **Write the previous output back...** returns the output to its
   value before the test, and **New step test** starts another one.

**Stop** ends the test at any time and leaves the output where it is. The test also ends if the connection is
lost, or if you change the PV or the CO. A PV that was already drifting before the step can keep the strip
from ever saying that it looks settled. Use your own judgement then, and place C2 yourself.

### Controller

This group says which form your controller uses to write its PID settings. It has three lists:

- **Form**: **Ideal (ISA)**, **Series (interacting)** or **Parallel**.
- **Gain**: **Kp** or **PB (%)**, the proportional band.
- **Integral**: **Time** (Ti in s or min) or **Repeats/min**. It is disabled for Parallel, which always
  shows Ki.

The panel always calculates in the ideal (ISA) form, u = Kp (e + 1/Ti ∫e dt + Td de/dt), with Ti and Td
in seconds. This group only changes how the settings are shown (the tuning table in the Open loop
area, and the controller settings of the prediction in the Closed loop area). Choose what your
controller's faceplate shows, and you can type the values from the screen straight into it. With
r = 1 − 4 Td / Ti:

| Choice | Shown as | Conversion from the ideal form |
|---|---|---|
| Ideal (ISA) | Kp, Ti, Td | none |
| Series (interacting) | Kc', Ti', Td' | Kc' = Kp (1 + √r) / 2, Ti' = Ti (1 + √r) / 2, Td' = Ti (1 − √r) / 2 |
| Parallel | Kp, Ki, Kd | Ki = Kp / Ti, Kd = Kp · Td |
| **PB (%)** | the gain as a proportional band | PB = 100 / Kp(%/%), where Kp(%/%) = Kp × PV span / CO span |
| **Repeats/min** | the integral action as a rate | repeats per minute = 60 / Ti, with Ti in s |

- Without integral action (or without derivative action), Series is the same as Ideal. Series has no
  equivalent when Ti is less than 4 Td: the row then says "No series equivalent: Ti is less than 4 Td."
- PB needs both ranges (see [1. Signals](#1-signals)). A negative PB means a direct-acting controller.
- With Parallel, Ki and Kd are calculated with the gain in percent when you choose PB.

Every value in the tuning table has a tooltip that shows the conversion with the numbers. The choices
are saved in the project.

### Open loop

Use this area for a step test with the controller in manual: you step the controller output and the
PV responds on its own. Put C1 just before the step and C2 after the PV has settled. The area finds
K, L and T of a first-order model with dead time, and turns them into PID settings. For example, it
gives the values for Ziegler-Nichols open-loop tuning. For a process whose PV keeps ramping after the
step, such as a tank level with a pumped outlet, choose **Integrating** in **Process type**: see
[Integrating process](#integrating-process). Several steps can be kept and compared: see
[Kept results](#kept-results).

#### 3. Model

**Process type** is the first list of the group:

- **Self-regulating** (the default): the PV settles at a new level after a step of the controller
  output. The model is a first-order lag with a dead time (gain K, time constant T, dead time L).
  Everything below, up to the tuning rules, describes this type.
- **Integrating**: the PV keeps ramping after the step. The model is a ramp with a dead time. It has its
  own results, checks and rules: see [Integrating process](#integrating-process).

The choice is saved in the project. With Integrating, **Method**, **From %**, **To %** and **Compare
with:** are hidden, because there are no two points to find.

**Method** chooses the two points of the response that give L and T. Let ta and tb be the times at
which the PV reaches the two points a and b (as fractions). All times are measured from the step time
t_step, which is the time of the controller output's step.

| Method | Points (a / b) | T (time constant) | L (dead time) |
|---|---|---|---|
| 0 % / 63.2 % (two points) | 0 % / 63.2 % | T = t63.2 − t0 | L = t0 |
| Smith, the default | 28.3 % / 63.2 % | T = 1.5 (t63.2 − t28.3) | L = t63.2 − T |
| Sundaresan-Krishnaswamy | 35.3 % / 85.3 % | T = 0.67 (t85.3 − t35.3) | L = 1.3 t35.3 − 0.29 t85.3 |
| Tangent (steepest slope) | the steepest point of the response | T = ΔPV / slope | L = the time the tangent crosses y0, minus t_step |
| Custom | **From %** (a) and **To %** (b) | see below | see below |

For **Custom**:

- T = (tb − ta) / (ln(1 − a) − ln(1 − b))
- L = ta + T · ln(1 − a)

**From %** and **To %** are used only for Custom. They must satisfy a < b, and both must be below 100.
The two points do not have to be in the Setpoints list: the panel searches for their times anyway.

**Tangent (steepest slope)** is the classic reaction-curve construction, the one the Ziegler-Nichols
rules were designed for. The panel finds the point where the response rises fastest and draws the
tangent to the curve there. L is the time at which the tangent crosses the starting level y0, counted
from the step. T is the time the tangent needs to go from y0 to y100, which is ΔPV divided by the
slope. The tangent is drawn on the Trend as a dashed line from y0 to y100, with a small marker where it
touches the response. It is shown while the PV is plotted.

- The slope is measured on the smoothed signal, as a least-squares line over a window of the
  **Smoothing** width S (at least 5 samples). With the Tangent method, **From %** and **To %** show
  0 % and 100 % and are disabled.
- **T from the 63.2 % point** (shown only with the Tangent method) takes T from the time the PV needs to
  reach 63.2 %: T = t63.2 − t_step − L. The slope of a noisy curve is uncertain, and this variant
  does not use the slope for T. L stays the same.
- On noisy data the steepest point is a noise spike, and the tangent is too steep. If there is no
  smoothing and the noise before C1 is more than 2 % of ΔPV, a check says so (see Checks below).

**Which method?** The default is Smith. With a lower point of 0 %, L is the moment the PV first
leaves its starting value. A small lag after the true dead time, such as transmitter damping or the
valve stroke, bends the start of the curve but does not delay its first movement. It ends up in T,
and L comes out too short. The first movement is also found in the measurement noise, so L changes
with where C1 is placed. Rules that divide by L (Ziegler-Nichols, Cohen-Coon) then give a Kp that can
be higher than the stability limit of the loop. Smith uses two points on the rising part of the
curve, so it is not affected. Ziegler-Nichols was designed around the dead time of the tangent line,
which includes those lags.

Use 0 % / 63.2 % when the response is clean and has little noise, and the process is a true
first-order one with a dead time and nothing else. When the method has a 0 % lower point (0 % / 63.2 %, or Custom
starting at 0 %) and the rule is Ziegler-Nichols or Cohen-Coon, the panel adds a check (see Checks
below). Use Tangent to follow the textbook construction, with a clean response or some smoothing.

**Results** (the table in this group):

| Row | Meaning |
|---|---|
| y0 | The PV level at C1 (0 %). |
| y100 | The PV level at C2 (100 %). |
| ΔPV | y100 − y0: how much the PV moved. |
| ΔCO | The change of the controller output between the cursors, or the typed value. |
| K | The process gain, K = ΔPV / ΔCO, in the PV unit per CO unit, for example `°C/%`. |
| K (%/%) | The gain in percent of the ranges. Shown only when both ranges are set. |
| L (s) | The dead time: the delay before the PV starts to respond. |
| T (s) | The time constant: how fast the PV follows after the dead time. |
| L/T | The controllability ratio. Below 0.3 is easy to control. Above 1, the dead time dominates. |
| Fit error | How far the model is from the measured PV, as an RMS value in the PV unit and as a percentage of ΔPV, with a word: **Good**, **Acceptable** or **Poor**. |

The fit error is Good below 3 %, Acceptable below 8 %, and Poor otherwise. A small fit error means the
first-order model with dead time describes the response well.

A value that cannot be computed shows "—".

**Show model curve** (off by default) draws the fitted model over the response: a dashed line, from
C1 to C2. It stays at the 0 % level until the step time plus L, and then rises towards 100 % with the
time constant T. Compare it with the measured curve. If they lie on top of each other, the model
describes the process well. Its colour is black by default. Click the colour button next to the
option to choose another colour. The option and the colour are saved in the project.

**Compare with:** shows what the other methods would give for the same cursors, so you can see how
much L and T depend on the method. Tick **0 % / 63.2 %**, **Smith**, **Sundaresan** or **Tangent**
(the box of the selected method is hidden: it is never compared with itself). A **Compare** table
appears under the results with one row for each method: **L (s)**, **T (s)** and **Fit error**. The
selected method comes first, marked "(used for tuning)". Hover over a value to see how that method
got it. Each compared method also draws its model curve on the Trend, with a different dash pattern
(dotted, dash-dotted, and so on), the same colour as the model curve. Only the selected method drives
the tuning. **Copy results** includes the table while it is shown.

**Checks.** Below the results the panel lists the checks that apply, each with a warning icon. The
list is hidden when there are no checks. Each message and what to do:

| Message | What to do |
|---|---|
| "K can't be computed: choose the controller output (CO) or type ΔCO in step 1." | Choose the CO tag, or choose **Typed ΔCO** and type the step. |
| "The controller output (CO) does not change between the cursors: K can't be computed. Move the cursors around the step." | A CO tag is chosen, but it has the same value at C1 and C2. Place C1 before the step and C2 after it, or use **Find step**. |
| "L and T can't be computed: the PV does not reach both model points (a % and b %) between the cursors." | The PV does not get past both levels before C2. Move C2 later, after the PV has risen past the second level, or choose another method. |
| "The PV is still moving at C2: move C2 later." | Move C2 later, until the PV is flat. |
| "The step is small compared with the noise: the results are uncertain." | Use a bigger step, or set **Reference** to **Mean before cursor** for a noisy signal. |
| "L is negative: C1 is after the start of the response. Move C1 before the step." | Move C1 earlier, to before the step. Or use **Find step**. |
| "L/T > 1: dead time dominates. Ziegler-Nichols and Cohen-Coon will be aggressive; prefer IMC / lambda or SIMC." | Choose **IMC / lambda** or **SIMC** in the Tuning group. |
| "L is taken at the first movement of the PV, so lags such as transmitter damping are counted in T and L is short. Ziegler-Nichols and Cohen-Coon then give a Kp that is too high: choose the Smith method, or IMC / lambda or SIMC." | Shown when the model's lower point is 0 % and the rule is Ziegler-Nichols or Cohen-Coon. Choose the **Smith** method, or choose **IMC / lambda** or **SIMC**. See Which method? above. |
| "The tangent is taken on noisy data, so its slope is uncertain. Set a smoothing S, or choose the Smith method." | Shown with the Tangent method when there is no smoothing and the noise is more than 2 % of ΔPV. Set **Smoothing** in the Setpoints tab, tick **T from the 63.2 % point**, or choose the **Smith** method. |
| "The model does not fit the response well (fit error > 8 %)." | Check that the cursors frame the step and that the model curve follows the PV. The response may not be first order, so K, L and T are rough. |
| "The PV is still ramping at C2: is this an integrating process? Choose Integrating in Process type." | Shown (with **The PV is still moving at C2**) when the PV is still rising at the same rate at the end as at its fastest. Choose **Integrating** in **Process type**, or move C2 later if the PV has not finished its rise. |
| "The controller output changes after the step: the loop looks closed. Put the controller in manual for an open-loop test, or use the Closed loop area." | The CO tag moved by itself while the PV was responding (by more than 10 % of ΔCO), so the controller was acting. Repeat the test with the controller in manual, or switch to the **Closed loop** area to measure this response. |

#### 4. Tuning

The tuning calculator turns K, L and T into P, PI and PID settings. Choose a rule in **Rule**. The
table shows one row for each controller type. With r = L / T, the rules are:

| Rule | Controller | Kp | Ti (s) | Td (s) |
|---|---|---|---|---|
| Ziegler-Nichols (open loop) | P | T / (K · L) | — | — |
| | PI | 0.9 · T / (K · L) | L / 0.3 (about 3.33 · L) | — |
| | PID | 1.2 · T / (K · L) | 2 · L | 0.5 · L |
| Cohen-Coon | P | (T / (K · L)) · (1 + r / 3) | — | — |
| | PI | (T / (K · L)) · (0.9 + r / 12) | L · (30 + 3r) / (9 + 20r) | — |
| | PID | (T / (K · L)) · (4/3 + r / 4) | L · (32 + 6r) / (13 + 8r) | 4 · L / (11 + 2r) |
| IMC / lambda | P | not defined | — | — |
| | PI | T / (K · (λ + L)) | T | — |
| | PID | (T + L/2) / (K · (λ + L/2)) | T + L/2 | T · L / (2T + L) |
| SIMC | P | T / (K · (λ + L)) | — | — |
| | PI | T / (K · (λ + L)) | min(T, 4 · (λ + L)) | — |
| | PID | not defined | not defined | not defined |

- **λ** (lambda) is the closed-loop time constant of IMC / lambda and SIMC, in seconds. A larger λ
  gives a slower, gentler controller. Enter 0, which is shown as **Auto (= L)**, to use λ = L. The box
  is enabled only for IMC / lambda and SIMC.
- The table above is in the ideal form. The table in the panel follows the **Controller** group: the
  column headers and the values change with the form, the gain unit and the integral unit. For example
  with Series the columns are Kc', Ti' and Td'. With Parallel they are Kp, Ki and Kd. With **PB (%)**
  the gain column is the proportional band. With **Repeats/min** the integral column is 60 / Ti. The
  **Kp (%/%)** column is shown only for the Ideal form with Kp, because PB is already a percentage.
  A row that cannot be written in the chosen form shows the reason across the row, for example when
  Series has no equivalent (Ti less than 4 Td) or when PB lacks a range. Hover over a value to see the
  rule's formula first, then the conversion with the numbers.
- The Ti and Td values are in seconds. Tick **Ti, Td in minutes** to show them in minutes (and Ki in
  1/min, Kd in min). The calculation is the same.
- The note under the table gives the form, for example for the ideal form:
  u = Kp (e + 1/Ti ∫e dt + Td de/dt). For Series and Parallel it adds "Converted from the ideal form."
- Kp is in the CO unit per PV unit. If K is negative (the PV falls when the output rises), Kp is
  negative too. The note then says "K is negative: the controller must be direct acting (Kp is shown
  negative)."
- The table is empty while K, L or T is missing, or while L is zero or negative. Fix the results above
  first. "not defined" means that the rule gives no setting for that controller.

The rules are a starting point. Test the controller on the process before you rely on the values. The
Closed loop area helps you do this: see [5. Prediction](#5-prediction).

#### Integrating process

An integrating process has no steady level of its own. A tank with a pumped outlet is the example: the
outlet flow does not depend on the level, so when the inflow differs from it the level ramps up or down
until the tank is full or empty. After a step of the controller output the PV does not settle, it
ramps at a new slope. Choose **Integrating** in **Process type** (group **3. Model**) to measure it.

The model is a ramp with a dead time: two straight lines. Before the step the PV follows a line with
the slope before. After the step it follows a line with the slope after, which starts L seconds after
the step. L is the time from the step to the point where the two lines meet.

- **Step time.** With a CO tag, the step is the first jump of the controller output between the
  cursors that is at least half of the largest jump. Moves in the same direction that follow it (a
  step that takes several samples, for example a rate-limited output) count as one step, and ΔCO is
  the whole move. A jump that does not stand out from the noise of the output is not a step. Without
  a CO tag (**Typed ΔCO**), the step is at C1.
- **Pulse (bump) test.** The controller output steps and comes back to its first value (within 20 % of
  the first jump). The panel recognises it and measures the slope after on the part before the output
  comes back. The tooltips of the slope after and of Kv say that the test is a pulse. A pulse is the way
  to measure an integrating process without letting the level run away: the PV ends at a new level and
  stays there. ΔCO is the first jump.
- **Cursors.** Put C1 a little before the step, while the PV is steady (or ramping at a constant rate),
  and C2 after the ramp is well established, or after the output has come back for a pulse. The slope
  after is measured on the last 40 % of the time between the step and the end (the end is C2, or the
  moment the output comes back for a pulse). That part must be on the straight ramp. The slope before is
  measured between C1 and the step, on at least 3 samples. With fewer samples, it counts as 0 (a
  balanced start).

The results table has these rows:

| Row | Meaning |
|---|---|
| Slope before | The rate of the PV before the step, in the PV unit per second. Near 0 for a balanced start. |
| Slope after | The rate of the PV after the step. |
| ΔCO | The first change of the controller output, or the typed value. |
| Kv | The integrating gain, Kv = (slope after − slope before) / ΔCO, in the PV unit per second per CO unit, for example `%/s/%`. |
| Kv (%/s/%) | The same in percent of the ranges. Shown only when both ranges are set. |
| L | The dead time, in seconds. |
| Fit error | How far the ramp model is from the measured PV, from C1 to the end, as an RMS value and as a percentage of the PV change after the step, with the same words as before (**Good**, **Acceptable**, **Poor**). |

Hover over a value to see how it was calculated, with the numbers of this result. **Show model curve**
draws the ramp model over the PV.

**Checks.** These are the checks of an integrating result:

| Message | What to do |
|---|---|
| "Kv can't be computed: choose the controller output (CO) or type ΔCO in step 1." | Choose the CO tag, or choose **Typed ΔCO** and type the step. |
| "The controller output (CO) does not change between the cursors: Kv can't be computed. Move the cursors around the step." | Place C1 before the step and C2 after it. |
| "L can't be computed: the PV ramps with the same slope before and after the step. Move the cursors around the step." | The two lines are parallel: the step did not change the slope, or it is outside the cursors. |
| "L is negative: C1 is after the start of the response. Move C1 before the step." | Move C1 earlier. |
| "The PV levels off after the step: is this a self-regulating process? Choose Self-regulating in Process type." | Shown for a plain step when the PV slope at the end is less than 30 % of its largest slope. Choose **Self-regulating**. |
| "The PV was already ramping before the step: the model takes it into account, but a balanced start gives a better Kv." | Information only. Start the step with OUT at the value that holds the level, if you can. |
| "The model does not fit the response well (fit error > 8 %)." | Check the cursors and the model curve. |

**Tuning.** The **Tuning** group gives the settings from Kv and L (there is no time constant). With
lam = λ, the rules for an integrating process are:

| Rule | Controller | Kp | Ti (s) | Td (s) |
|---|---|---|---|---|
| Ziegler-Nichols (open loop) | P | 1 / (Kv · L) | — | — |
| | PI | 0.9 / (Kv · L) | L / 0.3 | — |
| | PID | 1.2 / (Kv · L) | 2 · L | 0.5 · L |
| Cohen-Coon | P, PI, PID | not defined | not defined | not defined |
| IMC / lambda (λ is the arrest time) | P | 1 / (Kv · (λ + L)) | — | — |
| | PI | (2 · λ + L) / (Kv · (λ + L)²) | 2 · λ + L | — |
| | PID | not defined | not defined | not defined |
| SIMC | P | 1 / (Kv · (λ + L)) | — | — |
| | PI | 1 / (Kv · (λ + L)) | 4 · (λ + L) | — |
| | PID | not defined | not defined | not defined |

- λ works as before: enter 0 (**Auto (= L)**) to use λ = L. For an integrating process it is the time
  in which the controller arrests a disturbance. A larger λ gives a gentler controller.
- Cohen-Coon was derived for self-regulating processes, so its rows say "not defined for an integrating
  process". Choose another rule.
- A PI controller on an integrating process overshoots a setpoint step by a large amount, even when it
  rejects disturbances well. This is normal. A larger λ lowers the overshoot.
- If Kv is negative, Kp is negative too, and the note says "Kv is negative: the controller must be
  direct acting (Kp is shown negative)."
- The Controller group, the tooltips and **Copy results** work as for a self-regulating process.

The Closed loop area can predict the response with an integrating model: see
[5. Prediction](#5-prediction).

#### Kept results

A process is rarely linear. The gain at one level of the PV is not the gain at another, and a valve
with hysteresis gives a different gain going up than going down. The **Kept results** group, under
**4. Tuning**, lets you do several steps (at different operating points, up and down) and compare them.

- **Keep this result** adds the current result to the table. It is enabled when the result is valid
  with K (or Kv), L and, for a self-regulating process, T. Otherwise its tooltip says what is missing
  ("Needs a valid result with K, L and T." or "Needs a valid result with Kv and L."). At most 50
  results can be kept: at the limit the button is disabled and says "The maximum of 50 kept results
  is reached: remove one first."
- Each kept result is a row of the table, labelled **Step 1**, **Step 2**, and so on. Double-click the
  **Label** to rename it. The columns are **Label**, **Type** (Self-regulating or Integrating),
  **PV at start** (the operating point: the PV level at C1 for a self-regulating result, and the level at
  the time of the step, from the line before the step, for an integrating result), **ΔCO**, **K or Kv**, **L (s)**, **T (s)**
  and **Fit**.
- The units shown in the table are those of the current PV and CO.
- **Remove** deletes the selected rows. The kept results are saved in the project, so you can close the
  program and compare later. **Copy results** includes the table.

When at least two kept results have the same type, a small plot appears. It shows the gain (K or Kv)
against the PV at start, one symbol for each result. A filled symbol is a step up and a hollow symbol is
a step down. A flat line means that the process is linear. The checks below the table say what the plot
shows:

| Message | What to do |
|---|---|
| "K varies by more than 20 % with the operating point: the process is not linear. Tune at the operating point with the highest K (the safest)." | The largest gain is more than 1.2 times the smallest. Tune for the operating point with the highest gain: it is the one where the loop is the closest to unstable. For an integrating process the message says Kv. |
| "Steps up and down give different gains: valve hysteresis or stiction?" | A step up and a step down made at nearly the same level (within 10 % of the PV range of the kept results) differ in gain by more than 20 %. Check the valve. |

Results of different types are not compared with each other.

### Closed loop

Use this area to evaluate a loop that is in Auto. Record the response of the PV (and, if you can, of the
controller output) to a setpoint change or to a disturbance, and put C1 at the start of it and C2 after
the PV has settled. The area measures how good the control is. It does not need a model to do so.
The model is only for the prediction.

#### 3. Test

- **Test**: **Setpoint step** (the setpoint changed and the PV follows it) or **Disturbance** (the
  setpoint stays constant and the PV comes back after a load change, for example when a valve is
  opened).
- **SP before** and **SP after**: the setpoints, when the SP in step 1 is **Typed**. With **Setpoint
  step**, the panel puts the step at C1: the SP is *SP before* at C1 and *SP after* from then on. With
  **Disturbance** there is only one box, **Setpoint**. When an SP tag is chosen, these boxes are hidden
  and the panel reads the setpoint from the tag. It takes the moment the SP crosses the middle of its
  change as the time of the step.
- **Settling band**: **2 %** or **5 %**. The PV counts as settled once it stays within this band
  around the final setpoint. The band is a percentage of the setpoint step, or of the maximum
  deviation for a disturbance. A narrower band gives a longer settling time.

Place **C1** at the setpoint change (or just before the disturbance) and **C2** after the PV has
settled. The hint line says what is missing. Choose the PV in step 1. Choose the CO there too if you
want the rows about the output.

#### 4. Performance

The table has a **Quantity** column and a **Measured** column. With the prediction shown it also has a
**Predicted** column. A value that cannot be found shows "—". Times are counted from the setpoint
change (from C1 for a disturbance). With **e** = SP − PV, the rows are:

| Row | Meaning |
|---|---|
| SP before, SP after | The setpoint before and after the step (Setpoint step). |
| Setpoint | The constant setpoint (Disturbance). |
| Overshoot | How far the PV goes past the new setpoint, in the PV unit and as a percentage of the step. Zero or "—" when it does not. |
| Peak time | The time of that peak. |
| Rise time (10-90 %) | The time the PV needs to go from 10 % to 90 % of the step: how fast the loop reacts. |
| Max deviation | The largest distance between the setpoint and the PV after the disturbance (Disturbance). |
| Time of max deviation | The time of that largest distance (Disturbance). |
| Settling time (2 % band) | The time after which the PV stays inside the band. The band is 2 % (or 5 %) of the step, or of the maximum deviation. "—" when the PV is still outside the band at C2. |
| Decay ratio | The size of the second peak of the error divided by the first: how fast the oscillation dies out. 0.25 is a quarter-amplitude decay. The smaller, the better damped. "—" when there are fewer than two peaks above the band. |
| Period | The time between those two peaks: the period of the oscillation. |
| Steady-state error | What is left between the setpoint and the PV at the end: SP minus the mean PV over the last 10 % of the test. A controller with integral action brings it to about 0. |
| IAE | The integral of the absolute error, ∫\|e\| dt: the area between SP and PV. Smaller is better. Compare tunings on the same test. |
| ISE | The integral of the squared error, ∫e² dt. Like IAE, but large errors count much more, so it punishes big overshoots. |
| ITAE | The time-weighted absolute error, ∫t \|e\| dt. An error counts more the later it happens, so it favours a quick return to the setpoint. |
| Output min, Output max | The lowest and the highest controller output during the test. Only with a CO tag. |
| Output travel | The total distance the controller output moved. Less travel means less wear on the valve. Only with a CO tag. |

There is no single best row. Overshoot and settling time say how the response looks. IAE, ISE and
ITAE put the whole response in one number. Output travel and the output range say what it costs the
actuator. Hover over any value to see its definition with this result's numbers.

On the Trend (while the Closed loop area is shown) the panel draws the settling band and a marker at the
overshoot (or at the maximum deviation).

**Checks.** The list below the table shows the checks that apply:

| Message | What to do |
|---|---|
| "The setpoint does not change between the cursors: choose Disturbance, or move the cursors around the setpoint change." | Move C1 before the setpoint change and C2 after it, or choose **Disturbance** if the setpoint stays constant. |
| "The setpoint changes between the cursors: choose Setpoint step." | You chose Disturbance, but the SP tag moves. Choose **Setpoint step**, or move the cursors to a part where the setpoint is constant. |
| "The PV is still outside the settling band at C2: move C2 later." | Move C2 later, until the PV is inside the band. Without this, there is no settling time. |
| "The output reached its limit: the response shows the limits of the valve, not only the tuning." | The controller output touched its range limits (CO min and CO max in step 1). Use a smaller step, or do not use this response to judge the tuning. |
| "Choose the controller output (CO) in step 1 to see the output rows." | Choose the CO tag to fill in Output min, Output max and Output travel. |

#### 5. Prediction

Before you run a test on the real loop, the panel can predict the response from the process model and
the controller settings. After the test, you compare the prediction with what happened. The prediction
simulates the model of the process (first order with dead time, or a ramp with dead time for an
integrating process) with a PID controller in the ideal form. It starts from the PV and the controller output at the start of the test. The controller output is
limited to the CO range. There is no noise, no valve stroke and no
transmitter damping.

- **Predict from the open-loop model**: tick it to show the prediction. The **Predicted** column
  appears in the performance table, and the predicted PV and output are drawn as dashed curves on the
  Trend.
- **Model**: the line shows the K, L and T that the prediction uses and where they come from. The
  model is saved with the project. It is filled in for you from the open-loop result, the first time
  the Open loop area has a valid K, L and T. After that it stays as it is, so you can move the cursors
  to the closed-loop test without losing it. To take another model:
  - click **Use the open-loop model** to copy K, L and T from the open-loop result of the current
    cursors (the button is enabled while that result is valid), or
  - type **K**, **L (s)** and **T (s)** yourself, for example from a lab handout or another tool.
    L must be 0 or more, and T more than 0.

  When **Process type** in the Open loop area is **Integrating**, the model is an integrating one:
  the line reads "Model: Kv = ..., L = ... s", the box is labelled **Kv** (in the PV unit per second
  per CO unit), and there is no T. **Use the open-loop model** then copies Kv and L of the integrating
  result. The prediction takes the controller output at the start of the test as the one that holds
  the PV still, so start the test with the loop balanced. The **Load step** has the same meaning as
  before: a change at the process input, in CO units.

  Without a model the line says "No model yet: do the open-loop step test first (Open loop area), or
  type one." and there is no prediction.
- **Controller settings**: the gain, integral and derivative of the controller you want to predict,
  in the form chosen in the **Controller** group (for example Kp, Ti and Td, or PB and Repeats/min).
  **Off** means no integral (or derivative) action. Hover over a box to see the conversion to the
  ideal form.
- **Take tuning**: choose P, PI or PID in the list and click **Use** to copy the settings of the
  Open loop area's tuning rule, computed from the model, into the boxes above. This predicts what the
  rule would do before you try it. PI is the default choice.
- **Load step (CO units)**: shown for **Disturbance** only. The size of the load change, seen as a
  change at the process input, in controller-output units. A positive value acts like a higher output.
  A load that takes something away from the process, such as a bigger outlet, is a negative load step.

The **Predicted** column has the same rows as **Measured**. Comparing the two columns shows how well
the model describes the loop. They differ when the process is not first order or not linear, or when
there are lags that the model does not have. The difference is larger for aggressive tunings.

### Ultimate test

Use this area to tune from the **ultimate gain** Ku and the **ultimate period** Pu. Ku is the controller
gain at which the loop oscillates steadily, and Pu is the period of that oscillation. From these two
numbers the closed-loop rules (Ziegler-Nichols and others) give PID settings. There is no step to
measure and no model: you record the oscillation, and put C1 and C2 around at least three full
cycles of it, in a part where the amplitude is steady. In **1. Signals**, choose the PV and, for the
relay test, the CO.

#### 3. Test

**Test** has two choices:

- **Sustained oscillation**: the controller is P-only (no integral, no derivative) and you raised its
  gain, a little at a time, until the PV oscillates with a steady amplitude. Ku is that gain. Type it in
  **Gain in use** (the label follows the **Controller** group, for example **Gain in use (Kp)**). It is
  the gain that you set in the controller, in the form that the group shows. Pu is measured on the PV.
  This test drives the loop to the limit of stability: use small steps of gain, and watch the output
  limits.
- **Relay test**: an on-off output replaces the controller. It switches the output to its bias plus
  **d** when the PV is below the setpoint (minus the hysteresis), and to the bias minus d when the PV
  is above the setpoint (plus the hysteresis). The loop then oscillates by itself, with a small amplitude
  and no risk of going unstable. **Relay amplitude d** is the swing of the output, in CO units. Leave it
  at **From the CO** to take it from the CO tag: half of the CO's maximum minus minimum between the
  cursors. Or type it. **Hysteresis h** is the dead band of the relay switch, in the PV unit (0 for
  none). Type the value that your relay uses: it enters the formula for Ku.

The Loop Simulator has a relay test on its faceplate: see [The relay test](LOOP_SIMULATOR.md#the-relay-test).

#### 4. Results

The PV peaks are found on the raw signal. A maximum counts once the signal has fallen below it by more
than the larger of 5 % of the PV swing between the cursors and three times the noise, but never more
than 30 % of that swing. A minimum is the same the other way. The rows are:

| Row | Meaning |
|---|---|
| Ku | The ultimate gain, in the CO unit per PV unit. Sustained oscillation: the gain in use. Relay: Ku = 4 d / (π a). With a hysteresis h smaller than a: Ku = 4 d / (π √(a² − h²)). |
| Ku (%/%) | The same in percent of the ranges. Shown only when both ranges are set. |
| Pu | The ultimate period: the mean of the times between consecutive maxima and between consecutive minima. |
| Cycles | The number of full cycles between the cursors (the number of maxima minus 1). At least 3 are needed. |
| Amplitude a | Half of the mean peak-to-peak swing of the PV. |
| Amplitude trend | **Sustained**, **Growing** or **Decaying**, with the ratio last / first peak-to-peak swing. Sustained means a ratio between 0.85 and 1.15. |
| Relay amplitude d | The d that was used. Relay test only. |

Hover over a value to see the formula with the numbers. On the Trend, a marker is drawn on every
maximum and minimum, and a dashed line joins the first and the last maximum, labelled "Pu = 41.2 s" for
example.

**The relay estimate of Ku is approximate.** The formula uses the first harmonic of the oscillation (the
describing function). The PV of a lag-dominant process, a tank level for example, is close to a
triangle, not to a sine wave, so the estimate of Ku comes out low: typically 10 to 20 % below the gain
that really makes the loop oscillate, and sometimes more. This is on the safe side: settings made from
it are a little gentler than the rules intend. Use them as a starting point, and compare Ku and Pu with
a sustained-oscillation test if you need more accuracy.

**Checks.** The list below the results:

| Message | What to do |
|---|---|
| "Fewer than three full cycles between the cursors: Pu is uncertain. Move the cursors to include more cycles." | Record more cycles, or move the cursors. |
| "The amplitude is growing: the gain in use is above Ku. Lower the gain a little: Ku is reached when the amplitude stays constant." | Sustained oscillation: lower the gain. |
| "The amplitude is decaying: the gain in use is below Ku. Raise the gain a little: Ku is reached when the amplitude stays constant." | Sustained oscillation: raise the gain. |
| "The amplitude is growing (or decaying) between the cursors: the relay oscillation has not settled yet, so Ku is uncertain. Move the cursors to the part where the amplitude stays constant." | Relay test: leave out the first cycles. |
| "The controller output reached the limit of its range: the oscillation is clipped, so Ku and Pu are not reliable. Use a smaller relay amplitude or a lower gain." | Use a smaller d, or a lower gain. |
| "The PV spends much more time on one side of its mean than on the other: the oscillation is not symmetric. This can come from an offset in the output or from a non-linear valve, and Ku is less reliable." | The PV is above its mean for less than 40 % or more than 60 % of the cycle. Use a bias that holds the PV near the setpoint. |
| "Ku can't be computed: the relay amplitude d is unknown. Choose the controller output (CO) tag in step 1 (it must move between the cursors), or type d." | Relay test without a d: no CO tag, or a CO tag that does not move between the cursors. |
| "The hysteresis h is not smaller than the amplitude of the PV: it does not match this oscillation, so Ku is computed without it and comes out low. Check the value of h that your relay uses." | The typed **Hysteresis h** is at least the amplitude a. Ku is then 4 d / (π a). Type the h that the relay really uses. |

The amplitude check applies when the last swing differs from the first by more than 15 %.

#### 5. Tuning

Choose a rule in **Rule**. The table has a row for each controller type and follows the **Controller**
group, like the tuning table of the Open loop area. A row that the rule does not define says "not
defined". The rules, in the ideal form, are:

| Rule | Controller | Kp | Ti (s) | Td (s) |
|---|---|---|---|---|
| Ziegler-Nichols (closed loop) | P | 0.5 · Ku | — | — |
| | PI | 0.45 · Ku | Pu / 1.2 | — |
| | PID | 0.6 · Ku | Pu / 2 | Pu / 8 |
| Tyreus-Luyben | P | not defined | — | — |
| | PI | Ku / 3.2 | 2.2 · Pu | — |
| | PID | Ku / 2.2 | 2.2 · Pu | Pu / 6.3 |
| Some overshoot | PID only | 0.33 · Ku | Pu / 2 | Pu / 3 |
| No overshoot | PID only | 0.2 · Ku | Pu / 2 | Pu / 3 |

Ku is always positive here, so Kp is shown positive. For a direct-acting loop (the PV falls when the
output rises), set the controller's action to direct and use these values as they are.

Ziegler-Nichols is the classic rule, and a lively one: it aims at a quarter-amplitude decay, so
expect a large overshoot. Tyreus-Luyben, Some overshoot and No overshoot are gentler. Test the settings
on the loop with the **Closed loop** area before you rely on them.

**Copy results** copies the results and tuning tables of this area. **Export > Analysis results (CSV)...**
and the CSV button of the panel cover the open-loop results only. With **Include Analysis results**
ticked, the graph image shows a line such as "Ultimate test (relay): Ku = 5.43 %/%, Pu = 19.2 s, 4 cycles,
amplitude sustained".

### Setpoints and options

These options are in the **Setpoints** dock, a tab next to **Analysis** on the right side (View >
Setpoints).

- **Show setpoints on**: tick the PV and the other plotted tags whose setpoints you want to see. The
  panel finds their setpoint times too. Each ticked tag gets markers on the Trend, guide lines and
  rows in the setpoint table. The list is saved in the project. A tag that is not plotted on the
  Trend shows no markers, guide lines, model curve or rows, even when it is ticked. An unplotted PV
  is still analysed (results and tuning), and an unplotted tag other than the PV is not analysed at
  all, so the exported results match what the panel shows.
- **Reference**: how the 0 % and 100 % levels are taken.
  - **Value at cursor** (default): the recorded value at the cursor, interpolated between the two
    samples around it.
  - **Mean before cursor**: the mean of the recorded values in the window **W** seconds before the
    cursor (0.1 to 3600 s, default 1 s). Use it when the signal is noisy.
- **Smoothing** S (**Off** by default, up to 3600 s): a centred moving average of width S, applied to
  the samples between the cursors before the setpoint times are searched. The levels are not smoothed.

  Smoothing has a bias. A centred average starts to rise up to S/2 before the real response, so the
  0 % time comes out early by up to S/2, and L comes out too small. With smoothing on, use a model
  **From %** above 0 (for example 10), or keep S small compared with L.
- **Setpoints (%)**: the percentages of the step whose times are found. The default is 0 %, 28.3 % and
  63.2 %. Type a value from 0 to 100 (two decimals; the box starts at 50)
  and click **Add**. Select an entry and click **Remove**. The list stays sorted, has no duplicates and
  holds at most 20 values.
- **Show time and value on plot labels**: adds two lines to each setpoint label on the plot: the time
  (t = 15.512 s) and the target value with its unit (y = 56.32 °C).
- **Guide lines** (on by default): for every found setpoint, a dashed line from its marker straight
  down to the bottom of the plot, and one straight left to the Y axis. They show the time and the level
  of each setpoint. They follow zoom and pan, and they are included in the graph image.
- **Setpoint table**: one row for each checked tag and each setpoint, with these columns:

| Column | Meaning |
|---|---|
| Tag | Colour swatch and name [unit]. |
| % | The setpoint. |
| Target | The level of the setpoint: y0 + % × ΔPV. |
| Measured | The recorded (unsmoothed) value at the found time. |
| Time (s) | The found time. "—" when it is not found between the cursors. |
| t − C1 (s) | The found time minus the time of the earlier cursor. |

Each found setpoint is marked on the Trend with a cross at its time and level, in the tag's colour,
with a label such as "63.2 %". The label is drawn in a white box with a border in the tag's colour, so
it stays readable where it crosses a curve.

#### How the times are found

For each setpoint, the recorded samples between the cursors are searched as follows:

1. The 50 % point is found first: the first sample that has reached the 50 % level, counted from the
   starting value. This is the anchor.
2. For a setpoint of 50 % or more, the search runs forwards from the anchor to the first sample that
   has reached the setpoint level.
3. For a setpoint below 50 %, the search runs backwards from the anchor to the last sample that is
   still on the starting side of the setpoint level.
4. The time is interpolated linearly between the two samples on either side of the level.

Missing samples are skipped. When the level is never reached, the time shows "—".

The search never leaves the cursors: it ends at C2 with the 100 % level, and 100 % is never after C2.
The 0 % setpoint is always at C1: its time is C1, its level is y0, and t − C1 is 0. This holds even
when the signal crosses y0 later, for example a periodic signal or **Mean before cursor**. The other
setpoints are found as described above.

The model points are searched in the same way, even when they are not in the Setpoints list.

### Tooltips

Every value in the results, tuning, performance and setpoint tables has a tooltip. It explains the value
in three parts:

1. the name of the value and what it means;
2. the general formula;
3. the same formula with this result's numbers, and the value.

For example, the K tooltip reads: "K, process gain: change of the PV per unit of controller output,
once settled. K = ΔPV / ΔCO, K = 12.5 / 10 = 1.25 °C/%." The tooltips for L and T show the formula of
the chosen method with the crossing times (for Tangent, the construction of the tangent). The tooltips
of the tuning values show the rule's formula with K, L, T and λ filled in, then the conversion to the
controller's form. The tooltips of the performance table give the definition of each row with the
numbers of the test, and those of the **Predicted** column say that the value comes from the simulation
of the model. Numbers in the tooltips have 4 significant digits.

### Copy results and export

- **Copy results** (the button at the top of the panel) copies the tables of the area that is shown,
  with a blank line between them.
  - **Open loop**: the results table, the **Compare** table (while it is shown), the tuning table, the
    **Kept results** table (when it has rows) and the setpoint table. The tuning rows start with the controller type (P, PI or PID), and their
    columns follow the **Controller** group. Without a valid result, the button is still enabled when
    the **Kept results** table has rows, and it then copies that table and the setpoint table.
  - **Closed loop**: the performance table, with its header row (**Quantity**, **Measured** and, when
    shown, **Predicted**), then the setpoint table. The button is enabled when there is a closed-loop
    result.
  - **Ultimate test**: the results table and the tuning table only (no setpoint table). The button is enabled when there is
    an ultimate-test result.
- **Ctrl+C** on a table copies the selected cells. With nothing selected, it copies the whole table,
  with its header row.

The text is tab-separated. Pasting it into Excel or Word puts each value in its own cell.

**Export results (CSV)...** on the panel, or **Export > Analysis results (CSV)...**, is enabled when
the PV has a valid result. The default name is `analysis.csv` in the last export folder, or in
Documents.

- The file is UTF-8 with CRLF line endings and comma separators. It has two sections, separated by an
  empty line. The first has one row per setpoint (`tag,percent,target,measured,time_s,time_from_c1_s`).
  The second has one row per tag (`tag,c1_s,c2_s,y0,y100,delta_pv,delta_co,step_time_s,gain_k,dead_time_l_s,time_constant_t_s,fit_rms,fit_rms_percent,note`).
- A missing value is an empty cell, so `fit_rms` and `fit_rms_percent` are empty when no model is
  valid. For an invalid result, `note` holds the error text.
- The file holds the open-loop results only, whichever area is shown. While the **Closed loop** area is
  shown, the button on the panel is disabled, and its tooltip says "The CSV export covers the open-loop
  results. Use Copy results for the closed-loop numbers." Use **Copy results** for the closed-loop
  table. The button is disabled in the **Ultimate test** area too, with a similar tooltip.
  **Export > Analysis results (CSV)...** does not depend on the area.
- The file holds the self-regulating numbers, so both the button and **Export > Analysis results
  (CSV)...** are disabled while the **Process type** is **Integrating**. The tooltip says "The CSV
  export covers the self-regulating open-loop results. Use Copy results for the integrating numbers."

**Export > Graph image...** exports the Trend with the setpoint markers and the overlays of the area
that is shown. With **Include Analysis results** ticked, the box (see [Graph image](#graph-image))
holds the analysis summary, after the cursor readout.

- **Open loop**: the times of C1 and C2, the K, L, T and fit error of the PV, and the setpoint times of
  the other tags.
- **Ultimate test**: a line with Ku, Pu, the number of cycles and the amplitude trend, for example
  "Ultimate test (relay): Ku = 5.43 %/%, Pu = 19.2 s, 4 cycles, amplitude sustained", then the setpoint
  times of the other tags.
- **Closed loop**: a line with the measured numbers of the test instead of the K, L and T line, for
  example "SP step 50 → 60 %: overshoot 0.5 % (5 % of the step), settling 21.0 s (2 % band), IAE
  40.1" (or "max deviation ..." for a disturbance). With the prediction shown, a second line starts
  with "Predicted:". Then come the setpoint times of the other tags.

### Saving

The Analysis settings are saved in the project: the PV, CO and SP choices, the ranges, the area that is
shown, the Controller group, the method (Tangent included) and its options, the methods compared, the
setpoints, the reference, the model and tuning options, the process type, the kept results, the plot
labels, the model curve and the guide lines. For the Ultimate test area: the kind of test, the gain in
use, the relay amplitude and hysteresis, and the rule. For the Closed loop area: the kind of test, the typed setpoints, the settling band, the
prediction and its controller settings, the process model and the load step. The cursors are not saved
in a project. A session keeps them (see [Sessions](#sessions)).

### Try it with the test server

This test uses the **Open loop** area, which is the one shown when you start the panel.

1. Start the test server in a console: `build\msvc-debug\bin\modbus_test_server.exe --port 1502`.
2. Start the application, choose **File > Open example...** and open `demo.mbproj` from the examples folder, then click **Connect**.
3. Double-click the **Value** cell of **Setpoint** (HR 100), type 0 and confirm. Or click **A: 0** in
   the Quick write dock. Wait a few seconds.
4. Open the **Analysis** dock (View > Analysis). In **1. Signals**, choose **Lag** as the PV and
   **Setpoint** as the CO.
5. Place C1 now, before the step: click **Place cursors** on the Trend, then click once in the plot
   before the step.
6. Write 1000 to **Setpoint** the same way, or click **B: 1000** in the Quick write dock, and wait about
   10 s. The **Lag** signal (IR 10) starts to rise after its 1 s dead time, with a time constant of 2 s.
   When it has settled, place C2 the same way, or click **Find step** in **2. Cursors** and check the
   cursors on the Trend.
7. The **Lag** results show K ≈ 1, L ≈ 1 s and T ≈ 2 s. The fit error should be Good, the model curve
   should follow the measured curve, and the checks list should be empty.
8. Tick **Smith**, **0 % / 63.2 %** and **Tangent** in **Compare with:** (the box of the method in use is
   hidden) to see how L and T change with the method.

The test server does not close a loop. To try the **Closed loop** area, with a setpoint step, the
performance table and the prediction, use the [Loop simulator](LOOP_SIMULATOR.md) and the project
`examples\loop101.mbproj`: it has a level controller with a dead time, noise and a tank that is not
linear.

## Projects

Projects are saved as `.mbproj` files. A project holds the connection settings, the register numbering
(1-based or not), the tag list, including tag colours, the Y axis and the quick-write presets, the Y-axis ranges of the Trend, and the Analysis settings. Recorded data, cursors and the trend window are not saved in a project. To keep those, save a [session](#sessions).

In the file, each tag has an `axis` key (`"left"` or `"right"`) and optional `quickA` and `quickB`
keys (the quick-write presets) and `writeMin` and `writeMax` keys (the write limits; a key is written
only when the limit is set). The Analysis settings are in an `analysis` object: `pvTag` and
`setpointTags` (the PV and the tags whose setpoints are shown), `deltaCoTag` and `deltaCo`, `method`
(`"0-63.2"`, `"smith"`, `"sundaresan"`, `"tangent"` or `"custom"`), `modelPercents`, `percents`, `reference`
(`"cursor"` or `"mean"`), `referenceWindowS`, `smoothingS`, `pvRange`, `coRange`, `showModel`,
`modelColor` (`"#RRGGBB"`, default `"#202020"`), `guideLines`, `detailedLabels`, `tuningRule` (`"zn"`, `"cohen-coon"`, `"imc"` or `"simc"`), `lambdaS`
and `timeUnit` (`"s"` or `"min"`). The keys of the Closed loop area and of the Controller group are also in the `analysis` object, all optional:
`mode` (`"open"`, `"closed"` or `"ultimate"`, the area that is shown), `spTag` (the SP tag; 0 means a typed setpoint), `tangentT632` (true or false, the "T from the 63.2 % point" variant), `compareMethods` (an array of `"0-63.2"`, `"smith"`, `"sundaresan"` and `"tangent"`), `controller` (`form`: `"ideal"`, `"series"` or `"parallel"`; `gain`: `"kp"` or `"pb"`; `integral`: `"time"` or `"repeats"`) and `closedLoop`: `test` (`"setpoint"` or `"disturbance"`), `spBefore` and `spAfter` (the typed setpoints), `band` (the settling band in %, above 0 and up to 50), `prediction` (`show`, `kp`, `ti` and `td`, in the ideal form, in s), `model` (`set`, `k`, `l` in s, `t` in s and `source`, a text) and `loadStep`. The keys added with the Ultimate test area, the integrating process and the kept results are optional too: `processType` (`"self-regulating"` or `"integrating"`), `ultimate` (`test`: `"sustained"` or `"relay"`; `ku`, the gain in use, above 0; `relayD` and `relayH`, 0 or more; `rule`: `"zn"`, `"tyreus-luyben"`, `"some-overshoot"` or `"no-overshoot"`), `kept` (an array of at most 50 kept results, each with `label`, `processType`, `method`, `c1`, `c2`, `pvAtStart`, `deltaCo`, `deltaPv`, `gain`, `l`, `t` and `fit`) and, in `closedLoop.model`, `integrating` (true when the model is an integrating one, with `k` holding Kv). A missing key keeps the default (the Open loop area, a typed setpoint, the ideal form, a self-regulating process). A project saved with a `method` keeps it. An older project whose `analysis` object has no `method` keeps `"0-63.2"` (or `"custom"` when its `modelPercents` are not 0 and 63.2); a new project starts with `"smith"`. A top-level `yAxes` object holds the fixed Y-axis ranges of the Trend: `left` and `right` are each `"auto"` or a pair `[min, max]` with min less than max (for example `"left": [0, 100]`). A missing key means `"auto"`. A top-level `hiddenColumns` array lists the tag-table columns hidden in this project (for example `"raw"`, `"gain"`, `"quickA"`). All of these are optional: a file without them loads with the defaults (the compact view for `hiddenColumns`).

| Menu item | Shortcut | Action |
|---|---|---|
| File > New | Ctrl+N | Empty tag list. The connection fields are reset to the last connected settings. |
| File > Open... | Ctrl+O | Open a `.mbproj` file. |
| File > Open example... | | Open one of the example projects (`demo.mbproj`, `cm50.mbproj`, `loop101.mbproj`) from the examples folder. |
| Simulation > Load simulation... | | Load a simulation of the [Loop simulator](LOOP_SIMULATOR.md): its tags, then the simulator, then the connection. See [Loading a simulation](#loading-a-simulation). |
| File > Open recent | | The last 8 projects and sessions you opened or saved. Examples are not listed. A file that no longer exists is removed from the list when you choose it. **Clear list** empties the list. |
| File > Save | Ctrl+S | Save to the current file. Asks for a name when the project has none. |
| File > Save As... | Ctrl+Shift+S | Save under a new name. `.mbproj` is added when missing. |
| File > Quit | Ctrl+Q | Close the application. |

The window title shows `*` when there are unsaved changes. New, Open and Quit ask whether to save
(Save, Discard or Cancel).

Start-up: the application starts with an empty, unsaved project (Untitled, with no tags). The
connection fields are the ones you last connected with. It does not reopen the last project.
Add your own tags, or choose **File > Open example...** to open one of the example projects. The
example projects are in the `examples` folder of the installation. Opening an example asks first
about unsaved changes, like Open.
To start with a project, give its path on the command line:

```bat
build\msvc-debug\bin\modbus_control.exe examples\demo.mbproj
```

[`examples/demo.mbproj`](../examples/demo.mbproj) has the demo tags (Sine, Triangle, Counter,
Square, Noise, Sawtooth, Lag, Setpoint, Float sine, Float sine (CDAB) and Int32 saw) and connects to
the test server on 127.0.0.1:1502, unit 1, with a 200 ms period.
[`examples/cm50.mbproj`](../examples/cm50.mbproj) is a starting point for an ABB CM50 (see the next
section).
[`examples/loop101.mbproj`](../examples/loop101.mbproj) is for the [Loop simulator](LOOP_SIMULATOR.md).

### Loading a simulation

The **Simulation** menu loads a simulation of the [Loop simulator](LOOP_SIMULATOR.md) in one step.
Choose **Simulation > Load simulation...**. The window lists the simulations that the Loop Simulator
supports, with a one-line description of the selected one. There is no file dialog. The list has eight
entries, one for each scenario. Each one loads the project named in the table:

| Entry | Scenario | Project |
|---|---|---|
| Level loop LIC-101, step test | `loop101-step.mbloop` | `loop101.mbproj` |
| Level loop LIC-101, pumped outlet (integrating) | `loop101-integrating.mbloop` | `loop101.mbproj` |
| Flow loop FIC-201, step test | `flow201-step.mbloop` | `flow201.mbproj` |
| Flow loop FIC-201, sticky valve | `flow201-sticky-valve.mbloop` | `flow201.mbproj` |
| Flow loop FIC-201, linear valve | `flow201-linear-valve.mbloop` | `flow201.mbproj` |
| Temperature loop TIC-301, step test | `temp301-step.mbloop` | `temp301.mbproj` |
| Temperature loop TIC-301, low through-flow | `temp301-low-flow.mbloop` | `temp301.mbproj` |
| Temperature loop TIC-301, cold inlet (disturbance) | `temp301-cold-inlet.mbloop` | `temp301.mbproj` |

The pumped outlet entry has a constant-flow pump instead of the hand valve, so the level is an
integrating process.

Choose a simulation and press **Load**. Modbus Control then:

- asks about unsaved changes first, with the usual Save, Discard or Cancel prompt (Save asks for a
  name when the project has none),
- loads the tags of the matching project, as **File > Open example...** does,
- opens the Loop Simulator with that scenario,
- waits up to 10 s for the simulator to listen, then connects by itself.

If Modbus Control opened a simulator that is still running, it asks whether to restart it with the
chosen simulation. If another program already listens on the simulator's port, for example a simulator
you started yourself, Modbus Control tells you to close it first and changes nothing.

If the simulator does not start, a warning gives the reason. The tags stay loaded, but nothing connects.

Closing Modbus Control also closes the simulator it opened. A simulator that you started another way is
never closed.

**File > Open** and **File > Open example...** are unchanged. Your own `.mbloop` files are not in the
list. Open them from the simulator itself, with its File menu or with `--scenario`.

## Sessions

A session file (`.mbsession`) keeps a recording so that you can look at it later, without a
connection. It holds:

- the project: connection settings, tags and Analysis settings,
- the recording: the trend history with its start time,
- the cursors (C1 to C6) of the Trend.

| Menu item | Action |
|---|---|
| File > Save session... | Save the project, the recording and the cursors to a `.mbsession` file. `.mbsession` is added when missing. |
| File > Open session... | Open a session. Connection is closed first, if it is open. |

### Offline viewing and analysis

After **Open session...** the Trend, the Cursors panel and the Analysis panel show the recorded data
and the saved cursors. Nothing is polled. The Analysis works as usual, and so do the graph image
and CSV exports. Writes are not possible until you connect.

The window title shows the session file name. The project inside a session is not a `.mbproj` file
yet: use File > Save As... to keep it as one.

This is the way to analyse a lab recording at home: save the session at the lab, copy the file, and
open it with File > Open session... at home.

### Connecting after opening a session

When you click **Connect** with a session loaded, a question asks what to do with the recording:

- **Continue this recording**: the new samples are added after the loaded data. A gap is drawn in the
  trend, and the time keeps going from the loaded start time.
- **Start a new recording**: the loaded data is removed from the view and the time starts again at
  0. The session file on disk is not changed.
- **Cancel**: nothing is connected.

### Unsaved recordings

Modbus Control asks before it loses a recording that is not saved. The question appears when you quit,
open a session, load a simulation, or start a new recording after opening a session:

- It appears once the recording holds at least 30 s that are not saved. If you connected again to
  continue an opened session, any new sample counts.
- **Save** opens the Save session dialog, **Discard** gives the recording up, and **Cancel** goes back.
- A session contains the project too. If the project also has unsaved changes, the question says so and
  Save covers both.

New and Open keep a live recording, so they ask only about the project. A CSV export does not count as
saving: it does not keep the cursors or the project.

### After a crash or a power failure

While a recording is not saved, a copy is written once a minute. If Modbus Control did not close normally,
the next start offers to restore the recording:

- **Restore** opens it like a session: offline, with its cursors and its project, and not saved yet. Save it
  with **File > Save session...**
- **Discard** deletes the copy.
- Closing the question without an answer keeps the copy for the next start.

At most the last minute is lost. If several windows were open, the newest recording is offered first. After
you restore one, the others are offered at the next start.

### File size

The session file holds the whole recording in memory, so its size follows the length of the
recording and the number of tags. The history is limited to 72 000 rows (about 2 hours at a 100 ms
period). For 2 hours at 100 ms with 20 tags, the file is about 14 MB.

## Connecting to an ABB ControlMaster CM50

The facts below come from the ABB manual IM/CM/C-EN Rev. I. Check them against your controller's
firmware and configuration.

**Setup on the controller**

- Modbus TCP needs the controller's Ethernet option.
- The port is fixed at 502. Enter 502 in the Port field.
- The controller accepts at most 3 simultaneous connections, so close other Modbus clients if
  Connect fails.
- The controller can restrict clients by IP address (client IP authorization). If it does, add this
  PC's address.
- **Unit** is the controller's Device Address (1..247).

**Register numbers depend on the manual's revision.** The registers themselves are the same, but
ABB changed how the tables number them:

- Rev. A prints zero-based addresses: the input register table starts at `0000` (Output 1), the
  coils start at `0`, and the Loop 1 process variable is `5008`.
- Later revisions (for example Rev. I) print 1-based numbers: the same table starts at `0001`, the
  coils start at `1`, and the Loop 1 process variable is `5009`.

Look at the first row of your manual's input register table. If it is `0001`, tick **Options > Use
1-based register numbers** and type the numbers as printed. If it is `0000`, leave the option off
and type them as printed. Either way the app sends address 5008 for the Loop 1 process variable.
If a value still looks wrong, compare it with the controller's display: a register off by one
gives a nonsense value (or "Illegal data address").

**Floating-point values** are IEEE-754 single precision, high word first: byte order `ABCD`. If the
controller's "Reverse IEEE Data" setting is Yes, the words are swapped: use `CDAB`.

**Writes.** The manual documents holding registers for FC03 (read) and FC06 (write single). The
float32 setpoints of `examples/cm50.mbproj` are written with FC16 (Write Multiple Registers): one
request carries both registers, so the controller never holds half old, half new. If your CM50 does
not accept FC16, it rejects the request (nothing is written) and the app says so; such a controller
cannot take float32 writes from this app.

**First writes to a real controller**

1. Connect with every tag read-only (Writable unticked). Compare each value with the controller's
   display. Byte order and register numbers are right only if the values match. A tag with the
   warning icon has an unconfirmed encoding: confirm it with **Detect encoding...** (see Encoding
   detection) before you write to it. A 16-bit tag on half of a float32 setpoint is flagged the same
   way (see [A 16-bit tag on half of a 32-bit value](#a-16-bit-tag-on-half-of-a-32-bit-value)).
2. On each writable tag, set **Min** and **Max** to the controller's allowed range for that
   parameter.
3. Tick **Writable** on the tag.
4. Write the setpoint's current value back unchanged, and check that it reads back identically.
5. Then make one small change, and check the controller's display and the trend.
6. Keep quick-write confirmation on (**Options > Confirm quick writes**) until you know the tags.

**Example tags** (1-based numbers, as in Rev. I, with the 1-based option on; subtract 1 for a
Rev. A manual):

| Name | Area | Register | Type | Notes |
|---|---|---|---|---|
| Loop 1 Process Variable | Input | 5009 | float32, `ABCD` | Read-only. |
| Loop 1 Control Output | Input | 5013 | float32, `ABCD` | Read-only. |
| Loop 1 Local Setpoint 1 | Holding | 6639 | float32, `ABCD` | Writable. Example limits Min 0, Max 100 (placeholders). |
| Alarm 1 Trip | Holding | 6591 | float32, `ABCD` | Writable. Example limits Min 0, Max 100 (placeholders). |
| Totalizer 1 Batch Total | Input | 4001 | uint32, `ABCD` | The manual does not state the signedness; try `int32` if the value looks wrong. |
| Instrument Type | Input | 3 | uint16 | Read-only. |

`examples/cm50.mbproj` contains these tags, with the 1-based option on, host 192.168.1.50, port 502,
unit 1, and a 500 ms period. Open it with File > Open, or give its path on the
command line, then change the host and unit to match your controller. Setpoint and trip values are
written with confirmation, but check them against the controller's own limits first.

The example file has **Min** and **Max** limits of 0 and 100 on **Loop 1 Local Setpoint 1** and
**Alarm 1 Trip**. These are placeholder values, not the controller's real ranges. Replace them with
the allowed range of each parameter from your controller before you write to it.

**Coils and discrete inputs.** The app reads and writes coils and reads discrete inputs (see
[Coils and discrete inputs](#coils-and-discrete-inputs)), for example for alarm states or the
Auto/Manual mode. Check your controller's manual for the coils and discrete inputs it has. They are
numbered like the registers (see the numbering above).

**Not supported by this app:** Modbus RTU (serial). Use the controller's front panel or another tool
for that.

## Recording

- Every poll cycle is recorded as one row, covering all tags, not just the plotted ones.
- The history is kept in memory: 72 000 rows, about 2 hours at a 100 ms period. Older rows are
  dropped first.
- The time base starts at the first connection in this run. Disconnecting and reconnecting
  continues the same timeline, and the recorded data is not cleared. Use **Clear data** above the
  trend (or restart the application) to start a new recording.

## Limits

- One server at a time.
- Modbus TCP only. No serial (RTU) connections.
- Holding registers, input registers, coils and discrete inputs. Registers have `int16` or `uint16`
  (one register) or `int32`, `uint32` or `float32` (two registers) types; coils and discrete inputs
  are `bool`.
- Some TCP servers ignore the unit id. It is still sent with each request.
- The history is in memory only. A project file does not store it; a session file does (see
  [Sessions](#sessions)).
