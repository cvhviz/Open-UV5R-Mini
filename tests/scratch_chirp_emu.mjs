// Personal build: programming's 4 KB sector is in the scratch RAM (app/program.c, app/scratch.h), in the built image in
// the emulator. An app that took the scratch RAM (SCRATCH_Get) is open when CHIRP says hello and writes a block: the app
// is closed first (app.c app_leave runs, seen with the emulator's --calls; the app may not draw while programming has the
// screen), and the block reaches the external flash.
//   make ...; node tests/scratch_chirp_emu.mjs
// The emulator's cable takes text lines, so the CHIRP write is made of printable bytes: W, address 0x3040 ('0' '@'),
// 32 bytes (' '), and 32 letters; CHIRP's own scramble (program.c scramble) is undone here to know what the flash holds.
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import { mkdirSync, readFileSync } from 'node:fs';
import { LineLink } from '../web/lib/remote.js';
import { readConf, readSection, readOptions, putSetting } from '../web/lib/settings.js';
import { buildCode, extImage } from './userbuild.mjs';
import { PYTHON, ISA } from './python.mjs';

let bad = 0;
const check = (ok, what) => { bad += !ok; console.log((ok ? 'ok    ' : 'FAIL  ') + what); };
const FILE = 'build/tmp/scratch_chirp_ext.bin', DUMP = 'build/tmp/scratch_chirp_after.bin';
mkdirSync('build/tmp', { recursive: true });
const sleep = ms => new Promise(r => setTimeout(r, ms));

class Emu extends LineLink {
  constructor(ext) {
    super();
    this.texts = [];
    this.rawOut = 0;
    this.p = spawn(PYTHON, ['emu/boot_chain.py', '--isa', ISA, '--serve', '--texts', '--calls', 'app_leave', '--ext', ext], { stdio: ['pipe', 'pipe', 'inherit'] });
    createInterface({ input: this.p.stdout }).on('line', l => {
      if (l.startsWith('EXT WRITE OUTSIDE')) check(false, l);
      else if (l.startsWith('#text ')) this.texts.push(l.slice(6).split(' ').slice(2).join(' '));
      else if (l.startsWith('#call ')) this.texts.push('CALL ' + l.slice(6).split(' ')[0]);
      else if (l !== '.' && l[0] !== '#') this.gotText(l + '\n');
    });
    this.p.stdout.on('data', b => { this.rawOut += b.length; });
  }
  async write(b) { this.p.stdin.write(new TextDecoder().decode(b).replace(/\r\n/, '\n') + '\n\n'); }
  raw(line) { this.p.stdin.write(line + '\n'); }
  cmd(c) { return super.cmd(c, 5000); }
  async state() { return (await this.cmd('state'))[0]; }
  async key(k, ms = 70) { await this.cmd(`key ${k} ${ms}`); await sleep(ms + 150); }
  async home() { for (let i = 0; i < 5 && !(await this.state()).includes('screen MAIN'); i++) await this.key('EXIT'); }
  async set(n, what) {
    const s = (await readConf(this)).sections.find(x => x.name === 'BUTTON MAP');
    const r = (await readSection(this, s.id)).find(x => x.name === n), o = await readOptions(this, r);
    const got = await putSetting(this, r.id, o.indexOf(what));
    check(got.value === what, `${n}: ${got.value}`);
  }
  end() { this.p.stdin.write('QUIT\n'); this.p.kill(); }
}
async function drawn(r, re, why, ms = 8000) {
  const t = Date.now();
  for (;;) {
    const l = r.texts.filter(x => re.test(x)).pop();
    if (l) return l;
    if (Date.now() - t > ms) break;
    await sleep(30);
    r.raw('');
  }
  check(false, `${why}: not drawn (${r.texts.slice(-6).join(' | ')})`);
  return undefined;
}

const APP = `#include "app/userapp.h"
#include "app/scratch.h"
#define APP_VERSION "1.0"
static uint8_t *s_m;
static uint32_t s_n;
static bool s_drawn;
static void enter(void) { s_m = SCRATCH_Get(&s_n); for (uint32_t i = 0; i < s_n; i++) s_m[i] = 0xA5; s_drawn = false; }
static void leave(void) { Print(7, "SCRUSE LEFT", COLOR_TEXT); }
static AppsResult_t key(KEY_Code_t k) { return k == KEY_ACT_EXIT ? APPS_EXIT : APPS_STAY; }
static AppsResult_t tick(bool full)
{
	if (full || !s_drawn) {
		s_drawn = true;
		Clear("SCRUSE", "");
		Print(5, s_n >= 0x4000u ? "SCR 16K" : "SCR SMALL", COLOR_TEXT);
	}
	return APPS_STAY;
}
USER_APP("SCRUSE", enter, key, tick, leave, "EXIT   LEAVE");
`;
const m = await buildCode(APP);
check(m && m.name === 'SCRUSE', `SCRUSE builds: ${m ? m.size + ' bytes' : 'no'}`);
const r = new Emu(extImage([m], FILE));
await r.cmd('ping');
await r.home();

await r.set('= PRESS', 'SCRUSE');
await r.key('EQ');
check((await drawn(r, /^SCR (16K|SMALL)$/, 'SCRUSE opens')) === 'SCR 16K', 'SCRUSE has the 16 KB scratch RAM');
check((await r.state()).includes('app SCRUSE'), 'and is open');
// first: its leave can be heard (EXIT), then it is opened again for the session
r.raw('KEY 8');                          // KEY_EXIT, a key of the radio's own
for (let i = 0; i < 12; i++) { await sleep(50); r.raw(''); }
await sleep(300);
check(r.texts.includes('SCRUSE LEFT'), 'EXIT: its leave ran (SCRUSE LEFT)');
await r.home();
await r.key('EQ');
let open2 = false;
for (let i = 0; i < 40 && !open2; i++) { await sleep(100); open2 = (await r.state()).includes('app SCRUSE'); }
check(open2, 'SCRUSE open again');

// CHIRP: hello, one write in the channels, the end
const KEY = [0x43, 0x4F, 0x20, 0x37];                  // program.c KEY
const wire = Buffer.from('ABCDEFGHIJKLMNOPQRSTUVWXYZabcdef');
const flash = Buffer.from(wire.map((v, i) => { const k = KEY[i & 3]; return k !== 0x20 && v !== 0 && v !== 0xFF && v !== k && v !== (~k & 0xFF) ? v ^ k : v; }));
const textsBefore = r.texts.length;
r.raw('PROGRAMCOLORPROU');
check((await drawn(r, /^PROGRAMMING$/, 'the programming screen')) !== undefined, 'the CHIRP hello starts programming');
let was = r.rawOut;
r.raw('W0@ ' + wire.toString('latin1'));
let acked = false;
for (let i = 0; i < 80 && !acked; i++) { await sleep(50); acked = r.rawOut > was; }
check(acked, 'the write is answered');
r.raw('E');
await sleep(1500);
const st = await r.state();
const progAt = r.texts.indexOf('PROGRAMMING', textsBefore), leftAt = r.texts.indexOf('CALL app_leave', textsBefore);
check(progAt >= 0 && leftAt > progAt, `SCRUSE was closed in the session (app_leave after PROGRAMMING: ${leftAt >= 0 ? 'yes' : 'no'})`);
check(st.includes('screen MAIN') && !st.includes('SCRUSE'), `after the session: ${st.split(' freq')[0]}`);

r.raw(`EXT ${DUMP}`);
await sleep(800);
const got = readFileSync(DUMP).subarray(0x3040, 0x3040 + 32);
check(got.equals(flash), `the block is in the flash: ${got.toString('hex').slice(0, 24)}... (wanted ${flash.toString('hex').slice(0, 24)}...)`);

r.end();
console.log(bad ? `FAIL: ${bad}` : 'scratch_chirp_emu: all passed');
process.exit(bad ? 1 : 0);
