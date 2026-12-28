// The firmware's own apps ZONES and THEME (built in on 2026-12-22) in the emulator (emu/boot_chain.py --serve):
//  1. a radio that ran a build from before them (no ZONES, no THEME in the main flash): an update in place to this image
//     sends them (web/lib/updater.js compare, "fresh"), and after the restart UTILITIES lists them
//  2. an old copy of an app of the shelf whose length reaches over THEME (THEME went where the cache had copies): the
//     loader still finds THEME (src/module/loader.c MODULES_Init), and the copies of apps of the shelf opened since go
//     round the cache without ever taking THEME's or ZONES's sectors (loader.c owner)
//  3. EXIT held on the firmware's own ZONES in UTILITIES: refused on the radio, it stays; on a copy from the shelf
//     (ZONES+): DELETE?, MENU on the radio deletes it
//  4. EXIT held on an app of the main flash that an older build had and this one has not: DELETE?, and it goes
//  5. SDR (built in on 2026-12-23, 20 KB) on a radio that has it as an app: sent in place although it is bigger than the
//     RAM an app comes into, one SDR in the lists, the keys set to the old one open the new one, its settings come along
//   node tests/builtins_emu.mjs       (needs build/site; EMU_DIR: the build, build/fw by default)
import { spawn } from 'node:child_process';
import { readFileSync, writeFileSync, mkdirSync } from 'node:fs';
import { createInterface } from 'node:readline';
import { LineLink } from '../web/lib/remote.js';
import { radioInfo, askRadio, waitMenu, install, compare } from '../web/lib/updater.js';
import { modulesOf, crc32 } from '../web/lib/patch.js';
import { readConf, readSection, readOptions, putSetting } from '../web/lib/settings.js';
import { buildCode, extImage } from './userbuild.mjs';
import { PYTHON, ISA } from './python.mjs';

const DIR = process.env.EMU_DIR || 'build/fw';
let bad = 0;
const check = (ok, what) => { bad += !ok; console.log((ok ? 'ok    ' : 'FAIL  ') + what); };

class Emu extends LineLink {
  constructor(args) {
    super();
    this.p = spawn(PYTHON, ['emu/boot_chain.py', '--dir', DIR, '--isa', ISA, '--serve', '--calib', '--lcd', ...args], { stdio: ['pipe', 'pipe', 'inherit'] });
    createInterface({ input: this.p.stdout }).on('line', l => { if (l !== '.' && l[0] !== '#') this.gotText(l + '\n'); });
  }
  async write(b) { const t = new TextDecoder().decode(b).replace(/\r\n/, '\n'); this.p.stdin.write(t + '\n\n' + (t.startsWith('!up state') ? 'KEY 5\n' + '\n'.repeat(30) : '')); }
  cmd(c) { return super.cmd(c, 300000); }
  async state() { return (await this.cmd('state'))[0]; }
  async up() { return Number(/up_ms (\d+)/.exec(await this.state())[1]); }
  async idle(n) { for (let i = 0; i < n; i++) await this.cmd('ping'); }
  async wait(ms) { const t = await this.up(); while (await this.up() - t < ms) await this.idle(10); }
  async key(k, ms = 70) { await this.cmd(`key ${k} ${ms}`); await this.wait(ms + 300); }
  async text() { return (await this.cmd('screen')).join('\n'); }
  async home() { for (let i = 0; i < 6 && !(await this.state()).includes('screen MAIN'); i++) await this.key('EXIT'); }
  say(l) { this.p.stdin.write(l + '\n'); }
  end() { this.p.stdin.write('QUIT\n'); this.p.kill(); }
}
// the rows of UTILITIES on the screen, and the one picked
const rows = s => s.split('\n').filter(l => /^\s*[2-6]4\|/.test(l)).map(l => l.slice(3, 22).trim());
async function utilities(r) {
  await r.home(); await r.key('MENU'); await r.key('4');
  const seen = [];
  for (let i = 0; i < 12; i++) { for (const x of rows(await r.text())) if (!seen.includes(x)) seen.push(x); await r.key('DOWN'); }
  await r.home();
  return seen.map(x => x.replace(/\s+V\d+\.\d+$/, ''));
}
// UTILITIES with the cursor on the app of this name: so many rows down from the first
async function onApp(r, name) {
  const at = (await utilities(r)).indexOf(name);
  await r.key('MENU'); await r.key('4');
  for (let i = 0; i < at; i++) await r.key('DOWN');
  return at >= 0;
}

mkdirSync('build/tmp', { recursive: true });
const image = new Uint8Array(readFileSync(`${DIR}/firmware.bin`));
const mods = modulesOf(image), zones = mods.find(m => m.id === 41), theme = mods.find(m => m.id === 42), sdr = mods.find(m => m.id === 43);
check(!!zones && !!theme, `the image has ZONES and THEME built in (${mods.map(m => m.name).join(', ')})`);
writeFileSync('build/tmp/blank64.bin', Buffer.alloc(64, 0xFF));

// 1. a radio without them: what an update in place sends, and the radio takes
let r = new Emu(['--add', `${theme.at.toString(16)}=build/tmp/blank64.bin`, '--add', `${zones.at.toString(16)}=build/tmp/blank64.bin`]);
await r.cmd('ping');
let have = await radioInfo(r);
check(!have.mods.some(m => m.id === 41 || m.id === 42), 'the radio has neither: ' + have.mods.map(m => m.name).join(', '));
const c = compare(have, image);
check(!c.system && c.changed.some(m => m.id === 41) && c.changed.some(m => m.id === 42),
  'an update in place sends them: ' + c.changed.map(m => m.name).join(', '));
await askRadio(r, false, c.changed.length, 'TEST', []);
check(await waitMenu(r) === 'go', 'MENU on the radio');
const line = r.cmd.bind(r);
r.cmd = async x => x === 'up done' ? [] : line(x);      // the emulator does not start again: the flash is taken across
let why = '';
try { await install(r, have, c, { system: false, mods: c.changed, log: s => console.log('  ' + s) }); } catch (e) { why = e.message; }
check(!why, 'the radio took them' + (why ? ': ' + why : ''));
r.cmd = line;
r.say('MAIN build/tmp/builtins_main.bin'); await r.cmd('ping');
r.end();

// 2. the same flash after the restart, with an old copy of ZONES whose length reaches into the lowest built-in app over
// the run slot, SDR (made for one place: id 41, 0x2800 bytes from 0x1E5A000, so to 0x1E5C800, over SDR's first unit)
const ref = Buffer.from(image.subarray(theme.at - 0x1E00100, theme.at - 0x1E00100 + 64));
const at = sdr.at - 0x2000, stale = Buffer.alloc(0x2000, 0x5A);
ref.copy(stale, 0, 0, 64);
stale.writeUInt32LE(at + 0x100, 8); stale.writeUInt32LE(0x2800, 12); stale.writeUInt32LE(at + 0x200, 16);
stale.writeUInt32LE(stale.readUInt32LE(20), 24);                // no data: data_end = data_start
stale[32] = 41; stale[33] = 4 | 8; stale[34] = 4; stale[35] = 0; // SHARED | RUN, 4 units
stale.writeUInt16LE(0, 42);                                      // no relocations: made for that place
writeFileSync('build/tmp/builtins_stale.bin', stale);
const copy = await buildCode(`#include "app/userapp.h"
static void enter(void) { }
static AppsResult_t key(KEY_Code_t k) { return k == KEY_ACT_EXIT ? APPS_EXIT : APPS_STAY; }
static AppsResult_t tick(bool full) { if (full) Clear("ZONES+", "T"); return APPS_STAY; }
static void leave(void) { }
USER_APP("ZONES+", enter, key, tick, leave, "EXIT  LEAVE");
`);
// and four of nearly four sectors each, that fill the cache up to THEME and past it
const BIG = ['BIG1', 'BIG2', 'BIG3', 'BIG4'], bigs = [];   // ids 31 to 34 on the shelf (extImage), after ZONES+'s 30
for (const n of BIG) bigs.push(await buildCode(`#include "app/userapp.h"
static const unsigned char pad[13000] = { 1, 2, 3 };
static volatile unsigned at = 12999;
static void enter(void) { }
static AppsResult_t key(KEY_Code_t k) { return k == KEY_ACT_EXIT ? APPS_EXIT : APPS_STAY; }
static AppsResult_t tick(bool full) { if (full) Clear("${n}", pad[at] ? "A" : "T"); return APPS_STAY; }
static void leave(void) { }
USER_APP("${n}", enter, key, tick, leave, "EXIT  LEAVE");
`));
r = new Emu(['--add', '0x1E00100=build/tmp/builtins_main.bin', '--add', `${at.toString(16)}=build/tmp/builtins_stale.bin`,
  '--ext', extImage([copy, ...bigs], 'build/tmp/builtins_ext.bin')]);
await r.cmd('ping'); await r.wait(3000);
have = await radioInfo(r);
check(have.mods.some(m => m.id === 41) && have.mods.some(m => m.id === 42), 'after the restart the radio lists them: ' + have.mods.map(m => m.name).join(', '));
check(have.mods.find(m => m.id === 42)?.crc === theme.crc && have.mods.find(m => m.id === 41)?.crc === zones.crc, 'as the image has them');
check(have.mods.find(m => m.id === 43)?.crc === sdr.crc, 'and SDR, which the old copy reaches into');
check(have.ext.some(m => m.name === 'ZONES+'), 'and ZONES+ on the shelf');
const util = await utilities(r);
check(util.includes('BANKS') && util.includes('THEME') && util.includes('ZONES+'), 'UTILITIES lists BANKS, THEME and ZONES+: ' + util.join(', '));
// ZONES+ opened: its copy goes into the cache, never over THEME or ZONES (the old copy's sectors below THEME are free)
const copyAt = f => {                                           // the cache: the modules area, and the big run slot
  const b = readFileSync(f), id = have.ext.find(m => m.name === 'ZONES+')?.id;
  for (let a = 0x1E52000; a < 0x1E6B000 + 0x10000; a += 0x1000) { const o = a - 0x1E00100;
    if (o + 64 <= b.length && b.readUInt32LE(o) === 0x31444F4D && b[o + 33] & 8 && b[o + 32] === id) return a; }
  return 0;
};
check(await onApp(r, 'ZONES+'), 'the cursor on ZONES+');
await r.key('MENU'); await r.wait(1500);
check(/app ZONES\+/.test(await r.state()), 'ZONES+ opens');
await r.home();
r.say('MAIN build/tmp/builtins_main2.bin'); r.say('EXT build/tmp/builtins_ext2.bin'); await r.cmd('ping');
let x = (await radioInfo(r)).mods;
const ca = copyAt('build/tmp/builtins_main2.bin');
check(x.find(m => m.id === 42)?.crc === theme.crc && x.find(m => m.id === 41)?.crc === zones.crc, 'THEME and ZONES as they were');
check(ca && (ca + 0x1000 <= sdr.at || ca >= sdr.at + 0x6000) && (ca + 0x1000 <= theme.at || ca >= theme.at + 0x4000) && (ca + 0x1000 <= zones.at || ca >= zones.at + 0x4000),
  `its copy at ${ca.toString(16)}, off THEME (${theme.at.toString(16)}) and ZONES (${zones.at.toString(16)})`);
r.end();
r = new Emu(['--add', '0x1E00100=build/tmp/builtins_main2.bin', '--ext', 'build/tmp/builtins_ext2.bin']);
await r.cmd('ping'); await r.wait(3000);
x = (await radioInfo(r)).mods;
check(x.some(m => m.id === 41) && x.some(m => m.id === 42), 'after one more restart: ' + x.map(m => m.name).join(', '));
check(await onApp(r, 'ZONES+'), 'the cursor on ZONES+');
await r.key('MENU'); await r.wait(1500);
check(/app ZONES\+/.test(await r.state()), 'ZONES+ opens again');
await r.home();
r.say('MAIN build/tmp/builtins_main3.bin'); await r.cmd('ping');
check(Buffer.compare(readFileSync('build/tmp/builtins_main2.bin'), readFileSync('build/tmp/builtins_main3.bin')) === 0,
  'from the copy it had: nothing written');
// the big ones in turn: the cache goes round, and THEME's and ZONES's sectors are never one of its places
const own = (f, m) => Buffer.compare(readFileSync(f).subarray(m.at - 0x1E00100, m.at - 0x1E00100 + m.size), Buffer.from(m.data)) === 0;
const where = [];
for (const n of BIG) {
  check(await onApp(r, n), 'the cursor on ' + n);
  await r.key('MENU'); await r.wait(2500);
  const st = await r.state();
  await r.home();
  r.say('MAIN build/tmp/builtins_main4.bin'); await r.cmd('ping');
  const b = readFileSync('build/tmp/builtins_main4.bin');
  for (let a = 0x1E52000; a < 0x1E7B000; a += 0x1000) { const o = a - 0x1E00100;
    if (o + 64 <= b.length && b.readUInt32LE(o) === 0x31444F4D && b[o + 33] & 8 && b[o + 32] === 31 + BIG.indexOf(n)
        && !where.some(w => w.startsWith(n))) where.push(`${n}@${a.toString(16)}`); }
  check(st.includes('app ' + n), `${n} opens (${st.split(' ').slice(0, 4).join(' ')})`);
  check(own('build/tmp/builtins_main4.bin', theme) && own('build/tmp/builtins_main4.bin', zones) && own('build/tmp/builtins_main4.bin', sdr), '  SDR, THEME and ZONES untouched');
}
console.log('   copies: ' + where.join(' '));
x = (await radioInfo(r)).mods;
check(x.find(m => m.id === 42)?.crc === theme.crc && x.find(m => m.id === 41)?.crc === zones.crc, 'THEME and ZONES as the image has them');

// 3. EXIT held in UTILITIES
check(await onApp(r, 'BANKS'), 'the cursor on BANKS');
await r.key('EXIT', 900);
let s = await r.text();
check(/PART OF THE FIRMWARE/.test(s) && !/DELETE\?/.test(s), 'EXIT held on the firmware\'s BANKS: refused on the radio');
r.say('KEY 5'); await r.wait(600);
check((await radioInfo(r)).mods.some(m => m.id === 41), 'ZONES is still there');
check(await onApp(r, 'ZONES+'), 'the cursor on ZONES+');
await r.key('EXIT', 900);
check(/DELETE\?/.test(await r.text()), 'EXIT held on ZONES+ (from the shelf): DELETE?');
r.say('KEY 5'); await r.wait(1200);
check(/DELETED/.test(await r.text()), 'MENU on the radio: DELETED');
have = await radioInfo(r);
check(!have.ext.some(m => m.name === 'ZONES+') && have.mods.some(m => m.id === 41) && have.mods.some(m => m.id === 42),
  'ZONES+ is gone, ZONES and THEME stay');
const after = await utilities(r);
check(after.includes('BANKS') && after.includes('THEME') && !after.includes('ZONES+'), 'UTILITIES: ' + after.join(', '));
r.end();

// 4. an app of the main flash that this build has not (AES TEXT, 29, was built in once): EXIT held deletes it. Here
// CHANNELS of the flash of 1. with 29 for its number (byte 32 of its header); WEATHER was this one until Bandit 1.25, which
// builds it in no more
const gone = mods.find(m => m.id === 44), main = readFileSync('build/tmp/builtins_main.bin');
main[gone.at - 0x1E00100 + 32] = 29;
writeFileSync('build/tmp/builtins_old29.bin', main);
r = new Emu(['--add', '0x1E00100=build/tmp/builtins_old29.bin']);
await r.cmd('ping'); await r.wait(3000);
check((await radioInfo(r)).mods.some(m => m.id === 29 && m.name === 'CHANNELS'), 'an app of number 29, which this build has not');
check(await onApp(r, 'CHANNELS'), 'the cursor on it');
await r.key('EXIT', 900);
check(/DELETE\?/.test(await r.text()), 'EXIT held on it: DELETE?');
r.say('KEY 5'); await r.wait(1200);
check(/DELETED/.test(await r.text()), 'MENU on the radio: DELETED');
have = await radioInfo(r);
check(!have.mods.some(m => m.id === 29) && have.mods.some(m => m.id === 41), 'it is gone, ZONES stays');
r.end();
// 5. SDR, an app of the shelf until 1.12, on a radio that has it there with its settings, and a key set to one of its
// shortcuts. It is bigger than the RAM an app comes into: it waits on the shelf until it is whole
const oldSdr = await buildCode(`#include "app/userapp.h"
#define APP_VERSION "1.12"
#define APP_SHORTCUTS "LIST,LEVEL,AUTO"
static void enter(void) { }
static AppsResult_t key(KEY_Code_t k) { return k == KEY_ACT_EXIT ? APPS_EXIT : APPS_STAY; }
static AppsResult_t tick(bool full) { if (full) Clear("SDR", "OLD"); return APPS_STAY; }
static void leave(void) { }
USER_APP("SDR", enter, key, tick, leave, "EXIT  LEAVE");
`);
const extFile = extImage([oldSdr, copy], 'build/tmp/builtins_sdr_ext.bin', null, true), ext = readFileSync(extFile);
const kept = Buffer.alloc(44);                                   // its Conf_t: 145 MHz, LIST, 145.6 skipped
kept.writeUInt32LE(14500000, 0); kept[4] = 5; kept[8] = 1; kept[9] = 60; kept.writeUInt32LE(14560000, 12);
const recHead = Buffer.alloc(20);
recHead.write('ADA1'); recHead.writeUInt32LE(7, 4); recHead.writeUInt32LE(0x53445232, 8); recHead.writeUInt32LE(crc32(kept), 12); recHead.writeUInt16LE(44, 16);
const dataAt = 0x101000 + Math.ceil((oldSdr.data.length + 256) / 4096) * 4096;
recHead.copy(ext, dataAt); kept.copy(ext, dataAt + 20);
writeFileSync(extFile, ext);
r = new Emu(['--add', `${sdr.at.toString(16)}=build/tmp/blank64.bin`, '--ext', extFile]);
await r.cmd('ping'); await r.wait(3000);
const setKey = async (n, what) => { for (const s of (await readConf(r)).sections) for (const y of await readSection(r, s.id))
  if (y.name === n) { const o = await readOptions(r, y); if (o.includes(what)) await putSetting(r, y.id, o.indexOf(what)); return o; } };
await setKey('V/M HOLD', 'SDR LEVEL'); await setKey('MENU HOLD', 'SDR');
await r.wait(6000);                                              // settings are saved a while after
have = await radioInfo(r);
check(!have.mods.some(m => m.id === 43) && have.ext.some(m => m.name === 'SDR') && have.shelf.mod === 0xC000, 'a radio with SDR on the shelf only, that takes apps up to ' + have.shelf.mod);
const d = compare(have, image);
check(!d.system && d.changed.length === 1 && d.changed[0].id === 43 && sdr.size > 0x4000, `an update in place sends SDR, ${sdr.size} bytes`);
await askRadio(r, false, 1, 'TEST', []);
check(await waitMenu(r) === 'go', 'MENU on the radio');
const line5 = r.cmd.bind(r);
r.cmd = async z => z === 'up done' ? [] : line5(z);
why = '';
try { await install(r, have, d, { system: false, mods: d.changed, log: q => console.log('  ' + q) }); } catch (e) { why = e.message; }
check(!why, 'the radio took it' + (why ? ': ' + why : ''));
r.cmd = line5;
r.say('MAIN build/tmp/builtins_sdr_main.bin'); r.say('EXT build/tmp/builtins_sdr_ext2.bin'); await r.cmd('ping');
r.end();
check(own('build/tmp/builtins_sdr_main.bin', sdr) && own('build/tmp/builtins_sdr_main.bin', theme), 'in the flash as the image has it, THEME after it untouched');
r = new Emu(['--add', '0x1E00100=build/tmp/builtins_sdr_main.bin', '--ext', 'build/tmp/builtins_sdr_ext2.bin']);
await r.cmd('ping'); await r.wait(3000);
have = await radioInfo(r);
check(have.mods.find(m => m.id === 43)?.crc === sdr.crc && have.ext.some(m => m.name === 'SDR'), 'after the restart: SDR in the firmware, the old copy still in the memory');
const u5 = await utilities(r);
check(u5.filter(n => n === 'SDR').length === 1 && u5.includes('ZONES+'), 'UTILITIES has one SDR: ' + u5.join(', '));
const val = async n => { for (const s of (await readConf(r)).sections) for (const y of await readSection(r, s.id)) if (y.name === n) return y.value; };
check(await val('V/M HOLD') === 'SDR LEVEL' && await val('MENU HOLD') === 'SDR', `the keys set to the old one: ${await val('V/M HOLD')}, ${await val('MENU HOLD')}`);
await r.home(); await r.key('MENU', 900); await r.wait(1500);
check(/app SDR/.test(await r.state()) && /LIST/.test(await r.text()) && !/OLD/.test(await r.text()), 'MENU held opens the new one, in LIST as the old one was left');
await r.key('AB'); await r.home(); await r.wait(500);            // another view: kept on leaving
await r.key('VM', 900); await r.wait(1500);
check(/app SDR/.test(await r.state()) && /LEVEL/.test(await r.text()), 'V/M held opens it in LEVEL');
await r.home();
r.say('EXT build/tmp/builtins_sdr_ext3.bin'); await r.cmd('ping');
const e3 = readFileSync('build/tmp/builtins_sdr_ext3.bin');
const recs = [0x1FE000, 0x1FF000].map(o => ({ ok: e3.toString('latin1', o, o + 4) === 'ADA1' && e3.readUInt32LE(o + 12) === crc32(e3.subarray(o + 20, o + 20 + e3.readUInt16LE(o + 16))), seq: e3.readUInt32LE(o + 4), skip: e3.readUInt32LE(o + 32) }));
check(recs.some(q => q.ok && q.seq === 7) && recs.some(q => q.ok && q.seq > 7) && recs.every(q => !q.ok || q.skip === 14560000), 'its settings came along, with the frequency skipped, and were saved again: ' + JSON.stringify(recs));
check(Buffer.compare(e3.subarray(dataAt, dataAt + 64), ext.subarray(dataAt, dataAt + 64)) === 0, 'the old copy\'s own are as they were');
check(await onApp(r, 'SDR'), 'the cursor on SDR');
await r.key('EXIT', 900);
check(/PART OF THE FIRMWARE/.test(await r.text()), 'EXIT held on it: PART OF THE FIRMWARE');
r.say('KEY 5'); await r.wait(600);
r.end();
console.log(bad ? bad + ' FAILED' : 'builtins_emu: all passed');
process.exit(bad ? 1 : 0);
