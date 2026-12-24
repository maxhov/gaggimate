#!/usr/bin/env bash
# Runs the unit tests and the simulator tests, and reports which firmware code they use.
# Usage: scripts/coverage.sh   (report: .pio/coverage/report.md; needs what sim/README.md lists for the simulator tests)
set -euo pipefail
cd "$(dirname "$0")/.."

export PLATFORMIO_BUILD_FLAGS="--coverage -lgcov"
find .pio/coverage -name '*.gcda' -delete 2>/dev/null || true # counts of earlier runs

# Each has its own folder: PlatformIO empties the build folder when the project has new files, also while the other uses it.
export PLATFORMIO_BUILD_DIR=.pio/coverage/simulator
pio run -e display-sim-amoled
(
    export PLATFORMIO_BUILD_DIR=.pio/coverage/unit
    UNIT_RESULT=0
    scripts/ota_testbench.sh -f "test_*" || UNIT_RESULT=1
    pio test -e native-firmware || UNIT_RESULT=1
    exit "$UNIT_RESULT"
) &
UNIT_TESTS=$!
RESULT=0
SIM_ENV=display-sim-amoled python3 sim/tests/run.py || RESULT=1
wait "$UNIT_TESTS" || RESULT=1

python3 scripts/coverage_report.py .pio/coverage | tee .pio/coverage/report.md
exit "$RESULT"
