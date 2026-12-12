#!/usr/bin/env python3
"""Searches the freeze tests' random gestures for sequences which fail, and shrinks one to the fewest gestures failing
the same way (freeze_tests.cpp, README.md).

    gestures.py search FIRST LAST [--steps N]   runs seeds FIRST to LAST, writing each failing seed's gestures to
                                                gestures-SEED.txt and naming its failure
    gestures.py shrink FILE                     prints the shortest sequence found which fails as FILE's does

A freeze ends the tests' run, so a search runs on from the seed after one which ends it.
"""

import argparse
import os
import subprocess
import sys
import tempfile

TEST = "FreezeTests.RandomGesturesLeaveAutomationInPlace"
BINARY = os.path.join(
    os.path.dirname(os.path.abspath(__file__)),
    "../../../build/unit/instruments/InstrumentTests",
)


def run(env):
    try:
        return subprocess.run(
            [BINARY, "-t", TEST],
            env=dict(os.environ, **env),
            capture_output=True,
            check=False,
            text=True,
            timeout=600,
        )
    except subprocess.TimeoutExpired:
        return None


def failure(result):
    """How a run failed: the freeze's code or the failed check's message, a signal, or None if it passed."""
    if result is None:
        return "timeout"
    if result.returncode == 0:
        return None
    if result.returncode < 0:
        return f"signal {-result.returncode}"
    lines = (result.stdout + result.stderr).splitlines()
    for i, line in enumerate(lines):
        if "error:" in line and "Failure in" not in line and i + 1 < len(lines):
            return lines[i + 1].strip()
    return f"exit {result.returncode}"


def search(first, last, steps):
    seed = first
    with tempfile.TemporaryDirectory() as scratch:
        dump = os.path.join(scratch, "gestures.txt")
        while seed <= last:
            result = run(
                {
                    "DELUGE_GESTURES_SEED": str(seed),
                    "DELUGE_GESTURES_COUNT": str(last - seed + 1),
                    "DELUGE_GESTURES_STEPS": str(steps),
                    "DELUGE_GESTURES_DUMP": dump,
                }
            )
            how = failure(result)
            if how is None:
                return
            started = [
                int(l.split()[1])
                for l in (result.stderr if result else "").splitlines()
                if l.startswith("seed ")
            ]
            failed = started[-1] if started else seed
            with open(dump) as f, open(f"gestures-{failed}.txt", "w") as out:
                out.write(f.read())
            print(f"seed {failed}: {how}", flush=True)
            seed = failed + 1


def replay_failure(setup, gestures):
    with tempfile.NamedTemporaryFile("w", suffix=".txt", delete=False) as f:
        f.write("\n".join([setup] + gestures) + "\n")
    try:
        return failure(run({"DELUGE_GESTURES_REPLAY": f.name}))
    finally:
        os.unlink(f.name)


def shrink(path):
    with open(path) as f:
        lines = [l for l in f.read().splitlines() if l.strip()]
    setup, gestures = lines[0], [g for g in lines[1:] if g != "noop"]
    target = replay_failure(setup, gestures)
    if target is None:
        sys.exit(f"{path} doesn't fail")
    fails = lambda candidate: replay_failure(setup, candidate) == target
    # Delta debugging: drop ever smaller chunks, then single gestures.
    chunks = 2
    while len(gestures) >= 2:
        size = max(1, len(gestures) // chunks)
        for start in range(0, len(gestures), size):
            candidate = gestures[:start] + gestures[start + size :]
            if candidate and fails(candidate):
                gestures = candidate
                chunks = max(chunks - 1, 2)
                break
        else:
            if size == 1:
                break
            chunks = min(chunks * 2, len(gestures))
    i = 0
    while i < len(gestures):
        candidate = gestures[:i] + gestures[i + 1 :]
        if candidate and fails(candidate):
            gestures = candidate
        else:
            i += 1
    print(f"fails with: {target}", file=sys.stderr)
    print("\n".join([setup] + gestures))


def main():
    parser = argparse.ArgumentParser(
        description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter
    )
    commands = parser.add_subparsers(dest="command", required=True)
    searching = commands.add_parser("search")
    searching.add_argument("first", type=int)
    searching.add_argument("last", type=int)
    searching.add_argument("--steps", type=int, default=150)
    shrinking = commands.add_parser("shrink")
    shrinking.add_argument("file")
    args = parser.parse_args()
    if args.command == "search":
        search(args.first, args.last, args.steps)
    else:
        shrink(args.file)


main()
