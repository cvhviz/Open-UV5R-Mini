#!/usr/bin/env python3
"""Build and run tests/crash_host.c: the record of how the last run ended (src/driver/crash.c)."""
import os
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'build', 'crash_host')
os.makedirs(OUT, exist_ok=True)
src = open(os.path.join(ROOT, 'src', 'driver', 'crash.c'), encoding='utf-8').read().replace(' __attribute__((section(".ram2.crash")))', '')
src += '\nvoid crash_again(void) { s_restarted = s_safe = s_stable = false; s_vec = s_pc = 0; s_at = 0; s_last = (CrashLast_t){ 0 }; s_stack = 0; }\n'
open(os.path.join(OUT, 'crash_test.c'), 'w', encoding='utf-8').write(src)
exe = os.path.join(OUT, 'crash_host')
subprocess.run([os.environ.get('CC', 'gcc'), '-std=c11', '-Wall', '-Wextra', '-Wno-unused-function', '-I', os.path.join(ROOT, 'src'), os.path.join(ROOT, 'tests', 'crash_host.c'),
                os.path.join(OUT, 'crash_test.c'), '-o', exe], check=True)
# Bluetooth's start keeps the exceptions' handlers
bt = open(os.path.join(ROOT, 'src', 'platform', 'jl_sdk', 'bt_le.c'), encoding='utf-8').read()
good = 'IRQ_InitKeep();' in bt and 'IRQ_Init();' not in bt
print('ok   bt_le.c: IRQ_InitKeep' if good else 'FAIL bt_le.c: IRQ_Init forgets the exceptions\' handlers')
sys.exit(subprocess.run([exe]).returncode or not good)
