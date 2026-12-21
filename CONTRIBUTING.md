# Contributing to DrumPersona

Thanks for your interest. Contributions are **inbound = outbound**: by
submitting a change you license it under the project's dual
`Apache-2.0 OR MIT`, with no separate CLA. A change that copies or adapts
someone else's code is the exception: it goes under
`src/<module>/third_party/<project>/` with the upstream licence and copyright
header, is listed in `NOTICE`, and its licence must allow combination with the
AGPLv3 (MIT, Apache-2.0, GPL-2.0-or-later, GPL-3.0; never GPL-2.0-only,
non-commercial or "no derivatives" terms). Run `python3 tools/licence_lint.py .`.

## Build and check

```sh
cmake -S src -B src/build -DDP_BUILD_TESTS=ON
cmake --build src/build
ctest --test-dir src/build --output-on-failure
clang-format --dry-run --Werror $(git ls-files 'src/*.cpp' 'src/*.hpp' 'src/*.h')
```

All must pass before a PR is merged. `tools/ci_local.sh` runs on a Mac what the CI
runs there (the lints, `clang-format`, `clang-tidy` on the pure core, the core
tests); `--full` adds the render and plug-in tests and `pluginval`. The CI builds
and tests the core on Linux, macOS and Windows, builds the plug-in on Linux and
Windows, validates it on macOS with `pluginval` and `clap-validator`, and runs the
core under the address, undefined-behaviour and thread sanitizers. For compiling,
bundling the plug-in and installing it in a DAW, see `docs/BUILD.md`.

**Pull requests.** `main` takes changes only through a pull request from a branch,
with every CI job green and the branch up to date. The pull request template asks
what changes, which test proves it, and whether it touches the network, files, the
build, the CI or the audio thread. The `red-flags` job lists what a reviewer reads
first: network, process and file-deletion code, build fetches, encoded blobs,
binaries and files over 1 MB.

**Supply chain.** Every GitHub Action and every fetched dependency is pinned to a
full commit SHA (a tag can be moved), and the CI token is read-only; the
`workflow-guard` job rejects a workflow that breaks this. Changes to
`.github/`, a `CMakeLists.txt` or `tools/` need the code owner's review
(`.github/CODEOWNERS`) — expect them to be read line by line, so keep them small
and explained.

## Workflow

- **TDD, XML first.** For a new unit, write the XML definition, then a fixture,
  then a red Catch2 test, then the implementation until green. Tests precede
  code.
- **Surgical changes.** Touch only what the task needs; match the existing
  style; do not refactor unrelated code.
- **Never crash.** The audio thread must not allocate, lock or throw.

## Naming rules

- Shipped personas are **first-name only**; never a real drummer's full name,
  band, or song title.
- Shipped styles are **genre / technique names**, never a song.
- Real-name inspiration is never recorded in the repository.

## Adding content

A new style, persona, kit or bridge is an **XML data file** under
`assets-xml/` — no code change needed. It is embedded at build time, and the
`ctest` gate `dp_render --style all --drummer all --check` (see
`docs/DEVELOPER_GUIDE.md`) loads and checks every style × drummer.

## Language

English only in the repository: code, comments and public Markdown.
