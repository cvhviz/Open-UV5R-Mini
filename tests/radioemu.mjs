// The built image in the emulator as a test drives it, and made-up channels and banks for its external flash. For the
// tests that need a radio with things in it (tests/otherside_emu.mjs).
import { spawn } from 'node:child_process';
import { writeFileSync, readFileSync } from 'node:fs';
import { createInterface } from 'node:readline';
import { LineLink } from '../web/lib/remote.js';
import * as S from '../web/lib/settings.js';
import { PYTHON, ISA } from './python.mjs';

export let bad = 0;
export const check = (ok, what) => { bad += !ok; console.log((ok ? 'ok    ' : 'FAIL  ') + what); return ok; };
export class Emu extends LineLink {
  constructor(ext, args = []) {
    super();
    this.events = [];
    this.lcd = null;
    this.p = spawn(PYTHON, ['emu/boot_chain.py', '--isa', ISA, '--serve', '--calib', '--tones', ...(ext ? ['--ext', ext] : []), ...args],
                   { stdio: ['pipe', 'pipe', 'inherit'] });
    createInterface({ input: this.p.stdout }).on('line', l => {
      if (/OUTSIDE/.test(l)) check(false, l);
      if (l.startsWith('#txlcd ')) { if (!l.endsWith(' same')) this.txlcd = l.split(' ').pop(); this.events.push(l.slice(0, 40)); } else if (l.startsWith('#lcd ') || l.startsWith('#txlcd ')) { if (!l.endsWith(' same')) this.lcd = l.split(' ').pop(); this.lcdn = (this.lcdn || 0) + 1; this.events.push(l.slice(0, 40)); }
      else if (l !== '.' && l[0] === '#') this.events.push(l);
      else if (l !== '.') this.gotText(l + '\n');
    });
  }
  async write(b) { this.p.stdin.write(new TextDecoder().decode(b).replace(/\r\n/, '\n') + '\n\n'); }
  line(t) { this.p.stdin.write(t + '\n'); }
  cmd(c) { return super.cmd(c, 300000); }
  async state() { return (await this.cmd('state'))[0]; }
  async up() { return Number(/up_ms (\d+)/.exec(await this.state())[1]); }
  async idle(n) { for (let i = 0; i < n; i++) await this.cmd('ping'); }
  async wait(ms) { const t = await this.up(); while (await this.up() - t < ms) await this.idle(5); }
  async key(k, ms = 70) { await this.cmd(`key ${k} ${ms}`); await this.wait(ms + 150); }
  async home() { for (let i = 0; i < 5 && !(await this.state()).includes('screen MAIN'); i++) await this.key('EXIT'); }
  async row(n) { for (const s of (await S.readConf(this)).sections) { const r = (await S.readSection(this, s.id)).find(x => x.name === n); if (r) return r; } return null; }
  async rows() { const o = []; for (const s of (await S.readConf(this)).sections) for (const r of await S.readSection(this, s.id)) o.push(`${s.name}: ${r.name} = ${r.value}`); return o; }
  async set(name, what) {
    const r = await this.row(name);
    if (!r) throw new Error('no row ' + name);
    const o = await S.readOptions(this, r);
    if (o.indexOf(what) < 0) throw new Error(`${name}: no ${what} in ${o}`);
    return (await S.putSetting(this, r.id, o.indexOf(what))).value;
  }
  async go(l, n) { try { return await this.cmd(`go ${l} ${n}`); } catch (e) { return 'ERR ' + e.message; } }
  async ext(f) { this.p.stdin.write(`EXT ${f}\n`); await this.idle(5); return readFileSync(f); }
  async png(f) {                               // the display to a ppm
    const n = this.lcdn || 0; this.line('LCD'); await this.idle(3);
    while ((this.lcdn || 0) === n) await this.idle(2);
    writeLcd(this.lcd, f);
  }
  end() { this.p.stdin.write('QUIT\n'); this.p.kill(); }
}
export function writeLcd(hex, f) {
  const b = Buffer.from(hex, 'hex'), Z = 3, o = Buffer.alloc(128 * Z * 128 * Z * 3);
  for (let y = 0; y < 128 * Z; y++) for (let x = 0; x < 128 * Z; x++) {
    const v = b.readUInt16BE(((y / Z | 0) * 128 + (x / Z | 0)) * 2), i = (y * 128 * Z + x) * 3;
    o[i] = (v >> 11) * 255 / 31; o[i + 1] = (v >> 5 & 63) * 255 / 63; o[i + 2] = (v & 31) * 255 / 31;
  }
  writeFileSync(f, Buffer.concat([Buffer.from(`P6 ${128 * Z} ${128 * Z} 255\n`), o]));
}
const bcd = f => { const s = String(f).padStart(8, '0'); return Buffer.from([6, 4, 2, 0].map(i => parseInt(s.slice(i, i + 2), 16))); };
export function chan(rx, tx, name, { low = 0, sq = 3, step = 4, mod = 0, scan = 1, ext = true } = {}) {
  const r = Buffer.alloc(32);
  bcd(rx).copy(r, 0);
  if (tx) bcd(tx).copy(r, 4); else r.fill(0xFF, 4, 8);
  r[14] = low; r[15] = scan ? 4 : 0;
  if (ext) { r[17] = mod | step << 4; r[18] = sq; r[19] = 0x5A ^ (r[16] + r[17] + r[18] & 255); }
  r.write(name, 20, 'latin1');
  return r;
}
export function dec(r) {
  const f = o => r.readUInt32LE(o) === 0xFFFFFFFF ? 0 : Number(r.readUInt32LE(o).toString(16));
  return { rx: f(0), tx: f(4), low: r[14] & 3, narrow: r[15] >> 6 & 1, mod: r[17] & 3, step: r[17] >> 4, sq: r[18] & 15, name: r.slice(20).toString('latin1').replace(/[\0\xff]+$/, '') };
}
const crc = (c, b) => { for (const x of b) { c ^= x << 8; for (let i = 0; i < 8; i++) c = c & 0x8000 ? (c << 1 ^ 0x1021) & 0xFFFF : c << 1 & 0xFFFF; } return c; };
export function image(chans, zones = []) {      // chans: {n(0-based): record}; zones: [name, [n...]]
  const e = Buffer.alloc(0x200000, 0xFF);
  for (const [n, r] of Object.entries(chans)) r.copy(e, Number(n) * 32);
  if (zones.length) {
    e.fill(0, 0xC000, 0xD000);
    e.write('MMZ1', 0xC000); e[0xC004] = 1; e[0xC005] = zones.length; e.writeUInt16LE(999, 0xC008);
    zones.forEach(([nm, l], z) => {
      e.write(nm, 0xC200 + 16 * z); e.writeUInt16LE(l.length, 0xC200 + 16 * z + 12);
      for (const n of l) e[0xC400 + 128 * z + (n >> 3)] |= 1 << (n & 7);
    });
    let c = crc(0, e.subarray(0xC000, 0xC03E));
    c = crc(c, e.subarray(0xC200, 0xC200 + 16 * zones.length));
    c = crc(c, e.subarray(0xC400, 0xC400 + 128 * zones.length));
    e.writeUInt16LE(c, 0xC03E);
  }
  return e;
}
