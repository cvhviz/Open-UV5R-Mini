#!/usr/bin/env python3
"""The shelf (src/module/shelf.c) and the loader (src/module/loader.c) on the PC: tests/shelf_host.c.

    python tests/shelf_host.py

Needs a host gcc and mmap (Linux).
"""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def main():
    if os.name == 'nt' or sys.platform == 'darwin':
        print('skip: shelf_host needs Linux')
        return 0
    out = os.path.join(ROOT, 'build', 'host')
    os.makedirs(out, exist_ok=True)
    exe = os.path.join(out, 'shelf_host')
    src = lambda *p: os.path.join(ROOT, 'src', *p)
    subprocess.run(['gcc', '-std=gnu11', '-O1', '-Wall', '-Wextra', '-Wno-int-to-pointer-cast', '-Wno-attributes',
                    '-DSPLIT_IMAGE=1', '-DSETTINGS_ENABLE_SAVE=1', '-DAPP_FM_ENABLE=0', '-I', os.path.join(ROOT, 'src'),
                    os.path.join(ROOT, 'tests', 'shelf_host.c'), src('module', 'shelf.c'), src('module', 'loader.c'),
                    '-o', exe], check=True)
    return subprocess.run([exe]).returncode


if __name__ == '__main__':
    sys.exit(main())
