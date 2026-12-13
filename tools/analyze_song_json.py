"""Analyse a DrumPersona "Export analysis (JSON)" dump and report musical
justness. Read-only: it never changes the project, it judges the output.

Part of the feedback loop: DrumPersona exports a structured
JSON of the whole composed song (PluginProcessor::describeSongJson), and this
tool checks musical invariants on it. Companion to the .mid export -- the .mid
is for the ear/DAW, this JSON is for offline analysis. A durable tool, not a
one-off (lives in tools/, versioned).

Usage:
    python3 tools/analyze_song_json.py <song.json> [--assets assets-xml]

Hard checks (a violation exits non-zero -- these are real bugs):
  1. 4-limb playability: at most 4 distinct limbs fire at any one tick.
  2. endCrash=0 -> no crash anywhere in that part.
  3. Velocity in 1..127.

Soft checks (reported, never fail the run -- they need a human/musical call):
  4. Dead variant: a lane whose style declares >1 kick variant but only one
     shape ever appears across the part (the switch may be starved, or the part
     is just too short -- flagged, not failed).
  5. Accent presence: whether velProfile/accents actually produce a spread of
     velocities (a flat part may be fine, but a style meaning to accent should).
The average hits/bar is PRINTED per part for the reader to eyeball, but there is
no density "band" check: the per-style expectation was too loose to flag a true
positive, so asserting on it only produced noise.
"""
import json, sys, glob, os, re
from collections import defaultdict

CRASH = {"Crash1", "Crash2", "China", "Splash"}


def style_expectations(assets_dir):
    """Read each style's kick-variant count from its XML (for the dead-variant
    check). Returns {styleId: {'kickVariants': int}}.
    """
    out = {}
    for f in glob.glob(os.path.join(assets_dir, "styles", "*.xml")):
        t = open(f, encoding="utf-8").read()
        sid = re.search(r'id="([^"]+)"', t)
        sid = sid.group(1) if sid else os.path.basename(f)
        # Kick variants: isolate the Kick <Lane>...</Lane> block (or self-close)
        # and count its <Variant> children (used by the dead-variant check).
        kickVariants = 0
        km = re.search(r'<Lane\b[^>]*\bpiece="Kick"[^>]*?(?:/>|>(.*?)</Lane>)', t, re.S)
        if km and km.group(1):
            kickVariants = km.group(1).count("<Variant")
        out[sid] = {"kickVariants": kickVariants}
    return out


def analyze(path, assets_dir):
    doc = json.load(open(path))
    styles = style_expectations(assets_dir) if assets_dir and os.path.isdir(assets_dir) else {}
    parts = doc.get("partsData", [])
    hard_fail = False
    print(f"song: {doc.get('globalStyle')} / {doc.get('globalDrummer')} "
          f"power={doc.get('power'):.2f} meter={doc.get('meterNum')}/{doc.get('meterDen')} "
          f"parts={doc.get('parts')} bars={doc.get('totalBars')}")
    if not styles:
        print("  (no assets dir given -> density/variant expectations skipped)")

    for p in parts:
        name = f"[{p.get('index')}] {p.get('kind')} ({p.get('drummer')}/{p.get('styleId')})"
        bars = p.get("barsData", [])
        endCrash = p.get("endCrash", 0.0)
        total_hits = 0
        kick_shapes = set()
        crash_bars = 0
        vels = []
        for b in bars:
            evs = b.get("events", [])
            total_hits += len(evs)
            bytick = defaultdict(set)
            kick_cells = []
            for e in evs:
                bytick[e["tick"]].add(e["limb"])
                v = e["vel"]; vels.append(v)
                if not (1 <= v <= 127):               # hard (3)
                    print(f"  FAIL vel out of range: {name} bar {b['bar']} {e}")
                    hard_fail = True
                if e["piece"] == "Kick":
                    kick_cells.append(e["tick"])
            for t, limbs in bytick.items():           # hard (1)
                if len(limbs) > 4:
                    print(f"  FAIL >4 limbs at once: {name} bar {b['bar']} tick {t}: {sorted(limbs)}")
                    hard_fail = True
            kick_shapes.add(tuple(sorted(set(kick_cells))))
            if any(e["piece"] in CRASH for e in evs):
                crash_bars += 1
        if endCrash == 0.0 and crash_bars > 0:        # hard (2)
            print(f"  FAIL endCrash=0 but {crash_bars} bar(s) have a crash: {name}")
            hard_fail = True

        nbars = len(bars)
        avg = total_hits / nbars if nbars else 0.0
        line = f"  {name}: bars={nbars} avgHits/bar={avg:.1f} kickShapes={len(kick_shapes)} crashBars={crash_bars}"

        # The old "density band" soft check was dropped: expHits summed every
        # lane weight (incl. variant bases), so the band was so wide it never
        # flagged a true positive -- a check that cannot fire is noise. avgHits
        # is still printed on the line above for the reader to eyeball.
        st = styles.get(p.get("styleId"))
        notes = []
        # soft: dead variant
        if st and st["kickVariants"] > 1 and len(kick_shapes) == 1 and nbars >= 4:
            notes.append(f"kick has {st['kickVariants']} variants but only 1 shape over {nbars} bars (dead?)")
        # soft (6) accent spread
        if vels:
            spread = max(vels) - min(vels)
            if spread < 5 and len(vels) > 8:
                notes.append(f"flat velocities (spread {spread}) - no accents landing")
        print(line)
        for n in notes:
            print(f"      note: {n}")

    print("RESULT:", "FAIL (hard violations above)" if hard_fail else "ok (no hard violation)")
    return 1 if hard_fail else 0


if __name__ == "__main__":
    assets = "assets-xml"
    argv = sys.argv[1:]
    if "--assets" in argv:
        i = argv.index("--assets")
        assets = argv[i + 1] if i + 1 < len(argv) else assets
        del argv[i:i + 2]
    args = argv
    if len(args) != 1:
        print("usage: analyze_song_json.py <song.json> [--assets assets-xml]"); sys.exit(2)
    sys.exit(analyze(args[0], assets))
