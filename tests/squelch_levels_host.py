#!/usr/bin/env python3
"""Build and run tests/squelch_levels_host.c: the squelch's levels 1 to 4 with the readings of a radio.

    python tests/squelch_levels_host.py                 the checks
    python tests/squelch_levels_host.py --numbers       only the numbers
    python tests/squelch_levels_host.py --numbers --minutes 60      an hour of each empty channel
    python tests/squelch_levels_host.py --old SRC       the numbers of another src/, from before the levels had limits of their own
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def main():
    old = sys.argv[sys.argv.index('--old') + 1] if '--old' in sys.argv else None
    src = old or os.path.join(ROOT, 'src')
    out = os.path.join(ROOT, 'build', 'host')
    os.makedirs(out, exist_ok=True)
    exe = os.path.join(out, 'squelch_levels_host' + ('_old' if old else '') + ('.exe' if os.name == 'nt' else ''))
    c = ['radio/radio.c', 'radio/txlock.c', 'variant/nrfb.c', 'store/calib.c', 'store/channels.c', 'radio/tones.c', 'app/battery.c',
         'radio/scan.c', 'radio/dualwatch.c', 'radio/vox.c', 'radio/dtmfseq.c', 'radio/ax25.c']
    subprocess.run(['gcc', '-std=c11', '-O2', '-w', '-DRADIO_ENABLE_TX=1', '-DKIND_NRFB', '-DCHANNELS_HOST_TEST'] + (['-DOLD'] if old else []) +
                   ['-I', os.path.join(ROOT, 'tests', 'stubs'), '-I', src, '-I', os.path.join(ROOT, 'tests'),
                    os.path.join(ROOT, 'tests', 'squelch_levels_host.c')] + [os.path.join(src, p) for p in c] + ['-o', exe], check=True)
    return subprocess.run([exe] + ((['numbers'] + ([sys.argv[sys.argv.index('--minutes') + 1]] if '--minutes' in sys.argv else [])) if old or '--numbers' in sys.argv else [])).returncode


if __name__ == '__main__':
    sys.exit(main())
