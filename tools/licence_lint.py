#!/usr/bin/env python3
"""Licence lint: third-party source copied into the repository is traceable.

Third-party source files live under `src/<module>/third_party/<project>/`. For
each such project this checks that

  * the folder holds its upstream licence text (LICENSE*, COPYING*), and
  * every source file (.c .cc .cpp .h .hpp) opens with a copyright or SPDX line
    in its first 40 lines, and
  * NOTICE names the project (its folder name, case-insensitive).

Source files written for this project (everything else under `src/`) must open
with `SPDX-License-Identifier: Apache-2.0 OR MIT` in their first 5 lines.

Nothing under third_party/ is also fine: the lint then passes.

Usage: python3 tools/licence_lint.py [repo-root]     (exit 1 on any finding)
       python3 tools/licence_lint.py --self-test
"""
import pathlib
import re
import sys
import tempfile

SOURCE = {".c", ".cc", ".cpp", ".h", ".hpp"}
HEADER = re.compile(r"copyright|spdx-license-identifier", re.IGNORECASE)
LICENCE_FILE = re.compile(r"^(licen[sc]e|copying)", re.IGNORECASE)
SPDX = "SPDX-License-Identifier: Apache-2.0 OR MIT"
SOURCE_OURS = SOURCE | {".mm"}


def findings(root: pathlib.Path) -> list:
    out = []
    notice = root / "NOTICE"
    notice_text = notice.read_text(encoding="utf-8", errors="replace").lower() if notice.is_file() else ""
    for project in sorted(root.glob("src/*/third_party/*")):
        if not project.is_dir():
            continue
        name = project.name
        if not any(LICENCE_FILE.match(f.name) for f in project.iterdir() if f.is_file()):
            out.append(f"{project}: no LICENSE/COPYING file")
        if name.lower() not in notice_text:
            out.append(f"{project}: not named in NOTICE")
        for f in sorted(project.rglob("*")):
            if f.is_file() and f.suffix in SOURCE:
                head = "\n".join(f.read_text(encoding="utf-8", errors="replace").splitlines()[:40])
                if not HEADER.search(head):
                    out.append(f"{f}: no copyright or SPDX line in the first 40 lines")
    for f in sorted((root / "src").rglob("*")) if (root / "src").is_dir() else []:
        parts = f.relative_to(root).parts
        if not f.is_file() or f.suffix not in SOURCE_OURS or "third_party" in parts:
            continue
        if any(p.startswith("build") or p == "_deps" for p in parts):
            continue
        head = "\n".join(f.read_text(encoding="utf-8", errors="replace").splitlines()[:5])
        if SPDX not in head:
            out.append(f"{f}: no '{SPDX}' line in the first 5 lines")
    return out


def self_test() -> int:
    with tempfile.TemporaryDirectory() as tmp:
        root = pathlib.Path(tmp)
        assert findings(root) == [], "no third_party folder: nothing to check"
        proj = root / "src" / "dp_synth" / "third_party" / "freeverb3"
        proj.mkdir(parents=True)
        assert len(findings(root)) == 2, "a project with no licence file and not in NOTICE is flagged"

        (proj / "nrev.cpp").write_text("int x;\n")
        bad = findings(root)
        assert len(bad) == 3, bad  # no licence file, not in NOTICE, no header

        (proj / "COPYING").write_text("GPL\n")
        (proj / "nrev.cpp").write_text("/* Copyright (C) Teru Kamogashira */\nint x;\n")
        (root / "NOTICE").write_text("Freeverb3 (GPL-2.0-or-later), src/dp_synth/third_party/freeverb3\n")
        assert findings(root) == [], findings(root)

        ours = root / "src" / "dp_time" / "time.hpp"
        ours.parent.mkdir(parents=True)
        ours.write_text("#pragma once\n")
        assert len(findings(root)) == 1, "a first-party file without SPDX is flagged"
        ours.write_text("// " + SPDX + "\n#pragma once\n")
        assert findings(root) == [], findings(root)
    print("licence lint self-test: ok")
    return 0


def main() -> int:
    if "--self-test" in sys.argv:
        return self_test()
    args = [a for a in sys.argv[1:] if not a.startswith("--")]
    root = pathlib.Path(args[0] if args else ".")
    bad = findings(root)
    for line in bad:
        print(line)
    print("licence lint: clean" if not bad else f"licence lint: {len(bad)} finding(s)")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
