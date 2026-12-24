#!/bin/bash
# SPDX-License-Identifier: Apache-2.0 OR MIT
# SPDX-FileCopyrightText: 2026 Patrick Gaumond
#
# Uninstaller for the macOS installer (a .pkg has none of its own). The installer puts
# it in /Library/Application Support/DrumPersona/ ("Uninstall DrumPersona.command":
# double-click it, it opens Terminal and asks for your password).
#
# It removes the three plug-ins from /Library/Audio/Plug-Ins and, if you copied them
# there, from ~/Library/Audio/Plug-Ins; forgets the installer's receipt; and removes
# itself. Your own drummers, styles and kits (~/Library/Application Support/DrumPersona)
# are left alone. DP_ROOT and DP_HOME exist for the test only.
set -eu

root="${DP_ROOT:-}"
home="${DP_HOME:-$HOME}"

# The system folders need an administrator; keep the user's home across sudo.
if [ -z "$root" ] && [ "$(id -u)" -ne 0 ]; then
    echo "DrumPersona uninstaller: your password is needed to remove the plug-ins."
    exec sudo env DP_HOME="$home" /bin/bash "$0" "$@"
fi

plug="Library/Audio/Plug-Ins"
for base in "$root" "$home"; do
    rm -rf "$base/$plug/VST3/DrumPersona.vst3" \
           "$base/$plug/CLAP/DrumPersona.clap" \
           "$base/$plug/Components/DrumPersona.component"
done

if [ -z "$root" ] && command -v pkgutil > /dev/null 2>&1; then
    for id in io.github.gaumondp.drumpersona io.github.gaumondp.drumpersona.vst3 \
              io.github.gaumondp.drumpersona.clap io.github.gaumondp.drumpersona.au; do
        pkgutil --forget "$id" > /dev/null 2>&1 || true
    done
fi

# Remove this script and its folder (only if nothing else is in it).
folder="$root/Library/Application Support/DrumPersona"
rm -f "$folder/Uninstall DrumPersona.command"
rmdir "$folder" 2> /dev/null || true

echo "DrumPersona is removed. Your data is kept in $home/Library/Application Support/DrumPersona"
echo "(delete that folder yourself if you want your drummers, styles and kits gone too)."
