<img src="assets/icon/png/logo-128.png" alt="Modbus Control logo" width="96" align="right">

# Modbus Control

A Windows desktop client for reading and writing Modbus TCP registers, with a live trend graph,
measurement cursors and a step-response analysis view. It comes with a test server that simulates
signals.

## Download

Get the installer from the [latest release](https://github.com/francisboudreau7/modbus-control/releases/latest)
and run it (Windows 10/11, 64-bit). Read the guides online at **https://francisboudreau7.github.io/modbus-control/** (English and
French), or in this repository: start with the [Quick Start](docs/QUICK_START.md), then see the
[User Guide](docs/USER_GUIDE.md) for every option.

En français : [Guide de démarrage rapide](docs/fr/GUIDE_DEMARRAGE_RAPIDE.md) ·
[Guide de l'utilisateur](docs/fr/GUIDE_UTILISATEUR.md).

A portable zip, `ModbusControl-<version>-portable.zip`, is also attached to the release. Extract it anywhere and
run `bin\modbus_control.exe`; the settings are kept in `bin\settings` next to the programs. Unblock the zip before
extracting it (right-click > Properties > Unblock), so that Windows SmartScreen does not warn on every program.

## Features

- Holding registers (FC03 read, FC06/FC16 write) and input registers (FC04 read)
- Coils (FC01 read, FC05/FC15 write) and discrete inputs (FC02 read), shown as ON/OFF with step curves on the trend
- `int16`, `uint16`, `int32`, `uint32` and `float32` values with gain/offset scaling and a selectable
  byte order (ABCD, CDAB, BADC, DCBA)
- Live trend with two cursors (Δt, ΔY), zoom, pan and a second Y axis
- Y-axis ranges: fix each Y axis from its right-click menu, the axis wheel or Shift + wheel, and save them
  in the project
- Analysis panel for step tests: K, L and T of a first-order model with dead time, from the cursors,
  with method presets (0 % / 63.2 %, Smith, Sundaresan-Krishnaswamy, tangent, custom), a comparison
  of the methods, plain-language checks, a tuning calculator (Ziegler-Nichols, Cohen-Coon, IMC /
  lambda, SIMC) in the form of your controller (ideal, series or parallel; gain or proportional band;
  repeats per minute) and tooltips that show the formulas with your numbers
- Closed-loop analysis of a loop in Auto: overshoot, settling time, decay ratio, IAE and other
  measures of a setpoint step or a disturbance, and the response predicted from the model
- Safe writes: confirmation, per-tag Min/Max limits, checks for 32-bit values, one-click Quick A/B
  presets; 32-bit values are always written with one FC16 request
- Add tag dialog: reads the register and detects whether it holds a 16-bit value or a float32
  before the tag is added
- Encoding detection: works out the type and byte order of 32-bit values from what the device
  sends, flags 16-bit tags that sit on half of a float32, and asks before writing until confirmed
- Export of the graph (PNG, SVG, PDF) and of the data and analysis results (CSV)
- Projects (`.mbproj`) and recorded sessions (`.mbsession`) to review offline
- French interface: Options > Language (system language, English or Français)
- Test server `modbus_test_server` with simulated signals, coils and fault injection
  ([docs/TEST_SERVER.md](docs/TEST_SERVER.md))
- Loop simulator `modbus_loop_sim`: level, flow and temperature control loops (P&ID, faceplate) that are
  Modbus TCP servers, for step tests and classes ([docs/LOOP_SIMULATOR.md](docs/LOOP_SIMULATOR.md))
- PID auto mode in the loop simulator: switch LIC-101 to AUTO, enter Kp, Ti and Td and test a tuning on a
  closed loop
- Simulation > Load simulation: starts the loop simulator and connects to it in one step

## Try it

Start the test server, then open the demo project and click **Connect**:

```bat
modbus_test_server.exe --port 1502
modbus_control.exe examples\demo.mbproj
```

Write a new value to **Setpoint** and watch **Lag** follow it, then measure its step response in the
**Analysis** panel.

Or measure a simulated level loop: start `modbus_loop_sim.exe --speed 5`, open
`examples\loop101.mbproj` and step **LIC-101 OUT** (see the [loop simulator guide](docs/LOOP_SIMULATOR.md)).

## Build from source

Requirements: Visual Studio 2022 Build Tools (C++), CMake 3.25+ and Ninja, [vcpkg](https://vcpkg.io)
with `VCPKG_ROOT` set (installs libmodbus), and Qt 6.10.3 `msvc2022_64`:

```bat
pip install aqtinstall
aqt install-qt windows desktop 6.10.3 win64_msvc2022_64 -O C:\Qt
```

From an "x64 Native Tools Command Prompt for VS 2022":

```bat
cmake --preset msvc-debug
cmake --build --preset msvc-debug
ctest --preset msvc-debug
```

Qwt 6.3.0 is downloaded and built during configuration. Binaries land in `build\<preset>\bin`. Use
`msvc-release` for a release build, and `-DQT_ROOT=<path>` for another Qt location. The installer is
built with `installer\build_installer.ps1` (Inno Setup 6; see [installer/README.md](installer/README.md)).

## AI disclosure
Claude Code(Opus 5.5) was used to generate almost all the code in this project.
## License

MIT (see [LICENSE](LICENSE)). Modbus Control links dynamically to Qt 6 (LGPL-3.0), Qwt 6.3
(Qwt License) and libmodbus (LGPL-2.1+).
