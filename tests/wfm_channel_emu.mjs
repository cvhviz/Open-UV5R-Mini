// Memory channels in 87.5-108 MHz open in WFM (personal build, 2026-12-18), as tuning there in the VFO does: also from one
// broadcast channel to the next, where the VFO's rule (into the band from outside it) did not turn it on. A channel
// outside the band stays on its own width. A width chosen with * on a channel is that channel's from then on (W or N on a
// broadcast one: byte 18 bit 7 of its record). The FM receiver is emu/boot_chain.py's --fmplay stand-in.
//   node tests/wfm_channel_emu.mjs
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import { writeFileSync, mkdirSync, readFileSync } from 'node:fs';
import { LineLink } from '../web/lib/remote.js';
import { readConf, readSection, putSetting } from '../web/lib/settings.js';
import { PYTHON, ISA } from './python.mjs';

let bad = 0;
const check = (ok, what) => { bad += !ok; console.log((ok ? 'ok    ' : 'FAIL  ') + what); };
class Emu extends LineLink {
  constructor(ext) {
    super();
    this.menu = '';
    this.fm = [];
    this.p = spawn(PYTHON, ['emu/boot_chain.py', '--isa', ISA, '--serve', '--fmplay', '--ext', ext], { stdio: ['pipe', 'pipe', 'inherit'] });
    createInterface({ input: this.p.stdout }).on('line', l => {
      if (/OUTSIDE/.test(l)) check(false, l);
      else if (l.startsWith('#fm start ')) this.fm.push(Number(l.slice(10)));
      else if (l.startsWith('#menu ')) this.menu = l.slice(6);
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
  async home() { for (let i = 0; i < 5 && !(await this.state()).includes('screen MAIN'); i++) await this.key('EXIT'); }
  async put(n, v) {
    for (const s of (await readConf(this)).sections) {
      const row = (await readSection(this, s.id)).find(x => x.name === n);
      if (row) return putSetting(this, row.id, v);
    }
  }
  // BANDWIDTH, the fourth row of CHANNEL: WIDE, NARROW or BROADCAST (WFM)
  async width() {
    await this.key('MENU'); await this.key('MENU');
    for (let i = 0; i < 3; i++) await this.key('DOWN');
    const v = this.menu.split('|')[0];
    await this.home();
    return v;
  }
  async rec(n) {                                     // channel n's record (0-based), from the emulated flash
    this.p.stdin.write('EXT build/tmp/wfm_now.bin\n');
    await this.idle(3);
    return readFileSync('build/tmp/wfm_now.bin').subarray(32 * n, 32 * n + 32);
  }
  end() { this.p.stdin.write('QUIT\n'); this.p.kill(); }
}

// channels 1-3: two broadcast stations, then a 2 m one (records as zones_emu.mjs writes them)
const ext = Buffer.alloc(0x200000, 0xFF);
const bcd = v => Buffer.from([0, 1, 2, 3].map(i => { const two = Math.floor(v / 100 ** i) % 100; return (Math.floor(two / 10) << 4) | two % 10; }));
[[9810000, 'KISS'], [10150000, 'ROCK'], [14652000, 'CALL']].forEach(([f, name], n) => {
  const rec = Buffer.alloc(32, 0);
  bcd(f).copy(rec, 0); bcd(f).copy(rec, 4);
  rec.fill(0xFF, 8, 12); rec.fill(0xFF, 16, 20);
  rec.write(name, 20, 'latin1');
  rec.copy(ext, 32 * n);
});
mkdirSync('build/tmp', { recursive: true });
writeFileSync('build/tmp/wfm_ext.bin', ext);
const r = new Emu('build/tmp/wfm_ext.bin');
await r.cmd('ping');
await r.wait(3000);
await r.home();
await r.put('WATCH MODE', 1);                       // one side
if (!/ MR \d/.test(await r.state())) await r.key('VM');
await r.wait(500);
check(/ MR 0 /.test(await r.state()) && (await r.state()).includes('freq 98.100'), 'on channel 1, 98.1: ' + await r.state());
check(await r.width() === 'BROADCAST', 'channel 1 (98.1) opens in WFM');
await r.wait(1000);
check(r.fm.includes(9810000), 'the FM receiver started on 98.1: ' + r.fm.join(', '));
await r.key('UP');
await r.wait(500);
check((await r.state()).includes('freq 101.500'), 'channel 2: ' + await r.state());
check(await r.width() === 'BROADCAST', 'channel 2 (101.5), from a broadcast channel: WFM');
await r.key('UP');
await r.wait(500);
check((await r.state()).includes('freq 146.520'), 'channel 3: ' + await r.state());
check(await r.width() === 'WIDE', 'channel 3 (146.52): its own width, WIDE');
await r.key('UP');
await r.wait(500);
check(await r.width() === 'BROADCAST', 'back on channel 1 from 146.52: WFM');
await r.key('*');                                   // W/N: BROADCAST -> WIDE
check(await r.width() === 'WIDE', '* leaves WFM for WIDE on the channel');
let rec = await r.rec(0);
check((rec[18] & 0x80) !== 0 && (rec[15] & 0x40) === 0 && (0x5A ^ (rec[16] + rec[17] + rec[18])) % 256 === rec[19],
  'kept in channel 1: byte 18 bit 7 set, wide, the check byte right: ' + rec.subarray(15, 20).toString('hex'));
await r.key('UP'); await r.wait(500);
await r.key('DOWN'); await r.wait(500);
check(await r.width() === 'WIDE', 'loaded again from a broadcast channel: still WIDE');
await r.key('DOWN'); await r.wait(500);               // channel 3, 146.52
await r.key('*');                                   // WIDE -> NARROW on a 2 m channel
check(await r.width() === 'NARROW', 'channel 3: * gives NARROW');
check(((await r.rec(2))[15] & 0x40) !== 0, 'kept in channel 3 as narrow (stock byte 15 bit 6)');
await r.key('UP'); await r.wait(500);                // from 146.52 into the band: the VFO's rule does not override it
check(await r.width() === 'WIDE', 'channel 1 from 146.52: still WIDE, its own');
await r.key('DOWN'); await r.wait(500);
check(await r.width() === 'NARROW', 'channel 3 loaded again: NARROW');
await r.key('UP'); await r.wait(500);
await r.key('*'); await r.key('*');                 // channel 1: WIDE -> NARROW -> BROADCAST
check(await r.width() === 'BROADCAST', 'channel 1: * twice more, back to WFM');
rec = await r.rec(0);
check((rec[18] & 0x80) === 0, 'byte 18 bit 7 clear again: ' + rec.subarray(15, 20).toString('hex'));
await r.key('DOWN'); await r.wait(500);
await r.key('UP'); await r.wait(500);
check(await r.width() === 'BROADCAST', 'and WFM when loaded again');
r.end();
console.log(bad ? `${bad} failed` : 'all passed');
process.exit(bad ? 1 : 0);
