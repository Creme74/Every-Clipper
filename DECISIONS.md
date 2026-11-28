# Decisions

## 2026-11-27: Delta

- Delta = mix x output x auto gain x Match x (wet - drive x dry), crossfaded in 15 ms: only what the clipper
  changed, at the level you hear. Null test in every mode: normal - delta = dry x drive (tools/test_modes.py).
- Linear differences count as "changed": Broadcast's 15 kHz band, the DC blocker, and content above ~19 kHz
  removed by the oversampling filters (about -51 dB under a band-limited signal when nothing clips).
- A normal parameter (saved, automatable), as the user asked. It belongs to the per-mode memory (off on a first
  visit) and has its own padlock ("lock_delta") to stay in Delta across modes.
- Interface: Delta button + padlock under the curve (preview approved with the lock added by the user);
  the curve shows output - linear in orange, the Out meter becomes "Delta". Window 780 x 378.

## 2026-11-27: New mode list (9 modes, 3 groups)

- The user's list: Classic: Converter, Hard, Soft / Analog: Low end, Asymmetric, Envelope /
  Exotic: Foldback, Sine fold, Morph. Menu order = this order.
- **Hard**: curve::rails (u, Soft) (linear, then a tanh shoulder), Character "Soft",
  default 0 % (pure hard clip), >= 8x. The old Hard (quadratic knee) is gone; Morph's
  Hard side was always a plain hard clip and is unchanged.
- Removed: Recovery, Broadcast (not in the list).
- Envelope: default Release 30 % (about 32 ms).
- Saved projects: Mode numbers changed (no compatibility layer; the user gave no preference and the plugin
  is in development). An old session may reopen on another mode.
- Checks: tools/test_modes.py (all modes, true peak, link, delta null test) and plugin_test pass.

## 2026-11-27: Menus open inside the plugin window

- User: changing mode sometimes took several clicks in Logic. Likely cause: the combo-box menu was a separate
  popup window, whose first click in a host can only activate it. Menus are now children of the editor
  (LookAndFeel::getParentComponentForMenuOptions), open downwards, whole list, 22 px rows (fits 378 px).
  plugin_test checks that the mode menu adds no desktop window and snapshots it (ui_menu.png).
  Not reproducible on Linux: to confirm in Logic.

## 2026-11-27: interface redesign (branch feature/gui-redesign)

- Layout drawn by the user on a whiteboard, then a mockup validated step by step (v1 to v14); coordinates in
  `design/layout.json`, 780 x 308 design grid. Look validated: dirty brushed aluminium, raised oscilloscope
  display, pale-yellow aged knobs (Logicomp shape, 8 teeth), red jewel power lamp, square-LED VU.
- Rendered in Blender on the user's Mac (00-Graphic Lab/blender/everyclipper: panel_ec.py, knob_ec.py,
  lamp_ec.py; see that folder's DECISIONS.md), at about 3x so the window can be enlarged. Copied to `design/gui`
  and compiled in (juce_add_binary_data). Everything that moves or is text is drawn in code.
- Fonts embedded for the same look everywhere: Fira Sans SemiBold / Bold (SIL OFL 1.1) and DejaVu Sans Mono
  (Bitstream Vera licence); licence texts in `design/fonts`.
- The whole design is laid out in its own coordinates (EveryClipperEditor::Content) and scaled with an
  AffineTransform: the window is resizable from 75 % to 200 % at a fixed ratio; the scale is saved with the
  project (state property uiScale).
- **Ceiling removed** (user): it did the same as Drive, inverted. The parameter is gone (an old project's ceiling
  value is ignored); the engine runs at 0 dBFS. Per-mode memory now holds Drive, Character, Mix, Output, Mode B,
  Match, Delta and Auto gain.
- **Power lamp = bypass** (the "Bypass button" of Pending): new parameter `bypass`, returned by
  getBypassParameter(), so the host's bypass and the lamp are the same thing. processBlock runs the existing
  bypass path (dry delayed by the latency, fade-in when leaving) when it is on.
- **Unity** = Auto gain, now in the per-mode memory with its own padlock (the user asked for a padlock on it,
  which only makes sense if it is recalled per mode).
- **Menu** (three bars): Oversampling, Stereo link (5 steps: 0, 25, 50, 75, 100 %; default 0 % unchanged),
  True peak, About. Stereo link and True peak left the faceplate.
- **Padlocks** hidden until the control is right-clicked; a closed padlock stays visible. Knobs: in the gap at
  the bottom of the dot ring; keys: left of their name. True peak (in the menu) has no padlock: it was never
  part of the per-mode memory.
- **Meters**: one input VU (L/R, -36 to +12 dBFS, peak hold); the old Out meter is gone. Readouts: CLIP (held
  maximum, click to reset), INT and MOM: output loudness after BS.1770-4 / EBU R128 (Source/dsp/Loudness.h:
  K-weighting, 400 ms blocks every 100 ms, absolute gate -70 LUFS, relative gate -10 LU, 0.1 LU histogram).
  Measured on the output (what goes to the master); INT restarts on click and when the host starts playing.
  Checked in plugin_test (EBU Tech 3341 cases: 1 kHz at -23 and -33 dBFS, silence and relative gating).
- **Match** shows its measurement on the display (roll mode: the input scrolls like an old scope, with the
  progress at the bottom), then the correction for 2.5 s. The input reaches the editor through a small FIFO
  (one value per 1/300 s).
- The knob value is shown in place of its name while hovered or dragged (no value line under the knobs any more);
  double-click the name to type a value.

## 2026-11-27: after the first test in Logic (same branch)

- Opens at 115 % (processor uiScale default; old projects keep their saved size).
- Erratic jumps while resizing (seen before on Clipper 73): same fix as there. JUCE's own corner is replaced by
  an invisible CornerResizer that turns the diagonal drag into one width; the height always follows it
  (roundToInt (w * 308 / 780)), limits exactly at the ratio (585 x 231 to 1560 x 616). If a host forces another
  shape, the design is scaled to fit and centred, never distorted. plugin_test sets every width from 585 to 1560.
- VU = input x Drive (smoothed drive, per channel; also while bypassed): the level going into the clipper, "as
  when pushing my converter". Drive's default is now 0 dB (was +6).
- Match no longer keeps a hidden correction: the measured gain becomes the Output value (the measurement leaves
  Output out, so Output = result, clamped to -24..+12 dB), applied on the message thread (AsyncUpdater) with a
  host gesture; Output's padlock is opened (user). Match left the per-mode memory (Output is in it). Old projects:
  their "matchDb" is added to Output when they load. Checked: output loudness within 0.05 LU of the input.

## 2026-11-27: padlocks, Mode B name, two mode names (same branch)

- Padlocks always visible again (same small size); the keys' padlocks move to the right of Unity and Delta.
  Right-click no longer does anything on the knobs and keys.
- The MODE B name is printed only in Morph (its screen was already off in the other modes).
- Display names (user): Hard -> "Special K", Envelope -> "Full Massage". Only the names shown in the menu and
  to the host change; the enum names (ec::Hard, ec::Envelope), the parameter values and saved projects do not.

## 2026-11-27: the window opened at 75 % (bug)

- Cause: in the editor's constructor, setResizeLimits() resized the still empty editor to the minimum
  (585 x 231); resized() then stored that scale (0.75) before the saved size was read. Fix: read the saved
  scale first, and resized() stores the scale only once the editor is built. plugin_test now opens a new
  instance and checks 897 x 354 (115 %).
- Size key renamed "uiScale2": the "uiScale" saved by the first builds (always 0.75 because of this bug) is
  ignored, so those projects open at 115 % too.

## 2026-11-27: code review (user away)

- Fixed: the MOM readout showed about "-200.0" on silence (overflowing its window): below -70 LUFS it shows "--.-".
- Fixed: Match started while the plugin was bypassed waited forever (nothing is measured in bypass): now cancelled.
- Fixed (robustness): images and fonts were in a function-level static, destroyed at plugin unload after JUCE;
  now owned by the open editors (SharedResourcePointer), freed with the last one.
- Fixed (robustness): the menus' callbacks could reach a closed editor; they now hold a SafePointer.
- Faster: the faceplate (3x image resampled down) and the fixed lettering were redrawn under every meter frame;
  they are now a cached image (setBufferedToImage), redrawn only when the size or the MODE B name changes.
  The display repaints only when its parameters change or while Match animates (it was repainted 30 times a
  second). Knob frames are cut from the strip once instead of at each paint.

## 2026-11-27: loudness and VU rules (user)

- INT / MOM always measure the normal output, never the Delta signal: the meter moved into the Engine, fed with
  the output before Delta replaces it (and with the delayed dry signal while bypassed).
- INT / MOM are switched off (dimmed, "--.-", no click) while Unity is on: the output is then at the input
  level by design, so the reading means little.
- The VU stops while the plugin is bypassed.

## 2026-11-27: True peak is the last stage; fewer automatable parameters

- True peak moved from inside each Core (before Mix, Match, Output) to the very end (ec::FinalLimiter): linked
  true-peak lookahead limiter on the final output, target ceiling - 0.25 dB. It now holds whatever Output, Mix
  and Unity do (test: Output +9 dB, Mix 50 %: +8.5 dBTP off, -0.21 dBTP on). Its lookahead could not be shared
  with Full Massage's (that one sits before Mix and Output), so latency goes from 227 to 375 samples at 44.1 kHz
  (5.1 -> 8.5 ms), the same in every mode and with True peak on or off (no latency jump when switching it).
  Bypass goes through the same delay (no limiting), so leaving bypass stays seamless.
- Delta also hears what the final limiter removes (Delta's signal is carried through the same delay).
- Unity, True peak, Delta and Stereo link are no longer automatable (user); still saved with the project.

## 2026-11-27: TRUE PEAK key on the panel; lamp, Match and readouts moved (user's board)

- True peak leaves the menu: a 70 x 22 key under CLIP / INT / MOM (same size as the readouts, 7 px apart, CLIP
  top aligned with the display top), engraved legend backlit amber when on.
- Power lamp moved top right, centred between Delta's padlock and the menu (8 px each side), on the Delta /
  menu line; the title moves to the left margin. Match moved between Mix and Output (name on its left).

## 2026-11-27: bypass without clicks; Drive 0..+24, Output -24..+24; Shift = 20 x finer

- Bypass clicked at times (user): leaving bypass faded in, but entering it switched from processed to dry at
  once. Now one fade on the final output, both ways (512 samples): entering bypass keeps processing until the
  output has faded to the dry signal exactly as the bypass path plays it (same delay, same final-stage gain),
  then switches; leaving bypass keeps the output dry while the restarted cores and the final stage fill up,
  then fades in. With Delta on the fade goes to the dry signal too (the bypass path plays dry). Switching again
  mid-fade reverses from where it is. Test: the largest sample step around each switch stays at the steady
  signal's own (before: 1.95 vs 0.15 at Output +12 dB).
- Drive 0..+24 dB (36 was excessive), Output -24..+24 dB shown with two decimals; Match results up to +24 dB
  now reach Output unclamped. Projects keep their values (saved as values), but Drive or Output automation
  already written in Logic is stored normalised and would be read shifted.
- Shift on the knobs used JUCE's velocity mode (speed dependent, not really finer). Now FineSlider: relative
  drag, 180 px (design) for the whole range, Shift 20 x finer whatever the speed, no jump when Shift changes.

## 2026-11-28: Mode arrows; Match back right of Output

- Mode and Mode B screens: < and > at the ends (17 px click zones) step to the previous / next mode in the
  menu's order, wrapping; the name still opens the menu (the ˅ chevron is gone). Font 10.5 so FULL MASSAGE fits.
- Match key back at (653, 155), right of Output, name on the MODE / DELTA line (user: moved by mistake).

## 2026-11-28: user manual and installer

- Manual: one HTML page (docs/manual/manual.html, English, 3 A4 pages) turned into a PDF with headless Chrome:
  no new dependency, and Safari's Export as PDF does the same on the Mac. The PDF is committed.
- The PDF goes inside each plugin bundle (CMake post-build copy to Contents/Resources), so the menu's User Manual
  works whatever installed the plugin (package.sh or build_mac.sh); fallback: the installer's copy in
  /Library/Application Support/Every Clipper.
- Installer: package.sh and packaging/ copied from Logicomp (universal AU + VST3, optional; uninstaller;
  licences incl. the fonts'; source archive). No window badge for now (Logicomp has one).

## 2026-11-28: loudness always on; Pre / Post

- The loudness windows no longer switch off with Unity (user): loudness still changes when clipping at unity.
- Source (menu > Loudness, parameter loudnessPre, not automatable, default Post): Post = the normal output at
  the very end (as before); Pre = the clipper's output, before Mix, normalised to 0 dBFS sample peak (user: "as
  if I exported at Unity, normalised the export and measured it"). Simplest form: the meter's reading minus the
  highest sample peak since the last reset (reset with INT). A first version (after Mix at unity gain) was
  replaced the same night. Never the Delta signal. Switching restarts INT.
  Pre is marked by a small "PRE" line under INT / MOM ("INT·P" collided with "-23.4"). Test: a sine at
  -26 dBFS reads as at full scale in Pre whatever Drive, Output, Unity and Mix (-0.74 LUFS both ways).

## 2026-11-28: VU ends at 0 dBFS (branch vu-0dbfs)

- Same size and LEDs (40 squares), new scale: 1 dB per LED, -39 to 0 dBFS; the last LED is 0 dBFS in red (the
  input times Drive reaches the ceiling), the three before it yellow (-3, -2, -1), the rest green. Nothing above
  0 dBFS is shown (before: -36 to +12, red above 0). Ticks centred under the LED that lights from that level:
  -36, -30, -24, -18, -12, -9, -6, -3, 0 (0 in orange).

## 2026-11-28: version 1.0; mode names Hard K and Asymmetric 73

- Display names (user): "Special K" -> "Hard K", "Asymmetric" -> "Asymmetric 73" (enum names unchanged; projects
  store the index). The Mode screens shrink the font for names that do not fit between the arrows.
- Version 1.0.0 (CMake); About shows "EVERY CLIPPER 1.0"; the installer is Every-Clipper-1.0.pkg.

## 2026-11-28: update check

- Source/UpdateChecker.h (JUCE URL + JSON, no new dependency): GitHub's "latest release" of
  Creme74/Every-Clipper; tag vX.Y compared with the build's version; the link is the release's .pkg asset
  (else the release page). On its own thread, when an editor opens, at most once a day; menu toggle to turn the
  automatic check off; About's line checks on demand. Answer cached in a PropertiesFile (Application Support).
- Shown: amber dot on the menu button, a "Download" item at the top of the menu, an amber line in About.
- Release rule: every GitHub release must carry Every-Clipper-X.Y.pkg, or the link falls back to the page.

## 2026-11-28: 1.0.1, manual not readable after installing 1.0

- The .pkg of 1.0 installed the manual (and the licence texts) as root with mode 600: Preview could not open it
  from the menu ("you don't have permission"). The files in this folder are 600; CMake's copy and pkgbuild kept
  that. Fix: CMake post-build chmod 644 on the manual in the bundles; package.sh makes everything it installs
  readable by all (chmod -R go+rX) and refuses to build if a file is not. Version 1.0.1.

## 2026-11-28: SHORT (short-term) replaces MOM (momentary)

- User: the third readout shows the short-term loudness (EBU R128: 3 s window, ungated, every 100 ms) instead
  of the momentary (400 ms). The meter keeps 30 sub-blocks of 100 ms; momentary still feeds the integrated
  gating. Same Pre / Post rule. Legend "SHRT" (user), made smaller when needed so "-99.9" never touches it.
  Test: steady -20 -> -20.0; 1 s of -20 in the 3 s window -> -24.77.

## Pending

- **auval fails** (build_mac.sh): "Parameter values are different since last set". 2026-11-27: Mode declared
  as a meta parameter (withMeta (true): AU flag IsGlobalMeta), still automatable. **auval passes** (user's
  build_mac.sh, 2026-11-27 22:37). In Logic, Mode is no longer offered for automation (Logic hides
  meta parameters): accepted by the user, who does not intend to automate Mode, Unity, Match, Delta, True peak
  or Stereo link. (Making Mode non-automatable instead would not tell auval that it changes
  other parameters, and would lose Mode automation.) Changing Mode recalls
  the unlocked knobs of that mode (per-mode memory), so auval sees e.g. Mix change by itself. Fix: declare
  Mode as a meta parameter (AudioParameterChoiceAttributes().withMeta (true)) and check that hosts still
  record Mode automation sensibly. (Comes with the per-mode memory.)
  Decided 2026-11-24: leave it for the end of the plugin's development. Logic loads and runs the plugin.
  Delta (2026-11-27) is part of the per-mode memory too: the same meta-parameter fix covers it.
- ~~Remove Recovery; Envelope's default Release becomes 30 %~~ done 2026-11-27 (see "New mode list").
- ~~Bypass button in the plugin~~ done 2026-11-27: the power lamp (see "interface redesign").
- **Idea: Converter with gentle compression before the clip** (2026-11-27, to try on a branch). A slow soft-knee
  compressor (threshold 3-6 dB under the ceiling, about 2:1, at most 2-3 dB of reduction, attack 5-10 ms,
  release 100-300 ms) takes the body, the clipper takes the transients. Preferred: replace the static
  Front end rounding by this dynamic stage (Converter keeps one knob). Compare against the current Converter.
- **Idea: "Vari-mu" mode inspired by 1950s tube limiters** (2026-11-27). Ratio rising with level, fast attack,
  slow and partly program-dependent release, tube colour (even harmonics) growing with gain reduction, final
  clip for the ceiling. No maker or product name in the plugin. Open-source starting points found:
  Wavechild670 (P. Raffensperger, DAFx-12 wave digital filter model of the 670: 6386 triode, signal
  amplifier, sidechain), shipped as ZamChild670 in zam-plugins (GPL-2.0-or-later, so usable in this GPL-3
  project; check the headers of the Wavechild670 files before reusing code). Its author disabled it in his
  builds because he disliked its sound. Airwindows VariMu / Dynamics3 (MIT) are simpler vari-mu flavours.
