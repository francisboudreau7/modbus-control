<img src="assets/icon/png/logo-128.png" alt="Modbus Control logo" width="96" align="right">

# Modbus Control

[![Build and test](https://github.com/francisboudreau7/modbus-control/actions/workflows/build.yml/badge.svg?branch=main)](https://github.com/francisboudreau7/modbus-control/actions/workflows/build.yml)

Teach process control with a real step test, on a simulated tank or on your own Modbus TCP controller.
Free, for Windows, in English and French.

![A step test on the simulated tank: the output steps, the level follows, and the model gives K, L and T](docs/images/en/demo.gif)

In one class, students can:

- run a **step test** on a simulated level, flow or temperature loop, with no hardware;
- read **K, L and T** from the curve and see the formula behind every number;
- compare **tuning rules** (Ziegler-Nichols, Cohen-Coon, IMC / lambda, SIMC) and try the settings in automatic;
- hand in a **PDF lab report**, or save the recording and finish at home.

The application guides the test. The student decides when the curve has settled and which settings to use.

## Download

Get the installer from the [latest release](https://github.com/francisboudreau7/modbus-control/releases/latest)
(Windows 10 or 11, 64-bit). It installs without administrator rights.

For a computer where you cannot install anything, take the portable zip from the same page. Unblock it first
(right-click > Properties > Unblock), extract it anywhere and run `bin\modbus_control.exe`.

The programs are not code-signed yet, so Windows may show an "unknown publisher" warning.

## First lab in 10 minutes

1. Choose **Simulation > Load simulation...** and load **Level loop LIC-101, step test**.
2. In the **Analysis** panel, click **Step test...** and follow the strip.
3. Read K, L and T, then choose **Export > Lab report (PDF)...**

The [Quick Start](docs/QUICK_START.md) shows every step, with the results you should find.

![Main window after a step test](docs/images/en/main-window.png)

## Guides

| | English | Français |
|---|---|---|
| First lab | [Quick Start](docs/QUICK_START.md) | [Guide de démarrage rapide](docs/fr/GUIDE_DEMARRAGE_RAPIDE.md) |
| Everything else | [User Guide](docs/USER_GUIDE.md) | [Guide de l'utilisateur](docs/fr/GUIDE_UTILISATEUR.md) |
| Formulas, file formats | [Reference](docs/REFERENCE.md) | [Référence](docs/fr/REFERENCE.md) |
| The simulated loops, exercises | [Loop simulator](docs/LOOP_SIMULATOR.md) | [Simulateur de boucle](docs/fr/SIMULATEUR_DE_BOUCLE.md) |
| ABB CM50 controller | [CM50](docs/CM50.md) | [CM50](docs/fr/CM50.md) |

They are also online: **https://francisboudreau7.github.io/modbus-control/**

## Features

**For the lab**
- Guided step test, first-order and integrating models, five identification methods to compare
- Closed-loop performance (overshoot, settling time, IAE), prediction from the model, ultimate gain tests
- Tuning in the form of your controller: ideal, series or parallel, gain or proportional band
- Loop simulator with level, flow and temperature loops, a PID faceplate, valve stiction and disturbances
- Live trend with cursors and two Y axes; export to PNG, SVG, PDF and CSV
- Recordings are never lost silently: a question before closing, and recovery after a crash

**For real devices**
- Modbus TCP: holding and input registers, coils and discrete inputs
- 16-bit and 32-bit values in any byte order, with automatic detection of the encoding
- Test server with simulated signals and faults ([guide](docs/TEST_SERVER.md))

**For safety**
- Every write is confirmed, checked against limits and logged (only 16-bit quick writes can be set not to ask)
- Register settings are locked while connected; a teacher can lock the whole tag configuration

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

Claude Code (Opus 5.5) was used to generate almost all the code in this project.

## License

MIT (see [LICENSE](LICENSE)). Modbus Control links dynamically to Qt 6 (LGPL-3.0), Qwt 6.3
(Qwt License) and libmodbus (LGPL-2.1+).
