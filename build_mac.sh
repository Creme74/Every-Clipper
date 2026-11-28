#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Anotr Fuckn Plugn
# Compile l'Audio Unit "Every Clipper", l'installe pour Logic et la valide avec auval.
# Usage, dans Terminal : ./build_mac.sh
set -euo pipefail
cd "$(dirname "$0")"

echo "== Vérification des outils"
if ! xcode-select -p >/dev/null 2>&1; then
    echo "Les Command Line Tools d'Apple manquent. Une fenêtre d'installation va s'ouvrir ;"
    echo "relance ce script quand l'installation est terminée."
    xcode-select --install || true
    exit 1
fi
for p in /opt/homebrew/bin /usr/local/bin "$HOME/.homebrew/bin"; do
    [ -d "$p" ] && PATH="$p:$PATH"
done
if ! command -v cmake >/dev/null 2>&1; then
    if command -v brew >/dev/null 2>&1; then
        echo "Installation de CMake avec Homebrew…"
        brew install cmake
    else
        echo "CMake est introuvable. Installe-le depuis https://cmake.org/download/ puis relance."
        exit 1
    fi
fi

# Réutilise la copie de JUCE 9.0.5 déjà téléchargée pour S-10 Input Drive, si elle existe.
JUCE_ARG=""
for d in "../S10-Input-Drive/build-mac/_deps/juce-src" "../S10-Input-Drive/build/_deps/juce-src"; do
    if [ -f "$d/CMakeLists.txt" ]; then JUCE_ARG="-DJUCE_DIR=$(cd "$d" && pwd)"; break; fi
done
[ -n "$JUCE_ARG" ] && echo "== JUCE local : ${JUCE_ARG#-DJUCE_DIR=}" || echo "== JUCE 9.0.5 sera téléchargé (premier lancement)"

echo "== Configuration"
cmake -S . -B build-mac -DCMAKE_BUILD_TYPE=Release -DEC_FORMATS="AU;VST3" \
      -DCMAKE_OSX_ARCHITECTURES="$(uname -m)" $JUCE_ARG

echo "== Compilation de l'AU"
cmake --build build-mac --config Release --target EveryClipper_AU -j "$(sysctl -n hw.ncpu)"

COMP="build-mac/EveryClipper_artefacts/Release/AU/Every Clipper.component"
[ -d "$COMP" ] || { echo "Composant introuvable : $COMP"; exit 1; }

echo "== Signature locale et installation"
codesign --force --deep -s - "$COMP"
DEST="$HOME/Library/Audio/Plug-Ins/Components"
mkdir -p "$DEST"
rm -rf "$DEST/Every Clipper.component"     # ancienne version de ce plugin uniquement
cp -R "$COMP" "$DEST/"
killall -9 AudioComponentRegistrar 2>/dev/null || true

echo "== Validation Apple (auval)"
if auval -v aufx EvCl AnFp | tee build-mac/auval.log | grep -q "AU VALIDATION SUCCEEDED"; then
    echo ""
    echo "OK : AU installé et validé. Dans Logic : Plug-in Manager > Reset & Rescan Selection si besoin,"
    echo "puis Audio FX > Anotr Fuckn Plugn > Every Clipper."
else
    echo "auval a signalé un problème : voir build-mac/auval.log"
    exit 1
fi
