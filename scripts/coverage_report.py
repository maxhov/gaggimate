#!/usr/bin/env python3
"""Prints the share of firmware lines that the tests ran, as Markdown. Usage: coverage_report.py <build dir>

Needs a build with --coverage, see coverage.sh. Only the compiler knows which lines of a file count. For source files that
are in no test build this is estimated from their length, so that they lower the result as they should.
"""

import json
import os
import re
import subprocess
import sys
from collections import defaultdict
from concurrent.futures import ThreadPoolExecutor
from glob import glob

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
SOURCES = re.compile(r"^(src|lib)/.*\.(c|cpp|h)$")
GENERATED = re.compile(r"/lvgl/|/eez/|/fonts?/|\.pb\.|ca_bundle|/webassets/|src/version\.h")
AREAS = [
    ("Main control (shots, link, Wi-Fi, settings)", "src/display/core/"),
    ("Plugins (web server, history, scale, smart home)", "src/display/plugins/"),
    ("Screens", "src/display/ui/"),
    ("Screen and touch drivers", "src/display/drivers/"),
    ("Update download", "lib/OTA/"),
    ("Link to the controller", "lib/NanoPbComm/"),
    ("Heater, pump and valve control", ("lib/GaggiMateController/", "src/controller/")),
    ("Temperature regulation", "lib/NayrodPID/"),
]


def measure(gcno):
    out = subprocess.run(["gcov", "--json-format", "--stdout", gcno], cwd=ROOT, capture_output=True, text=True).stdout
    found = []
    for document in filter(None, out.split("\n")):
        for source in json.loads(document)["files"]:
            path = os.path.relpath(os.path.join(ROOT, source["file"]), ROOT)
            if SOURCES.match(path) and not GENERATED.search(path):
                found.append((path, [(line["line_number"], line["count"]) for line in source["lines"]]))
    return found


def length(path):
    with open(os.path.join(ROOT, path), errors="replace") as source:
        return sum(1 for line in source if line.strip() and not line.strip().startswith(("//", "/*", "*")))


def share(files, untested_lines=0):
    used = sum(sum(file.values()) for file in files)
    total = sum(len(file) for file in files) + round(untested_lines)
    return f"{100 * used / total:.0f}% | {used} of {'about ' if untested_lines else ''}{total}"


def main(build_dir):
    files = defaultdict(dict)
    with ThreadPoolExecutor() as pool:
        for found in pool.map(measure, glob(os.path.join(ROOT, build_dir, "**/*.gcno"), recursive=True)):
            for path, lines in found:
                for number, count in lines:
                    files[path][number] = files[path].get(number, False) or count > 0
    if not files:
        sys.exit("No coverage data found: run scripts/coverage.sh")

    tracked = subprocess.run(["git", "ls-files", "-co", "--exclude-standard"], cwd=ROOT, capture_output=True, text=True).stdout
    missing = [f for f in tracked.split("\n") if re.match(r"^(src|lib)/.*\.(c|cpp)$", f) and not GENERATED.search(f) and f not in files]

    measured = [path for path in files if path.endswith((".c", ".cpp"))]
    ratio = sum(len(files[path]) for path in measured) / sum(length(path) for path in measured)

    print("## Test coverage of the firmware\n")
    print("| Part | Lines used by tests | Lines | Source files in no test |\n|---|---|---|---|")
    for name, prefix in [*AREAS, ("**All**", "")]:
        untested = [path for path in missing if path.startswith(prefix)]
        area = [lines for path, lines in files.items() if path.startswith(prefix)]
        print(f"| {name} | {share(area, ratio * sum(map(length, untested)))} | {len(untested)} |")

    print("\n<details><summary>Per file</summary>\n\n| File | Lines used by tests | Lines |\n|---|---|---|")
    for path, lines in sorted(files.items(), key=lambda item: sum(item[1].values()) - len(item[1])):
        print(f"| {path} | {share([lines])} |")
    print("\nIn no test:\n")
    for path in missing:
        print(f"- {path}")
    print("\n</details>")


if __name__ == "__main__":
    main(sys.argv[1])
