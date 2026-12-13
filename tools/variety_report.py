#!/usr/bin/env python3
"""How differently does one player play across styles, or do several players play one style?

Renders each combination headless with dp_render (the playback path, no DAW), turns each into a
fingerprint -- how often each piece strikes each position of the bar, over the whole song -- and
compares every pair of fingerprints (cosine similarity, 1.0 = the same part note for note). A
player whose part does not change with the style, or two players who play one style the same
way, shows as a pair at or near 1.0.

Usage:
    python3 tools/variety_report.py --drummer nour             # one player, every style
    python3 tools/variety_report.py --style mambo              # one style, every player
    python3 tools/variety_report.py --percussionists           # each percussionist, every style
    options: --kit ID | --kit-file PATH, --power P, --styles a,b,c, --drummers a,b,
             --mid-dir DIR (a .mid per combination, to listen to), --check MAX (exit 1 when a
             pair is at least MAX similar), --top N (the N most similar pairs, default 10)

Two parts that share a few strokes (a backbeat) stay well under 0.9; 0.98 and above is the
same part with a few notes moved. Needs src/build/dp_tools/dp_render (cmake --build src/build).
"""
import argparse
import collections
import concurrent.futures
import json
import math
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RENDER = os.path.join(ROOT, "src", "build", "dp_tools", "dp_render")
ASSETS = os.path.join(ROOT, "assets-xml")
POSITIONS = 48  # positions a bar: 16ths and triplets land exactly


def stems(folder):
    """The asset file stems of a folder.

    :param folder: styles or personas.
    :return: the stems, sorted.
    """
    return sorted(f[:-4] for f in os.listdir(os.path.join(ASSETS, folder)) if f.endswith(".xml"))


def percussionists():
    """The shipped players with role="percussion".

    :return: their stems.
    """
    out = []
    for s in stems("personas"):
        with open(os.path.join(ASSETS, "personas", s + ".xml"), encoding="utf-8") as f:
            if 'role="percussion"' in f.read(2000):
                out.append(s)
    return out


def render(style, drummer, args):
    """Render one combination and fingerprint it.

    :param style: style stem.
    :param drummer: drummer stem.
    :param args: the command line.
    :return: (style, drummer, fingerprint Counter, notes per bar) or an error string.
    """
    cmd = [RENDER, "--style", style, "--drummer", drummer, "--power", str(args.power), "--json", "-"]
    if args.kit:
        cmd += ["--kit", args.kit]
    if args.kit_file:
        cmd += ["--kit-file", args.kit_file]
    out = subprocess.run(cmd, capture_output=True, text=True)
    if out.returncode != 0:
        return f"{style} x {drummer}: {out.stderr.strip()}"
    song = json.loads(out.stdout)
    fp = collections.Counter()
    bars = 0
    for part in song["partsData"]:
        for bar in part["barsData"]:
            bars += 1
            ticks = bar.get("ticksPerBar") or 16
            for e in bar["events"]:
                fp[(e["piece"], round(e["tick"] * POSITIONS / ticks) % POSITIONS)] += 1
    if args.mid_dir:
        os.makedirs(args.mid_dir, exist_ok=True)
        mid = [c for c in cmd if c not in ("--json", "-")]
        mid += ["--mid", os.path.join(args.mid_dir, f"{drummer}-{style}.mid")]
        subprocess.run(mid, capture_output=True)
    return style, drummer, fp, sum(fp.values()) / max(1, bars)


def cosine(a, b):
    """Cosine similarity of two fingerprints.

    :param a: one Counter.
    :param b: another.
    :return: 0 (nothing in common) to 1 (the same part); 1 for two silent parts.
    """
    if not a and not b:
        return 1.0
    dot = sum(v * b.get(k, 0) for k, v in a.items())
    na = math.sqrt(sum(v * v for v in a.values()))
    nb = math.sqrt(sum(v * v for v in b.values()))
    return dot / (na * nb) if na and nb else 0.0


def report(combos, label, top):
    """Print the pairs of one group, most similar first.

    :param combos: [(style, drummer, fingerprint, notes per bar)].
    :param label: what varies in the group, for the title.
    :param top: how many pairs to print.
    :return: the highest similarity of the group.
    """
    pairs = []
    for i in range(len(combos)):
        for j in range(i + 1, len(combos)):
            pairs.append((cosine(combos[i][2], combos[j][2]), combos[i], combos[j]))
    pairs.sort(key=lambda p: -p[0])
    sims = [p[0] for p in pairs]
    if not sims:
        return 0.0
    name = lambda c: c[0] if label == "styles" else c[1]
    print(f"\n{combos[0][1] if label == 'styles' else combos[0][0]}: {len(combos)} {label}, "
          f"mean similarity {sum(sims) / len(sims):.2f}, highest {sims[0]:.2f}, "
          f"{sum(1 for s in sims if s >= 0.98)} pairs >= 0.98")
    for s, a, b in pairs[:top]:
        print(f"  {s:.3f}  {name(a):<22} {name(b):<22}  ({a[3]:.1f} / {b[3]:.1f} notes a bar)")
    return sims[0]


def main():
    """Entry point.

    :return: exit code.
    """
    global RENDER
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--drummer")
    ap.add_argument("--style")
    ap.add_argument("--percussionists", action="store_true")
    ap.add_argument("--styles")
    ap.add_argument("--drummers")
    ap.add_argument("--kit")
    ap.add_argument("--kit-file")
    ap.add_argument("--power", type=float, default=0.78)
    ap.add_argument("--mid-dir")
    ap.add_argument("--check", type=float)
    ap.add_argument("--top", type=int, default=10)
    ap.add_argument("--render", default=None, help="the dp_render binary (default: src/build/dp_tools/dp_render)")
    args = ap.parse_args()
    if args.render:
        RENDER = args.render
    if not os.path.exists(RENDER):
        print("build dp_render first: cmake --build src/build --target dp_render", file=sys.stderr)
        return 2

    styles = args.styles.split(",") if args.styles else stems("styles")
    if args.style:
        groups = [("drummers", [(args.style, d) for d in (args.drummers.split(",") if args.drummers else stems("personas"))
                                if d != "soundless"])]
    else:
        players = [args.drummer] if args.drummer else percussionists() if args.percussionists else []
        if not players:
            ap.error("--drummer, --style or --percussionists")
        groups = [("styles", [(s, p) for s in styles]) for p in players]

    worst = 0.0
    with concurrent.futures.ThreadPoolExecutor(max_workers=os.cpu_count() or 4) as pool:
        for label, jobs in groups:
            results = list(pool.map(lambda j: render(j[0], j[1], args), jobs))
            errors = [r for r in results if isinstance(r, str)]
            for e in errors:
                print("error:", e, file=sys.stderr)
            if errors and args.check is not None:
                return 1 # a combination that does not render is not a varied one
            worst = max(worst, report([r for r in results if not isinstance(r, str)], label, args.top))
    if args.check is not None and worst >= args.check:
        print(f"\nvariety check: a pair is {worst:.3f} similar (limit {args.check})", file=sys.stderr)
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main())
