#!/usr/bin/env python3
"""Measure how real drummers play a genre, from the Groove MIDI Dataset.

The Groove MIDI Dataset (Google LLC, CC BY 4.0, https://magenta.withgoogle.com/datasets/groove)
holds 1,150 MIDI performances by 10 drummers, each labelled with a genre. This script reads its
4/4 beats of one genre (the `style` column of info.csv: "reggae", "rock/indie", ...) and prints
what a style's lanes are measured from:

  * per role, the share of bars in which each cell of the bar is struck (a lane's weights);
  * the most frequent whole-bar patterns of kick + snare, and of the time-keeping hand;
  * the swing: where the hand's off-beat eighth lands (50 % of the beat = straight, 67 % = a
    triplet).

A genre played by one or two drummers shows their habits, not the genre: read it with the
genre's own definition. Nothing of the dataset is copied into the repository; the styles carry
weights measured from it, and docs/MANUAL.md credits it.

Usage:
    curl -LO https://storage.googleapis.com/magentadata/datasets/groove/groove-v1.0.0-midionly.zip
    unzip groove-v1.0.0-midionly.zip            # -> groove/info.csv, groove/drummer1/...
    python3 tools/groove_stats.py groove reggae
    python3 tools/groove_stats.py groove blues --triplet    # a 12-cell (8th-triplet) bar

No dependency: the MIDI files are read by midi_drum_report.py's parser.
"""
import collections
import csv
import pathlib
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import midi_drum_report as mdr  # noqa: E402

# The dataset's note map (its kit's notes, as published with the dataset), folded into roles:
# K kick, S snare, X side stick, h closed hat, p pedal hat, o open hat, R ride, B ride bell,
# F floor tom, T other toms, C crash.
ROLE = {36: "K", 38: "S", 40: "S", 37: "X", 42: "h", 22: "h", 44: "p", 46: "o", 26: "o",
        43: "F", 58: "F", 47: "T", 45: "T", 50: "T", 48: "T", 49: "C", 55: "C", 57: "C", 52: "C",
        51: "R", 59: "R", 53: "B"}
ORDER = "KSXhpoRBFTC"
HAND = "hopRB"


def bars_of(path, cells):
    """The bars of one performance: {bar: {role: set of cells}}, and the hand's off-beat positions.
    @param path the MIDI file.
    @param cells cells a bar (16 or 12).
    @return (bars, swing positions 0..1 of a beat).
    """
    ppq, notes, _tempos, _sigs = mdr.parse(path)
    bar_len = ppq * 4
    bars = collections.defaultdict(lambda: collections.defaultdict(set))
    swing = []
    for tick, note, _vel in notes:
        role = ROLE.get(note)
        if role is None:
            continue
        bar, pos = divmod(tick, bar_len)
        cell = round(pos / bar_len * cells)
        if cell == cells:
            bar, cell = bar + 1, 0
        bars[bar][role].add(cell)
        beat_pos = (pos % ppq) / ppq
        if role in "hR" and 0.35 < beat_pos < 0.8:
            swing.append(beat_pos)
    return bars, swing


def main(argv):
    """Print the measurements of one genre.
    @param argv the command line.
    @return the exit code.
    """
    if len(argv) < 3:
        print(__doc__)
        return 2
    root, genre = pathlib.Path(argv[1]), argv[2]
    cells = 12 if "--triplet" in argv else 16
    rows = [r for r in csv.DictReader(open(root / "info.csv"))
            if r["beat_type"] == "beat" and r["time_signature"] == "4-4" and r["style"].startswith(genre)]
    hits = collections.defaultdict(lambda: [0] * cells)
    backbone, hand = collections.Counter(), collections.Counter()
    total, swing = 0, []
    for r in rows:
        bars, s = bars_of(root / r["midi_filename"], cells)
        swing += s
        for b in sorted(bars)[1:-1]:  # the first and last bars are often partial
            bar = bars[b]
            total += 1
            for role, struck in bar.items():
                for c in struck:
                    hits[role][c] += 1

            def grid(roles):
                return "".join(next((x for x in roles if c in bar.get(x, ())), ".") for c in range(cells))

            backbone[grid("KS") + " | " + grid("X")] += 1
            hand[grid(HAND)] += 1
    drummers = len({r["drummer"] for r in rows})
    print(f"{genre}: {len(rows)} files, {drummers} drummers, {total} bars, {cells} cells a bar")
    if total == 0:
        return 1
    if swing:
        swing.sort()
        print(f"  the hand's off-beat eighth at {100 * swing[len(swing) // 2]:.0f} % of the beat (median)")
    print("  % of bars struck, cell by cell:")
    for role in ORDER:
        if role in hits:
            print(f"    {role} " + " ".join(f"{100 * n / total:3.0f}" for n in hits[role]))
    print("  kick/snare | side stick, the most frequent bars:")
    for p, n in backbone.most_common(8):
        print(f"    {100 * n / total:4.1f}%  {p}")
    print("  time-keeping hand (h closed, o open, p pedal, R ride, B bell), the most frequent bars:")
    for p, n in hand.most_common(6):
        print(f"    {100 * n / total:4.1f}%  {p}")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
