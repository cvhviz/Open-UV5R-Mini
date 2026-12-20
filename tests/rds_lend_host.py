#!/usr/bin/env python3
"""The RDS sample ring lent as the store's 4 KB sector buffer (src/radio/rds.c RDS_RingLend, RDS_RingReturn): while it
is lent, the interrupt half writes none of it and the main-loop half reads none; after a lend that lost samples the
decoder finds block sync again at once. Builds tests/rds_lend_host.c with a
host gcc and runs it.

    python tests/rds_lend_host.py
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def main():
    out = os.path.join(ROOT, 'build', 'host')
    os.makedirs(out, exist_ok=True)
    exe = os.path.join(out, 'rds_lend_host.exe')
    subprocess.run(['gcc', '-std=c11', '-O2', '-Wall', '-Wextra', '-Werror', '-I', os.path.join(ROOT, 'src'),
                    os.path.join(ROOT, 'tests', 'rds_lend_host.c'), os.path.join(ROOT, 'src', 'radio', 'rds.c'),
                    '-o', exe, '-lm'], check=True)
    sys.exit(subprocess.run([exe]).returncode)


if __name__ == '__main__':
    main()
