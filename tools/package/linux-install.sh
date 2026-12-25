#!/bin/sh
# SPDX-License-Identifier: Apache-2.0 OR MIT
# SPDX-FileCopyrightText: 2026 Patrick Gaumond
#
# Install DrumPersona, from the archive tools/package/linux.sh builds. It goes in this archive as install.sh.
#
#   ./install.sh                         both formats, for you only
#   ./install.sh --system                both formats, for every user (run as root)
#   ./install.sh --formats vst3          only the VST3 (vst3, clap or vst3,clap)
#
# Only the formats you name are written; the other one, if it is installed, stays as it was.
set -eu

here="$(cd "$(dirname "$0")" && pwd)"
system=0
formats="vst3,clap"
while [ $# -gt 0 ]; do
    case "$1" in
        --system) system=1 ;;
        --formats)
            [ $# -ge 2 ] || { echo "install.sh: --formats needs a value (vst3, clap or vst3,clap)" >&2; exit 2; }
            formats="$2"
            shift
            ;;
        --formats=*) formats="${1#--formats=}" ;;
        *) echo "install.sh: unknown option $1 (use --system, --formats vst3,clap)" >&2; exit 2 ;;
    esac
    shift
done

want_vst3=0
want_clap=0
old_ifs="$IFS"
IFS=','
for f in $formats; do
    case "$f" in
        vst3) want_vst3=1 ;;
        clap) want_clap=1 ;;
        *) IFS="$old_ifs"; echo "install.sh: unknown format '$f' (vst3 or clap)" >&2; exit 2 ;;
    esac
done
IFS="$old_ifs"
if [ "$want_vst3" = 0 ] && [ "$want_clap" = 0 ]; then
    echo "install.sh: no format chosen (vst3, clap or vst3,clap)" >&2
    exit 2
fi

if [ "$system" = 1 ]; then
    vst3=/usr/lib/vst3
    clap=/usr/lib/clap
else
    vst3="$HOME/.vst3"
    clap="$HOME/.clap"
fi

done_in=""
if [ "$want_vst3" = 1 ]; then
    mkdir -p "$vst3"
    rm -rf "$vst3/DrumPersona.vst3"
    cp -R "$here/DrumPersona.vst3" "$vst3/DrumPersona.vst3"
    done_in="$vst3"
fi
if [ "$want_clap" = 1 ]; then
    mkdir -p "$clap"
    cp "$here/DrumPersona.clap" "$clap/DrumPersona.clap"
    done_in="${done_in:+$done_in and }$clap"
fi
echo "Installed in $done_in. Rescan plug-ins in your DAW."
