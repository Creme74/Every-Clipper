#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Anotr Fuckn Plugn
#
# Double-click this file (or run it in Terminal) to make the Every Clipper installer
# (build/Every-Clipper-<version>.pkg): Audio Unit + VST3 for Apple Silicon and Intel Macs.
cd "$(dirname "$0")" || exit 1
mkdir -p build
./package.sh 2>&1 | tee build/package.log
echo "${PIPESTATUS[0]}" > build/package.status
echo
echo "You can close this window."
