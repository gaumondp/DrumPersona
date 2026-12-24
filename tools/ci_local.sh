#!/usr/bin/env bash
# The CI of .github/workflows/ci.yml that runs on this Mac, before a push, so a red GitHub run
# is seen here first. Each step prints its name; the script stops at the first failure.
#
#   tools/ci_local.sh          before a push (about a minute once built): workflow-guard, the
#                              four lints, clang-format, clang-tidy (core and plugin), core tests
#   tools/ci_local.sh --full   at the end of a task: also the render and UI tests and pluginval
#
# Not here: the Linux, Windows and TSan jobs (no other machine). Needs Homebrew's llvm
# (clang-format, clang-tidy). Builds src/build, the usual build.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
LLVM="$(brew --prefix llvm)/bin"
MODE="${1:-quick}"

step() { printf '\n==> %s\n' "$1"; }

workflow_guard() {
    step "workflow-guard"
    local bad=0
    if grep -rnE '^[[:space:]]*[p]ull_request_target' .github/workflows; then echo "pull_request_target is forbidden"; bad=1; fi
    if grep -rnE '[u]ses:[[:space:]]*[^ #]+@' .github/workflows | grep -vE '@[0-9a-f]{40}([[:space:]]|$)'; then
        echo "every action must be pinned to a full commit SHA"; bad=1; fi
    if grep -rnE '[w]rite-all|:[[:space:]]*[w]rite([[:space:]]|$)' .github/workflows; then echo "no job may get a write permission"; bad=1; fi
    return "$bad"
}

lints() {
    step "lints (translation, licence, manual, brand)"
    python3 tools/i18n_lint.py .
    python3 tools/licence_lint.py --self-test > /dev/null
    python3 tools/licence_lint.py .
    python3 tools/manual_lint.py --self-test > /dev/null
    python3 tools/manual_lint.py .
    python3 tools/brand_lint.py --self-test > /dev/null
    python3 tools/brand_lint.py .
    python3 tools/red_flags.py --self-test > /dev/null
    bash tools/package/test_macos_uninstall.sh > /dev/null
    bash tools/package/test_linux_install.sh > /dev/null
    bash tools/package/test_macos_pkg.sh > /dev/null 2>&1
    bash tools/package/test_windows_nsi.sh > /dev/null
}

clang_format() {
    step "clang-format (fix with: tools/ci_local.sh --format)"
    # shellcheck disable=SC2046
    "$LLVM/clang-format" --dry-run --Werror $(git ls-files 'src/*.cpp' 'src/*.hpp' 'src/*.h')
}

build() {
    step "build"
    # The usual build, the plug-in in it (clang-tidy reads its compile database, with the headers
    # JUCE generates, as the CI's plugin job does), never installed: a check must not replace the
    # plug-in a DAW has loaded (tools/build_plugin.sh installs, in a tree of its own).
    cmake -S src -B src/build -DDP_BUILD_TESTS=ON -DDP_BUILD_PLUGIN=ON -DDP_INSTALL_PLUGIN=OFF \
        -DCMAKE_EXPORT_COMPILE_COMMANDS=ON > /dev/null
    cmake --build src/build -j8 > /dev/null
}

clang_tidy() {
    step "clang-tidy (core and plugin)"
    local log status=0
    log="$(mktemp)"
    "$LLVM/clang-tidy" -p src/build --quiet \
        src/dp_time/src/*.cpp src/dp_model/src/*.cpp src/dp_compose/src/*.cpp \
        src/dp_engine/src/*.cpp src/dp_rt/src/*.cpp src/dp_synth/src/*.cpp src/dp_synth/tools/*.cpp \
        src/dp_tools/*.cpp src/dp_*/tests/*.cpp \
        src/plugin/Source/*.cpp src/plugin/tools/*.cpp src/plugin/tests/*.cpp > "$log" 2>&1 || status=$?
    grep -E "error:|warning:" "$log" || true
    rm -f "$log"
    return "$status"
}

core_tests() {
    step "core tests"
    (cd src/build && ctest -j8 -L core --output-on-failure | grep -E "tests passed|FAILED|Failed")
}

full_tests() {
    step "render tests"
    (cd src/build && ctest -j8 -L render --output-on-failure | grep -E "tests passed|FAILED|Failed")
    step "UI tests (serial)"
    (cd src/build && ctest -L ui --output-on-failure | grep -E "tests passed|FAILED|Failed")
    step "pluginval"
    tools/build_plugin.sh | tail -2
}

case "$MODE" in
    --format)
        # shellcheck disable=SC2046
        "$LLVM/clang-format" -i $(git ls-files 'src/*.cpp' 'src/*.hpp' 'src/*.h')
        exit 0 ;;
    --full) workflow_guard; lints; clang_format; build; clang_tidy; core_tests; full_tests ;;
    *) workflow_guard; lints; clang_format; build; clang_tidy; core_tests ;;
esac
printf '\nci_local: all green (%s)\n' "$MODE"
