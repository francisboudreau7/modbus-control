# Loop simulator

Read online: [https://francisboudreau7.github.io/modbus-control/loop-simulator/](https://francisboudreau7.github.io/modbus-control/loop-simulator/)

En français : [Simulateur de boucle de niveau](fr/SIMULATEUR_DE_BOUCLE.md).

`modbus_loop_sim.exe` simulates small control loops, for classes and for trying the step-response
analysis of Modbus Control. It has three loops: the level loop 101 (the default; this part of the page
describes it), the flow loop 201 and the temperature loop 301 (see [Three loops](#three-loops)).

In the level loop, a tank is filled by a pump through a control valve and
drains through a hand valve. The level transmitter and the regulator are a Modbus TCP server, so
Modbus Control reads and writes them like a real controller. The program has a window with the
P&ID, the regulator faceplate and a few controls.

The regulator starts in **Manual** (MAN). Then the valve command (OUT) changes only when a Modbus client
writes it or when you change it on the faceplate. The loop is open, so you can do step tests and measure
the process. Switch the regulator to **Auto** and it becomes a PID controller that holds the level at
SP: you then enter the tuning you calculated from the step test and see the closed loop work.

Contents: [Three loops](#three-loops), [Starting it](#starting-it), [The P&ID](#the-pid), [The physics](#the-physics),
[Pumped outlet](#pumped-outlet-integrating-level), [Flow loop 201](#flow-loop-201),
[Temperature loop 301](#temperature-loop-301), [Modbus registers](#modbus-registers), [The window](#the-window),
[The PID controller](#the-pid-controller), [Scenario files](#scenario-files),
[Exercise: step test](#exercise-step-test-with-modbus-control), [Exercise: closed loop](#exercise-closed-loop),
[Exercise: integrating level](#exercise-integrating-level), [Exercise: relay test](#exercise-relay-test),
[Exercise: flow loop](#exercise-flow-loop), [Exercise: sticky valve](#exercise-sticky-valve),
[Exercise: temperature loop](#exercise-temperature-loop),
[Exercise: low flow and disturbances](#exercise-low-flow-and-disturbances).

## Three loops

The simulator runs one loop at a time. The level loop 101 is the default. The other two are the flow
loop 201 and the temperature loop 301, described in [Flow loop 201](#flow-loop-201) and
[Temperature loop 301](#temperature-loop-301). Choose the loop in one of these ways:

- In the window, the **Loop** menu (between File and Help): **Level loop 101**, **Flow loop 201** or
  **Temperature loop 301**.
- On the command line, with `--loop level`, `--loop flow` or `--loop temperature` (see [Starting it](#starting-it)).
- In a scenario file, with the top-level key `"process"`: `"level"`, `"flow"` or `"temperature"`. The key
  is optional and the default is `"level"`. With `--scenario` the loop of the file is used, and a `--loop`
  that names another loop is an error (exit code 2).
- In Modbus Control, with **Simulation > Load simulation...**: the simulator starts with the loop of the
  chosen scenario.

Choosing another loop in the **Loop** menu asks first, because the settings and the state of the current
loop are lost. Save a scenario first to keep them.

The window title shows the loop, and the schematic and the bottom bar change with it. Each loop has its
own regulator: LIC-101, FIC-201 or TIC-301. For the flow and temperature loops the faceplate shows PV and
SP in the unit of the measurement, L/min or °C, with the % in brackets (for example "PV 101.3 L/min
(50.6 %)"). OUT stays in %. The example projects `flow201.mbproj` and `temp301.mbproj` show L/min and °C,
and Modbus Control scales the values to and from the % that the registers carry. The PID controller, the
relay test, the speed and the Modbus server work the same way for the three loops.

## Starting it

From the Start menu, choose **Modbus Loop Simulator**. Or start it from a console:

```bat
modbus_loop_sim.exe --speed 2
```

The programs are in the `bin` folder of the installation folder. For a per-user installation (the
default) this is `%LOCALAPPDATA%\Programs\Modbus Control`; for an all-users installation it is
`C:\Program Files\Modbus Control`. Example files such as the scenario below are in its `examples`
folder, so with `--scenario` start from the installation folder:

```bat
cd "%LOCALAPPDATA%\Programs\Modbus Control"
bin\modbus_loop_sim.exe --scenario examples\loop101-step.mbloop
```

(For an all-users installation, use `cd "C:\Program Files\Modbus Control"`.)

The window follows the interface language of Modbus Control (**Options > Language**, see the
[User Guide](USER_GUIDE.md#language)) when it starts: French if that setting is French, or is System
language on a French Windows, otherwise English. The command-line help and the headless output stay in
English.

The window version is a Windows GUI program: started from `cmd` or PowerShell it returns to the prompt
at once, and Ctrl+C or closing the console does not stop it (close its window instead). Its exit
code is therefore not available to the shell. To wait for it and read the exit code, use
`start /wait bin\modbus_loop_sim.exe --headless` in `cmd` or `Start-Process -Wait -NoNewWindow -PassThru`
in PowerShell (then read `ExitCode` of the returned object). `--help`, `--version`, command-line
errors and `--headless` do write to the console.

The server listens on `127.0.0.1:1601` by default, so only this PC can connect. The status bar of the
window shows the address and the number of clients.

| Option | Meaning |
|---|---|
| `-h`, `--help` | Show the help. |
| `--version` | Show the version and the libmodbus version. |
| `--port <port>` | TCP port. Default 1601. `0` lets the OS choose. |
| `--host <address>` | Address to listen on. Default `127.0.0.1`. Use `0.0.0.0` to accept clients from the network. The server has no authentication. |
| `--scenario <file>` | Load a scenario file (`.mbloop`) at start (see [Scenario files](#scenario-files)). |
| `--loop <level\|flow\|temperature>` | The loop to run: `level` (loop 101, the default), `flow` (loop 201) or `temperature` (loop 301). With `--scenario`, the scenario's loop is used; giving `--loop` as well with another loop is an error. |
| `--speed <factor>` | Simulation speed: 1, 2 or 5 (see **Speed** below). Default 1. |
| `--headless` | No window. Runs the loop and the Modbus server only, and prints `Listening on <host>:<port>`. Stop it with Ctrl+C. |

Exit codes: 0 for a normal stop, 1 when the server cannot start (for example the port is in use,
only in `--headless`), 2 for an invalid command line or scenario file. Without `--headless`, a start
error is shown in the status bar and the window stays open.

### From Modbus Control

To start a simulation without the command line, choose **Simulation > Load simulation...** in Modbus
Control, select "Level loop LIC-101, step test" (or "Level loop LIC-101, pumped outlet (integrating)")
and press **Load**. Modbus Control starts the simulator
with that scenario, loads the matching tags and connects by itself, so you can go straight to the
exercises below. Closing Modbus Control also closes the simulator it opened. See
[Loading a simulation](USER_GUIDE.md#loading-a-simulation) for the details.

- If a simulator that Modbus Control opened is still running, Modbus Control asks whether to restart it
  with the chosen simulation.
- If another program already listens on the simulator's port, close it first. Modbus Control then
  changes nothing.
- A simulator you started yourself is never closed by Modbus Control.
- Your own `.mbloop` files are not in the list. Open them from the File menu or with `--scenario`.

## The P&ID

The drawing follows the ISA symbols (ISA-5.1). Process lines are solid. The dashed lines are
electric signals.

```
 TK-102 --> P-101 --> FCV-101 --> (pipe) --> TK-101 --> HV-102 --> TK-102
                         ^                      |  \--- overflow (99 %) ---> TK-102
                         |                      |
                      LIC-101 <---------------- LT-101
```

| Tag | What it is | ISA symbol in the window |
|---|---|---|
| TK-102 | Base tank. It is very large, so its level does not change. It supplies the pump and receives the water from HV-102 and the overflow. | Wide tank, bottom left. |
| P-101 | Centrifugal pump. Its speed is set in the window (default 100 %). The pressure is 1.00 bar at 100 % and falls with the square of the speed. | Circle with a triangle pointing downstream. |
| FCV-101 | Flow control valve. **Fail closed** (air to open): it closes when the signal or the air is lost. Linear: the flow is proportional to the stem position. Full stroke takes 5 s. It is moved by the regulator output OUT (4 to 20 mA = 0 to 100 %). | Globe valve (two triangles tip to tip) with a diaphragm actuator and "FC" under it. |
| Pipe | The line from FCV-101 to TK-101. It adds a pure dead time of 2 s. | Solid line with arrows. |
| TK-101 | Process tank, diameter 0.30 m, height 1 m. The level is the controlled variable. | Tall cylinder with graduations 0, 25, 50, 75 and 100 %. |
| HV-102 | Hand valve at the bottom outlet of TK-101. It is the load: you change it by hand (default 50 % open). | Hand valve (two triangles) with a T handle. |
| P-102 | Alternative outlet: a constant-flow pump instead of HV-102 (a scenario with `"outlet": {"mode": "pump"}`, see [Pumped outlet](#pumped-outlet-integrating-level)). | Pump circle with a triangle pointing down, in place of HV-102. |
| Overflow | A pipe at 99 % of the height that returns the excess water to TK-102. The level cannot go above 99 %. | Line from the top of TK-101 to TK-102, drawn in colour while water flows. |
| LT-101 | Level transmitter: 0 to 1 m = 0 to 100 % = 4 to 20 mA. It has 2 s damping and a noise of ±0.05 %. Its output is the regulator input (PV). | Circle (field instrument). |
| LIC-101 | Level indicating controller. It is the Modbus server. It shows PV, SP and OUT. | Circle with a horizontal line (panel instrument). |

## The physics

In plain words: the pump pushes water through FCV-101. The more the valve is open, the more water
reaches TK-101, after a delay. Water leaves through HV-102. The more water in the tank, the higher
the pressure at the bottom, and the faster it drains. So the level rises until the outflow equals the
inflow, and then it stays there. This is a self-regulating process, but not a linear one: the
outflow depends on the square root of the level.

With the pump speed s, the FCV stem position y, the HV-102 opening v (all as fractions from 0 to 1) and
the level h (in m):

| Quantity | Equation |
|---|---|
| Pump pressure | p = 1 bar × s² |
| Flow through FCV-101 | Qfcv = 5.0×10⁻³ m³/s × y × s (300 L/min at full opening and full speed) |
| Stem movement | moves toward OUT at most 100 % per 5 s (full stroke time) |
| Flow into TK-101 | Qin(t) = Qfcv(t − 2 s) |
| Flow out through HV-102 | Qhv = 7.0711×10⁻³ m^2.5/s × v × √h |
| Level | A × dh/dt = Qin − Qhv, with A = π × 0.15² = 0.070686 m² |
| Overflow | when h would exceed 0.99 m, h stays at 0.99 m and the excess leaves through the overflow |
| LT-101 | The sensor reads 100 × h / 1 m plus a random value between −0.05 and +0.05 % (a new value every 0.1 s of simulation time); the transmitter damping, a first-order lag of 2 s, filters that reading, noise included |

The simulation runs in steps of 10 ms of simulation time.

**Settled level.** When Qin = Qhv, the level stops:

h = ( 5.0×10⁻³ × y × s / ( 7.0711×10⁻³ × v ) )²

With the pump at 100 % and HV-102 at 50 %, the stem y equals OUT:

| OUT | Inflow | Settled level (LT-101) |
|---|---|---|
| 30 % | 90 L/min | 18 % |
| 50 % | 150 L/min | 50 % |
| 60 % | 180 L/min | 72 % |
| 70 % | 210 L/min | 98 % |
| above about 70 % | | 99 % and water leaves through the overflow |

**Gain and time constant.** Near a level h, the process behaves like a first-order lag. Its gain is
the slope of the table above: about 1.6 %/% between 30 and 50 %, 2.2 %/% between 50 and 60 %, and 2.4 %/%
between 50 and 70 %. Its time constant is

T = 2 × A × h / Qhv

This is about 28 s at a level of 50 % (0.50 m and 150 L/min). It is about 17 s at a level of 18 % and about
34 s at 72 %. The flows are large for such a small tank on purpose: a step settles in about 2.5 minutes,
in real time. The higher the level, the slower the loop.

## Pumped outlet (integrating level)

With the default outlet the level is self-regulating: the more water in the tank, the more flows out
through HV-102, so the level settles by itself. A scenario can replace HV-102 by the pump **P-102**
that draws a constant flow whatever the level (`"outlet": {"mode": "pump", "flowLpm": 150}`). Then

dh/dt = (Qin − Qpump) / A

and the level is an **integrator**: if the inflow differs from the pump flow, the level ramps at a
constant rate until the tank is empty (the level stays at 0 and the pump gives only what comes in) or
full (the overflow takes the excess). There is no steady level except when the flows are equal, so OUT
must be controlled. With the pump at 100 % speed and a pump flow of 150 L/min, OUT = 50 % holds the
level. In the window, the **HV-102** slider is replaced by **Outlet pump flow (L/min)** (0 to 300), and
the schematic shows P-102 instead of HV-102. **Reset** then sets OUT to the value that balances the
pump, and SP to the starting level (50 %), so the level holds at 50 %. [examples/loop101-integrating.mbloop](../examples/loop101-integrating.mbloop)
starts this way; in Modbus Control choose **Level loop LIC-101, pumped outlet (integrating)**.

## Flow loop 201

The flow loop pumps water through a flow control valve and back to the tank. The controller FIC-201
holds the flow at its setpoint. The loop is fast: a step settles in a few seconds, and the flow
measurement is noisy.

In plain words: the pump takes water from the tank TK-201 and pushes it through the control valve
FCV-201 and the orifice FE-201. The water goes back to the tank through the hand valve HV-202. The more
the valve opens, the more flow. The pump gives less pressure as the flow rises, and the line resistance
grows with the flow, so the gain falls at high flow. FT-201 measures the flow after the orifice, and
FIC-201 moves the valve.

| Tag | What it is |
|---|---|
| TK-201 | Base tank. It is large, so its level does not matter. |
| P-201 | Centrifugal pump. Its speed is set in the window (100 % by default). |
| FCV-201 | Flow control valve. **Fail closed** (air to open). It is moved by the regulator output OUT (0 to 100 %). |
| FE-201 | Orifice (the flow element). Its pressure drop is part of the line resistance. |
| FT-201 | Flow transmitter: 0 to 200 L/min = 0 to 100 %. Its output is the regulator input (PV). |
| HV-202 | Hand valve on the return line, fully open by default. Closing it adds resistance, so less flow for the same OUT. |
| FIC-201 | Flow indicating controller. It is the Modbus server. |

With the pump speed s, the valve stem position y, the HV-202 opening v (all as fractions from 0 to 1)
and the flow q in L/min:

| Quantity | Equation |
|---|---|
| Pump pressure | dp_pump = s² × p0 − kp × q², with p0 = 3.0 bar and kp = 4.0×10⁻⁵ bar/(L/min)² |
| Line, orifice and HV-202 | dp_line = kl × q², with kl = kl0 / v² and kl0 = 4.836×10⁻⁵ bar/(L/min)². With v = 0 there is no flow |
| Valve | q = Cv × f(y) × √dp_valve, with Cv = 486 L/min per √bar |
| Valve characteristic | Linear: f = y. Equal percentage: f = R^(y − 1) for y > 0, and f = 0 at y = 0 (tight shut-off), with R = 50 |
| Steady flow | q* = s × √( p0 / (kp + kl + 1 / (Cv × f)²) ) |
| Flow | follows q* through a first-order lag of 0.3 s |
| Stem | moves toward OUT at most 100 / (stroke time) % per second. The stroke time is 2 s by default |

**Steady flow.** With the default settings (P-201 at 100 %, HV-202 fully open), the steady flow is:

| OUT | Equal percentage (default) | Linear |
|---|---|---|
| 30 % | 52 L/min | 149 L/min |
| 50 % | 100 L/min | 169 L/min |
| 70 % | 150 L/min | 176 L/min |
| 100 % | 180 L/min | 180 L/min |

With the linear valve the gain is high at small openings and falls as the valve opens. With equal
percentage it rises with the opening. With the default settings OUT 50 % gives about 100 L/min and OUT
100 % about 170 to 190 L/min. A step's time constant is about 1 to 2 s, from the stroke, the flow lag and
the damping together.

**Stiction.** The FCV-201 stiction is a dead band b (0 to 5 %). With b > 0 the stem stays where it is
until OUT differs from the stem by more than b. Then the stem slips, at the stroke speed, to OUT minus
b / 2 on the side of the move, and sticks again (stick-slip). OUT 0 % or 100 % takes the stem to the end
stop, so the valve still closes. A PI controller in Auto then shows a limit cycle: PV keeps cycling
around SP.

**Measurement.** FT-201 reads the flow after the dead time (0.2 s by default). Then it adds noise, a
uniform random value of ±1 % of the range (a new value every 0.05 s), and the damping of 0.5 s filters
the result. The noise is added before the damping, as for LT-101.

**Window controls.** The bottom bar has these:

- **P-201 speed** (slider, 0 to 100 %, default 100). A slower pump gives less flow at the same OUT.
- **HV-202 opening** (slider, 0 to 100 %, default 100). Closing it is a load disturbance.
- **FCV-201 characteristic** (combo: **Linear** or **Equal percentage**; default Equal percentage).
- **FCV-201 stiction** (slider, 0 to 5 %, default 0). See [Exercise: sticky valve](#exercise-sticky-valve).

These settings are scenario only (see [Scenario files](#scenario-files)): FCV-201 stroke time (0 to 30 s,
default 2 s), dead time (0 to 5 s, default 0.2 s), FT-201 noise (0 to 5 %, default 1 %) and FT-201 damping
(0 to 10 s, default 0.5 s).

## Temperature loop 301

The temperature loop heats water with steam. Water flows through the stirred tank TK-301, and a steam
coil in the tank heats it. The steam valve TV-301 sets the steam flow. The temperature transmitter
TT-301 is in a thermowell on the outlet pipe, and TIC-301 holds the outlet temperature at its setpoint.
The loop is slow: a step settles in about 10 minutes of process time, and the dead time grows at low flow.

In plain words: the inlet water enters TK-301 at the inlet temperature and leaves at the through-flow.
The steam coil adds heat, so the more steam, the hotter the water. The water reaches TT-301 after a delay
that is the volume of the outlet pipe divided by the flow. At low flow the heat per litre grows, so the
gain rises, and the tank time constant and the dead time grow too.

| Tag | What it is |
|---|---|
| TK-301 | Stirred tank with 40 L of water. Its temperature is the outlet temperature. |
| Steam coil | Heats the water in TK-301. Its metal lag is 30 s. |
| TV-301 | Steam valve. **Fail closed**. Linear by default, or equal percentage. Full stroke takes 5 s. |
| Outlet pipe | 5 L between TK-301 and TT-301. It sets the dead time. |
| TT-301 | Temperature transmitter, 0 to 100 °C, in a thermowell (lag 10 s). Its output is the regulator input (PV). |
| TIC-301 | Temperature indicating controller. It is the Modbus server. |

With the steam pressure Ps (bar), the valve stem position y and the through-flow F (L/min):

| Quantity | Equation |
|---|---|
| Steam flow | ms = Cs × f(y) × Ps, with Cs = 0.0175 kg/s per bar at full opening. At 3 bar and full opening: 189 kg/h |
| Heat from the steam | Qs = ms × 2.2 MJ/kg. At 3 bar and full opening: 115.5 kW |
| Heat into the water | Qc follows Qs through a first-order lag of 30 s (the coil metal) |
| Tank | V × ρ × c × dT/dt = F × ρ × c × (Ti − T) + Qc, with V = 40 L, ρ = 1 kg/L, c = 4186 J/(kg·K) and Ti the inlet temperature. T is held at 100 °C (boiling) |
| Outlet pipe | TT-301 sees the tank temperature 5 L / F earlier: 15 s at 20 L/min, 30 s at 10 L/min |
| TT-301 | Thermowell lag of 10 s on the delayed temperature. Noise of ±0.05 % (a new value every 0.1 s, before the lag) |
| Valve | the stem moves toward OUT at most 100 / 5 % per second |

**Steady temperature.** With the inlet at 15 °C, the through-flow at 20 L/min and the steam at 3 bar
(the default settings), the steady temperature is:

| OUT | Linear (default) | Equal percentage |
|---|---|---|
| 30 % | 39.8 °C | 20.4 °C |
| 50 % | 56.4 °C | 26.7 °C |
| 70 % | 72.9 °C | 40.6 °C |
| 100 % | 97.8 °C | 97.8 °C |

Full opening heats 20 L/min by 82.8 K, so the water reaches 97.8 °C, just below boiling. The through-flow
changes the result a lot (linear valve, same inlet and steam):

| OUT | 10 L/min | 20 L/min | 40 L/min |
|---|---|---|---|
| 30 % | 64.7 °C | 39.8 °C | 27.4 °C |
| 50 % | 97.8 °C | 56.4 °C | 35.7 °C |
| 70 % | boiling | 72.9 °C | 44.0 °C |
| 100 % | boiling | 97.8 °C | 56.4 °C |

**Step response.** From a step of OUT 50 to 60 % at 20 L/min, the Smith model gives K 0.83 %/%, L 52 s
and T 127 s (process times). At 10 L/min, a step of OUT 30 to 40 % gives K 1.60 %/%, L 72 s and T 227 s.
The tank time constant is V / F: 2 minutes at 20 L/min.

**Boiling.** The water is held at 100 °C. When it boils the schematic shows **Boiling!**, and the
temperature stops rising. A step that goes into boiling gives a wrong K and T, as for the overflow of the
level loop.

**Speed.** A step settles in about 10 minutes of process time. The presets therefore run at ×5, and the
times that Modbus Control shows are five times shorter than the process times.

**Window controls.** The bottom bar has these:

- **Inlet temperature** (slider, 0 to 50 °C, default 15 °C). It is a disturbance. The same value is the
  Modbus register described in [Modbus registers](#modbus-registers).
- **Through-flow** (slider, 5 to 40 L/min, default 20 L/min). Less flow raises the temperature and
  lengthens the dead time.
- **Steam pressure** (slider, 0 to 6 bar, default 3 bar).
- **TV-301 characteristic** (combo: **Linear** or **Equal percentage**; default Linear).

These settings are scenario only: TV-301 stroke time (0 to 60 s, default 5 s), coil lag (0 to 120 s,
default 30 s), thermowell lag (0 to 60 s, default 10 s) and TT-301 noise (0 to 5 %, default 0.05 %).

## Modbus registers

The server answers any unit id. Values are `float32` in `ABCD` order (high word first). The
register numbers below are 1-based, as in the manual of an ABB CM50 and as the example project
shows them (**Address base 1**). The protocol addresses in the frames are one less.

| Value | Area | Register (1-based) | Protocol address | Range |
|---|---|---|---|---|
| LT-101 PV (level) | Input register (FC04) | 1-2 | 0-1 | read only, 0 to 100 % |
| LIC-101 SP | Holding register (FC03, FC16) | 1-2 | 0-1 | 0 to 100 % |
| LIC-101 OUT | Holding register (FC03, FC16) | 3-4 | 2-3 | 0 to 100 % |
| LIC-101 A/M | Coil (FC01, FC05) | 1 | 0 | 0 = Auto, 1 = Manual |
| LIC-101 relay test | Coil (FC01, FC05) | 2 | 1 | 0 = off, 1 = relay on |
| Relay amplitude d | Holding register (FC03, FC16) | 5-6 | 4-5 | 0 to 50 % |
| Relay hysteresis h | Holding register (FC03, FC16) | 7-8 | 6-7 | 0 to 10 % |
| FCV-101 valve position | Input register (FC04) | 3-4 | 2-3 | read only, 0 to 100 % |
| P-101 speed (disturbance 1) | Holding register (FC03, FC16) | 9-10 | 8-9 | 0 to 100 % |
| HV-102 opening (disturbance 2) | Holding register (FC03, FC16) | 11-12 | 10-11 | 0 to 100 % |
| P-102 flow (disturbance 3) | Holding register (FC03, FC16) | 13-14 | 12-13 | 0 to 300 L/min |

The same map serves the three loops. The PV, SP, OUT, A/M and relay registers are the same for every
loop, and the valve position (input registers 3-4) is the valve of the running loop. Only the
disturbance registers depend on the loop:

| Loop | Registers 9-10 (slot 0) | Registers 11-12 (slot 1) | Registers 13-14 (slot 2) |
|---|---|---|---|
| Level 101 | P-101 speed, 0 to 100 % | HV-102 opening, 0 to 100 % | P-102 flow, 0 to 300 L/min |
| Flow 201 | P-201 speed, 0 to 100 % | HV-202 opening, 0 to 100 % | not used (exception 2) |
| Temperature 301 | Inlet temperature, 0 to 50 °C | Through-flow, 5 to 40 L/min | Steam pressure, 0 to 6 bar |

The disturbances are written in their own unit, not in %, and their range is the one of the table. A
value outside it is refused with exception 3, as for SP and OUT. The protocol addresses are one less
than the numbers shown.

Rules, like the CM50:

- Read a float with one request of 2 registers. Reading holding registers 1-8 in one request also works, and
  so does reading input registers 1-4 (PV and valve position) or holding registers 1-14 (all of them).
- A write of SP, OUT, d or h must be a FC16 request on pairs (start at an odd register number 1, 3, 5 or 7,
  an even count, within registers 1-8). A value outside its range (0 to 100 for SP and OUT, 0 to 50 for d,
  0 to 10 for h), or a value that is not a number, is refused with exception 3 (illegal data value) and
  nothing of the request is written.
- Anything else is refused with exception 2 (illegal data address): FC06, a request that starts in the
  middle of a float, a count that splits a float, any other address, and the discrete inputs (FC02).
  For the coil see below.
- SP is stored. In Manual nothing uses it: it is only shown on the faceplate and on the schematic. In
  Auto it is the setpoint of the PID.
- While LIC-101 is in **Auto** or **Relay**, a write that includes OUT (registers 3-4) is refused with exception 3
  (illegal data value) and nothing is written, not even the SP of the same request. Writing SP alone
  (registers 1-2) is accepted. Reading is not affected: OUT is computed by the PID and you read it
  as before.
- The **disturbances** (P-101 speed, HV-102 opening and P-102 flow, the same settings as the sliders of the
  window) are written like SP and OUT, with a FC16 request on a pair, and are **always writable**, also in Auto
  and Relay: they are what you change to disturb a loop that regulates. A value outside the range of the
  table, or not a number, is refused with exception 3. The window's sliders follow what a client writes.
  The disturbances that the running loop does not have (they depend on the loop) are an illegal address
  (exception 2), also inside a longer read. The valve position cannot be written: it is where FCV-101 really
  is, which follows OUT at the stroke speed.

In Manual, a written OUT takes effect at once on FCV-101 (the stem then moves at the stroke speed).

**The A/M coil.** Coil 1 (protocol address 0) is the Auto/Manual mode of LIC-101, as on the CM50:
`0` (OFF) is Auto and `1` (ON) is Manual. The simulator starts in Manual, so it reads `1` at first.

- FC01 reads it. The request must be exactly coil 1 with a count of 1; any other start or count is
  refused with exception 2 (illegal data address).
- FC05 writes it: `0xFF00` (ON) switches to Manual and `0x0000` (OFF) to Auto. Any other value is
  refused with exception 3 (illegal data value), and any other coil with exception 2. FC15 with one
  coil at coil 1 is accepted too.
- The switch is the same as the A/M button of the faceplate, and it is bumpless: going to Auto starts
  the PID from the present OUT, going to Manual keeps the present OUT (see
  [The PID controller](#the-pid-controller)). Writing the mode already in force changes nothing.
- A coil write is always accepted, also in Auto (unlike a write of OUT). The mode shown on the faceplate
  follows it at once, and the coil reads the mode the faceplate shows.

**The relay coil.** Coil 2 (protocol address 1) starts and stops the relay test of LIC-101 (see
[The relay test](#the-relay-test)): `1` (ON) is relay on, `0` (OFF) relay off. FC01 reads it (exactly one
coil: coil 1 or coil 2, a count of 1), FC05 writes it (`0xFF00` / `0x0000`) and FC15 with one coil at
coil 2 is accepted too. Like the A/M coil it is accepted in every mode. Switching it on takes the present
OUT as the bias; switching it off returns to Manual with OUT equal to the bias. While the relay is on, a
write of OUT is refused as in Auto. Writing coil 1 to Auto while the relay is on ends the relay first. While the relay is on, coil 1 reads
`1` (Manual); writing `1` to it ends the relay and goes to Manual, with OUT held at the relay bias, like
leaving the relay from the faceplate. If coil 1 and coil 2 are written in the same tick, coil 1 is applied
first and coil 2 second.
The registers 5-8 (d and h) can be written at any time, also while the relay runs.

`examples/loop101.mbproj` has this coil as the tag **LIC-101 A/M** (writable, not plotted). Connect, double-click its **Value** cell and choose `ON` (Manual) or `OFF` (Auto).

## The window

- **Schematic** (centre): the P&ID. The water level in TK-101 is drawn at the true level. The labels show
  the values: LT-101 in % and mA, FCV-101 OUT in % and mA and the stem position, HV-102 opening, pump
  speed, and PV, SP and OUT on LIC-101. The overflow line is coloured while water flows.
- **Show process data** (check box in the bottom bar): adds the level in m, the flows Qin, Qhv and
  overflow in L/min, the pump pressure in bar and the dead time.
- **LIC-101 faceplate** (right): like a panel controller. It has a vertical PV bar with the SP mark,
  and the values PV, SP and OUT with the mA of PV and OUT. The **▲** and **▼** buttons change OUT by
  1 % (5 % with Shift held). Type a value in the OUT or SP box and press Enter. Typed values outside 0 to
  100 are clamped. A client that writes by Modbus changes the same values. The mode button and the
  tuning fields are described in [The PID controller](#the-pid-controller).
- **Modbus panel** (under the schematic; tick **Show Modbus registers** in the bottom bar to show it, hidden by default): the server address and port actually in use
  (or the start error in red), the number of connected clients, and a table of the four values: PV
  (input registers 1-2, read only), SP (holding registers 1-2), OUT (holding registers 3-4) and the A/M
  coil (coil 1), with the 1-based number shown by Modbus Control, the 0-based address, the type, the
  function codes, the access and the current value. The Access of OUT reads "Read only (AUTO)" in Auto. **Help > Modbus
  registers...** shows the same table in a dialog.
- **Sliders** (bottom bar): **HV-102** opening (0 to 100 %) and **P-101 speed** (0 to 100 %). Moving
  HV-102 is the load disturbance of the loop. With a pumped outlet, the HV-102 slider is replaced by
  **Outlet pump flow (L/min)** (0 to 300), and moving it is the load disturbance.
- **Speed**: ×1, ×2 or ×5. ×1 is real time: the times that Modbus Control shows are the process
  times. At ×2 or ×5 the process runs faster than the clock: multiply the times of Modbus Control by the
  speed to get process times. The time **t** under the schematic is process time.
- **Pause** / **Run**: stops the simulation. The Modbus server still answers, with frozen values, and
  writes still change SP and OUT.
- **t = ...**: the simulation time since the start or the last reset.
- **File** menu: **Open scenario...**, **Save scenario...**, **Reset** (back to the steady state at
  OUT = SP = 50 %) and **Quit**. **Help > About** shows the version.
- **Status bar**: the server address and the number of connected clients.

## The PID controller

The mode button of the faceplate shows **MAN** (amber) or **AUTO** (green). Click it to switch. The
program starts in Manual.

- **Manual**: OUT is yours, as in the step test. The tuning fields can be edited but are not used.
- **Auto**: the controller computes OUT every 0.1 s of simulation time from SP and PV. The OUT
  buttons and the OUT box are disabled, and Modbus writes to OUT are refused (exception 3). You can
  still change SP, on the faceplate or by Modbus.
- The mode can also be switched by Modbus, with the A/M coil (see [Modbus registers](#modbus-registers)).
- Going from MAN to AUTO is **bumpless**: OUT does not jump, because the controller starts from the
  present OUT. This holds with Ti = 0 too: the controller then keeps a constant bias (set at the
  transfer, like a manual reset) so that OUT = bias + Kp × e. Going back to MAN keeps the present OUT.

The **Tuning** fields (type a value and press Enter; values are clamped to the range):

| Field | Meaning | Range | Default |
|---|---|---|---|
| Kp | Proportional gain, in % of OUT per % of error | 0 to 100 | 1 |
| Ti | Integral time, in seconds. 0 means no integral action. | 0 to 3600 | 30 |
| Td | Derivative time, in seconds. 0 means no derivative action. | 0 to 600 | 0 |
| Action | **Reverse** or **Direct** (see below) | | Reverse |

The controller is the ideal (ISA) form, the same one as the tuning calculator of the Analysis panel:

u = Kp × (e + 1/Ti × ∫e dt + Td × de/dt)

- The error e is SP − PV for **Reverse** action: when PV rises, OUT falls. This is the right action
  for this loop: more water in the tank must close the valve. **Direct** action uses e = PV − SP. With
  it the loop has positive feedback and OUT runs away to 0 or 100 %.
- PV is the transmitter output, noise included. The derivative acts on the PV, not on the error, and
  the PV goes through a first-order filter of Td / 10, so a change of SP does not kick OUT and the noise
  is limited.
- Anti-windup: the integral is frozen while OUT is at 0 or 100 % and the error would push it further.
- OUT is limited to 0 to 100 %. The FCV-101 stem still follows OUT at the stroke speed.

## The relay test

The **Relay test** button of the faceplate (or coil 2) puts LIC-101 in **RELAY** mode (blue), for the
relay feedback test that finds the critical gain and period of a loop. When it is switched on, the
present OUT becomes the **bias**. Then, every 0.1 s of simulation time:

- if PV < SP − h, OUT = bias + d;
- if PV > SP + h, OUT = bias − d;
- in between OUT does not change (hysteresis).

This is for the default Reverse action; with Direct action the two cases are swapped. **d** (amplitude,
0 to 50 %, default 10) and **h** (hysteresis, 0 to 10 %, default 0.5) are the two fields under the
button, or holding registers 5-8. PV oscillates around SP, and the amplitude and period of that limit
cycle give the ultimate gain Ku = 4d / (π √(a² − h²)), where a is the amplitude of the PV oscillation
(Ku = 4d / (π a) when h is negligible), and the ultimate period Pu. In Relay the OUT buttons and the OUT box
are disabled, and Modbus writes to OUT are refused. Click the mode button (or switch the test off) to
return to Manual with OUT equal to the bias; switching to Auto ends the relay too.

The relay switches OUT only when PV is outside the band SP ± h. If PV is already inside it when you
start (for example PV = SP in a steady state), nothing happens and OUT stays at the bias. Move SP a
little more than h away from PV first, for example SP = 52 % with PV at 50 %, and then switch the relay
on. The oscillation starts at once and is steady from the first cycle.

## Scenario files

A scenario (`.mbloop`) is a JSON file with the settings, and optionally the state to start from. All
keys are optional. **Save scenario...** writes the current settings and state. Open one from **File >
Open scenario...** or with `--scenario`. An invalid file is refused with a message that names the
key.

| Key (in `settings`) | Range | Default |
|---|---|---|
| `pumpSpeedPct` | 0 to 100 | 100 |
| `hvOpeningPct` | 0 to 100 | 50 |
| `deadTimeS` | 0 to 30 | 2 |
| `ltNoisePct` | 0 to 5 | 0.05 |
| `ltDampingS` | 0 to 60 | 2 |
| `fcvStrokeS` | 0 to 120 | 5 |
| `speedFactor` | 1, 2 or 5 | 1 |
| `outlet` | object: `mode` (`"valve"` or `"pump"`) and `flowLpm` (0 to 300) | valve, 150 |

`outlet` is written only when the mode is `"pump"`.

The optional `pid` object holds the controller: `mode` (`"manual"`, `"auto"` or `"relay"`), `kp` (0 to 100), `tiS`
(0 to 3600), `tdS` (0 to 600), `action` (`"reverse"` or `"direct"`) and the relay test settings `relayD`
(0 to 50) and `relayH` (0 to 10), written only when they are not the defaults or the mode is `"relay"`. The defaults are those of the
table in [The PID controller](#the-pid-controller). **Save scenario...** always writes it. With
`"mode": "auto"` the loop starts in Auto, entered bumplessly after the `state` is applied. A scenario
without `pid` (saved by version 1.3.0) loads with the default PID settings, in Manual.

The optional `state` object has `levelPct` (0 to 99), `outPct`, `spPct` and `stemPct` (0 to 100). Without it,
the loop starts at the steady state for OUT = 50 %.

[examples/loop101-step.mbloop](../examples/loop101-step.mbloop) has the default settings at speed ×1, for
the step test below. A teacher can save other scenarios: a longer dead time, more noise, a slower
valve, a smaller pump.

The optional top-level key `"process"` chooses the loop: `"level"` (the default), `"flow"` or
`"temperature"`. It is written only when it is not `"level"`, so level files are the same as before.
For the flow and temperature loops the `settings` object holds the keys of that loop, each optional. A
choice is written as its number (0 is the first choice). `speedFactor` is accepted for all loops. The
`state` object takes `outPct`, `spPct` and `stemPct`; `levelPct` and `outlet` are unknown keys there.
These loops start at the steady state for the saved OUT, with the valve at `stemPct`: a scenario saved
during a transient (a flow or a temperature still moving) restarts from that steady state, not from
the transient.

Flow loop 201 (`"settings"` keys):

| Key (in `settings`) | Range | Default |
|---|---|---|
| `pumpSpeedPct` | 0 to 100 | 100 |
| `hvOpeningPct` | 0 to 100 | 100 |
| `valveCharacteristic` | 0 (linear) or 1 (equal percentage) | 1 |
| `stictionPct` | 0 to 5 | 0 |
| `strokeS` | 0 to 30 | 2 |
| `deadTimeS` | 0 to 5 | 0.2 |
| `ftNoisePct` | 0 to 5 | 1 |
| `ftDampingS` | 0 to 10 | 0.5 |
| `speedFactor` | 1, 2 or 5 | 1 |

Temperature loop 301 (`"settings"` keys):

| Key (in `settings`) | Range | Default |
|---|---|---|
| `inletTempC` | 0 to 50 | 15 |
| `throughFlowLpm` | 5 to 40 | 20 |
| `steamPressureBar` | 0 to 6 | 3 |
| `valveCharacteristic` | 0 (linear) or 1 (equal percentage) | 0 |
| `strokeS` | 0 to 60 | 5 |
| `coilLagS` | 0 to 120 | 30 |
| `thermowellS` | 0 to 60 | 10 |
| `ttNoisePct` | 0 to 5 | 0.05 |
| `speedFactor` | 1, 2 or 5 | 1 |

A flow scenario, `examples/flow201-sticky-valve.mbloop`:

```json
{
  "format": "modbus-loop-scenario",
  "version": 1,
  "process": "flow",
  "settings": { "stictionPct": 2, "speedFactor": 1 },
  "pid": { "mode": "auto", "kp": 0.3, "tiS": 1, "tdS": 0, "action": "reverse" },
  "state": { "outPct": 50, "spPct": 55, "stemPct": 50 }
}
```

A temperature scenario, `examples/temp301-low-flow.mbloop`:

```json
{
  "format": "modbus-loop-scenario",
  "version": 1,
  "process": "temperature",
  "settings": { "throughFlowLpm": 10, "speedFactor": 5 },
  "pid": { "mode": "manual", "kp": 1.49, "tiS": 128, "tdS": 0, "action": "reverse" },
  "state": { "outPct": 30, "spPct": 64.7, "stemPct": 30 }
}
```

The examples of the other loops are in the `examples` folder: `flow201-step.mbloop` (defaults, Manual),
`flow201-linear-valve.mbloop` (linear valve, Manual at OUT 30 %), `temp301-step.mbloop` (defaults at speed
×5, Manual) and `temp301-cold-inlet.mbloop` (Auto with Kp 1.49 and Ti 128 s, at SP 56.4 °C).

## Exercise: step test with Modbus Control

You measure the process at OUT = 50 %: the K, L and T of a first-order model with dead time. Then you
compare them with the theory. See [Analysis](USER_GUIDE.md#analysis-step-response) in the User Guide
for the panel.

1. Start the simulator with `bin\modbus_loop_sim.exe --scenario examples\loop101-step.mbloop`, run
   from the installation folder (see [Starting it](#starting-it))
   (or start it from the Start menu: the default speed ×1 is right). The level is steady at 50 %.
2. Start Modbus Control. It starts with an empty project, so choose **File > Open example...** and open
   [examples/loop101.mbproj](../examples/loop101.mbproj). The project
   connects to `127.0.0.1:1601`, unit 1, with four tags: **LT-101 PV** (input register 1), **LIC-101 SP**
   (holding register 1), **LIC-101 OUT** (holding register 3) and **LIC-101 A/M** (coil 1). Click
   **Connect**.
3. Wait 10 s. **LT-101 PV** is about 50 % and flat. The Trend shows PV and OUT.
4. In the **Quick write** dock, click **B: 60** to step OUT from 50 to 60 % (**A: 50** goes back).
   The write confirmation appears if it is turned on.
5. Wait until PV is steady, about 2.5 minutes (five time constants). The PV rises to about 72 %.
6. Open the **Analysis** dock. The project already has **LT-101 PV** as the PV and **LIC-101 OUT** as the
   CO. Click **Find step**, or place C1 just before the step and C2 after the PV has settled with
   **Place cursors**. Check the cursors on the Trend.
7. Read K, L and T. Hover over them to see the formulas.

**What to expect.**

- **K** (about 2.2 %/%): ΔPV/ΔCO = (72 − 50) / (60 − 50). It matches the table of settled levels.
- **L**: the dead time of 2 s, plus the delays of the FCV-101 stroke (a 10 % move takes 0.5 s) and of the
  LT-101 damping (2 s). With the default method, Smith, L is about 4 s. The project polls every 100 ms,
  so the Trend resolves it well at ×1.
- **T**: about 32 to 33 s with Smith. The theory says 2 × A × h / Qhv = 28 s at 50 % and 34 s at 72 %,
  and the step covers both. A model fitted on the 63.2 % point gives a value between them.

**Try the other method.** In the **Model** group, choose **0 % / 63.2 % (two points)**. L becomes much
shorter (between about 0.3 and 1.2 s) and it changes when you move C1: it is 1.2 s with C1 10 s before the
step and 0.25 s with C1 0.5 s before it. T is about 35 s. With the Ziegler-Nichols rule, a check appears
in the list. With a 0 % lower point, L is the moment the PV first leaves its starting value. The small
lags after the dead time (the LT-101 damping, the valve stroke) bend the start of the curve but do not
delay that first movement, so they go into T and L comes out too short. Smith uses two points on the
rising part of the curve and is not affected.

**Why does a bigger step give a larger T?** The outflow follows √h, so the tank is slower at high levels.
Step from 50 to 70 % and T is larger than for 50 to 60 %, and K is larger too (2.4 against 2.2 %/%).
Step from 50 to 30 % and both are smaller. A linear process would give the same K and T each time.
When you tune a PID from these numbers, tune for the operating point you will use.

**Load disturbance.** Set OUT back to 50 % and wait for the steady state. Then move the **HV-102** slider from 50 to 60 %.
OUT does not change, and the level falls to about 35 %, because the outlet is larger. The loop has no
regulator action, so the level does not come back. In the Analysis panel, with the CO set to **Typed
ΔCO**, you can measure the response to a disturbance, but there is no ΔCO to give a K.

**Overflow.** Write 80 to **LIC-101 OUT**. The level rises to 99 % and stays there. The overflow line turns
colour, and with **Show process data** you see the overflow flow in L/min. PV stays at 99 % whatever
OUT, so the process gain is zero there. A step test that goes into the overflow gives a wrong K and T.
Keep OUT at 70 % or below with the default settings.

**Other things to try.** Change the dead time, the noise or the stroke time in a scenario file and
repeat the test. Lower the pump speed to 70 %: the same OUT then gives a lower level. Close HV-102 (0 %)
and the tank fills up to the overflow.

## Exercise: closed loop

You put the controller in Auto with the settings that the step test gave, and compare tuning rules.
Do the [step test](#exercise-step-test-with-modbus-control) first, so that K, L and T are in the
Open loop area of the Analysis panel.

**1. Read the tuning.** In the **Open loop** area of the **Analysis** dock, the Tuning group turns K, L and T into settings. With
the numbers of the step test with the Smith method (K 2.2 %/%, L about 4 s, T about 32 s) you get
roughly the values below, with the overshoot (as a percentage of the 10 % step) and the settling time (2 % band)
measured for SP 50 to 60 %. Yours will differ a little. The PV and the OUT of this loop are both in %,
so the Kp of the table (in % per %) can be typed as it is.

| Rule | Controller | Kp (about) | Ti (about) | Overshoot | Settles in |
|---|---|---|---|---|---|
| IMC / lambda, λ = Auto (= L) | PI | 1.9 | 32 s | about 5 % | about 27 s |
| SIMC, λ = Auto (= L) | PI | 1.9 | 32 s | about 6 % | about 27 s |
| Ziegler-Nichols | PI | 3.4 | 13 s | about 60 % | about 52 s |
| Cohen-Coon | PI | 3.4 | 10.5 s | about 73 % | about 65 s |

Do not take these values from a 0 % / 63.2 % model. Its L is too short, and Ziegler-Nichols then gives a
Kp of about 12 or more. The limit of this loop with P only is about Kp 8.5, so the loop does not settle: OUT
swings between 0 and 100 %.

**2. Start in Auto.** Set OUT to 50 % and wait for the steady state (PV and SP are both 50 %). On the
faceplate, type Kp and Ti (Td stays 0, Action Reverse), then click **MAN**. It becomes **AUTO**, and
OUT does not move.

**3. Step the setpoint and measure it.** In Modbus Control, open the Trend and set its left axis to 0 to
100: right-click the left Y axis and choose **0 to 100** (see [Y-axis ranges](USER_GUIDE.md#y-axis-ranges)
in the User Guide). The Trend then does not rescale while the loop moves. Plot PV and OUT on that axis.
Then write 60 to **LIC-101 SP**.

With the default values (Kp 1, Ti 30 s) PV rises to 60 % with no overshoot and stays within 0.5 % of
SP after about 30 s. OUT first jumps by Kp × 10 % = 10 %, to 60 %, then falls back and settles at about
55 %, the OUT that holds a level of 60 % with HV-102 at 50 %.

Now measure it in the **Analysis** dock:

- Click **Closed loop**, below the Controller group. In **1. Signals**, choose **LIC-101 SP** as the
  **Setpoint (SP)**. The project has already chosen the PV and the CO (**LIC-101 OUT**).
- Place C1 just before the setpoint change and C2 after PV has settled, with **Place cursors** on the
  Trend. **Find step** is made for open-loop tests, so place the cursors yourself.
- In **3. Test**, choose **Setpoint step** and a **2 %** settling band.
- In **4. Performance**, read **Overshoot**, **Settling time**, **Decay ratio** and **IAE**. With
  Kp 1 and Ti 30 s there is no overshoot, and the decay ratio shows "—", because the response does not
  oscillate. Hover over a value to see how it is defined. **Output max** and **Output travel** tell
  you how hard OUT worked.

**4. Compare the rules.** Return SP to 50 %, then try each pair of values in turn: type Kp and Ti on the
faceplate and write SP to 60 % again. Place the cursors around each step and read the same four numbers
in the Performance table. The settling time depends on the band, so keep the same band for all the
tests. The Ziegler-Nichols PI is the most aggressive: its Kp is larger and its Ti shorter. PV overshoots
by more than half of the step (it peaks near 66 %) and oscillates before it settles, so its decay ratio
is large and its IAE is the worst. Ziegler-Nichols aims at a quarter-amplitude decay and at rejecting
disturbances, not at clean setpoint changes. IMC and SIMC with λ = L overshoot by a few percent. A
larger λ is slower and gentler.

**Predict before you try.** The model of the step test lets the panel predict these responses. In
**5. Prediction**, tick **Predict from the open-loop model**. The **Model** line shows K, L and T
(about 2.2 %/%, 4.0 s and 32.5 s): the panel took them from the step test and keeps them, so you can
move the cursors to the setpoint step. Type the Kp and Ti of the tuning, or choose the rule in the
Tuning group of the **Open loop** area and use **Take tuning** and **Use**. The **Predicted** column
appears beside **Measured**, and the predicted PV and OUT are drawn as dashed curves on the Trend. With
the model K 2.2 %/%, L 4.0 s and T 32.5 s the panel predicts, for the 10 % step and a 2 % band:

| Rule | Controller | Predicted overshoot | Predicted settling time |
|---|---|---|---|
| IMC / lambda, λ = Auto (= L) | PI | about 4.7 % | about 24.5 s |
| Ziegler-Nichols | PI | about 70 % | about 59 s |

Compare them with the measured values of the table above (about 5 % and 27 s for IMC, about 60 % and
52 s for Ziegler-Nichols). The prediction is close for IMC and too pessimistic for Ziegler-Nichols. The
model is a first-order lag with a dead time: it ignores the tank's nonlinearity (T is not the same at 50
and at 60 %) and the small lags of the valve and of the LT-101 damping. The more aggressive the tuning,
the more those details matter, so the prediction and the real loop agree less.

**5. Load disturbance.** With the loop in Auto and PV steady at SP (60 %), move the **HV-102**
slider from 50 to 60 %. The outlet is larger, so PV falls at first. The controller opens the valve,
and the integral action brings PV back to SP: OUT ends at about 66 %, against about 55 % before.
Measure it with the **Disturbance** test: in **3. Test** of the Closed loop area, choose
**Disturbance**, and place C1 just before you move the slider and C2 after PV is back at SP. The table
now shows the **Max deviation** (the dip of PV), the **Time of max deviation** and the **Settling
time** (the band is a percentage of the maximum deviation), with the IAE and the output rows. Compare
the dip in PV and the movement of OUT for different tunings. To predict the dip, tick **Predict from
the open-loop model** and type about −11 in **Load step (CO units)**: a bigger outlet acts like 11 %
less OUT, which is what the controller has to give back at the end.

Now type Ti = 0 (P-only) and repeat from a steady state. PV no longer returns to SP: an **offset**
remains, because a P controller needs an error to give a different OUT. A larger Kp makes the offset
smaller. The offset is (OUT at the new steady state - the bias) / Kp, where the bias is the OUT at the moment
you switched to AUTO. Switching to AUTO with Ti = 0 does not make OUT jump, as explained in
[The PID controller](#the-pid-controller).

**6. The wrong action.** In Auto with Ti = 30 s, set **Action** to **Direct**. The controller now
opens the valve when PV is above SP, which adds water. PV moves away from SP and OUT runs away to 100 %
(PV above SP) or to 0 % (PV below SP) and stays there. Set the Action back to Reverse and click
**AUTO** to return to **MAN**, then set OUT by hand if the level has gone to the overflow or to empty.

**Derivative and noise.** Derivative action reacts to how fast PV changes, and noise changes fast, so
D amplifies it: OUT jitters even when the level is steady, and the valve works for nothing. The
transmitter damping (2 s by default) smooths the noise before the regulator sees it. Set
`ltDampingS` to 0 in a scenario file and add Td: OUT chatters by several %. With the damping back, it
calms down, but the damping also adds a lag to the loop. This is why most level loops are run as PI
(Td = 0).

**Other things to try.** Add Td (for example Td = L / 2) and look at the noise on OUT. Make the dead
time longer in a scenario file and see how the same tuning behaves. Try a setpoint of 80 %: at that
level the process is slower and its gain is higher, so a tuning made at 50 % is less stable.

## Exercise: integrating level

With a pumped outlet the level is an integrator. You measure its gain Kv and its dead time L, tune a PI
controller with the IMC / lambda rule, check the tuning with the prediction, and then try it in Auto.
See [Integrating process](USER_GUIDE.md#integrating-process) in the User Guide for the panel.

**1. Load it.** In Modbus Control, choose **Simulation > Load simulation...**, select "Level loop LIC-101,
pumped outlet (integrating)" and press **Load**. The pump P-102 draws 150 L/min whatever the level, and
OUT = 50 % brings 150 L/min, so the level holds at 50 % and does not move. If it has drifted, choose **File
> Reset** in the simulator. Wait 10 s: PV is flat.

**2. Do a pulse test.** In the **Quick write** dock click **B: 60** to step OUT from 50 to 60 %. After about
30 s click **A: 50** to bring OUT back. The level starts to rise after about 4 s, at a constant rate, and
stops when OUT is back at 50 %. A step that you do not undo would run the level up to the overflow
in about 70 s, so the pulse is the safe way to measure an integrating process.

**3. Measure it.** Open the **Analysis** dock, **Open loop** area. In **3. Model**, set **Process type** to
**Integrating**. The project already has LT-101 PV as the PV and LIC-101 OUT as the CO. Place C1 about 10 s
before the step and C2 about 15 s after OUT came back, with **Place cursors**. Read the results:

| Row | Value (about) | Why |
|---|---|---|
| Slope before | 0 %/s | The flows were equal. |
| Slope after | 0.71 %/s | A step of +10 % of OUT is +30 L/min. The tank area is 0.0707 m², so the level rises at 0.0005 m³/s ÷ 0.0707 m² = 0.0071 m/s. |
| ΔCO | 10 % | The first jump of the pulse. |
| Kv | 0.071 %/s/% | 0.71 %/s ÷ 10 %. |
| L | 4.2 s | The pipe dead time of 2 s, plus half of the 0.5 s that FCV-101 needs for the 10 % move (0.25 s; the full stroke is 5 s), plus the 2 s damping of LT-101. |
| Fit error | Good (below 1 %) | The ramp model is a straight line. |

The checks list should be empty. The panel recognises the pulse by itself. If you only step OUT and
do not come back, the same Kv and L come out, but the level keeps rising: stop it before 99 %.

**4. Tune.** In **4. Tuning**, choose **IMC / lambda** and leave λ on **Auto (= L)**. The PI row gives about
Kp 2.5 and Ti 12.7 s. Try the other rules and a larger λ. These are the PI rows with the measured results
in Auto, for a setpoint step from 50 to 60 % (the overshoot as a percentage of the 10 % step, the
settling time in a 2 % band):

| Rule | Kp (about) | Ti (about) | Predicted | Measured in Auto |
|---|---|---|---|---|
| IMC / lambda, λ = Auto (= L) | 2.5 | 12.7 s | 83 % overshoot, 65 s | 71 % overshoot, 57 s |
| IMC / lambda, λ = 13 s | 1.5 | 30 s | 29 %, 76 s | 29 %, 76 s |
| SIMC, λ = Auto (= L) | 1.7 | 34 s | 28 %, 83 s | 27 %, 86 s |
| Ziegler-Nichols | 3.0 | 14 s | 95 %, 90 s | 75 %, 60 s |

The overshoot is large. This is how a PI controller behaves on an integrating process: while the level
is below SP the integral term keeps adding up, and it can only be unwound by an error of the other sign.
A larger λ is gentler. Cohen-Coon has no rule for an integrating process.

**5. Predict, then try.** In the **Closed loop** area, in **5. Prediction**, tick **Predict from the
open-loop model**. The **Model** line reads Kv and L (about 0.071 %/s/% and 4.2 s). Type the Kp and Ti of
the rule, or use **Take tuning**. The **Predicted** column and the dashed curves show what the model
expects. Then, in the simulator, choose **File > Reset** (level 50 %, OUT 50 %, in Manual). On the
faceplate type Kp and Ti (Td stays 0) and click **MAN** to go to **AUTO**. Write 60 to **LIC-101 SP**
and measure the step in the **Closed loop** area (see [Exercise: closed loop](#exercise-closed-loop)).
The prediction and the measurement are close for λ = 13 s and a bit apart for the aggressive tunings,
for which the small lags that the model ignores (the valve stroke and the damping of LT-101) matter more.

**6. Load disturbance.** With the loop in Auto at SP = 50 %, move **Outlet pump flow** from 150 to
165 L/min. The outlet draws 15 L/min more, so PV falls and the controller opens the valve. With
IMC / lambda and λ = L, PV dips by about 2 % after about 11 s, and comes back to SP within about 60 s. OUT
ends at 55 % (165 L/min needs 55 %). Measure it with the **Disturbance** test and a load step of −5 (the
bigger outlet acts like 5 % less OUT, since 1 % of OUT is 3 L/min): the prediction gives a dip of about
2.4 %. With λ = 13 s the dip is larger (about 3 %) and the recovery slower (about 85 s). A controller on
an integrating process is tuned for how well it rejects the load, with λ as the compromise.

**Other things to try.** Place C2 while the level is still ramping (before OUT comes back) and choose
**Self-regulating**: the check "The PV is still ramping at C2: is this an integrating process? Choose
Integrating in Process type." appears. Do the pulse downwards (OUT 40 % for about 30 s) and click **Keep
this result** after each pulse: Kv and L come out the same, because the ramp does not depend on the level
(unlike the self-regulating tank, whose gain changes with the level), and the Kept results checks stay
quiet. Change the outlet pump flow and the OUT that balances it changes with it.

## Exercise: relay test

The relay test finds the ultimate gain Ku and the ultimate period Pu of a loop without taking it to
the edge of instability. You measure them on LIC-101 in the Ultimate test area, and compare the two
closed-loop tuning rules in Auto. See [Ultimate test](USER_GUIDE.md#ultimate-test) in the User Guide
for the panel. Use the "Level loop LIC-101, step test" simulation.

**1. Start from a steady level.** Load the simulation (or choose **File > Reset** in the simulator). PV is
50 % and OUT is 50 %, in Manual. Write 52 to **LIC-101 SP**, so that PV is more than h away from SP: the
relay does nothing while PV is within SP ± h.

**2. Switch the relay on.** On the faceplate, check d = 10 % and h = 0.5 %, and click **Relay test**. The mode
button shows **RELAY**. The present OUT (50 %) becomes the bias. OUT now switches between 60 % and
40 % and PV oscillates around SP, with a period of about 19 s and a swing of PV from about 49.4 to
54.2 %. The oscillation is steady from the first cycle. Let it run for 5 or more cycles (about 100 s), so
that you can leave out the start. To follow the loop on the Trend, plot PV and OUT on the same axis.

**3. Measure it.** In the **Analysis** dock, click **Ultimate test**. In **1. Signals** the PV and the CO are
already LT-101 PV and LIC-101 OUT. Place C1 and C2 around 4 cycles with **Place cursors**. In **3.
Test**, choose **Relay test**, leave the **Relay amplitude d** on **From the CO** and type 0.5 in **Hysteresis
h**. Read the results (about):

| Row | Value | Why |
|---|---|---|
| Amplitude a | 2.4 % | Half of the swing of PV. |
| Relay amplitude d | 10 % | Half of the swing of OUT (60 % minus 40 %). |
| Pu | 19 s | The mean time between peaks. |
| Ku | 5.4 %/% | 4 × 10 / (π √(2.4² − 0.5²)). |
| Cycles | 4 or more | A check asks for at least 3. |

**4. How good is Ku?** The relay estimate is approximate. The describing function uses the first harmonic
of the oscillation, and the PV of this tank, which is dominated by its lag, is close to a triangle. The
estimate is typically 10 to 20 % low. Here it is lower, about a third, because of the hysteresis and the
valve and transmitter lags. For comparison, with a P-only controller this loop starts to oscillate
steadily at about Kp 8.5, with a period of about 14 s. So the relay values are on the safe side: they
give gentler settings than the true Ku and Pu would.

**5. Tune.** In **5. Tuning**, compare the rules. The PI rows give (about):

| Rule | Kp | Ti | Measured in Auto, SP 50 to 60 % |
|---|---|---|---|
| Ziegler-Nichols (closed loop) | 2.4 | 16 s | 35 % overshoot, settles in 29 s |
| Tyreus-Luyben | 1.7 | 42 s | no overshoot, settles in 68 s |

The PID rows are Ziegler-Nichols 3.2, 9.5 s and 2.4 s, and Tyreus-Luyben 2.5, 42 s and 3.0 s (Kp, Ti and Td).

**6. Try them in Auto.** Click the mode button to leave the relay (OUT returns to the bias, in Manual) and
write SP = 50 %. Wait until PV is steady at 50 %. Type Kp and Ti on the faceplate and click **MAN**
to go to **AUTO**, then write 60 to **LIC-101 SP** and measure the step in the **Closed loop** area. The
Ziegler-Nichols PI overshoots and settles quickly, the Tyreus-Luyben PI does not overshoot and is
slow. Tyreus-Luyben was designed for this: the same Ku and Pu, a gentler rule.

**Other things to try.** Change d to 5 % (and h to 0.25 %): the amplitude falls to about half and Ku comes
out about the same (about 5.9 %/%). Set h to 0: Ku comes out higher (about 6.6 %/%), so the hysteresis is
part of the estimate. Switch the relay on and off from Modbus Control with coil 2 (see
[Modbus registers](#modbus-registers)), and write d and h in holding registers 5 to 8.

## Exercise: flow loop

You measure the flow process at OUT = 50 %, tune FIC-201 with three rules, and compare them in Auto.
The loop is fast, so the times are seconds. For the panels, see [Analysis](USER_GUIDE.md#analysis-step-response)
in the User Guide.

1. In Modbus Control, choose **Simulation > Load simulation...**, select "Flow loop FIC-201, step test" and
   press **Load**. The simulator starts in Manual with OUT at 50 % and the flow at 100 L/min. The speed ×1
   is right for this loop. (Or start `bin\modbus_loop_sim.exe --scenario examples\flow201-step.mbloop`
   from the installation folder, see [Starting it](#starting-it).)
2. Wait 10 s. **FT-201 PV** is about 50 % and flat, with a little noise.
3. In the **Quick write** dock, click **B: 60** to step OUT from 50 to 60 %. Wait 10 s.
4. Open the **Analysis** dock, **Open loop** area. The project already has the PV and the CO
   (**FIC-201 OUT**). Click **Find step**, or place C1 just before the step and C2 after PV has settled with
   **Place cursors**.
5. Read K, L and T. Expect K about 1.4 %/% (2.7 L/min for each % of OUT), L about 0.5 s and T about 0.7 s
   with the Smith method. The project polls every 100 ms, so L is only a few samples long: zoom the Trend
   on the step before you read it.

**Tune it.** In **Open loop**, in the Tuning group, compare the rules. The PI rows from this model are
(about):

| Rule | Controller | Kp | Ti |
|---|---|---|---|
| IMC / lambda, λ = Auto (= L) | PI | 0.50 | 0.66 s |
| Ziegler-Nichols | PI | 0.91 | 1.6 s |
| Cohen-Coon | PI | 0.97 | 0.7 s |

6. Set OUT to 50 % and wait for a steady state (PV and SP at 100 L/min). On the faceplate, type the Kp and
   Ti of the rule, leave Td at 0 and the action at Reverse, then click **MAN** to go to **AUTO**.
7. Write 120 to **FIC-201 SP** (Modbus Control sends 60 %, so this is a +10 % step of the range). In the
   **Closed loop** area, place C1 before the change and C2 after PV has settled, choose **Setpoint step**
   and read the **Overshoot** and the **Settling time**. Expect about these values, measured in the
   same way: IMC about 3.7 % and 2.5 s; Ziegler-Nichols no overshoot and 7.1 s; Cohen-Coon about 44 % and
   a long settling.
8. Write 100 to **FIC-201 SP**, wait for the steady state, and repeat steps 6 and 7 for the other rules.

**Why not derivative.** Type Td = 0.2 s with the IMC values and repeat the step with PV steady. The
derivative acts on the noise of FT-201 (±1 %, a new value every 0.05 s). OUT jitters even when the flow
is steady, and the valve works for nothing. Keep Td at 0 for this loop, as for the level loop.

**Damping of FT-201.** The damping is a scenario setting. Copy `examples\flow201-step.mbloop` to two new
files, set `"ftDampingS"` in `"settings"` to 0 in one and to 2 in the other, and start the simulator with
each one (`--scenario`, from the installation folder). Watch the noise of **FT-201 PV** on the Trend, then
repeat the step test. A larger damping gives a smoother PV, but it adds a lag: L and T grow, and the tuning
from step 5 is no longer the best.

## Exercise: sticky valve

The valve of this loop has a dead band (stiction): the stem sticks, then slips. A PI loop in Auto then
hunts. You see the cycle, compare the controller output with the valve position, and find the cause.

1. Load "Flow loop FIC-201, sticky valve" with **Simulation > Load simulation...**. The simulator starts in
   Auto at SP 55 % (110 L/min), with FCV-201 stiction 2 %, Kp 0.3 and Ti 1 s. The valve starts at 50 %,
   so the controller has to move it at once.
2. Wait about a minute, for two or three cycles. PV cycles around SP by about 2.2 % of the range (about
   4.5 L/min peak to peak), with a period of about 28 s.
3. Add **FCV-201 position** to the Trend (the project does not plot it: turn its plot on). Compare it with
   **FIC-201 OUT**. OUT moves smoothly, but the stem stays and then slips.
4. In the window, set **FCV-201 stiction** to 0 %. PV settles on SP: the PI works, and the valve is the cause.
5. Set the stiction back to 2 %, then click **AUTO** to go to **MAN** and set OUT to 50 %. In **Open loop**,
   make an up step (OUT 50 to 55 %, typed in the OUT box), click **Keep this result**, then a down step
   (OUT 55 to 50 %) and click **Keep this result** again. The two kept results differ. With stiction the
   stem moves in a different way for each direction.
6. Two ways to calm the loop: less integral action (type Ti = 2 s: the period grows to about 52 s, and
   the valve moves less often), or Manual (the loop is open, so the valve no longer hunts, but the flow is
   not controlled any more). The cure for the cause is the valve itself.
7. Load "Flow loop FIC-201, linear valve" (it starts in Manual at OUT 30 %, flow 149 L/min). Make the same
   10 % step at OUT 30 % with the linear valve and with the equal percentage valve (the default), and
   compare the K. With the linear valve the gain falls as the valve opens. With equal percentage it rises
   with the opening (the steady flow is 52 L/min at 30 % and 100 L/min at 50 %).

## Exercise: temperature loop

This process is slow. Its dead time is long and its time constant is minutes. You measure it, compare the
tuning rules, check the prediction in Auto, and find the ultimate gain with the relay test.

1. Load "Temperature loop TIC-301, step test". The simulator starts in Manual at OUT 50 % (56.4 °C), with
   the inlet at 15 °C and a through-flow of 20 L/min. The speed is ×5. Wait until **TT-301 PV** is flat.
2. In the **Quick write** dock, click **B: 60**. Wait about 2 minutes of clock time (10 minutes of process
   time) for the PV to settle.
3. Open **Analysis**, **Open loop**, and read K, L and T. Expect K about 0.83 %/%, and about 10 s for L
   and 25 s for T on the clock: multiply the times of Modbus Control by 5 to get the process times (52 s
   and 127 s, see [The window](#the-window)).
4. In the Tuning group, compare the PI rows (process times): IMC / lambda, λ = Auto (= L), Kp 1.49,
   Ti 127 s; Ziegler-Nichols, Kp 2.67, Ti 173 s; Cohen-Coon, Kp 2.78, Ti 94 s.
5. Set OUT to 50 % and wait until PV is flat at 56.4 °C. Type the Kp and Ti of the rule, then click **MAN** to
   go to **AUTO**. Write 66.4 to **TIC-301 SP** (+10 °C) and measure the step in **Closed loop**: C1
   before the change, C2 after PV has settled. Expect about: IMC 5 % overshoot and 348 s to settle;
   Ziegler-Nichols 17 % and 403 s; Cohen-Coon 45 % and 664 s. The settling times are process times.
6. In **Closed loop**, tick **Predict from the open-loop model** and compare the dashed predicted curves,
   and the Predicted column, with the measured ones for each rule.
7. Relay test: write 58.4 to **TIC-301 SP** (2 °C above PV), so PV is outside the band SP ± h. Check d = 10 %
   and h = 0.5 % (for this loop 0.5 % of the range is 0.5 °C) and click **Relay test**. OUT switches between
   60 % and 40 %. The cycle of this loop is long, so let it run for several cycles. Then, in the **Ultimate
   test** area, place C1 and C2 around four cycles, choose **Relay test** and read the results as in
   [Exercise: relay test](#exercise-relay-test).

## Exercise: low flow and disturbances

The gain and the dead time of this loop depend on the through-flow. A tuning that is right at 20 L/min
overshoots more at 10 L/min. Then you disturb the loop with the inlet temperature.

1. Load "Temperature loop TIC-301, low through-flow". The simulator starts in Manual at OUT 30 % (64.7 °C),
   with a through-flow of 10 L/min.
2. Once PV is flat, type 40 in the **OUT** box of the faceplate and press Enter. Wait for PV to settle
   (about 2 minutes of clock time at ×5).
3. In **Open loop**, read K, L and T. Expect K about 1.60 %/%, L about 72 s and T about 227 s (process
   times). At 20 L/min the same step gave K 0.83 %/%, L 52 s and T 127 s: the gain is larger, and the
   dead time and the time constant are longer.
4. Type Kp 1.49 and Ti 128 s (the tuning of the step at 20 L/min), set SP to 64.7 °C and click **MAN** to go
   to **AUTO**. Write 74.7 to **TIC-301 SP** and measure the step in **Closed loop**. The overshoot is larger
   than the 5 % measured at 20 L/min. Move the **Through-flow** slider back to 20 L/min and repeat to see
   the difference.
5. Load "Temperature loop TIC-301, cold inlet (disturbance)". It starts in Auto at SP 56.4 °C, with the
   inlet at 15 °C and a through-flow of 20 L/min.
6. In **Closed loop**, **3. Test**, choose **Disturbance**. Place C1 before you write the inlet temperature
   and C2 after PV is back at SP.
7. In Modbus Control, write 5 to the **Inlet temperature** tag (the window's **Inlet temperature** slider
   does the same). A disturbance is accepted in Auto. The colder inlet pulls PV down, and the controller
   opens TV-301 to bring it back. Read the **Max deviation**, the **Time of max deviation**, the
   **Settling time** and the movement of OUT in the table.
8. Write 15 back to **Inlet temperature** to end the disturbance, and measure the return with the same
   test.

