## What this changes

<!-- One or two sentences: what the user or the developer gets. -->

## The test that proves it

<!-- The Catch2 test (file and name) that fails without this change and passes with it.
     A change without a test is sent back. -->

## What it touches

- [ ] The network, a process, or files outside the plug-in's own folders
- [ ] The build (CMakeLists.txt, *.cmake, a new dependency)
- [ ] The CI (`.github/`) or the dev scripts (`tools/`)
- [ ] The audio thread (`processBlock`, the bar cache, anything it calls)
- [ ] None of these

<!-- Keep it small: one change per pull request. -->

## Checked locally

- [ ] `tools/ci_local.sh` is green
- [ ] No code, preset, sample or name copied from another product (AGENTS.md, hard rule 1)
