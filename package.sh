#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Anotr Fuckn Plugn
#
# Makes the Every Clipper installer: build/Every-Clipper-<version>.pkg (modelled on Logicomp's package.sh)
#   - the Audio Unit and the VST3, universal (Apple Silicon + Intel), each one optional
#     in the installer ("Installation Type" step)
#   - an uninstaller app, in /Applications/Anotr Fuckn Plugn (shared with the other plugins)
#   - licence texts, in /Library/Application Support/Every Clipper
#   - the user manual (docs/manual): inside each plugin (the menu opens it) and in
#     /Library/Application Support/Every Clipper
#
# Also writes build/Every-Clipper-<version>-source.tar.gz (the matching source code, to hand out
# with the installer as the GPL asks).
#
# Usage, in Terminal:   ./package.sh      (or double-click "Make Every Clipper Installer.command")
# Options (environment):
#   MIN_MACOS=10.13            oldest macOS for the Intel slice (Apple Silicon always starts at 11)
#   JUCE_DIR=/path/to/JUCE     local JUCE 9.0.5 checkout (otherwise reused from another plugin or downloaded)
#   SIGN_APP="Developer ID Application: ..."  SIGN_INSTALLER="Developer ID Installer: ..."
#   NOTARY_PROFILE=<notarytool keychain profile>      (optional)
set -euo pipefail
cd "$(dirname "$0")"

say() { printf '\n== %s\n' "$*"; }
die() { printf '\nERROR: %s\n' "$*" >&2; exit 1; }

MIN_MACOS="${MIN_MACOS:-10.13}"
ARCHS="arm64;x86_64"
PKG_ID="com.anotrfucknplugn.everyclipper.pkg"
VERSION="$(sed -n 's/^project(EveryClipper VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)"     # 0.2.0
[[ -n "$VERSION" ]] || die "Could not read the version from CMakeLists.txt."
SHOWN="${VERSION%.0}"                                                                    # 0.2

say "Checking the tools"
for p in /opt/homebrew/bin /usr/local/bin "$HOME/.homebrew/bin"; do [[ -d "$p" ]] && PATH="$p:$PATH"; done
xcode-select -p >/dev/null 2>&1 || { xcode-select --install || true; die "Apple's Command Line Tools are missing: install them, then run this again."; }
command -v cmake >/dev/null 2>&1 || { command -v brew >/dev/null 2>&1 && brew install cmake || die "CMake is missing: https://cmake.org/download/"; }
for t in pkgbuild productbuild lipo codesign otool python3 ditto osacompile plutil; do
    command -v "$t" >/dev/null 2>&1 || die "$t is missing (it comes with Apple's developer tools)."
done
[[ -f "docs/manual/Every Clipper Manual.pdf" ]] || die "Missing docs/manual/Every Clipper Manual.pdf (see docs/manual/manual.html)."

JUCE_ARG=()
if [[ -z "${JUCE_DIR:-}" ]]; then
    for d in "../S10-Input-Drive/build-mac/_deps/juce-src" "../Every Clipper/build-mac/_deps/juce-src" \
             "../Clipper 73/build-mac/_deps/juce-src" "build-mac/_deps/juce-src"; do
        if [[ -f "$d/CMakeLists.txt" ]] && grep -q "project(JUCE VERSION 9.0.5" "$d/CMakeLists.txt"; then
            JUCE_DIR="$(cd "$d" && pwd)"; break
        fi
    done
fi
[[ -n "${JUCE_DIR:-}" ]] && JUCE_ARG=(-DJUCE_DIR="$JUCE_DIR")

# --- 1. The plugins, universal ------------------------------------------------------
say "Building the Audio Unit and the VST3 (Apple Silicon + Intel, macOS $MIN_MACOS+)"
B=build/universal
cmake -S . -B "$B" -DCMAKE_BUILD_TYPE=Release -DEC_FORMATS="AU;VST3" -DEC_BUILD_TESTS=OFF \
      -DCMAKE_OSX_ARCHITECTURES="$ARCHS" -DCMAKE_OSX_DEPLOYMENT_TARGET="$MIN_MACOS" ${JUCE_ARG[@]+"${JUCE_ARG[@]}"}
cmake --build "$B" --config Release --target EveryClipper_AU EveryClipper_VST3 -j "$(sysctl -n hw.ncpu)"
AU_SRC="$B/EveryClipper_artefacts/Release/AU/Every Clipper.component"
VST3_SRC="$B/EveryClipper_artefacts/Release/VST3/Every Clipper.vst3"
JUCE_SRC="${JUCE_DIR:-$B/_deps/juce-src}"

say "Checking the binaries"
minos() { # minos <binary> <arch>: minimum macOS the slice was built for
    otool -arch "$2" -l "$1" | awk '/LC_BUILD_VERSION/ {b=1} /LC_VERSION_MIN_MACOSX/ {v=1}
                                    b && $1=="minos" {print $2; exit} v && $1=="version" {print $2; exit}'
}
for bin in "$AU_SRC/Contents/MacOS/Every Clipper" "$VST3_SRC/Contents/MacOS/Every Clipper"; do
    [[ -f "$bin" ]] || die "Missing build output: $bin"
    info="$(lipo -info "$bin")"
    [[ "$info" == *arm64* && "$info" == *x86_64* ]] || die "Not a universal binary: $info"
    echo "$(basename "$(dirname "$(dirname "$(dirname "$bin")")")"): arm64 (macOS $(minos "$bin" arm64)+), x86_64 (macOS $(minos "$bin" x86_64)+)"
done

# --- 2. Files to install (one root per optional part) -------------------------------------
say "Preparing the installer contents"
R=build/pkgroot
rm -rf "$R" build/pkgparts
mkdir -p "$R/au/Library/Audio/Plug-Ins/Components" "$R/vst3/Library/Audio/Plug-Ins/VST3" \
         "$R/common/Applications/Anotr Fuckn Plugn" "$R/common/Library/Application Support/Every Clipper/Licenses" \
         build/pkgparts/resources
AU_DEST="$R/au/Library/Audio/Plug-Ins/Components/Every Clipper.component"
VST3_DEST="$R/vst3/Library/Audio/Plug-Ins/VST3/Every Clipper.vst3"
UNINSTALLER="$R/common/Applications/Anotr Fuckn Plugn/Every Clipper Uninstaller.app"
ditto --norsrc --noextattr "$AU_SRC" "$AU_DEST"
ditto --norsrc --noextattr "$VST3_SRC" "$VST3_DEST"

# The uninstaller: a small AppleScript app (asks for the password with the usual macOS dialog).
osacompile -o "$UNINSTALLER" "packaging/uninstaller/Every Clipper Uninstaller.applescript" \
    || die "Could not make the uninstaller (osacompile)."
install -m 755 packaging/uninstaller/uninstall.sh "$UNINSTALLER/Contents/Resources/uninstall.sh"
plutil -replace CFBundleIdentifier -string com.anotrfucknplugn.everyclipper.uninstaller "$UNINSTALLER/Contents/Info.plist"
plutil -replace CFBundleShortVersionString -string "$VERSION" "$UNINSTALLER/Contents/Info.plist"
plutil -replace LSMinimumSystemVersion -string "$MIN_MACOS" "$UNINSTALLER/Contents/Info.plist"

L="$R/common/Library/Application Support/Every Clipper/Licenses"
cp LICENSE "$L/Every Clipper (GPL-3.0).txt"
cp THIRD_PARTY_NOTICES.md "$L/THIRD_PARTY_NOTICES.md"
cp design/fonts/OFL-FiraSans.txt "$L/Fira Sans (OFL-1.1).txt"
cp design/fonts/LICENSE-DejaVu.txt "$L/DejaVu Sans Mono.txt"
cp "docs/manual/Every Clipper Manual.pdf" "$R/common/Library/Application Support/Every Clipper/"
for b in "$AU_DEST" "$VST3_DEST"; do     # copied there by CMake (the menu's User Manual opens it)
    [[ -f "$b/Contents/Resources/Every Clipper Manual.pdf" ]] || die "The manual is missing in $b"
done
mkdir -p "$L/JUCE"
cp "$JUCE_SRC/LICENSE.md" "$JUCE_SRC/JUCE.spdx.json" "$L/JUCE/"
cp "$JUCE_SRC/modules/juce_gui_extra/native/typescript/webview-interop/LICENSE-AGPL.md" "$L/JUCE/AGPL-3.0.md"
cp "$JUCE_SRC/modules/juce_audio_plugin_client/AU/AudioUnitSDK/LICENSE.txt" "$L/AudioUnitSDK (Apache-2.0).txt"
cp "$JUCE_SRC/modules/juce_audio_processors_headless/format_types/VST3_SDK/LICENSE.txt" "$L/VST3 SDK (MIT).txt"
find "$R" -name .DS_Store -delete
# Everything installed must be readable by every user (installed as root: a file that is 600 in this folder,
# like the manual was in 1.0, could not be opened by Preview).
chmod -R u+rwX,go+rX-w "$R"
[[ -z "$(find "$R" -type f ! -perm -o+r -print -quit)" ]] || die "Some installer files are not readable by all users."
xattr -cr "$R" 2>/dev/null || true

say "Signing"
if [[ -n "${SIGN_APP:-}" ]]; then
    for b in "$AU_DEST" "$VST3_DEST" "$UNINSTALLER"; do
        codesign --force --timestamp --options runtime --sign "$SIGN_APP" "$b"
    done
    echo "Signed with: $SIGN_APP"
else
    for b in "$AU_DEST" "$VST3_DEST" "$UNINSTALLER"; do codesign --force --deep --sign - "$b"; done
    echo "Signed locally (ad hoc). The installer is not signed with a Developer ID."
fi

# --- 3. The .pkg ------------------------------------------------------------------------------
say "Building the installer"
component_pkg() { # component_pkg <part> <scripts dir or ""> <output name>
    local part="$1" scripts="$2" out="$3" plist="build/pkgparts/$1.plist"
    pkgbuild --analyze --root "$R/$part" "$plist" >/dev/null
    # Always install into /Library and /Applications, even if a copy exists elsewhere on the disk.
    python3 -I - "$plist" <<'PY'
import plistlib, sys
path = sys.argv[1]
items = plistlib.load(open(path, "rb"))
def fix(entries):
    for e in entries:
        e["BundleIsRelocatable"] = False
        e["BundleHasStrictIdentifier"] = False
        e["BundleOverwriteAction"] = "upgrade"
        fix(e.get("ChildBundles", []))
fix(items)
plistlib.dump(items, open(path, "wb"))
PY
    local args=(--root "$R/$part" --component-plist "$plist" --identifier "$PKG_ID.$part"
                --version "$VERSION" --install-location /)
    [[ -n "$scripts" ]] && args+=(--scripts "$scripts")
    pkgbuild "${args[@]}" "build/pkgparts/$out" >/dev/null
}
component_pkg au     packaging/scripts/au     EveryClipper-AU.pkg
component_pkg vst3   packaging/scripts/vst3   EveryClipper-VST3.pkg
component_pkg common packaging/scripts/common EveryClipper-Common.pkg

sed -e "s/@VERSION@/$VERSION/g" -e "s/@SHOWN@/$SHOWN/g" -e "s/@MIN_MACOS@/$MIN_MACOS/g" -e "s/@PKG_ID@/$PKG_ID/g" \
    packaging/Distribution.xml > build/pkgparts/Distribution.xml
for f in packaging/resources/*.html; do
    sed -e "s/@VERSION@/$SHOWN/g" -e "s/@MIN_MACOS@/$MIN_MACOS/g" "$f" > "build/pkgparts/resources/$(basename "$f")"
done

PKG="build/Every-Clipper-$SHOWN.pkg"
rm -f "$PKG"
PB=(--distribution build/pkgparts/Distribution.xml --resources build/pkgparts/resources --package-path build/pkgparts)
if [[ -n "${SIGN_INSTALLER:-}" ]]; then
    productbuild "${PB[@]}" --sign "$SIGN_INSTALLER" --timestamp "$PKG" >/dev/null
else
    productbuild "${PB[@]}" "$PKG" >/dev/null
fi
if [[ -n "${NOTARY_PROFILE:-}" ]]; then
    say "Notarizing (Apple)"
    xcrun notarytool submit "$PKG" --keychain-profile "$NOTARY_PROFILE" --wait
    xcrun stapler staple "$PKG"
fi

# --- 4. Matching source code ----------------------------------------------------------------
SRC="build/Every-Clipper-$SHOWN-source.tar.gz"
if git rev-parse --is-inside-work-tree >/dev/null 2>&1 && [[ -z "$(git status --porcelain 2>/dev/null)" ]]; then
    git archive --format=tar.gz --prefix="Every-Clipper-$SHOWN/" -o "$SRC" HEAD
else
    COPYFILE_DISABLE=1 tar -czf "$SRC" -s ",^\.,Every-Clipper-$SHOWN," \
        --exclude ./build --exclude './build-*' --exclude ./_to_delete --exclude ./.git \
        --exclude .DS_Store --exclude '*.pkg' --exclude '*.wav' .
fi

say "Done"
echo "Installer:   $PKG ($(du -h "$PKG" | cut -f1 | tr -d ' '))"
echo "Source code: $SRC"
echo "Installs Every Clipper $SHOWN: Audio Unit and/or VST3, Apple Silicon + Intel, macOS $MIN_MACOS+ (Intel) / 11+ (Apple Silicon)."
pkgutil --check-signature "$PKG" 2>/dev/null | sed -n 2p || true
echo "PACKAGE_OK"
