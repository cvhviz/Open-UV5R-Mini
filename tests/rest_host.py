#!/usr/bin/env python3
"""Build and run tests/rest_host.c: the wait that stops the CPU (src/driver/system.c), its registers through two functions."""
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'build', 'rest_host')
os.makedirs(OUT, exist_ok=True)
src = open(os.path.join(ROOT, 'src', 'driver', 'system.c'), encoding='utf-8').read()
src = re.sub(r'#include "(bsp/ac695n|driver/irq|radio/rds)\.h"\n', '', src).replace(' __attribute__((section(".ram2.rest")))', '')
src = re.sub(r'#define (T[23]_(?:CON|CNT|PRD)) REG32\((0x[0-9A-Fa-f]+)u\)', r'enum { A_\1 = \2 };', src)
src = src.replace('for (volatile uint32_t i = us * LOOPS_PER_US; i; i--)\n\t\t;', 'now += us * 3u / 8u + 1u;')   # time goes on in a delay
assert 'now += us' in src
src = src.replace('RDS_AT_DEFINE;', "static volatile uint8_t gRdsAt = 'O';")
src = re.sub(r'\b(T[23]_(?:CON|CNT|PRD)) (\|?)= ([^;]+);', lambda m: 'set(A_%s, %s%s);' % (m[1], 'get(A_%s) | ' % m[1] if m[2] else '', m[3]), src)
src = re.sub(r'(?<!A_)\b(T[23]_(?:CON|CNT|PRD))\b(?!S)', r'get(A_\1)', src)
head = '#define IRQ_HANDLER\nstatic uint32_t get(uint32_t a);\nstatic void set(uint32_t a, uint32_t v);\nvoid P33_Or(uint32_t r, uint32_t v);\nbool IRQ_GlobalIsOn(void);\nvoid IRQ_GlobalOn(void);\nvoid IRQ_GlobalOff(void);\nbool IRQ_IsMasked(void);\nvoid IRQ_InitKeep(void);\nvoid IRQ_Request(uint8_t n, uint8_t p, void (*h)(void));\nvoid IRQ_Free(uint8_t n);\n'
open(os.path.join(OUT, 'rest_test.c'), 'w', encoding='utf-8').write(head + src)
exe = os.path.join(OUT, 'rest_host')
subprocess.run([os.environ.get('CC', 'gcc'), '-std=c11', '-O1', '-Wall', '-Wextra', '-Wno-unused-function', '-Wno-unused-variable', '-Wno-unused-but-set-variable', '-I', os.path.join(ROOT, 'src'), '-I', OUT,
                os.path.join(ROOT, 'tests', 'rest_host.c'), '-o', exe], check=True)
sys.exit(subprocess.run([exe]).returncode)
