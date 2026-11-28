"""Run manually with the PID of a settled Linux framebuffer Monitor. Prints to stdout."""

import argparse
import os
from pathlib import Path
import time


def read_cpu(pid):
    # After the parenthesized process name, fields start at state (field 3).
    fields = Path(f"/proc/{pid}/stat").read_text().rsplit(") ", 1)[1].split()
    if fields[0] in {"Z", "X"}:
        raise ValueError(f"process {pid} exited")
    return int(fields[11]) + int(fields[12]), int(fields[19])


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("pid", type=int)
    pid = parser.parse_args().pid
    ticks_per_second = os.sysconf("SC_CLK_TCK")
    start_ticks, identity = read_cpu(pid)
    start = time.monotonic()
    time.sleep(15)
    end_ticks, end_identity = read_cpu(pid)
    elapsed = time.monotonic() - start
    if end_identity != identity:
        raise ValueError(f"PID {pid} was reused")
    percent = 100 * (end_ticks - start_ticks) / (ticks_per_second * elapsed)
    print(f"Idle CPU over {elapsed:.2f} s: {percent:.2f}% of one logical CPU (limit 5%)")
    return 0 if percent <= 5 else 1


if __name__ == "__main__":
    try:
        raise SystemExit(main())
    except (OSError, ValueError) as error:
        raise SystemExit(str(error))
