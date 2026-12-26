// A bank chosen with one key (src/app/zones.c, app/zone.h use) in the built image in the emulator: V/M held opens BANKS, a number uses
// that bank and is back on the main screen; "!go b N" does the same for a program. From a frequency too, never an empty one, and the
// scan goes by it. V/M HOLD's new default comes once to a radio that was saved with the one before.
//   node tests/bankuse_emu.mjs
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
    this.side = {};
    this.p = spawn(PYTHON, ['emu/boot_chain.py', '--isa', ISA, '--serve', '--lcd', '--ext', ext], { stdio: ['pipe', 'pipe', 'inherit'] });
    createInterface({ input: this.p.stdout }).on('line', l => {
      if (/OUTSIDE/.test(l)) check(false, l);
      else if (l.startsWith('#lcd ')) { const x = l.split(' ')[2]; if (x !== 'same') this.last = x; }
      else if (/^~L[01]/.test(l)) this.side[l[2]] = l.split('|');
      else if (l !== '.' && l[0] !== '#' && l[0] !== '~') this.gotText(l + '\n');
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
    writeFileSync(`build/ui/bankuse_${name}.hex`, this.last);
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
    this.p.stdin.write('EXT build/tmp/bankuse_now.bin\n');
    await this.idle(3);
    return readFileSync('build/tmp/bankuse_now.bin');
  }
  async open(app) { await this.put('= PRESS', app); await this.key('EQ'); await this.wait(2500); }
  async banks() { await this.cmd('live 1'); await this.wait(900); await this.cmd('live 0'); return [0, 1].map(i => this.side[i]?.[4] ?? '?').join(', '); }   // of A and B
  async vm() { await this.home(); await this.key('VM', 900); await this.wait(2500); }   // V/M held
  async row(n) { for (const s of (await readConf(this)).sections) { const x = (await readSection(this, s.id)).find(q => q.name === n); if (x) return x.value; } }
  async go(s) { try { await this.cmd('go ' + s); return 'ok'; } catch (e) { return e.message; } }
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

const CH = {}, at = n => new RegExp(` MR ${n - 1} `);
for (let n = 1; n <= 7; n++) CH[n] = [14500000 + 10000 * (n - 1), 'CH' + n];
const TABLE = [['HOME', [1, 2, 3]], ['AWAY', [3, 4]], ['NOTHING', []], ['LOCAL', [5]], ['FIVE', [5]], ['SIX', [6]], ['SEVEN', [7]], ['EIGHT', [1]],
  ['NINE', [2]], ['TEN', [6]], ['AIR', [7]], ['LAST', [1]]];
const start = async file => { const r = new Emu('build/tmp/' + file); await r.cmd('ping'); await r.wait(1500); return r; };
const said = async (r, want, no, what) => { const s = await r.state(); check(want.test(s) && !(no && no.test(s)), `${what}: ${s}`); };
writeFileSync('build/tmp/bankuse_ext.bin', flash(CH, TABLE));
let r = await start('bankuse_ext.bin');
check(await r.row('V/M HOLD') === 'BANKS', 'V/M HOLD: ' + await r.row('V/M HOLD'));
await r.key('VM');
await r.put('DUAL WATCH', 'OFF');
if (/ VFO /.test(await r.state())) await r.key('VM');
await said(r, / MR /, null, 'on channels');

// ---- the keys
await r.vm();
await said(r, /app BANKS/, null, 'V/M held opens it');
await r.see('list', ['ALL', 'HOME', 'AWAY']);
await r.key('2'); await r.wait(300);
await said(r, /screen MAIN/, /app/, '2: out at once');
await said(r, at(3), null, 'on the bank\'s channel');
await r.see('said', ['AWAY']);
await r.vm(); await r.see('inuse', ['AWAY', 'NOTHING']);
await r.key('1'); await r.wait(300);
await said(r, /app BANKS/, null, '1 waits, as there is a bank 10');
await r.see('typed', ['1_']);
await r.key('1'); await r.wait(300);
await said(r, at(7), /app/, '1 1: bank 11');
await r.vm(); await r.key('1'); await r.wait(1900);
await said(r, at(1), /app/, '1 and a moment: bank 1');
await r.vm(); await r.key('3'); await r.wait(300);
await r.see('empty', ['THE BANK IS EMPTY']);
await said(r, /app BANKS/, null, 'an empty bank: it stays');
await r.key('EXIT'); await r.wait(300);
await said(r, at(1), null, 'and nothing has changed');
check(await r.banks() === 'HOME, ', 'the banks of A and B: ' + await r.banks());
await r.vm(); await r.key('1'); await r.key('DOWN'); await r.wait(2200);
await said(r, /app BANKS/, null, 'another key after the 1: it is not waited for');
await r.key('1'); await r.key('MENU'); await r.wait(300);
await said(r, at(1), /app/, '1 MENU: bank 1, no wait');
await r.home(); await r.cmd('key VM 900'); await r.wait(960); await r.cmd('key 2 70'); await r.wait(700);
await said(r, at(3), /app/, 'V/M held and 2 right after it: bank 2');
await r.vm(); await r.key('8'); await r.wait(300);
await said(r, at(1), /app/, 'bank 8');
await r.vm(); await r.key('0'); await r.wait(300);
await said(r, at(1), /app/, '0: all channels');
await r.see('all', ['ALL CHANNELS'], ['HOME']);
await r.key('UP'); await r.key('UP'); await r.key('UP');
await said(r, at(4), null, 'and UP goes through all of them');
await r.key('MENU'); await r.key('4'); await r.key('3'); await r.wait(2500);
await said(r, /app BANKS/, null, 'opened from the menu');
await r.key('DOWN'); await r.key('MENU'); await r.wait(300);
await said(r, /screen MAIN .* MR 0 /, null, 'MENU on bank 1: the main screen');

// ---- from a frequency
await r.key('VM'); await r.wait(300);
const vfo = /freq (\S+)/.exec(await r.state())[1];
await said(r, / VFO /, null, 'on a frequency');
await r.vm(); await r.key('2'); await r.wait(300);
await said(r, at(3), /app/, 'a bank chosen: on its channel');
await r.key('VM'); await r.wait(300);
await said(r, new RegExp(`freq ${vfo} .* VFO `), null, 'V/M: the frequency it was on');

// ---- a program
check((await r.cmd('caps')).some(l => / bank( |$)/.test(l)), '!caps has bank');
await said(r, / VFO /, null, 'on a frequency');
check(await r.go('b 2') === 'ok', 'go b 2'); await r.wait(300);
await said(r, at(3), null, 'on channels, in it');
await r.see('go', ['AWAY']);
for (const [n, why] of [['3', 'the bank is empty'], ['13', 'no such bank'], ['-1', 'no such bank'], ['99999', 'no such bank']]) {
  const e = await r.go('b ' + n);
  check(e.includes(why), `go b ${n}: ${e}`);
}
await said(r, at(3), null, 'nothing changed');
check(await r.scan() === '3 4', 'the scan is the bank\'s');
await r.stop();
await r.put('= PRESS', 'SCAN'); await r.key('EQ'); await r.wait(500);
check(await r.go('b 1') === 'ok', 'go b 1 in a scan'); await r.wait(300);
const s1 = await r.state(); await r.wait(900);
await said(r, new RegExp(` MR ${/ MR (\d+) /.exec(s1)?.[1]} `), null, 'the scan has ended');
check(await r.scan() === '1 2 3', 'and a new one is in bank 1');
await r.stop();
await r.go('x 41'); await r.wait(2500);
let e = await r.go('b 2');
check(e.includes('not on the main screen'), 'in an app: ' + e);
await r.home();
await r.go('a 1'); await r.go('m 1'); await r.go('b 4'); await r.go('a 0'); await r.wait(300);
check(await r.banks() === 'HOME, LOCAL', 'each side its own: ' + await r.banks());
for (const view of ['SCOPE VIEW', 'SINGLE VFO']) {     // one side shown: A's
  await r.put('VIEW', view); await r.wait(300);
  const n = view === 'SCOPE VIEW' ? 7 : 2, name = TABLE[n - 1][0];
  check(await r.go('b ' + n) === 'ok', `${view}: go b ${n}`); await r.wait(300);
  const b = await r.banks();
  check(b === name + ', LOCAL', 'A has it, B keeps its own: ' + b);
  await said(r, at(TABLE[n - 1][1][0]), null, 'and A is on its channel');
}

// ---- the new default, once
const save = async f => { await r.wait(4000); r.p.stdin.write(`EXT build/tmp/${f}\n`); await r.idle(5); r.end(); };
await r.put('V/M HOLD', 'CH TO VFO');
await save('bankuse_tovfo.bin');
const old = readFileSync('build/tmp/bankuse_tovfo.bin'), OWN = 0xA800 + 11 * 32, KEYS = 0xA800 + 8 * 32 + 6;
check(old[OWN] === 0x4C && old[OWN + 7] === 0x42 && old[KEYS + 5] === 17, 'the record: CH TO VFO, marked');
r = await start('bankuse_tovfo.bin');
check(await r.row('V/M HOLD') === 'CH TO VFO', 'chosen with this version: it stays: ' + await r.row('V/M HOLD'));
r.end();
old[OWN + 7] = 0;                                        // as the versions before left it
writeFileSync('build/tmp/bankuse_old.bin', old);
r = await start('bankuse_old.bin');
check(await r.row('V/M HOLD') === 'BANKS', 'saved with the default before: ' + await r.row('V/M HOLD'));
await r.put('SQUELCH', 4);
await save('bankuse_new.bin');
r = await start('bankuse_new.bin');
check(await r.row('V/M HOLD') === 'BANKS', 'and after a save: ' + await r.row('V/M HOLD'));
await r.put('V/M HOLD', 'CH TO VFO');
await save('bankuse_back.bin');
r = await start('bankuse_back.bin');
check(await r.row('V/M HOLD') === 'CH TO VFO', 'CH TO VFO chosen after that: ' + await r.row('V/M HOLD'));
await r.put('V/M HOLD', 'SCAN');
await save('bankuse_scan.bin');
const other = readFileSync('build/tmp/bankuse_scan.bin'); other[OWN + 7] = 0;
writeFileSync('build/tmp/bankuse_scan.bin', other);
r = await start('bankuse_scan.bin');
check(await r.row('V/M HOLD') === 'SCAN', 'a key set to something else before: it stays: ' + await r.row('V/M HOLD'));
r.end();
console.log(bad ? `bankuse_emu: ${bad} FAILED` : 'bankuse_emu: all passed');
process.exit(bad ? 1 : 0);
