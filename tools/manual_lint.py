#!/usr/bin/env python3
"""The manual's numbering and table of contents stay whole.

Checks docs/MANUAL.md:
  * its numbered sections run 1, 2, 3... in reading order (no 3b, no gap);
  * the table of contents lists every section, in order, with a working anchor;
  * every in-page link (#anchor) and every "section N" reference points at a
    section that exists.

Usage: python3 tools/manual_lint.py [repo-root]     (exit 1 on any problem)
       python3 tools/manual_lint.py --self-test
"""
import pathlib
import re
import sys


def anchor(heading: str) -> str:
    """GitHub's anchor for a heading: lower case, punctuation dropped, spaces to dashes."""
    a = re.sub(r"[^\w\- ]", "", heading.strip().lower())
    return a.replace(" ", "-")


def problems(text: str) -> list:
    out = []
    lines = text.split("\n")
    toc_at = next((i for i, l in enumerate(lines) if l.strip() == "## Table of contents"), None)
    if toc_at is None:
        return ["no '## Table of contents'"]
    toc_end = next(i for i in range(toc_at + 1, len(lines)) if lines[i].startswith("## "))
    heads = [l[3:].strip() for l in lines[toc_end:] if l.startswith("## ")]
    sub = [l.lstrip("#").strip() for l in lines[toc_end:] if l.startswith("### ")]

    numbers = [m.group(1) for h in heads if (m := re.match(r"(\w+)\. ", h))]
    for n, got in enumerate(numbers, start=1):
        if got != str(n):
            out.append(f"section {n} is numbered '{got}' (sections run 1, 2, 3... in order)")
            break

    toc = re.findall(r"^- \[(.+)\]\(#([^)]+)\)$", "\n".join(lines[toc_at:toc_end]), flags=re.M)
    if [t for t, _ in toc] != heads:
        out.append("the table of contents does not list every section in order")
    anchors = {anchor(h) for h in heads + sub}
    for title, a in toc:
        if a != anchor(title):
            out.append(f"table of contents: '{title}' links to #{a}")

    body = "\n".join(lines[toc_end:])
    for a in re.findall(r"\]\(#([^)]+)\)", body):
        if a not in anchors:
            out.append(f"link to #{a}: no such section")
    existing = set(numbers)
    for ref in re.findall(r"\b[Ss]ections? (\d+[a-z]?)(?![.]\d)\b", body):
        if ref not in existing:
            out.append(f"'section {ref}': no such section")
    for a, b in re.findall(r"\b[Ss]ections (\d+) (?:to|and|or) (\d+)\b", body):
        if b not in existing:
            out.append(f"'sections {a} to {b}': no section {b}")
    return out


def self_test() -> None:
    good = "## Table of contents\n\n- [1. A](#1-a)\n- [2. B](#2-b)\n\n## 1. A\nsee section 2\n## 2. B\n[x](#1-a)\n"
    assert problems(good) == [], problems(good)
    assert any("numbered" in p for p in problems(good.replace("## 2. B", "## 2b. B")))
    assert any("table of contents" in p for p in problems(good.replace("- [2. B](#2-b)\n", "")))
    assert any("no such section" in p for p in problems(good.replace("see section 2", "see section 9")))
    assert any("#3-c" in p for p in problems(good.replace("[x](#1-a)", "[x](#3-c)")))
    print("manual lint self-test: ok")


if __name__ == "__main__":
    if "--self-test" in sys.argv:
        self_test()
        sys.exit(0)
    root = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else ".")
    found = problems((root / "docs" / "MANUAL.md").read_text(encoding="utf-8"))
    for p in found:
        print("MANUAL.md:", p)
    print("manual lint:", "clean" if not found else f"{len(found)} problem(s)")
    sys.exit(1 if found else 0)
