// TEXT (DISPLAY/SOUND, src/ui/island_text.c ISL_Edge) in the built image in the emulator (emu/boot_chain.py --serve --lcd): the letters' edges.
//   SMOOTH is how a radio comes since 1.23, also one updated from 1.19 to 1.22 (which kept SHARP under another mark): the letters as they
//   were, the same picture to the pixel as a build before 1.19 (TEXT_OLD=its build folder). SHARP has fewer half-lit pixels on every
//   screen. The change shows at once, and it is kept.
//   node tests/textedge_emu.mjs          (TEXT_DIR=build/x: another build; TEXT_KEEP=folder: the pictures as hex)
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import { rmSync, writeFileSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { LineLink } from '../web/lib/remote.js';
import { readConf, readSection, readOptions, putSetting } from '../web/lib/settings.js';
import { PYTHON, ISA } from './python.mjs';

let bad = 0;
const check = (ok, what) => { bad += !ok; console.log((ok ? 'ok    ' : 'FAIL  ') + what); return ok; };
class Emu extends LineLink {
  constructor(dir, ext) {
    super();
    this.p = spawn(PYTHON, ['emu/boot_chain.py', '--isa', ISA, '--serve', '--lcd', ...(ext ? ['--ext', ext] : []), ...(dir ? ['--dir', dir] : [])], { stdio: ['pipe', 'pipe', 'inherit'] });
    createInterface({ input: this.p.stdout }).on('line', l => {
      if (l.startsWith('#lcd ')) { const x = l.split(' ')[2]; if (x !== 'same') this.last = x; } else if (l !== '.' && l[0] !== '#') this.gotText(l + '\n');
    });
  }
  async write(b) { this.p.stdin.write(new TextDecoder().decode(b).replace(/\r\n/, '\n') + '\n\n'); }
  cmd(c) { return super.cmd(c, 300000); }
  async up() { return Number(/up_ms (\d+)/.exec((await this.cmd('state'))[0])[1]); }
  async idle(n) { for (let i = 0; i < n; i++) await this.cmd('ping'); }
  async wait(ms) { const t = await this.up(); while (await this.up() - t < ms) await this.idle(10); }
  async key(k, ms = 70) { await this.cmd(`key ${k} ${ms}`); await this.wait(ms + 300); }
  async row(n) { for (const s of (await readConf(this)).sections) { const r = (await readSection(this, s.id)).find(x => x.name === n); if (r) return { ...r, section: s.name }; } return null; }
  async set(name, what) { const r = await this.row(name), o = await readOptions(this, r); return (await putSetting(this, r.id, o.indexOf(what))).value === what; }
  async shot(name) { await this.wait(400); this.p.stdin.write('LCD\n'); await this.idle(3); if (process.env.TEXT_KEEP) writeFileSync(join(process.env.TEXT_KEEP, name + '.hex'), this.last); return this.last; }
  async pages(name) {
    const out = {};
    for (const [n, ...keys] of [['main'], ['menu', 'MENU'], ['settings', '5'], ['back', 'EXIT', 'EXIT', 'EXIT']]) { for (const k of keys) await this.key(k); out[n] = await this.shot(`${name}-${n}`); }
    return out;
  }
  end() { this.p.stdin.write('QUIT\n'); this.p.kill(); }
}
const lines = h => h.match(/.{512}/g), below = h => lines(h).slice(15, 113).join('');       // without the status bar and the footer: the battery, and what counts
const gray = h => { let n = 0; for (const p of h.match(/.{4}/g)) { const v = parseInt(p, 16), r = v >> 11, g = v >> 5 & 63, b = v & 31, m = Math.max(r * 2, g, b * 2); if (m > 8 && m < 44) n++; } return n; };

const r = new Emu(process.env.TEXT_DIR);
await r.wait(2500);
const row = await r.row('TEXT');
check(row?.section === 'DISPLAY/SOUND' && row.value === 'SMOOTH', `TEXT is in ${row?.section}, and comes as ${row?.value}`);
const smooth = await r.pages('smooth');
await r.key('MENU');
const before = await r.shot('live-smooth');
check(await r.set('TEXT', 'SHARP'), 'SHARP');
const after = await r.shot('live-sharp');
check(before !== after && lines(before).filter((l, i) => l !== lines(after)[i]).length > 50, 'the open page changes at once, all of it');
await r.key('EXIT');
const sharp = await r.pages('sharp');
for (const n of ['main', 'menu', 'settings']) check(gray(sharp[n]) < gray(smooth[n]) * 0.85, `${n}: ${gray(sharp[n])} half-lit pixels, ${gray(smooth[n])} smoothed`);
if (process.env.TEXT_OLD) {
  const o = new Emu(process.env.TEXT_OLD);
  await o.wait(2500);
  const old = await o.pages('old');
  for (const n of ['main', 'menu', 'settings']) check(below(old[n]) === below(smooth[n]), `${n}: SMOOTH is the picture of the build before, to the pixel`);
  o.end();
}
const file = join(tmpdir(), `textedge-${process.pid}.bin`);
await r.wait(8000);
r.p.stdin.write(`EXT ${file}\n`);
await r.wait(200);
r.end();
const again = new Emu(process.env.TEXT_DIR, file);
await again.wait(2500);
check((await again.row('TEXT')).value === 'SHARP', 'switched off and on: SHARP is kept');
check(await again.set('TEXT', 'SMOOTH') && below((await again.pages('again')).main) === below(smooth.main), 'and SMOOTH again is what it was');
again.end();
rmSync(file, { force: true });
console.log(bad ? `${bad} FAILED` : 'textedge_emu: all ok');
process.exit(bad ? 1 : 0);
