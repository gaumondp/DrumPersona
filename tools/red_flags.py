#!/usr/bin/env python3
"""Red flags: what in a change deserves a line-by-line read before a merge.

Lists, for the commits between a base and a head, what a malicious or careless
pull request aims at:

  * added code that reaches the network, runs a process or deletes files
    (juce::URL, ChildProcess, system(, popen, std::filesystem::remove ...);
  * added build steps that fetch or run something (FetchContent,
    ExternalProject, file(DOWNLOAD, execute_process);
  * a long encoded blob on one added line (base64 or hex);
  * a binary file, or any file over 1 MB;
  * a change to a path that runs on the CI runners or changes the build
    (.github/, CMakeLists.txt, *.cmake, tools/, src/plugin/tools/).

A flag is not a verdict: the network code of the kit library is meant to be
there. It says where to read first.

Usage: python3 tools/red_flags.py <base> [<head>]   (exit 1 when anything is flagged)
       python3 tools/red_flags.py --self-test
"""
import re
import subprocess
import sys

CODE = [
    (re.compile(r"\bjuce::URL\b|\bURL::|\bWebInputStream\b|\bStreamingSocket\b|\bDatagramSocket\b"), "network"),
    (re.compile(r"\bChildProcess\b|\bsystem\s*\(|\bpopen\s*\(|\bexec[lv]p?e?\s*\(|\bShellExecute|\bCreateProcess"), "process"),
    (re.compile(r"filesystem::remove|\bremove_all\b|\bdeleteFile\s*\(|\bdeleteRecursively\s*\(|\bunlink\s*\("), "file deletion"),
    (re.compile(r"FetchContent_Declare|ExternalProject_Add|file\s*\(\s*DOWNLOAD|execute_process\s*\("), "build fetch or run"),
    (re.compile(r"[A-Za-z0-9+/=]{200,}|(?:0x[0-9a-fA-F]{2},\s*){64,}|[0-9a-fA-F]{256,}"), "encoded blob"),
]
RISKY_PATH = re.compile(r"^\.github/|(^|/)CMakeLists\.txt$|\.cmake$|^tools/|^src/plugin/tools/")
BIG = 1_000_000


def flags(diff: str, numstat: str, sizes: dict) -> list:
    """Return (kind, place) pairs for a unified diff, its --numstat and the head's file sizes."""
    out = []
    for line in numstat.splitlines():
        parts = line.split("\t")
        if len(parts) == 3 and parts[0] == "-" and parts[1] == "-":
            out.append(("binary file", parts[2]))
    for path, size in sorted(sizes.items()):
        if size > BIG:
            out.append(("file over 1 MB", path))
    path, lineno, seen = None, 0, set()
    for line in diff.splitlines():
        if line.startswith("+++ "):
            path = line[6:] if line.startswith("+++ b/") else None
            if path and RISKY_PATH.search(path) and path not in seen:
                seen.add(path)
                out.append(("CI or build path", path))
            continue
        hunk = re.match(r"^@@ -\d+(?:,\d+)? \+(\d+)", line)
        if hunk:
            lineno = int(hunk.group(1))
            continue
        if path is None:
            continue
        if line.startswith("+"):
            for pattern, kind in CODE:
                if pattern.search(line):
                    out.append((kind, f"{path}:{lineno}"))
            lineno += 1
        elif not line.startswith("-"):
            lineno += 1
    return out


def git(*args) -> str:
    return subprocess.run(["git", *args], check=True, capture_output=True, text=True).stdout


def main(argv) -> int:
    if argv[1:] == ["--self-test"]:
        return self_test()
    if len(argv) not in (2, 3):
        print(__doc__)
        return 2
    base, head = argv[1], argv[2] if len(argv) == 3 else "HEAD"
    span = f"{base}...{head}"
    sizes = {}
    for path in git("diff", "--name-only", "--diff-filter=AM", span).splitlines():
        size = git("cat-file", "-s", f"{head}:{path}").strip()
        sizes[path] = int(size) if size.isdigit() else 0
    found = flags(git("diff", "--unified=0", span), git("diff", "--numstat", span), sizes)
    for kind, place in found:
        print(f"::warning file={place.split(':')[0]}::red flag ({kind}): {place}")
    print(f"red flags: {len(found)}" if found else "red flags: none")
    return 1 if found else 0


def self_test() -> int:
    diff = "\n".join([
        "+++ b/src/plugin/Source/Foo.h",
        "@@ -1,0 +10,3 @@",
        "+    juce::URL url (\"https://example.com\");",
        "+    int x = 1;",
        "+    std::system (\"rm -rf /\");",
        "+++ b/src/CMakeLists.txt",
        "@@ -5 +5 @@",
        "-old",
        "+FetchContent_Declare (evil GIT_REPOSITORY https://example.com/x.git)",
        "+++ b/assets-xml/styles/rock.xml",
        "@@ -1 +1 @@",
        "+<Style blob=\"" + "QUJD" * 60 + "\"/>",
        "+++ /dev/null",
        "+++ b/src/dp_compose/src/groove.cpp",
        "@@ -1 +1 @@",
        "+    const int notes = 4; // a quiet line",
    ])
    numstat = "-\t-\tassets-xml/blob.bin\n3\t0\tsrc/plugin/Source/Foo.h"
    got = flags(diff, numstat, {"assets-xml/huge.xml": 2_000_000, "src/a.cpp": 10})
    want = [
        ("binary file", "assets-xml/blob.bin"),
        ("file over 1 MB", "assets-xml/huge.xml"),
        ("network", "src/plugin/Source/Foo.h:10"),
        ("process", "src/plugin/Source/Foo.h:12"),
        ("CI or build path", "src/CMakeLists.txt"),
        ("build fetch or run", "src/CMakeLists.txt:5"),
        ("encoded blob", "assets-xml/styles/rock.xml:1"),
    ]
    if got != want:
        print("self-test FAILED\n got:", got, "\nwant:", want)
        return 1
    print("self-test ok")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
