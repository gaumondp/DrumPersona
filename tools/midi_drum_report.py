#!/usr/bin/env python3
"""Measure a folder of drum MIDI files before turning it into a drummer.

Read-only: it reports what the recordings actually contain, so the hand-authored
part of a new drummer (meters, kit, fills, habits) rests on evidence, and so the
traits `dp_drummer_from_midi` measures can be sanity-checked:

  * tempo and time-signature map (odd meters, recurring asymmetric cycles);
  * the pieces played, with non-GM sampler articulations decoded (Superior
    Drummer 3 hi-hat openings, ride edge -- see SD3_NAMES);
  * notes per bar and how often bar patterns repeat (hypnotic vs varied);
  * velocity per piece;
  * timing vs the 16th grid: plain and ROBUST spread (median absolute
    deviation), the share of big offsets, and whether those offsets cluster on
    a 32nd / triplet (a figure) or spread out (a human push or drag). A plain
    standard deviation mixes quantized clips, grace notes and real feel; the
    robust numbers separate them.

Usage:
    python3 tools/midi_drum_report.py <folder-or-file.mid>...

No dependency: a minimal Standard MIDI File parser (format 0/1, running status,
meta tempo/time signature, channel 10 = drums).
"""
import collections
import pathlib
import statistics as st
import struct
import sys

GM = {35: "Kick2", 36: "Kick", 37: "SideStick", 38: "Snare", 39: "HandClap", 40: "SnareRim", 41: "LowFloorTom",
      42: "ClosedHat", 43: "FloorTom", 44: "PedalHat", 45: "LowTom", 46: "OpenHat", 47: "LowMidTom",
      48: "HighMidTom", 49: "Crash1", 50: "HighTom", 51: "Ride", 52: "China", 53: "RideBell", 54: "Tambourine",
      55: "Splash", 56: "Cowbell", 57: "Crash2", 59: "Ride2", 75: "Claves", 81: "Triangle"}
# Superior Drummer 3 notes outside GM (its default map; source: the SDX
# pitch lists at https://github.com/loopgazer/SDX.Pitchlist). Treat them as
# hi-hat articulations when deciding the kit and the hat habits.
SD3_NAMES = {12: "HH open tip 0", 13: "HH open tip 1", 14: "HH open tip 2", 15: "HH open tip 3",
             16: "HH open tip 4", 17: "HH open tip 5", 21: "HH pedal closed", 22: "HH closed edge",
             23: "HH pedal open", 24: "HH open edge 1", 25: "HH open edge 2", 26: "HH open edge 3",
             59: "Ride edge (GM Ride2)"}


def name(note):
    """Readable name of a drum note (GM, else SD3, else the number)."""
    return SD3_NAMES.get(note) or GM.get(note) or f"note {note}"


def vlq(data, i):
    """Read a MIDI variable-length quantity at i; return (value, next index)."""
    value = 0
    while True:
        b = data[i]
        i += 1
        value = (value << 7) | (b & 0x7F)
        if not b & 0x80:
            return value, i


def parse(path):
    """Parse a .mid: (ppq, [(tick, note, vel)] on channel 10, tempos, signatures)."""
    data = path.read_bytes()
    if data[:4] != b"MThd":
        raise ValueError(f"{path.name}: not a Standard MIDI File")
    _fmt, ntracks, division = struct.unpack(">HHh", data[8:14])
    ppq = division if division > 0 else 480
    notes, tempos, sigs = [], [], []
    i = 8 + struct.unpack(">I", data[4:8])[0]
    for _ in range(ntracks):
        if data[i:i + 4] != b"MTrk":
            break
        end = i + 8 + struct.unpack(">I", data[i + 4:i + 8])[0]
        j, tick, status = i + 8, 0, None
        while j < end:
            dt, j = vlq(data, j)
            tick += dt
            b = data[j]
            if b == 0xFF:  # meta event
                kind = data[j + 1]
                length, k = vlq(data, j + 2)
                payload = data[k:k + length]
                j = k + length
                if kind == 0x51:
                    tempos.append((tick, 60e6 / int.from_bytes(payload, "big")))
                elif kind == 0x58:
                    sigs.append((tick, payload[0], 2 ** payload[1]))
                continue
            if b in (0xF0, 0xF7):  # sysex
                length, k = vlq(data, j + 1)
                j = k + length
                continue
            if b & 0x80:
                status = b
                j += 1
            hi, channel = status & 0xF0, status & 0x0F
            if hi == 0x90 and data[j + 1] > 0 and channel == 9:
                notes.append((tick, data[j], data[j + 1]))
            j += 1 if hi in (0xC0, 0xD0) else 2
        i = end
    return ppq, sorted(notes), tempos, sigs


def bars_of(notes, ppq, sigs):
    """Split the notes into bars following the time-signature map."""
    sig_map = sigs or [(0, 4, 4)]
    last = notes[-1][0] if notes else 0
    bars, t, idx = [], 0, 0
    while t <= last:
        while idx + 1 < len(sig_map) and sig_map[idx + 1][0] <= t:
            idx += 1
        n, d = sig_map[idx][1], sig_map[idx][2]
        bars.append((t, n, d))
        t += int(ppq * 4 * n / d)
    return bars


def report(path):
    """Print the measurements of one file."""
    ppq, notes, tempos, sigs = parse(path)
    print("=" * 78)
    print(path.name)
    if not notes:
        print("  no channel-10 drum notes")
        return
    print("  tempo map (beat, bpm):", [(t // ppq, round(b, 1)) for t, b in tempos][:12])
    print("  time signatures (beat, sig):", [(t // ppq, f"{n}/{d}") for t, n, d in sigs][:24])
    bars = bars_of(notes, ppq, sigs)
    print("  bars", len(bars), "| meters:", collections.Counter(f"{n}/{d}" for _, n, d in bars).most_common())
    counts = collections.Counter(n for _, n, _ in notes)
    print("  pieces:", ", ".join(f"{name(k)}={v}" for k, v in sorted(counts.items())))

    per_bar, cells = [], []
    for b, (start, _n, _d) in enumerate(bars):
        stop = bars[b + 1][0] if b + 1 < len(bars) else float("inf")
        evs = [(t, n) for t, n, _ in notes if start <= t < stop]
        per_bar.append(len(evs))
        cells.append(tuple(sorted((round((t - start) / (ppq / 4)), n) for t, n in evs)))
    played = [c for c in per_bar if c]
    reps = collections.Counter(c for c in cells if c)
    print("  notes/bar mean %.1f max %d | distinct bar patterns %d of %d (top repeats %s)"
          % (st.mean(played), max(played), len(reps), len(played), [v for _, v in reps.most_common(5)]))
    for k in sorted(counts):
        vels = [v for _, n, v in notes if n == k]
        if len(vels) > 4:
            print("    vel %-22s mean %5.1f sd %4.1f range %3d-%3d" % (name(k), st.mean(vels), st.pstdev(vels),
                                                                       min(vels), max(vels)))

    bpm = tempos[0][1] if tempos else 120.0
    ms_per_tick = 60000.0 / bpm / ppq
    grid = ppq / 4
    for k in (36, 38, 42):
        offs = [(t - round(t / grid) * grid) * ms_per_tick for t, n, _ in notes if n == k]
        if len(offs) < 5:
            continue
        med = st.median(offs)
        robust = 1.4826 * st.median([abs(o - med) for o in offs])
        big = [o for o in offs if abs(o) > 15]
        core = [o for o in offs if abs(o) <= 15]
        figure_ms = grid / 2 * ms_per_tick  # a 32nd from the 16th grid
        on_figure = sum(abs(abs(o) - figure_ms) < 4 for o in big) / len(big) if big else 0
        print("  timing %-9s sd %4.1f ms | robust %4.1f | core mean %+4.1f sd %4.1f | >15ms %4.1f%% (%.0f%% on a 32nd)"
              % (name(k), st.pstdev(offs), robust, st.mean(core) if core else 0, st.pstdev(core) if core else 0,
                 100 * len(big) / len(offs), 100 * on_figure))
    triplet = sum(1 for t, *_ in notes if t % grid and not t % (ppq / 3)) / len(notes)
    print("  on the 8th-triplet grid (off 16ths): %.1f%% of notes" % (100 * triplet))


def main(args):
    """Report every .mid/.midi given (files or folders)."""
    files = []
    for a in args:
        p = pathlib.Path(a)
        files += sorted(p.glob("*.mid")) + sorted(p.glob("*.midi")) if p.is_dir() else [p]
    if not files:
        print(__doc__)
        return 2
    for f in files:
        report(f)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
