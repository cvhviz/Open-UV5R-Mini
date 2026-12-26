#!/usr/bin/env python3
"""The key help table (src/ui/screen_help.c) on the PC: what each row of a help text comes out as."""
import os, subprocess, sys
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, 'build', 'help_host')
C = r'''
#include <stdio.h>
#include <string.h>
#define UI_STYLE_DEFAULT 0               /* the keys as one string, not in badges */
#include "ui/screen_help.c"
uint8_t ISL_Tag(uint8_t x, uint8_t y, uint8_t h, const char *s, uint16_t f, uint16_t c, uint16_t b) { (void)y; (void)h; (void)s; (void)f; (void)c; (void)b; return x; }
uint8_t ISL_Key(uint8_t x, uint8_t y, const char *s, uint16_t f, uint16_t b) { (void)y; (void)s; (void)f; (void)b; return x; }
uint8_t ISL_TagWidth(uint8_t h, const char *s) { (void)s; return h; }
void ISL_Text(uint8_t x, uint8_t y, uint8_t w, const char *s, uint16_t f, uint16_t b, bool r) { (void)x; (void)y; (void)w; (void)s; (void)f; (void)b; (void)r; }
unsigned ISL_TextWidth(const char *s) { return 6u * (unsigned)strlen(s); }
uint8_t ISL_KeyBar(const char *s) { (void)s; return 112; }
void ST7735S_FillRect(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint16_t c) { (void)x; (void)y; (void)w; (void)h; (void)c; }
void UI_TitleBar(const char *a, const char *b) { (void)a; (void)b; }
void UI_KeyLine(const char *s, uint8_t y) { (void)s; (void)y; }   /* personal build: the bottom line (screen_apps.c) */
uint8_t UI_PrintString(const char *s, uint8_t x, uint8_t y, uint16_t f, uint16_t b, uint8_t sc)
{
	(void)f; (void)sc;
	/* k: on a badge or band (the key column), n: on the screen's background */
	if (y < 112) printf("%u %u %c %s\n", (unsigned)((y - 2 - ROW_Y) / ROW_H), (unsigned)x, b != COLOR_BG ? 'k' : 'n', s);
	return x;
}
int main(int argc, char **argv)
{
	(void)argc;
	unsigned all;

	UI_HelpBegin("T", 999u);
	UI_HelpAdd(argv[1]);
	all = UI_HelpEnd();
	for (unsigned top = 0; top < all; top += UI_HELP_ROWS) {
		printf("top %u\n", top);
		UI_HelpBegin("T", top);
		UI_HelpAdd(argv[1]);
		UI_HelpEnd();
	}
	return 0;
}
'''

def rows(text):
    out = subprocess.run([EXE, text], capture_output=True, text=True, check=True).stdout
    got, top = {}, 0
    for line in out.splitlines():
        if line.startswith('top '):
            top = int(line[4:])
            continue
        r, x, w, s = line.split(' ', 3)
        got.setdefault(top + int(r), {})[int(x)] = (w, s)
    return [got[k] for k in sorted(got)]

os.makedirs(OUT, exist_ok=True)
with open(os.path.join(OUT, 'help.c'), 'w') as f:
    f.write(C)
EXE = os.path.join(OUT, 'help.exe')
subprocess.run(['gcc', '-std=c11', '-Wall', '-I' + os.path.join(ROOT, 'src'), '-o', EXE, os.path.join(OUT, 'help.c')], check=True)

bad = 0
def check(text, want):
    global bad
    # the key or a note at x 2, a heading at 4 (personal build: in a band); what the keys do after the widest key
    # (personal build: "HOLD" of "HOLD #" is printed on its own, so the key is what is on the badge, joined)
    def first(r):
        k = [v for x, (w, v) in sorted(r.items()) if w == 'k']
        return ' '.join(k) if k else next((v for x, (w, v) in sorted(r.items()) if x <= 4), '')
    got = [(first(r), next((v for x, (w, v) in sorted(r.items()) if x > 4 and w == 'n'), '')) for r in rows(text)]
    ok = got == want
    bad += not ok
    print('%s %r%s' % ('ok  ' if ok else 'FAIL', text, '' if ok else ' -> %r' % got))

check('MENU  SEND / STOP', [('MENU', 'SEND / STOP')])
check('UP/DN TEMPO\n4 6   TRANSPOSE', [('UP/DN', 'TEMPO'), ('4 6', 'TRANSPOSE')])
check('1 7     SCAN STEP', [('1 7', 'SCAN STEP')])
check('#  F ON/OFF\nHOLD #  KEY LOCK', [('#', 'F ON/OFF'), ('HOLD #', 'KEY LOCK')])
check('HOLD EXIT  DELETE APP', [('HOLD EXIT', 'DELETE APP')])
check('BT OFF TILL EXIT', [('BT OFF TILL EXIT', '')])
check('0  CLEAR, OR LEAVE THE\n   SERVER IN THE LIST', [('0', 'CLEAR, OR LEAVE'), ('', 'THE'), ('', 'SERVER IN THE LIST')])   # one key letter: 18 a row
check('NO WIRE NEEDED:\n THE CHIP\'S MODEM', [('NO WIRE NEEDED:', ''), ("THE CHIP'S MODEM", '')])
check('0-9 A CHANNEL', [('0-9', 'A CHANNEL')])
check('X2 =  SCAN', [('X2 =', 'SCAN')])
check('', [])
sys.exit(1 if bad else 0)
