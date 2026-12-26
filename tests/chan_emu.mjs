// CHANNELS (src/app/channels.c), in the built image in the emulator: it opens on the channel the side is on, moves, jumps by
// number, goes through the zones, puts the side on a channel, and renames, deletes, undoes, and puts a channel in the scan and in
// a zone. The flash is read back after each change. The screens are written to build/ui/chan_*.hex (RGB565).
//   node tests/chan_emu.mjs
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { LineLink } from '../web/lib/remote.js';
import { readConf, readSection, readOptions, putSetting } from '../web/lib/settings.js';
import { buildCode, extImage } from './userbuild.mjs';
import { PYTHON, ISA } from './python.mjs';

let bad = 0;
const check = (ok, what) => { bad += !ok; console.log((ok ? 'ok    ' : 'FAIL  ') + what); };
mkdirSync('build/tmp', { recursive: true });
mkdirSync('build/ui', { recursive: true });
class Emu extends LineLink {
  constructor(ext) {
    super();
    this.p = spawn(PYTHON, ['emu/boot_chain.py', '--isa', ISA, '--serve', '--lcd', '--ext', ext], { stdio: ['pipe', 'pipe', 'inherit'] });
    createInterface({ input: this.p.stdout }).on('line', l => {
      if (/OUTSIDE/.test(l)) check(false, l);
      else if (l.startsWith('#lcd ')) { const x = l.split(' ')[2]; if (x !== 'same') this.last = x; }
      else if (l !== '.' && l[0] !== '#') this.gotText(l + '\n');
    });
  }
  async write(b) { this.p.stdin.write(new TextDecoder().decode(b).replace(/\r\n/, '\n') + '\n\n'); }
  cmd(c) { return super.cmd(c, 300000); }
  async state() { return (await this.cmd('state'))[0]; }
  async up() { return Number(/up_ms (\d+)/.exec(await this.state())[1]); }
  async idle(n) { for (let i = 0; i < n; i++) await this.cmd('ping'); }
  async wait(ms) { const t = await this.up(); while (await this.up() - t < ms) await this.idle(10); }
  async key(k, ms = 70) { await this.cmd(`key ${k} ${ms}`); await this.wait(ms + 200); }
  async keys(s) { for (const k of s) await this.key(k); }
  async home() { for (let i = 0; i < 6 && !(await this.state()).includes('screen MAIN'); i++) await this.key('EXIT'); }
  async text() { return (await this.cmd('screen')).join('\n'); }
  async shot(name) {
    await this.wait(200);
    this.p.stdin.write('LCD\n');
    await this.idle(3);
    writeFileSync(`build/ui/chan_${name}.hex`, this.last);
  }
  // the words on the screen; no: words that are not
  async see(name, words, no = []) {
    await this.shot(name);
    const t = (await this.text()).toUpperCase(), has = w => t.includes(w.toUpperCase());
    const miss = words.filter(w => !has(w)), more = no.filter(has);
    check(!miss.length && !more.length, `${name}: ${words.join(', ')}` + (miss.length ? `   missing ${miss.join(', ')}` : '')
      + (more.length ? `   and not ${more.join(', ')}` : '') + (miss.length || more.length ? ` in\n${t}` : ''));
  }
  async put(n, v) {
    for (const s of (await readConf(this)).sections) {
      const row = (await readSection(this, s.id)).find(x => x.name === n);
      if (!row) continue;
      const i = typeof v === 'number' ? v : (await readOptions(this, row)).indexOf(v);
      if (i < 0) throw new Error(`${n}: no ${v}`);
      return putSetting(this, row.id, i);
    }
  }
  async flash() {
    this.p.stdin.write('EXT build/tmp/chan_now.bin\n');
    await this.idle(3);
    return readFileSync('build/tmp/chan_now.bin');
  }
  async open() {
    check((await this.put('= PRESS', 'CHANNELS'))?.value === 'CHANNELS', 'BUTTON MAP: = opens CHANNELS');
    await this.key('EQ');
    await this.wait(2500);                               // it reads the channels first
    check((await this.state()).includes('app CHANNELS'), 'CHANNELS opens: ' + await this.state());
  }
  end() { this.p.stdin.write('QUIT\n'); this.p.kill(); }
}

const crc16 = (b, crc = 0) => { for (const x of b) { crc ^= x << 8; for (let i = 0; i < 8; i++) crc = (crc & 0x8000 ? crc << 1 ^ 0x1021 : crc << 1) & 0xFFFF; } return crc; };
function zones(f) {
  const t = f.subarray(0xC000, 0xD000), n = t[5];
  if (t.toString('latin1', 0, 4) !== 'MMZ1' || t[4] !== 1 || n > 24 || t[6] || t.readUInt16LE(8) !== 999) return 'no table';
  const names = t.subarray(0x200, 0x200 + 16 * n), bits = t.subarray(0x400, 0x400 + 128 * n);
  if (crc16(Buffer.concat([t.subarray(0, 62), names, bits])) !== t.readUInt16LE(62)) return 'bad table';
  return [...Array(n).keys()].map(z => `${names.toString('latin1', 16 * z, 16 * z + 12).replace(/\0+$/, '')}[${
    [...Array(999).keys()].filter(c => bits[128 * z + (c >> 3)] >> (c & 7) & 1).map(c => c + 1)}]`).join(' ');
}
const rec = (f, n) => f.subarray(32 * (n - 1), 32 * n);
const nameOf = r => r[0] === 0xFF ? 'empty' : r.toString('latin1', 20, 32).replace(/[\0\xFF].*$/s, '');
const bcd = v => Buffer.from([0, 1, 2, 3].map(i => { const two = Math.floor(v / 100 ** i) % 100; return (Math.floor(two / 10) << 4) | two % 10; }));
// number: [rx, name, { tx, tone (0.1 Hz), low, narrow, scan }]
function flash(chans, table) {
  const ext = Buffer.alloc(0x200000, 0xFF);
  for (const [n, [rx, name, o = {}]] of Object.entries(chans)) {
    const r = Buffer.alloc(32, 0);
    bcd(rx).copy(r, 0);
    if (o.tx === 0) r.fill(0xFF, 4, 8); else bcd(o.tx ?? rx).copy(r, 4);
    r.writeUInt16LE(o.tone ?? 0, 8); r.writeUInt16LE(o.tone ?? 0, 10);
    r[12] = 5;                                           // the signal code: a byte the app does not know of
    r[14] = o.low ? 1 : 0;
    r[15] = (o.narrow ? 0x40 : 0) | (o.scan === false ? 0 : 4);
    r.fill(0xFF, 16, 20);
    r.write(name, 20, 'latin1');
    r.copy(ext, 32 * (n - 1));
  }
  if (table) {
    const t = Buffer.alloc(0x1000, 0);
    t.write('MMZ1', 0, 'latin1'); t[4] = 1; t[5] = table.length; t.writeUInt16LE(999, 8);
    table.forEach(([name, m], z) => {
      t.write(name, 0x200 + 16 * z, 'latin1'); t.writeUInt16LE(m.length, 0x200 + 16 * z + 12);
      for (const c of m) t[0x400 + 128 * z + (c - 1 >> 3)] |= 1 << (c - 1 & 7);
    });
    t.writeUInt16LE(crc16(Buffer.concat([t.subarray(0, 62), t.subarray(0x200, 0x200 + 16 * table.length), t.subarray(0x400, 0x400 + 128 * table.length)])), 62);
    t.copy(ext, 0xC000);
  }
  return ext;
}

const CH = {
  1: [14652000, '2M CALL', { tone: 1000 }], 2: [14694000, 'CITY RPTR', { tx: 14634000, tone: 885 }], 3: [44600625, 'PMR 1', { low: true, narrow: true, tone: 670 }],
  12: [46261250, 'GMRS 3', { narrow: true, tone: 1413 }], 13: [12185000, 'TOWER', { tx: 0, scan: false }], 14: [15680000, 'MARINE 16', { low: true }],
  40: [14500000, '', { }], 200: [16255000, 'WX 1', { tx: 0, narrow: true }], 999: [44000000, 'THE LAST ONE', { tone: 23 }],
};
const TABLE = [['HOME', [1, 2, 13]], ['EMPTY', []], ['AWAY', [3, 12, 14, 200]]];
let r = new Emu(extImage([], 'build/tmp/chan_ext.bin', flash(CH, TABLE), true));
await r.cmd('ping');
await r.wait(3000);
await r.home();
await r.put('VIEW', 1); await r.put('DUAL WATCH', 0);
if (!/ MR \d/.test(await r.state())) await r.key('VM');
await r.wait(500);
await r.keys('012');
await r.wait(600);
check(/ MR 11 /.test(await r.state()), 'the side is on channel 12: ' + await r.state());
const start = await r.flash();

// ---- the list
await r.open();
await r.see('list', ['Side A Channel', '002', '003', '012', 'GMRS 3', '013', 'TOWER', '462.6125']);
await r.key('DOWN');
await r.see('down', ['121.850', 'AM  NO TX']);
await r.key('UP'); await r.key('UP');
await r.see('up', ['446.00625', 'NFM']);
await r.keys('040');
await r.see('noname', ['040', '145.000', 'HIGH'], ['NFM', 'AM  ']);
await r.keys('999');
await r.see('last', ['999', 'THE LAST ONE', '440.000']);
await r.key('DOWN');
await r.see('round', ['001', '2M CALL', '146.520', 'HIGH  100']);
await r.key('1');
await r.see('typing', ['Channels', '1_']);
await r.wait(1700);
await r.see('typed', ['Side A Channel', '146.520'], ['1_']);
await r.keys('050');
await r.see('gap', ['CH 50 IS EMPTY']);
await r.wait(2600);
await r.see('after', ['146.520'], ['EMPTY']);
await r.key('0'); await r.key('1');
await r.see('typing2', ['01_']);
await r.key('EXIT');
check((await r.state()).includes('app CHANNELS'), 'EXIT while typing: the digits go, the app stays');
await r.key('EXIT');
await r.wait(500);
check(/screen MAIN/.test(await r.state()) && / MR 11 /.test(await r.state()), 'EXIT: still on channel 12: ' + await r.state());
const same = (a, b) => a.subarray(0, 0x7D00).equals(b.subarray(0, 0x7D00)) && a.subarray(0xC000, 0xD000).equals(b.subarray(0xC000, 0xD000));
check(same(await r.flash(), start), 'and no channel and no zone written');

// ---- the zones
await r.key('EQ'); await r.wait(2500);
await r.key('VM');
await r.see('home', ['Home', '001', '2M CALL', 'CITY RPTR', 'TOWER'], ['GMRS 3', 'PMR 1']);
await r.key('VM');
await r.see('away', ['Away', 'PMR 1', 'GMRS 3', 'MARINE 16'], ['TOWER', 'Empty']);
await r.keys('013');
await r.see('notin', ['CH 13 NOT IN BANK']);
await r.key('VM');
await r.see('all', ['Side A Channel', 'PMR 1', 'TOWER']);
await r.keys('200');
await r.key('MENU');
await r.wait(700);
check(/screen MAIN/.test(await r.state()) && / MR 199 /.test(await r.state()) && (await r.state()).includes('freq 162.550'), 'MENU: the side is on channel 200: ' + await r.state());
await r.key('EQ'); await r.wait(2500);
await r.key('VM'); await r.key('MENU');
await r.wait(700);
check(/ MR 0 /.test(await r.state()), 'MENU in HOME, which has not channel 200: on its first: ' + await r.state());
await r.key('DOWN'); await r.wait(500);
check(/ MR 12 /.test(await r.state()), 'and the side is in HOME: DOWN goes to its last, 13: ' + await r.state());

// ---- the actions, on channel 13
await r.key('EQ'); await r.wait(2500);
await r.key('*');
await r.see('act', ['Channel 013', 'Rename it', 'In the scan', 'OFF', 'Its banks', 'IN 1', 'Delete it'], ['Undo']);
await r.key('DOWN'); await r.key('MENU'); await r.wait(500);
let f = await r.flash();
check(rec(f, 13)[15] === 4 && rec(f, 13)[12] === 5, 'IN THE SCAN: on, and nothing else changed');
await r.see('scanon', ['ON', 'SAVED']);
await r.key('DOWN'); await r.key('MENU');
await r.see('zones', ['Channel 013', 'HOME', 'IN', 'EMPTY', 'OUT', 'AWAY']);
await r.key('DOWN'); await r.key('DOWN'); await r.key('MENU'); await r.wait(600);
check(zones(await r.flash()) === 'HOME[1,2,13] EMPTY[] AWAY[3,12,13,14,200]', 'into AWAY: ' + zones(await r.flash()));
await r.key('UP'); await r.key('UP'); await r.key('MENU'); await r.wait(600);
check(zones(await r.flash()) === 'HOME[1,2] EMPTY[] AWAY[3,12,13,14,200]', 'out of HOME: ' + zones(await r.flash()));
await r.key('EXIT');
await r.see('act2', ['IN 1', 'Undo last change']);
await r.key('UP'); await r.key('UP');                      // from ZONES: SCAN, RENAME
await r.key('MENU');
await r.see('name', ['RENAME CHANNEL', 'TOWER']);
for (let i = 0; i < 5; i++) await r.key('*');
await r.see('name0', ['RENAME CHANNEL', '_'], ['TOWER']);
await r.key('2'); await r.wait(1200); await r.key('3');    // A, D
await r.key('MENU'); await r.wait(600);
f = await r.flash();
check(nameOf(rec(f, 13)) === 'AD' && rec(f, 13)[12] === 5, 'renamed: ' + nameOf(rec(f, 13)));
await r.see('renamed', ['013 AD', 'SAVED']);
await r.key('*'); await r.key('UP'); await r.key('MENU'); await r.wait(700);
check(nameOf(rec(await r.flash(), 13)) === 'TOWER', 'UNDO: ' + nameOf(rec(await r.flash(), 13)));
const before = Buffer.from(rec(await r.flash(), 13));
await r.key('*'); for (let i = 0; i < 3; i++) await r.key('DOWN');
await r.key('MENU');
await r.see('delete', ['Delete Channel', '013 TOWER', 'DELETE', 'KEEP']);
check(nameOf(rec(await r.flash(), 13)) === 'TOWER', 'DELETE asks first');
await r.key('EXIT');
check(nameOf(rec(await r.flash(), 13)) === 'TOWER', 'EXIT keeps it');
await r.key('*'); for (let i = 0; i < 3; i++) await r.key('DOWN');
await r.key('MENU'); await r.key('MENU'); await r.wait(700);
check(nameOf(rec(await r.flash(), 13)) === 'empty', 'MENU deletes it');
await r.see('deleted', ['014', 'MARINE 16'], ['TOWER']);
await r.key('*'); await r.key('UP'); await r.key('MENU'); await r.wait(700);
check(rec(await r.flash(), 13).equals(before), 'UNDO puts it back, every byte: ' + rec(await r.flash(), 13).toString('hex') + ' ' + before.toString('hex'));
await r.see('back', ['013', 'TOWER']);
await r.key('EXIT'); await r.wait(400);
check(/screen MAIN/.test(await r.state()), 'EXIT leaves');

// ---- a side on VFO: EXIT leaves it there, and MENU puts it on the channel, in a zone's list into the zone too
await r.key('VM'); await r.wait(500);
const vfo = await r.state();
check(!/ MR \d/.test(vfo), 'the side on VFO: ' + vfo);
await r.key('EQ'); await r.wait(2500);
await r.see('vfo', ['001', '2M CALL']);
await r.key('EXIT'); await r.wait(400);
check((/freq (\S+)/.exec(await r.state()) || [])[1] === (/freq (\S+)/.exec(vfo) || [])[1] && !/ MR \d/.test(await r.state()), 'EXIT: it is as it was');
await r.key('EQ'); await r.wait(2500);
await r.key('MENU'); await r.wait(600);
check(/ MR \d/.test(await r.state()) && /screen MAIN/.test(await r.state()), 'MENU: on the channel now: ' + await r.state());
r.end();

// ---- one channel, no zones; then none. And the CHANNELS app of before still in the external flash: this one is there, once
const old = await buildCode(`#include "app/userapp.h"
static void enter(void) { }
static AppsResult_t key(KEY_Code_t k) { return k == KEY_ACT_EXIT ? APPS_EXIT : APPS_STAY; }
static AppsResult_t tick(bool full) { if (full) Clear("CHANNELS", "OLD"); return APPS_STAY; }
static void leave(void) { }
USER_APP("CHANNELS", enter, key, tick, leave, "EXIT  LEAVE");
`);
r = new Emu(extImage([old], 'build/tmp/chan_ext1.bin', flash({ 999: [14652000, 'ONLY'] }), true));
await r.cmd('ping'); await r.wait(3000); await r.home();
await r.open();
await r.see('only', ['999', 'ONLY'], ['OLD']);
{
  const map = (await readConf(r)).sections.find(x => x.name === 'BUTTON MAP'), row = (await readSection(r, map.id)).find(x => x.name === '= PRESS');
  const o = (await readOptions(r, row)).filter(x => x === 'CHANNELS');
  check(o.length === 1, `BUTTON MAP lists CHANNELS once: ${o.length}`);
}
await r.key('DOWN');
await r.see('only2', ['999', 'ONLY']);
await r.key('VM');
await r.see('nozones', ['NO BANKS YET']);
await r.key('*');
await r.see('act1', ['Rename it', 'Delete it'], ['Its banks']);
await r.key('UP'); await r.key('MENU'); await r.key('MENU'); await r.wait(700);
check(nameOf(rec(await r.flash(), 999)) === 'empty', 'the only one deleted');
await r.wait(2600);
await r.see('none', ['NO CHANNELS', 'LEAVE']);
await r.keys('1'); await r.key('MENU'); await r.key('UP');
check((await r.state()).includes('app CHANNELS'), 'no channels: the keys do nothing');
await r.key('*'); await r.see('undo1', ['Undo last change'], ['Delete it']);
await r.key('MENU'); await r.wait(700);
check(nameOf(rec(await r.flash(), 999)) === 'ONLY', 'UNDO puts it back');
await r.see('only3', ['999', 'ONLY']);
r.end();
console.log(bad ? `chan_emu: ${bad} FAILED` : 'chan_emu: all passed');
process.exit(bad ? 1 : 0);
