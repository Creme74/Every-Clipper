# Every Clipper

**Anotr Fuckn Plugn** · Audio Unit + VST3 · macOS · free software (GPL-3.0)

![Every Clipper](docs/manual/panel.jpg)

One clipper, every known clipping mode: classic curves, analog-style clippers, mastering clippers
and a few unusual ones, all behind the same Drive control (ceiling fixed at 0 dBFS) so they can be compared fairly.

Version 1.0: 9 modes.

## Building on a Mac

In Terminal, from this folder:

- `./build_mac.sh` builds the Audio Unit, installs it in `~/Library/Audio/Plug-Ins/Components` and validates it with `auval`.
- `./build_mac_vst3.sh` builds the VST3 and installs it in `~/Library/Audio/Plug-Ins/VST3`.

The first run downloads JUCE 9.0.5 (or reuses the copy from S-10 Input Drive if it sits next to this folder).

## Installer

`./package.sh` (or double-click `Make Every Clipper Installer.command`) makes `build/Every-Clipper-<version>.pkg`:
Audio Unit and VST3 for Apple Silicon and Intel (each optional), an uninstaller in
/Applications/Anotr Fuckn Plugn, the licences and the user manual in /Library/Application Support/Every Clipper,
plus the matching source archive (GPL). Modelled on Logicomp's installer.

## User manual

`docs/manual/manual.html` is the source of `docs/manual/Every Clipper Manual.pdf` (English, 3 pages). CMake
copies the PDF into each plugin bundle (`Contents/Resources`), where the menu's User Manual opens it. After
editing the HTML, remake the PDF: Safari, File > Export as PDF (A4), or headless Chrome (command in the file).

## Controls

The interface is a 780 x 308 faceplate (rendered in Blender, see `design/`). It opens at 115 %; drag the
bottom-right corner to resize it (75 % to 200 %, same proportions, size saved with the project). The handle is
invisible: the cursor changes over the corner.

- **Power lamp** (red jewel, top right, between Delta and the menu): lit = on. Click to bypass the plugin. It is also the host's bypass, so
  Logic's bypass button and the lamp stay in sync. The input delayed by the latency comes out while bypassed.
  Switching either way crossfades over about 12 ms (512 samples), so there is no click.
- **Menu** (three bars, top right): Oversampling (Off, 2x, 4x default, 8x, 16x; Converter and Hard K always run at
  8x or more), Stereo link (0 % default: each channel clipped on its own; 100 %: the louder channel sets the gain
  of both), Loudness (Post, default: the output; Pre: the clipper's output, normalised), User Manual (opens the PDF
  manual in Preview), Check for updates automatically (on by default), About.
- **Updates**: when the window opens (at most once a day, in the background), the plugin asks GitHub for the
  latest release of Creme74/Every-Clipper. If it is newer: an amber dot on the menu, "Update available: X.Y -
  Download" at the top of the menu and in About, which opens the release's .pkg in the browser. Each release
  must have the installer attached (Every-Clipper-X.Y.pkg). Last answer kept in
  ~/Library/Application Support/Every Clipper/Every Clipper.settings.
- **TRUE PEAK** (wide key under the readouts, legend lit amber when on): the very last stage, after Mix, Match
  and Output: a lookahead limiter that keeps the output's true peak under 0 dBTP whatever the settings.
- **VU** (input, L and R): the input times the Drive, i.e. the level going into the clipper, as when you push a
  converter. It stops while the plugin is bypassed. 40 square LEDs, 1 dB each, from −39 to 0 dBFS: green up to −4, yellow −3 to −1, the last one red = 0 dBFS (the
  clipper's ceiling reached); nothing above 0 is shown. Peak hold 1.5 s.
- **Mode**: 9 modes in three groups (Classic, Analog, Exotic): click the screen for the list.
- **Mode B** (Morph only): the curve Morph blends towards, from Hard K. Its name and screen light up only
  in Morph.
- **Display** (oscilloscope): transfer curve (input across, output up, dashed lines at 0 dBFS); "DYN" for the
  dynamic modes, whose curve is static.
- **Drive** (0 to +24 dB, default 0 dB), **Character** (its role and name change with the mode, see below), **Mix** (dry
  signal latency-aligned), **Output** (−24 to +24 dB, shown to 0.01 dB). Drag up / down (180 px for the whole range);
  hold Shift for 20 times finer moves (about 0.01 dB per pixel on Output), Option-click to reset. The name under a knob shows its value while you hover or drag; double-click it to type a value.
- **Unity** (auto gain, key above Drive): divides the output by the drive, so switching modes or turning Drive
  compares the clipping, not the level.
- **Match** (key right of Output): click while the music plays: it measures 3 s (silence ignored), compares the
  K-weighted loudness of the input and of the clipped signal, then sets **Output** to the gain that makes the
  output as loud as the input (and opens Output's padlock if it was closed). Meanwhile the display rolls the
  input like an oscilloscope, with the progress at the bottom; then it shows the new Output value for a moment.
  Click while measuring to cancel. Projects saved before this change: their separate Match correction is added
  to Output when they load.
- **Delta** (key at the top): you hear only what the clipper changes: the output minus the same signal without
  clipping (Drive as a plain gain), at the output level, so Unity, Match, Mix and Output are included. The display
  shows the removed part in orange. Saved with the project (not automatable). Content above about 19 kHz, removed
  by the oversampling filters, is heard in Delta even when nothing clips.
- **Padlocks** (always visible, small: under each knob, right of Unity and Delta): click to close. When the
  mode changes, an unlocked control takes the value last used in that mode since the plugin was opened (its
  default on a first visit); a locked one keeps its value. Locks are saved with the project; the per-mode
  memory is not.
- **Readouts**: CLIP = most clipping since the last reset (dB, click to reset); INT = integrated loudness of the
  output (EBU R128, LUFS; click to restart, restarts by itself when playback starts); SHRT = short-term loudness
  (EBU R128: 3 s window, updated every 100 ms, "--.-" for the first 3 s). INT and SHRT always measure, Unity on or off: Post (default) = the normal output at the very end;
  Pre (menu > Loudness, "PRE" under the legends) = the clipper's output (before Mix) as if normalised to
  0 dBFS sample peak: its loudness minus its highest sample peak since the last reset, i.e. what an export,
  normalised, then measured, would read. No gain moves it (Unity, Match, Output, Mix). Never the Delta
  signal (while Delta is on they keep measuring the normal signal). Changing the source restarts INT.

Latency: about 8.5 ms in every mode, True peak on or off (375 samples at 44.1 kHz): oversampling filters, the
3 ms lookahead of the Full Massage limiter, and the 3 ms lookahead of the final True peak limiter.

Not offered for automation: Mode (it recalls the other settings), Unity, Delta, True peak, Stereo link. They are
still saved with the project.

The ceiling is fixed at 0 dBFS (a Ceiling knob was removed on 2026-11-27: it did the same as Drive, inverted).

## Modes

| Group | Mode | Character (default) | What it does |
|---|---|---|---|
| Classic | Converter | Front end (50 %) | A/D-style: hard clip at 8x+, decimation, output word clamped again; front end adds analog softness |
| | Hard K | Soft (0 %) | Hard clip whose corner becomes a tanh shoulder: linear up to (100 − Soft) % of the ceiling (0 % = pure hard clip, 100 % = pure tanh). 8x or more. |
| | Soft | Curve (50 %) | Soft clip: cubic (0 %) → tanh (50 %) → arctan (100 %) |
| Analog | Low end | Frequency (57 % = 100 Hz) | The low end saturates first (corner 30–250 Hz) |
| | Asymmetric 73 | Asymmetry (50 %) | Lower ceiling for the negative side: even harmonics (DC removed) |
| | Full Massage | Release (30 % ≈ 32 ms) | Lookahead limiter on the true peak: 3 ms gradual attack, 20 ms hold, release 10–500 ms; no clipping, very few harmonics, clean low end |
| Exotic | Foldback | Bias (50 %) | Triangle fold beyond the ceiling; bias makes the folds asymmetric |
| | Sine fold | Bias (50 %) | Rounded (sine) fold, same level as the other modes below the ceiling |
| | Morph | Morph (50 %) | Blend from a pure hard clip to Mode B (Soft, Asymmetric 73, Foldback, Sine fold) |

Note: with oversampling, the decimation filter can make sample peaks overshoot the ceiling a little
(more with heavy drive). Turn TRUE PEAK on to keep the output under the ceiling; Converter clamps the samples.

## Tests

```
cmake -S . -B build -DEC_BUILD_TESTS=ON && cmake --build build --target ec_cli plugin_test
python3 tools/test_modes.py build/ec_cli
build/plugin_test_artefacts/Release/plugin_test .
```
