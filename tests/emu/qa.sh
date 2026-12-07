#!/bin/sh
# The emulator QA gate: build the firmware, run every scenario in tests/emu/scenarios, write the evidence.
#   sh tests/emu/qa.sh [run.mjs options...]      e.g. --no-video, a name filter
# Evidence and report: build/qa/<time>/ (report.md, summary.json, <scenario>/video.mp4 ...). The last line on
# stdout is the summary as JSON. Exit 0 when every scenario passed. Run before every merge to fm1-dev.
set -e
cd "$(dirname "$0")/../.."
mkdir -p build
sh ./build.sh > build/qa-build.log 2>&1 || { echo "build failed: see build/qa-build.log" >&2; exit 2; }
exec node tests/emu/run.mjs "$@"
