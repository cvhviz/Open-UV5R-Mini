// Zones left out of the scan (src/store/zones.h ZONES_LeftOut), in the built image in the emulator: marked in ZONES, * actions, and
// skipped for now by holding 0 on a stop. Which channels a scan comes by is told by where it stops on a signal. The table is read
// back from the flash. The screens are written to build/ui/zskip_*.hex (RGB565).
//   node tests/zskip_emu.mjs
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import { mkdirSync, readFileSync, writeFileSync } from 'node:fs';
import { LineLink } from '../web/lib/remote.js';
import { readConf, readSection, readOptions, putSetting } from '../web/lib/settings.js';
import { extImage } from './userbuild.mjs';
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
    writeFileSync(`build/ui/zskip_${name}.hex`, this.last);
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
    this.p.stdin.write('EXT build/tmp/zskip_now.bin\n');
    await this.idle(3);
    return readFileSync('build/tmp/zskip_now.bin');
  }
  async open(app) { await this.put('= PRESS', app); await this.key('EQ'); await this.wait(2500); }
  signal(f) { this.p.stdin.write(`RX ${f}\n`); }          // a strong signal on that frequency only (10 Hz), 0: none
  // the channels (1-based) a scan comes by
  async scan() { await this.put('= PRESS', 'SCAN'); await this.key('EQ'); return this.seen(); }
  // which of channels 1 to 7 it stops on, a signal on each in turn. (Read from the state alone, a round of 2, 3 or 4 channels shows
  // the same one each time: a command takes three ticks here, and twelve looks.)
  async seen() {
    const s = [];
    for (let n = 1; n <= 7; n++) {
      this.signal(14500000 + 10000 * (n - 1));
      await this.wait(700);
      const st = await this.state();
      if (new RegExp(` rssi -70 .*MR ${n - 1} `).test(st)) s.push(n);
      this.signal(0);
      await this.key('UP');                              // on from the stop; else only the way it goes
    }
    return s.join(' ');
  }
  async stop() { await this.key('EXIT'); await this.wait(300); }
  end() { this.p.stdin.write('QUIT\n'); this.p.kill(); }
}

const crc16 = (b, crc = 0) => { for (const x of b) { crc ^= x << 8; for (let i = 0; i < 8; i++) crc = (crc & 0x8000 ? crc << 1 ^ 0x1021 : crc << 1) & 0xFFFF; } return crc; };
function zones(f) {
  const t = f.subarray(0xC000, 0xD000), n = t[5];
  if (t.toString('latin1', 0, 4) !== 'MMZ1' || t[4] !== 1 || n > 24 || t[6] || t.readUInt16LE(8) !== 999) return 'no table';
  const names = t.subarray(0x200, 0x200 + 16 * n), bits = t.subarray(0x400, 0x400 + 128 * n);
  if (crc16(Buffer.concat([t.subarray(0, 62), names, bits])) !== t.readUInt16LE(62)) return 'bad table';
  return [...Array(n).keys()].map(z => `${names[16 * z + 14] & 1 ? '-' : ''}${names.toString('latin1', 16 * z, 16 * z + 12).replace(/\0+$/, '')}[${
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


// 6 and 7 are not in the scan list; 5 and 6 are in no zone
const CH = {
  1: [14500000, 'ONE'], 2: [14510000, 'TWO'], 3: [14520000, 'BOTH'], 4: [14530000, 'FOUR'], 5: [14540000, 'NONE'],
  6: [14550000, 'QUIET', { scan: false }], 7: [14560000, 'QUIET 2', { scan: false }],
};
const TABLE = [['HOME', [1, 2, 3, 7]], ['AWAY', [3, 4]]];
async function start(chans, table, file) {
  const r = new Emu(extImage([], `build/tmp/${file}`, flash(chans, table), true));
  await r.cmd('ping'); await r.wait(3000); await r.home();
  await r.put('VIEW', 1); await r.put('DUAL WATCH', 0); await r.put('= DOUBLE', 0);
  if (!/ MR \d/.test(await r.state())) await r.key('VM');
  await r.wait(500); await r.keys('001'); await r.wait(600);
  return r;
}
const is = (got, want, what) => check(got === want, `${what}: ${got}` + (got === want ? '' : `, not ${want}`));

let r = await start(CH, TABLE, 'zskip_ext.bin');
is(zones(await r.flash()), 'HOME[1,2,3,7] AWAY[3,4]', 'a table from before');
is(await r.scan(), '1 2 3 4 5', 'no zone marked: the scan of all channels');
await r.stop(); await r.keys('001'); await r.wait(600);

// ---- marked on the radio
await r.open('BANKS');
await r.key('DOWN');                                     // HOME
await r.key('*');
await r.see('act', ['HOME', 'Add a bank', 'Rename it', 'Skip in scan', 'OFF', 'Delete it']);
await r.key('DOWN'); await r.key('DOWN');
await r.key('MENU'); await r.wait(700);
is(zones(await r.flash()), '-HOME[1,2,3,7] AWAY[3,4]', 'SKIP IN SCAN: HOME marked');
await r.wait(2600);
await r.see('list', ['HOME', 'SKIP', 'AWAY']);
await r.key('VM');
await r.see('chans', ['HOME', 'SKIP', 'ONE']);
await r.key('EXIT'); await r.key('EXIT'); await r.wait(400);
await r.see('main', ['SKIP']);
is(await r.scan(), '3 4 5', 'HOME marked: not 1 and 2, and 3 as it is in AWAY too');
await r.stop();

// a side in a zone scans it, marked or not
await r.keys('001'); await r.wait(500);
await r.open('BANKS'); await r.key('DOWN'); await r.key('MENU'); await r.wait(500);
await r.see('inzone', [], ['SKIP']);
is(await r.scan(), '1 2 3', 'the side in HOME: HOME is scanned');
await r.stop();
await r.open('BANKS'); await r.key('2'); await r.wait(500);
is(await r.scan(), '3 4', 'in AWAY: AWAY');
await r.stop();
await r.open('BANKS'); await r.key('0'); await r.wait(500);

// both marked, then renamed, one deleted before the other, undone
await r.open('BANKS'); await r.key('DOWN'); await r.key('DOWN');
await r.key('*'); await r.key('DOWN'); await r.key('DOWN'); await r.key('MENU'); await r.wait(700);
is(zones(await r.flash()), '-HOME[1,2,3,7] -AWAY[3,4]', 'AWAY marked too');
await r.key('EXIT'); await r.wait(300);
is(await r.scan(), '5', 'both marked: only the channel in no zone');
await r.stop();
await r.open('BANKS'); await r.key('DOWN');
await r.key('*'); await r.key('DOWN'); await r.key('DOWN'); await r.key('MENU'); await r.wait(700);
is(zones(await r.flash()), 'HOME[1,2,3,7] -AWAY[3,4]', 'and off HOME');
await r.key('DOWN'); await r.key('*'); await r.key('DOWN'); await r.key('MENU');
await r.key('*'); await r.key('9'); await r.wait(1200); await r.key('MENU'); await r.wait(700);
is(zones(await r.flash()), 'HOME[1,2,3,7] -AWAW[3,4]', 'renamed: the mark stays');
await r.key('UP'); await r.key('*'); for (let i = 0; i < 3; i++) await r.key('DOWN');
await r.key('MENU'); await r.key('MENU'); await r.wait(700);
is(zones(await r.flash()), '-AWAW[3,4]', 'the zone before it deleted: the mark moves up with it');
await r.key('EXIT'); await r.wait(300);
is(await r.scan(), '1 2 5', 'and the scan goes by it');
await r.stop();
await r.open('CHANNELS'); await r.key('VM');
await r.see('filter', ['AWAW', 'SKIP', 'BOTH']);
await r.key('*'); await r.key('DOWN'); await r.key('DOWN'); await r.key('MENU'); await r.key('MENU'); await r.wait(700);
is(zones(await r.flash()), '-AWAW[4]', 'a channel taken out in CHANNELS: the mark stays');
r.end();

// ---- skipped for now: 0 held on a stop
r = await start(CH, TABLE, 'zskip_ext2.bin');
const held = async (f, ms) => {                          // a scan stopped on f, 0 pressed for ms, the signal gone
  r.signal(f);
  await r.put('= PRESS', 'SCAN'); await r.key('EQ'); await r.wait(1500);
  const at = await r.state();
  await r.key('0', ms);
  r.signal(0);
  return at;
};
const seen = () => r.seen();
let at = await held(14510000, 70);
check(/ MR 1 /.test(at), 'the scan stopped on channel 2: ' + at);
await r.see('tap', ['SKIPPED (1 UNDOES)']);
is(await seen(), '1 3 4 5', '0 pressed: channel 2 alone, as ever');
await r.key('1');
await r.see('cleared', ['SKIPS CLEARED']);
is(await seen(), '1 2 3 4 5', '1: all again');
await r.stop(); await r.wait(4500);
at = await held(14510000, 800);
check(/ MR 1 /.test(at), 'stopped on channel 2 again: ' + at);
await r.see('zone', ['HOME SKIPPED']);
is(await seen(), '3 4 5', '0 held: what is only in HOME');
is(zones(await r.flash()), 'HOME[1,2,3,7] AWAY[3,4]', 'nothing written');
await r.key('1'); await r.wait(300);
is(await seen(), '1 2 3 4 5', '1: all again');
await r.stop(); await r.wait(4500);
await held(14540000, 800);
await r.see('nozone', ['IN NO BANK']);
await r.stop(); await r.wait(4500);
await held(14520000, 800);
await r.see('two', ['2 BANKS SKIPPED']);
is(await seen(), '5', 'a channel in two zones: both');
await r.key('1');
await r.stop();
r.end();

// ---- nothing left: the marks are not looked at, and what is skipped for now is dropped
delete CH[5];
r = await start(CH, TABLE, 'zskip_ext3.bin');
await held(14520000, 800);
await r.see('dropped', ['ALL SKIPPED: UNDONE']);
await r.wait(4000);                                      // it stopped on channel 3 again, the signal still there: past that stop
is(await seen(), '1 2 3 4', 'every zone skipped for now: undone');
await r.stop();
await r.open('BANKS');
for (let z = 1; z <= 2; z++) { await r.key('DOWN'); await r.key('*'); await r.key('DOWN'); await r.key('DOWN'); await r.key('MENU'); await r.wait(700); }
is(zones(await r.flash()), '-HOME[1,2,3,7] -AWAY[3,4]', 'every zone marked');
await r.key('EXIT'); await r.wait(300);
await r.put('= PRESS', 'SCAN'); await r.key('EQ'); await r.wait(300);
await r.see('all', ['ALL BANKS SCANNED']);
is(await seen(), '1 2 3 4', 'and scanned all the same');
r.end();
console.log(bad ? `zskip_emu: ${bad} FAILED` : 'zskip_emu: all passed');
process.exit(bad ? 1 : 0);
