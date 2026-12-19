// Zones written on the radio (personal build): the CHANNEL menu's CH ZONES puts the channel in a zone and takes it out,
// and ZONES+ 2.2 (../apps/zones-plus, or ZONES_APP) adds a zone with a typed name, deletes one with its channels left as
// they are, and undoes. The table is read back from the emulated flash after each step and checked as the radio's
// ZONES_Check does.   node tests/zones_emu.mjs   (needs build/site/toolchain)
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import { readFileSync } from 'node:fs';
import { LineLink } from '../web/lib/remote.js';
import { readConf, readSection, readOptions, putSetting } from '../web/lib/settings.js';
import { buildCode, extImage } from './userbuild.mjs';
import { codeOf } from '../web/lib/ours.js';
import { PYTHON, ISA } from './python.mjs';

let bad = 0;
const check = (ok, what) => { bad += !ok; console.log((ok ? 'ok    ' : 'FAIL  ') + what); };
class Emu extends LineLink {
  constructor(ext) {
    super();
    this.menu = '';
    this.p = spawn(PYTHON, ['emu/boot_chain.py', '--isa', ISA, '--serve', '--ext', ext], { stdio: ['pipe', 'pipe', 'inherit'] });
    createInterface({ input: this.p.stdout }).on('line', l => {
      if (/OUTSIDE/.test(l)) check(false, l);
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
  async put(n, v) {                                    // a setting by name, to an option by its index or its text
    for (const s of (await readConf(this)).sections) {
      const row = (await readSection(this, s.id)).find(x => x.name === n);
      if (!row) continue;
      const i = typeof v === 'number' ? v : (await readOptions(this, row)).indexOf(v);
      if (i < 0) throw new Error(`${n}: no ${v}`);
      return putSetting(this, row.id, i);
    }
  }
  async flash() {                                       // the external flash as it is now
    this.p.stdin.write('EXT build/tmp/zones_now.bin\n');
    await this.idle(3);
    return readFileSync('build/tmp/zones_now.bin');
  }
  end() { this.p.stdin.write('QUIT\n'); this.p.kill(); }
}

const crc16 = (b, crc = 0) => { for (const x of b) { crc ^= x << 8; for (let i = 0; i < 8; i++) crc = (crc & 0x8000 ? crc << 1 ^ 0x1021 : crc << 1) & 0xFFFF; } return crc; };
// the table as ZONES_Check reads it: [{ name, members }] or null when it fails a check
function zones(f) {
  const t = f.subarray(0xC000, 0xD000), n = t[5];
  if (t.toString('latin1', 0, 4) !== 'MMZ1' || t[4] !== 1 || n > 24 || t[6] || t.readUInt16LE(8) !== 999) return null;
  const names = t.subarray(0x200, 0x200 + 16 * n), bits = t.subarray(0x400, 0x400 + 128 * n);
  if (crc16(Buffer.concat([t.subarray(0, 62), names, bits])) !== t.readUInt16LE(62)) return null;
  return [...Array(n).keys()].map(z => ({
    name: names.toString('latin1', 16 * z, 16 * z + 12).replace(/\0+$/, ''),
    count: names.readUInt16LE(16 * z + 12),
    members: [...Array(999).keys()].filter(c => bits[128 * z + (c >> 3)] >> (c & 7) & 1),
  }));
}
const show = z => z ? z.map(x => `${x.name}[${x.members}]`).join(' ') : 'no table';

// three channels and two zones: HOME has channel 1 (0-based 0), CITY channel 2
const ext = Buffer.alloc(0x200000, 0xFF);
const bcd = v => Buffer.from([0, 1, 2, 3].map(i => { const two = Math.floor(v / 100 ** i) % 100; return (Math.floor(two / 10) << 4) | two % 10; }));
[[14525000, 'ONE'], [14652000, 'TWO'], [14700000, 'THREE']].forEach(([f, name], n) => {
  const rec = Buffer.alloc(32, 0);
  bcd(f).copy(rec, 0); bcd(f).copy(rec, 4);
  rec.fill(0xFF, 8, 12); rec.fill(0xFF, 16, 20);
  rec.write(name, 20, 'latin1');
  rec.copy(ext, 32 * n);
});
{
  const t = Buffer.alloc(0x1000, 0);
  t.write('MMZ1', 0, 'latin1'); t[4] = 1; t[5] = 2; t.writeUInt16LE(999, 8);
  [['HOME', [0]], ['CITY', [1]]].forEach(([name, m], z) => {
    t.write(name, 0x200 + 16 * z, 'latin1'); t.writeUInt16LE(m.length, 0x200 + 16 * z + 12);
    for (const c of m) t[0x400 + 128 * z + (c >> 3)] |= 1 << (c & 7);
  });
  t.writeUInt16LE(crc16(Buffer.concat([t.subarray(0, 62), t.subarray(0x200, 0x220), t.subarray(0x400, 0x500)])), 62);
  t.copy(ext, 0xC000);
}
const dir = process.env.ZONES_APP || '../apps/zones-plus';
const manifest = JSON.parse(readFileSync(`${dir}/manifest.json`, 'utf8'));
const app = await buildCode(codeOf({ manifest, code: readFileSync(`${dir}/${manifest.source}`, 'utf8') }));
check(app && app.name === 'ZONES+', `ZONES+ ${manifest.version} builds: ${app.size} bytes`);
const r = new Emu(extImage([app], 'build/tmp/zones_ext.bin', ext, true));
await r.cmd('ping');
await r.wait(3000);
await r.home();
await r.put('WATCH MODE', 1);                       // one side
check(show(zones(await r.flash())) === 'HOME[0] CITY[1]', 'the table to start with: ' + show(zones(await r.flash())));
if (!/ MR \d/.test(await r.state())) await r.key('VM');  // channel mode ("MR 0": channel 1, 0-based)
await r.wait(500);
check(/ MR 0 /.test(await r.state()) && (await r.state()).includes('freq 145.250'), 'on channel 1: ' + await r.state());

// ---- CH ZONES in the CHANNEL menu, on channel 1 (in HOME)
await r.key('MENU');                                  // the first page
await r.key('MENU');                                  // CHANNEL
for (const k of '13') await r.key(k);                 // its 13th item
await r.wait(300);
console.log('menu: ' + r.menu);
check(r.menu.includes('IN 1 OF 2'), 'CH ZONES: channel 1 is in 1 zone of 2: ' + r.menu);
await r.key('MENU');                                  // choose a zone
check(r.menu.includes('HOME IN'), 'choosing: HOME, and the channel is in it: ' + r.menu);
await r.key('DOWN');
check(r.menu.includes('CITY OUT'), 'DOWN: CITY, not in it: ' + r.menu);
await r.key('MENU');                                  // into CITY
await r.wait(500);
check(r.menu.includes('CITY IN'), 'MENU puts it in CITY: ' + r.menu);
check(show(zones(await r.flash())) === 'HOME[0] CITY[0,1]', 'the table: ' + show(zones(await r.flash())));
check(zones(await r.flash())?.[1].count === 2, 'with its member count');
await r.key('UP');
await r.key('MENU');                                  // out of HOME
await r.wait(500);
check(show(zones(await r.flash())) === 'HOME[] CITY[0,1]', 'MENU on HOME takes it out: ' + show(zones(await r.flash())));
await r.key('EXIT');
check(r.menu.includes('IN 1 OF 2'), 'EXIT: in 1 zone of 2: ' + r.menu);
const chans = (await r.flash()).subarray(0, 999 * 32);

// ---- ZONES+: add a zone named on the keypad, delete one, undo
await r.home();
check((await r.put('= PRESS', 'ZONES+'))?.value === 'ZONES+', '= PRESS opens ZONES+');
await r.key('EQ');
await r.wait(2500);                                   // it reads the channels first
check((await r.state()).includes('app ZONES+'), 'ZONES+ opens: ' + await r.state());
await r.key('*');                                     // the actions: ADD A ZONE first
await r.key('MENU');
await r.key('6');                                     // M
await r.wait(1200);
for (const k of '777') await r.key(k);                // R
await r.wait(1200);
for (const k of '33') await r.key(k);                 // E
await r.key('MENU');                                  // saved
await r.wait(800);
let z = zones(await r.flash());
check(show(z) === 'HOME[] CITY[0,1] MRE[]', 'a zone added, named MRE, empty: ' + show(z));
await r.key('UP');                                    // from MRE to CITY
await r.key('*');
await r.key('DOWN'); await r.key('DOWN');             // ADD, RENAME, DELETE
await r.key('MENU');                                  // asks
check(show(zones(await r.flash())) === show(z), 'DELETE asks first: nothing written yet');
await r.key('MENU');                                  // yes
await r.wait(800);
z = zones(await r.flash());
check(show(z) === 'HOME[] MRE[]', 'CITY deleted, MRE moved up: ' + show(z));
check((await r.flash()).subarray(0, 999 * 32).equals(chans), 'the channels are as they were');
await r.key('*');
for (let i = 0; i < 3; i++) await r.key('DOWN');      // ADD, RENAME, DELETE, UNDO
await r.key('MENU');
await r.wait(800);
check(show(zones(await r.flash())) === 'HOME[] CITY[0,1] MRE[]', 'UNDO puts CITY back: ' + show(zones(await r.flash())));
await r.key('EXIT');
await r.wait(400);
check((await r.state()).includes('screen MAIN'), 'EXIT leaves');
r.end();
console.log(bad ? `zones_emu: ${bad} FAILED` : 'zones_emu: all passed');
process.exit(bad ? 1 : 0);
