#!/usr/bin/env python3
"""Runs the simulator tests side by side. See sim/README.md."""

import os
import sys
import unittest
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
WORKERS = int(os.environ.get("SIM_TEST_WORKERS", "4"))


def tests_in(suite):
    for item in suite:
        if isinstance(item, unittest.TestSuite):
            yield from tests_in(item)
        else:
            yield item


def run(test):
    result = unittest.TestResult()
    test.run(result)
    problems = [text for _, text in result.failures + result.errors]
    print("FAIL" if problems else "PASS", test.id(), *problems, flush=True)
    return not problems


if __name__ == "__main__":
    # Longest first, so that a slow test does not start last.
    tests = sorted(tests_in(unittest.defaultTestLoader.discover(HERE)), key=lambda t: not any(word in t.id() for word in ("wakes", "wifi", "lost", "shot")))
    with ThreadPoolExecutor(WORKERS) as pool:
        results = list(pool.map(run, tests))
    print(f"{sum(results)} of {len(results)} simulator tests passed")
    sys.exit(0 if results and all(results) else 1)
