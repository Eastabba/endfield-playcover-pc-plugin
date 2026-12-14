#!/usr/bin/env python3
"""Regression test for throttling the live FG status path on Unity's main thread."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile


FIXTURE = r'''
#include <cassert>
#include <cmath>
#include <cstdio>
#include <limits>

PRODUCTION_HELPER

int main() {
    assert(!ProductStatusCacheFresh(1.0, 1.0));
    assert(ProductStatusCacheFresh(1.05, 1.0));
    assert(!ProductStatusCacheFresh(1.100001, 1.0));
    assert(!ProductStatusCacheFresh(0.9, 1.0));
    assert(!ProductStatusCacheFresh(std::numeric_limits<double>::quiet_NaN(), 1.0));
    assert(!ProductStatusCacheFresh(1.0, std::numeric_limits<double>::infinity()));
    std::puts("product status cache policy PASS");
}
'''


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--report", type=Path, required=True)
    args = parser.parse_args()
    root = Path(__file__).resolve().parent.parent
    source_path = root / "tools" / "UFRGameFrameBridge.hpp"
    source = source_path.read_text()
    marker = "static bool ProductStatusCacheFresh"
    result = {
        "scope": "CPU-only helper policy; no game, Metal, or container writes",
        "sourceSHA256": hashlib.sha256(source.encode()).hexdigest(),
        "passed": False,
    }
    if marker not in source:
        result["failure"] = "ProductStatusCacheFresh helper is missing"
        args.report.parent.mkdir(parents=True, exist_ok=True)
        args.report.write_text(json.dumps(result, indent=2) + "\n")
        print("product status cache policy FAIL: helper missing")
        return 1
    start = source.index(marker)
    end = source.index("static double ProductPercentile", start)
    helper = source[start:end]
    with tempfile.TemporaryDirectory(prefix="ufr-fg-status-cache-") as temp:
        fixture = Path(temp) / "fixture.cpp"
        binary = Path(temp) / "fixture"
        fixture.write_text(FIXTURE.replace("PRODUCTION_HELPER", helper))
        build = subprocess.run(["c++", "-std=c++17", "-Wall", "-Wextra", "-Werror", str(fixture), "-o", str(binary)], capture_output=True, text=True)
        result["compileExit"] = build.returncode
        result["compileOutput"] = build.stdout + build.stderr
        if build.returncode == 0:
            run = subprocess.run([str(binary)], capture_output=True, text=True, timeout=5)
            result["runExit"] = run.returncode
            result["runOutput"] = run.stdout + run.stderr
            result["passed"] = run.returncode == 0
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps(result, indent=2) + "\n")
    print("product status cache policy", "PASS" if result["passed"] else "FAIL")
    return 0 if result["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
