"""Run the turbo-tests ROMs of rom_tests (not in Git) and compare their results.

usage: turbo.py [-v] [name ...] [MAKEOPTION=value ...]

The ROMs compare the emulator with a real console and keep a table of results in
RAM. FAILS lists the tests that are known to fail; any other failure is an error. The
video ROMs need the cycle position of the display and fail nearly everywhere, so
they only run if named, and are not judged.
"""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import sys
import tempfile

import games

FAILS = {
    "cpu": {16, 17, 18, 19, 20, 21},	# an access to the VDC or VCE takes one more cycle
    "timer": {20},	# the request of a stop comes at once
    "bus": set(),
    "interrupts": {12, 13, 14, 16, 17, 18, 19, 20, 21, 22},	# the exact cycle of the decision
}
# These wait 120000 cycles for a flag that comes every 119437, so where the code is in the instruction cache decides. They
# are reported but do not count.
PHASE = {"bus": {12}, "interrupts": {6}}
STATES = "-", "pass", "FAIL", "SYNC"


def run(name, options):
    with tempfile.TemporaryDirectory() as tmp:
        path = Path(tmp)
        games.build(path, games.ROOT / f"rom_tests/{name}.pce", *options)
        games.run(path, 3000, "--dump", "ram", "ram")
        table = (path / "ram").read_bytes()[0x2200:0x2400]
    assert table[:8] == b"TURBOTST" and table[9] == 2, f"{name} did not finish"
    rows = [table[16 + 8*i:24 + 8*i] for i in range(table[10])]
    return name, [(STATES[r[0] & 3], r[1], r[2], r[3], r[4] | r[5] << 8, r[6] | r[7] << 8) for r in rows]


def main():
    args = sys.argv[1:]
    verbose = "-v" in args
    options = [a for a in args if "=" in a]
    names = [a for a in args if "=" not in a and a != "-v"] or list(FAILS)
    worse = 0
    with ThreadPoolExecutor(6) as pool:
        for name, rows in pool.map(lambda n: run(n, options), names):
            failed = {i + 1 for i, r in enumerate(rows) if r[0] != "pass"}
            print(f"{name}: {len(rows) - len(failed)} of {len(rows)} passed")
            new = failed - FAILS.get(name, failed)
            worse += len(new - PHASE.get(name, set()))
            for i, (state, checks, bad, first, got, expected) in enumerate(rows, 1):
                if verbose and state != "pass" or i in new:
                    print(f"  {i:2} {state}{' NEW' if i in new else ''}: {bad} of {checks} checks, "
                          f"the first is {first}: got {got:#x} instead of {expected:#x}")
    assert not worse, f"{worse} tests got worse"


if __name__ == "__main__":
    main()
