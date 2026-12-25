#!/bin/sh
# SPDX-License-Identifier: Apache-2.0 OR MIT
# SPDX-FileCopyrightText: 2026 Patrick Gaumond
#
# Remove what install.sh wrote (same option: --system for the plug-ins of every user). Whichever of the
# VST3 and the CLAP is there is removed. Your data folder is left alone. It goes in the archive as uninstall.sh.
set -eu

if [ "${1:-}" = "--system" ]; then
    vst3=/usr/lib/vst3
    clap=/usr/lib/clap
else
    vst3="$HOME/.vst3"
    clap="$HOME/.clap"
fi
rm -rf "$vst3/DrumPersona.vst3" "$clap/DrumPersona.clap"
echo "Removed. Your data is in ${XDG_DATA_HOME:-$HOME/.local/share}/DrumPersona (kept)."
