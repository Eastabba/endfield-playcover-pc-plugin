#!/usr/bin/env python3
"""Check recoverable pair jitter, hard-failure streaks, and rate grids."""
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
#include <initializer_list>

constexpr double kInterval = 1.0 / 120.0;
PRODUCTION_HELPER

int main() {
    const double period = 1.0 / 60.0;
    assert(kMaximumConsecutiveUnpresented == 16);
    assert(kMaximumPairTimingLogs == 16);
    assert(PairTimingRecoverable(0.0, period));
    assert(PairTimingRecoverable(period * .5, period));
    assert(PairTimingRecoverable(period * 2.5, period));
    assert(!PairTimingRecoverable(-.001, period));
    assert(!PairTimingRecoverable(period * 4.1, period));
    assert(!PairTimingRecoverable(std::numeric_limits<double>::quiet_NaN(), period));
    assert(TimingIsSoftSkip(period * 1.5, period));
    for (double interval : {1.0 / 30.0, 1.0 / 45.0, 1.0 / 60.0}) {
        assert(ClassifyPairTiming(interval, interval) == PairTimingDisposition::Healthy);
        assert(ClassifyPairTiming(interval * 1.5, interval) ==
               PairTimingDisposition::RecoverableJitter);
        assert(ClassifyPairTiming(-.001, interval) == PairTimingDisposition::HardFailure);
        assert(ClassifyPairTiming(interval * 5.0, interval) ==
               PairTimingDisposition::HardFailure);
        assert(ClassifyPairTiming(std::numeric_limits<double>::quiet_NaN(), interval) ==
               PairTimingDisposition::HardFailure);
    }
    uint64_t streak = 0;
    for (unsigned i = 0; i < 5; ++i)
        streak = AdvanceConsecutiveHardPairTiming(streak, PairTimingDisposition::HardFailure);
    assert(streak == 5);
    streak = AdvanceConsecutiveHardPairTiming(streak, PairTimingDisposition::Healthy);
    assert(streak == 0);
    for (unsigned i = 0; i < 6; ++i)
        streak = AdvanceConsecutiveHardPairTiming(streak, PairTimingDisposition::HardFailure);
    assert(streak == kMaximumConsecutiveProductPairTimingFailures);
    streak = AdvanceConsecutiveHardPairTiming(streak, PairTimingDisposition::RecoverableJitter);
    assert(streak == 0);
    std::puts("pair timing recoverability and bounded hard streak PASS");
}
'''


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--report", type=Path, required=True)
    args = parser.parse_args()
    root = Path(__file__).resolve().parent.parent
    source_path = root / "tools" / "UFROffscreenPresent.hpp"
    source = source_path.read_text()
    marker = "inline bool PairTimingRecoverable"
    result = {
        "scope": "CPU-only timing, 30/45/60 grid policy, and hard-streak bounds; no game, Metal, or container writes",
        "sourceSHA256": hashlib.sha256(source.encode()).hexdigest(),
        "passed": False,
    }
    if marker not in source:
        result["failure"] = "PairTimingRecoverable helper is missing"
        args.report.parent.mkdir(parents=True, exist_ok=True)
        args.report.write_text(json.dumps(result, indent=2) + "\n")
        print("pair timing recoverability FAIL: helper missing")
        return 1
    start = source.index(marker)
    end = source.index("// Six 3928x2466", start)
    helper = source[start:end]
    with tempfile.TemporaryDirectory(prefix="ufr-fg-pair-timing-", dir="/tmp") as temp:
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
    print("pair timing recoverability", "PASS" if result["passed"] else "FAIL")
    return 0 if result["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
