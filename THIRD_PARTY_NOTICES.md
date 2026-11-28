# Third-party software

Every Clipper is free software, licensed under the GNU General Public License,
version 3 or (at your option) any later version: see [LICENSE](LICENSE).

It is built with the software below. CMake downloads JUCE from its authors'
GitHub repository at the pinned version (or uses a local copy); it is not modified.

## Inside the plugin (statically linked)

| Software | Version | Licence |
|---|---|---|
| [JUCE](https://github.com/juce-framework/JUCE) | 9.0.5 | AGPL-3.0-only (or the commercial JUCE licence) |
| VST3 SDK (Steinberg, included in JUCE; VST3 version only) | | MIT |
| AudioUnitSDK (Apple, included in JUCE; AU version only) | | Apache-2.0 |

JUCE is used under the AGPLv3. Section 13 of the GPLv3 and of the AGPLv3 allows
combining the two: the JUCE part of the plugin stays under the AGPLv3, the rest
under the GPLv3. JUCE itself contains other libraries (zlib, HarfBuzz, libpng,
the IJG JPEG library, …); they are listed with their licences in JUCE's
`JUCE.spdx.json`.

## Fonts (embedded in the plugin)

| Font | Licence |
|---|---|
| Fira Sans SemiBold and Bold (Mozilla / Carrois) | SIL Open Font License 1.1 (`design/fonts/OFL-FiraSans.txt`) |
| DejaVu Sans Mono | Bitstream Vera / DejaVu licence, free (`design/fonts/LICENSE-DejaVu.txt`) |

## Artwork and manual

The faceplate, knob and lamp images in `design/gui/` (3D renders made with Blender) and the
user manual in `docs/manual/` were made for Every Clipper and are distributed under the same
licence as the code.

## Trademarks

Audio Units, Logic Pro and GarageBand are trademarks of Apple Inc. VST is a registered
trademark of Steinberg Media Technologies GmbH. Other names mentioned in this project are
trademarks of their respective owners. Every Clipper's modes are independent models; no code
of any other manufacturer is used.
