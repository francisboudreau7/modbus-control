# Documentation pictures

`mc_doc_pictures` renders the real windows of Modbus Control and the Loop Simulator into the
pictures of the documentation, in English and French.

Regenerate everything (from the repository root; needs a normal build setup, `VCPKG_ROOT`, and
Python with Pillow):

```
powershell -NoProfile -ExecutionPolicy Bypass -File tools\make_pictures.ps1
```

Add `-Preset msvc-debug` to use the debug build folder. The script builds the tool (CMake option
`MC_BUILD_DOC_PICTURES`, off by default), writes `docs/images/en` and `docs/images/fr`, and makes
`demo.gif` from numbered frames with `tools/make_demo.py`. Run it again after a change of the
interface or of the translations, look at the pictures, and commit them.

The tool can also be run by itself:
`mc_doc_pictures --out <dir> --lang en|fr [--frames <dir>]` writes the still pictures to the
`--out` folder and, with `--frames`, the frames of the animation (`--frames` alone makes only
those).

What it does, and does not do:

- The windows never appear on the desktop (`WA_DontShowOnScreen`), no mouse or keyboard input is
  synthesised and the screen is not captured. An unexpected dialog ends the program.
- No network port is opened. The recording is computed by the simulator's level process with a
  fixed noise seed and handed to the application as if it had been read from a device.
- Settings are private to the run (a temporary folder).
- The look does not depend on the PC: light theme, one pixel per unit at 96 dpi, fixed window
  sizes, font and accent colour.

The pictures: `main-window`, `load-simulation`, `simulator`, `step-prepare`, `step-settled`,
`results` (PNG) and `demo.gif`.
