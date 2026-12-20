// The VFOs kept over power-off in the built image in the emulator, starting from an external flash with no VFO log
// (all 0xFF): the frequency typed is there after a restart (before 2026-12-20 the VFOs were never written once the
// log did not read), and POWER OFF (receive only) set on a VFO is still OFF after a restart, HIGH again after that.
//   node tests/vfosave_emu.mjs
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import { mkdirSync, readFileSync } from 'node:fs';
import { LineLink } from '../web/lib/remote.js';
import { readConf, readSection, putSetting } from '../web/lib/settings.js';
import { decodeVfo } from '../web/lib/cps.js';
import { PYTHON, ISA } from './python.mjs';

let bad = 0;
const check = (ok, what) => { bad += !ok; console.log((ok ? 'ok    ' : 'FAIL  ') + what); };
const FILE = 'build/tmp/vfosave_ext.bin';
mkdirSync('build/tmp', { recursive: true });

class Emu extends LineLink {
  constructor(ext) {
    super();
    this.p = spawn(PYTHON, ['emu/boot_chain.py', '--isa', ISA, '--serve', ...(ext ? ['--ext', ext] : [])], { stdio: ['pipe', 'pipe', 'inherit'] });
    createInterface({ input: this.p.stdout }).on('line', l => {
      if (l.startsWith('EXT WRITE OUTSIDE')) check(false, l);
      else if (l !== '.' && l[0] !== '#') this.gotText(l + '\n');
    });
  }
  async write(b) { this.p.stdin.write(new TextDecoder().decode(b).replace(/\r\n/, '\n') + '\n\n'); }
  cmd(c) { return super.cmd(c, 300000); }
  async state() { return (await this.cmd('state'))[0]; }
  async up() { return Number(/up_ms (\d+)/.exec(await this.state())[1]); }
  async idle(n) { for (let i = 0; i < n; i++) await this.cmd('ping'); }
  async wait(ms) { const t = await this.up(); while (await this.up() - t < ms) await this.idle(10); }
  async key(k, ms = 70) { await this.cmd(`key ${k} ${ms}`); await this.wait(ms + 300); }
  async freq() { return /freq (\S+)/.exec(await this.state())[1]; }
  // with two sides watched the receiver is on each in turn: looked at for a while
  async sees(f) { for (let i = 0; i < 40; i++) { if (await this.freq() === f) return true; await this.wait(100); } return false; }
  async row(name) {
    for (const s of (await readConf(this)).sections) for (const x of await readSection(this, s.id)) if (x.name === name) return x;
  }
  async save(f) { await this.wait(8000); this.p.stdin.write(`EXT ${f}\n`); await this.idle(5); }
  end() { this.p.stdin.write('QUIT\n'); this.p.kill(); }
}

// the VFO log's current slot in a saved flash: the first header bit still set names it (src/store/settings.h)
function vfoSlot(file) {
  const ext = readFileSync(file);
  let i = 0;
  while (i < 64 && !(ext[0x8000 + (i >> 3)] >> (i & 7) & 1)) i++;
  return { i, rec: ext.subarray(0x8010 + i * 0x42, 0x8010 + i * 0x42 + 0x42) };
}

const r = new Emu();
await r.cmd('ping');
check(await r.freq() === '145.520', 'no VFO log: the VFO starts on 145.520');
for (const c of '446000') await r.key(c);
await r.wait(1700);
check(await r.sees('446.000'), 'A typed to 446.000');
const power = await r.row('TX POWER');
check(!!power, 'the settings list has TX POWER');
check((await putSetting(r, power.id, 2)).value === 'OFF', 'TX POWER set to OFF on the VFO');
await r.save(FILE);
r.end();
{
  const { i, rec } = vfoSlot(FILE);
  const a = decodeVfo(rec.subarray(0, 32)), b = decodeVfo(rec.subarray(32, 64));
  check(i >= 1 && a && a.freq === 44600000, `the VFO log was written though none was read: slot ${i}, A ${a && a.freq}`);
  check(b && b.freq === 14552000, `and B has a frequency too (${b && b.freq})`);
  check(a && a.rxOnly && (rec[31] & 0xF0) === 0xB0 && b && !b.rxOnly, `A's byte 31 says receive only (${rec[31].toString(16)}), B's not (${rec[63].toString(16)})`);
}

const t = new Emu(FILE);
await t.cmd('ping');
check(await t.sees('446.000'), 'after a restart: 446.000 again');
check((await t.row('TX POWER')).value === 'OFF', 'and TX POWER is still OFF');
check((await putSetting(t, (await t.row('TX POWER')).id, 0)).value === 'HIGH', 'TX POWER set to HIGH');
await t.save(FILE);
t.end();
check(!decodeVfo(vfoSlot(FILE).rec.subarray(0, 32)).rxOnly, 'the record no longer says receive only');

const u = new Emu(FILE);
await u.cmd('ping');
check((await u.row('TX POWER')).value === 'HIGH' && await u.sees('446.000'), 'after another restart: HIGH, on 446.000');
u.end();

console.log(bad ? `vfosave_emu: ${bad} FAILED` : 'vfosave_emu: all passed');
process.exit(bad ? 1 : 0);
