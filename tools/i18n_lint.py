#!/usr/bin/env python3
"""Every user-visible English string of the plug-in has a French and a Spanish line.

Collects the keys the UI translates -- every TRANS("...") literal (adjacent
literals joined, as C++ does) plus the string tables passed to TRANS through a
variable (the Fill dock schema, the Habits group titles, the Pocket shuffle
choices) and the mood names of the shipped drummers -- and checks each one
against the two tables in Localisation.h.

Usage: python3 tools/i18n_lint.py [repo-root]   (exit 1 on any missing key)
"""
import pathlib
import re
import sys

ROOT = pathlib.Path(sys.argv[1] if len(sys.argv) > 1 else ".")
SRC = ROOT / "src" / "plugin" / "Source"
LIT = r'"((?:[^"\\]|\\.)*)"'
# Keys that read the same in every language (proper names, units, symbols).
SAME = {"Intro", "Outro", "Global", "OK", "Groove", "Ride", "8th", "16th", "Kit", "MIDI", "Break", "Prefs...",
        "Hi-hat", "Style", "Timing", "Tom", "Splash", "Crash"}


def unescape(s: str) -> str:
    return s.encode("utf-8").decode("unicode_escape").encode("latin-1").decode("utf-8")


def trans_keys(text: str) -> set:
    keys = set()
    for m in re.finditer(r'\b(?:TRANS|NEEDS_TRANS)\s*\(\s*((?:' + LIT + r'\s*)+)\)', text):
        keys.add("".join(re.findall(LIT, m.group(1))))
    return keys


def block(text: str, start: str) -> str:
    """The brace block that follows the first `start` (a function or array body)."""
    i = text.find(start)
    if i < 0:
        return ""
    i = text.find("{", i)
    depth = 0
    for j in range(i, len(text)):
        depth += {"{": 1, "}": -1}.get(text[j], 0)
        if depth == 0:
            return text[i:j + 1]
    return ""


def literals(text: str) -> set:
    # Adjacent literals are one string; a lone "" is not a key.
    out = set()
    for m in re.finditer(r'(?:' + LIT + r'\s*)+', text):
        s = "".join(re.findall(LIT, m.group(0)))
        if s:
            out.add(s)
    return out


def table_keys(text: str, fn: str) -> set:
    body = block(text, fn)
    # Lines of the JUCE translation format: "key" = "value", written as C++
    # literals whose content holds escaped quotes.
    joined = "".join(re.findall(LIT, body))
    joined = joined.replace('\\"', '"').replace("\\n", "\n")
    return {m.group(1) for m in re.finditer(r'^"(.*)" = "', joined, re.M)}


def main() -> int:
    keys = set()
    for f in sorted(SRC.glob("*.[hc]*")):
        if f.name == "Localisation.h":
            continue
        t = f.read_text(encoding="utf-8")
        keys |= trans_keys(t)
        if f.name == "FillDock.h":
            schema = block(t, "std::vector<GroupDef>& schema()")
            assert schema, "FillDock.h: the schema() table was not found"
            keys |= literals(schema)
        if f.name == "HabitsDock.h":
            titles = block(t, "titles[]")
            assert titles, "HabitsDock.h: the titles[] table was not found"
            keys |= literals(titles)
        if f.name == "PocketDock.h":
            keys |= {"off", "8th", "16th"}
    keys = {unescape(k) for k in keys if k.strip()}
    # A shipped drummer's mood names are shown through juce::translate too.
    for f in sorted((ROOT / "assets-xml" / "personas").glob("*.xml")):
        for m in re.finditer(r'<Mood\b[^>]*\bname="([^"]+)"', f.read_text(encoding="utf-8")):
            keys.add(m.group(1).replace("&amp;", "&"))
    loc = (SRC / "Localisation.h").read_text(encoding="utf-8")
    missing = 0
    # Each table is two literals (A, then B): one past 64 KB is longer than a compiler must accept.
    for lang, fn in (("fr", "frenchTable"), ("es", "spanishTable")):
        have = {unescape(k) for part in ("A()", "B()") for k in table_keys(loc, fn + part)}
        for k in sorted(keys - have - SAME):
            print(f"{lang}: missing translation for {k!r}")
            missing += 1
    print(f"i18n lint: {len(keys)} keys, {missing} missing")
    return 1 if missing else 0


if __name__ == "__main__":
    sys.exit(main())
