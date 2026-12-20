#!/usr/bin/env python3
"""What an RDS station may leave out (src/radio/rds.c): the programme type name (10A), the clock (4A, once a minute)
and the alternative frequencies (0A block C, methods A and B), from made-up stations with and without bit errors: how
long each takes from tuning, that nothing is shown the station did not send, and that "not sent" is told from "not
received yet" (RdsInfo_t's ct_state, ptyn_state, af_state). Builds tests/rds_fields_host.c with a host gcc and runs
it: 25 minutes of signal, about a minute.

    python tests/rds_fields_host.py            # every station
    python tests/rds_fields_host.py "method B" # those with this in their name
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def main():
    out = os.path.join(ROOT, 'build', 'host')
    os.makedirs(out, exist_ok=True)
    exe = os.path.join(out, 'rds_fields_host.exe')
    subprocess.run(['gcc', '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-I', os.path.join(ROOT, 'src'),
                    os.path.join(ROOT, 'tests', 'rds_fields_host.c'), os.path.join(ROOT, 'src', 'radio', 'rds.c'),
                    '-o', exe, '-lm'], check=True)
    sys.exit(subprocess.run([exe] + sys.argv[1:]).returncode)


if __name__ == '__main__':
    main()
