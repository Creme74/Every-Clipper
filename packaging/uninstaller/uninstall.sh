#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Anotr Fuckn Plugn
#
# Run as root by "Every Clipper Uninstaller.app". Argument: the user's home folder.
# Removes everything the installer put on the Mac, plus copies of the plugin in the
# user's own Plug-Ins folder (built with build_mac.sh).
set -u
user_home="${1:-}"
vendor_dir="/Applications/Anotr Fuckn Plugn"

rm -rf "/Library/Audio/Plug-Ins/Components/Every Clipper.component" \
       "/Library/Audio/Plug-Ins/VST3/Every Clipper.vst3" \
       "/Library/Application Support/Every Clipper"

if [[ "$user_home" == /* && -d "$user_home/Library" ]]; then
    rm -rf "$user_home/Library/Audio/Plug-Ins/Components/Every Clipper.component" \
           "$user_home/Library/Audio/Plug-Ins/VST3/Every Clipper.vst3"
fi

for id in com.anotrfucknplugn.everyclipper.pkg.au com.anotrfucknplugn.everyclipper.pkg.vst3 \
          com.anotrfucknplugn.everyclipper.pkg.common; do
    /usr/sbin/pkgutil --forget "$id" >/dev/null 2>&1 || true
done
killall -9 AudioComponentRegistrar >/dev/null 2>&1 || true

# Last: the uninstaller itself. The shared folder goes only when no other Anotr Fuckn Plugn
# uninstaller is left in it.
rm -rf "$vendor_dir/Every Clipper Uninstaller.app"
if [[ -d "$vendor_dir" ]] && [[ -z "$(find "$vendor_dir" -mindepth 1 -maxdepth 1 ! -name .DS_Store ! -name $'Icon\r' -print -quit)" ]]; then
    rm -rf "$vendor_dir"
fi
exit 0
