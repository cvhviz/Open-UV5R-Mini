// The flashlight comes on only from the button BUTTON MAP has on LAMP (2026-12-23: LAMP PRESS set to SCAN still lit
// it in the menu and in every app), and leaving an app with the strobe on ends it (it went on blinking).
// Watches PB6, the lamp's pin.
//   node tests/lamp_emu.mjs
import { buildCode, extImage } from './userbuild.mjs';
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import { mkdirSync } from 'node:fs';
import { LineLink } from '../web/lib/remote.js';
import { readConf, readSection, readOptions, putSetting } from '../web/lib/settings.js';
import { PYTHON, ISA } from './python.mjs';

let bad = 0;
const check = (ok, what) => { bad += !ok; console.log((ok ? 'ok    ' : 'FAIL  ') + what); };
mkdirSync('build/tmp', { recursive: true });

class Emu extends LineLink {
  constructor(ext) {
    super();
    this.lamp = false;
    this.lit = 0;                        // times the lamp came on
    this.onEvent = e => {
      if (!e.startsWith('pb ')) return;
      const on = !!(parseInt(e.slice(3), 16) & 1 << 6);
      this.lit += on && !this.lamp;
      this.lamp = on;
    };
    this.p = spawn(PYTHON, ['emu/boot_chain.py', '--isa', ISA, '--serve', '--pins', '--ext', ext], { stdio: ['pipe', 'pipe', 'inherit'] });
    createInterface({ input: this.p.stdout }).on('line', l => { if (l !== '.') this.gotText(l + '\n'); });
  }
  async write(b) { this.p.stdin.write(new TextDecoder().decode(b).replace(/\r\n/, '\n') + '\n\n'); }
  cmd(c) { return super.cmd(c, 300000); }
  async state() { return (await this.cmd('state'))[0]; }
  async up() { return Number(/up_ms (\d+)/.exec(await this.state())[1]); }
  async wait(ms) { const t = await this.up(); while (await this.up() - t < ms) for (let i = 0; i < 10; i++) await this.cmd('ping'); }
  async key(k, ms = 70) { await this.cmd(`key ${k} ${ms}`); await this.wait(ms + 250); }
  async at(name) { return (await this.state()).includes('screen ' + name); }
  async home() { for (let i = 0; i < 6 && !await this.at('MAIN'); i++) await this.key('EXIT'); }
  async set(n, what) {
    const s = (await readConf(this)).sections.find(x => x.name === 'BUTTON MAP');
    const r = (await readSection(this, s.id)).find(x => x.name === n), o = await readOptions(this, r);
    const got = await putSetting(this, r.id, o.indexOf(what));
    check(got.value === what, `${n} is ${got.value}`);
  }
  async presses(n) { const was = this.lit; for (let i = 0; i < n; i++) await this.key('LAMP'); return this.lit - was; }
  end() { this.p.stdin.write('QUIT\n'); this.p.kill(); }
}

const app = await buildCode(`#include "app/userapp.h"
static void enter(void) { }
static AppsResult_t key(KEY_Code_t k) { return k == KEY_ACT_EXIT ? APPS_EXIT : APPS_STAY; }
static AppsResult_t tick(bool full) { if (full) Clear("LAMPT", "T"); return APPS_STAY; }
static void leave(void) { }
USER_APP("LAMPT", enter, key, tick, leave, "EXIT  LEAVE");
`);
const r = new Emu(extImage([app], 'build/tmp/lamp_ext.bin'));
await r.cmd('ping');
await r.home();
await r.set('V/M HOLD', 'LAMPT');

// the defaults of =: FREQ COPY on a press, SCAN on two, and a press while it scans only stops the scan
const mhz = async () => /freq ([\d.]+)/.exec(await r.state())[1];
const twice = async () => { await r.cmd('key EQ 60'); await r.wait(130); await r.cmd('key EQ 60'); await r.wait(900); };
await r.home();
await r.key('EQ'); await r.wait(600);
check(await r.at('TSCAN'), '= opens FREQ COPY: ' + await r.state());
await r.key('EXIT'); await r.home();
const f0 = await mhz();
await twice();
const f1 = await mhz();
await r.wait(500);
check(f1 !== f0 && await mhz() !== f1, `= twice scans: ${f0}, ${f1}, ${await mhz()}`);
await r.key('EQ'); await r.wait(600);
const f2 = await mhz();
await r.wait(800);
check(await r.at('MAIN') && await mhz() === f2, '= while it scans: stopped, on the main screen: ' + await r.state());
const open = async () => { await r.home(); await r.key('VM', 900); check(await r.at('APP'), 'the app is open'); };

await r.set('LAMP PRESS', 'SCAN');
await r.key('MENU');
check(await r.at('MENU'), 'the menu is open');
check(await r.presses(3) === 0 && !r.lamp, 'LAMP PRESS on SCAN: no light in the menu');
await open();
check(await r.presses(3) === 0 && !r.lamp, 'no light in an app');
await r.home();
check(await r.presses(2) === 0 && !r.lamp, 'no light on the main screen, where it scans');
await r.home();

await r.set('LAMP PRESS', 'NONE');
await r.set('= PRESS', 'LAMP');
await r.home();
await r.key('EQ');
await r.wait(600);
check(r.lamp, '= PRESS on LAMP: = lights it');
await r.key('EQ'); await r.wait(600);
await r.key('EQ'); await r.wait(600);
check(!r.lamp, '= twice more: strobe, then off');
check(await r.presses(2) === 0, 'and the flashlight key does not');
await r.set('= PRESS', 'SCAN');

await r.set('LAMP PRESS', 'LAMP');
await r.home();
await r.key('LAMP');
check(r.lamp, 'LAMP PRESS on LAMP: light on the main screen');
await r.key('LAMP'); await r.key('LAMP');
check(!r.lamp, 'strobe, then off');
await r.key('MENU');
await r.key('LAMP');
check(r.lamp, 'light in the menu');
await r.key('LAMP'); await r.key('LAMP');
await open();
await r.key('LAMP');
check(r.lamp, 'light in an app');
await r.key('LAMP');                     // the strobe
await r.key('EXIT');
await r.home();
const was = r.lit;
await r.wait(1500);
check(!r.lamp && r.lit === was, 'the app left with the strobe on: the light stays off');
await r.key('LAMP');
check(r.lamp, 'and the next press lights it');
await r.key('LAMP'); await r.key('LAMP');

// LAMP HOLD, with SCAN on the press; the key help is EXIT held
const HOLD = 900, held = async (k) => { await r.key(k, HOLD); };
await r.set('LAMP PRESS', 'SCAN');
await r.home();
await held('LAMP');
check(r.lamp && await r.at('MAIN'), 'LAMP HOLD on LAMP (the default): held lights it on the main screen, no help');
await held('LAMP'); await held('LAMP');
check(!r.lamp, 'held twice more: strobe, then off');
await r.key('MENU');
await held('LAMP');
check(r.lamp && await r.at('MENU'), 'held lights it in the menu');
check(await r.presses(1) === 0 && r.lamp, 'pressed there leaves it on');
await held('LAMP'); await held('LAMP');
await held('EXIT');
check(await r.at('HELP'), 'EXIT held in the menu: the key help');
await r.key('EXIT');
check(await r.at('MENU'), 'EXIT: back to the menu');
await r.key('EXIT');
check(await r.at('MAIN'), 'and a short EXIT leaves it');
await held('EXIT');
check(await r.at('HELP'), 'EXIT held on the main screen: the key help');
await r.key('EXIT');
check(await r.at('MAIN'), 'EXIT: back');
await open();
await held('EXIT');
check(await r.at('HELP'), 'EXIT held in an app: its key help');
await r.key('EXIT');
check(await r.at('APP'), 'EXIT: back to the app');
await r.key('EXIT');
check(!await r.at('APP'), 'and a short EXIT leaves it');
await r.home();
await r.cmd('key * 1300'); await r.wait(1800);
await held('LAMP');
check(r.lamp, 'the keys locked: the light still works');
await held('LAMP'); await held('LAMP');
await held('EXIT');
check(await r.at('HELP'), 'and the key help');
await r.key('EXIT');
await r.cmd('key * 1300'); await r.wait(1800);
await r.set('LAMP HOLD', 'LAMPT');
await r.home();
await held('LAMP');
check(await r.at('APP') && !r.lamp, 'LAMP HOLD on an app: held opens it, no light');
await held('LAMP');
check(!r.lamp, 'and nothing in the app');
await r.home();

await held('5');
check((await r.state()).includes('app SDR'), '5 held: SDR opens: ' + await r.state());
await r.home();

// kept over power-off, and the seven others with it
const rows = async e => { const s = (await readConf(e)).sections.find(x => x.name === 'BUTTON MAP'); return (await readSection(e, s.id)).map(x => x.name + ' ' + x.value).join(', '); };
const before = await rows(r);
await r.wait(9000);
r.p.stdin.write('EXT build/tmp/lamp_ext2.bin\n');
await r.wait(200);
r.end();
const q = new Emu('build/tmp/lamp_ext2.bin');
await q.cmd('ping');
const after = await rows(q);
check(after === before && /LAMP PRESS SCAN, LAMP HOLD LAMPT/.test(after), 'after a restart: ' + after);
q.end();
console.log(bad ? `${bad} FAILED` : 'all ok');
process.exit(bad ? 1 : 0);
