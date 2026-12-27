// PTT-A and PTT-B on both hardware versions (src/app/app.c s_ptt_v10, src/driver/keyboard.c), in the built image in the
// emulator (emu/boot_chain.py --serve --calib --tones --hw V). Hardware V1.0 has the two buttons on each other's pins:
// what is pressed here is a pin (PA4 or PA12), and what counts is the side that transmits.
//   the record names V1.7: PA4 is PTT-A; V1.0: PA4 is PTT-B; no record: as V1.7, until SWAP PTT is ON;
//   SWAP PTT ON turns V1.0 round too; the setting is there after the radio was switched off and on
//   node tests/swapptt_emu.mjs          (SWAPPTT_DIR=build/x: another build)
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import { rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { LineLink } from '../web/lib/remote.js';
import { readConf, readSection, readOptions, putSetting } from '../web/lib/settings.js';
import { PYTHON, ISA } from './python.mjs';

let bad = 0;
const check = (ok, what) => { bad += !ok; console.log((ok ? 'ok    ' : 'FAIL  ') + what); return ok; };
class Emu extends LineLink {
  constructor(hw, ext) {
    super();
    this.tx = 0;
    this.texts = [];
    this.p = spawn(PYTHON, ['emu/boot_chain.py', '--isa', ISA, '--serve', '--calib', '--tones', '--texts', ...(hw ? ['--hw', hw] : []), ...(ext ? ['--ext', ext] : []),
                           ...(process.env.SWAPPTT_DIR ? ['--dir', process.env.SWAPPTT_DIR] : [])], { stdio: ['pipe', 'pipe', 'inherit'] });
    createInterface({ input: this.p.stdout }).on('line', l => {
      if (l === '.') return;
      if (l.startsWith('#tone ')) { const w = l.split(' '); if (w[2] === '30' && w[3] === 'C1FE') this.tx = Number(w[4]) / 1e5; }
      else if (l.startsWith('#text ')) this.texts.push(l.slice(6).split(' ').slice(2).join(' '));
      else if (!l.startsWith('#')) this.gotText(l + '\n');
    });
  }
  async write(b) { this.p.stdin.write(new TextDecoder().decode(b).replace(/\r\n/, '\n') + '\n\n'); }
  cmd(c) { return super.cmd(c, 300000); }
  async state() { return (await this.cmd('state'))[0]; }
  async up() { return Number(/up_ms (\d+)/.exec(await this.state())[1]); }
  async idle(n) { for (let i = 0; i < n; i++) await this.cmd('ping'); }
  async wait(ms) { const t = await this.up(); while (await this.up() - t < ms) await this.idle(10); }
  async key(k, ms = 70) { await this.cmd(`key ${k} ${ms}`); await this.wait(ms + 200); }
  async row(n) { for (const s of (await readConf(this)).sections) { const r = (await readSection(this, s.id)).find(x => x.name === n); if (r) return { ...r, section: s.name }; } return null; }
  async set(name, what) {
    const r = await this.row(name), o = await readOptions(this, r);
    return (await putSetting(this, r.id, o.indexOf(what))).value === what;
  }
  // the pin held low for ms: the side that transmitted, '' for none
  async ptt(pin, ms = 400) {
    this.tx = 0;
    this.p.stdin.write(`PTT ${pin} ${ms}\n`);
    await this.idle(50);
    await this.wait(ms + 500);
    return this.tx ? this.tx > 400 ? 'B' : 'A' : 'none';          // by its frequency (145.520 and 446.000): no PTT changes the side in use
  }
  end() { this.p.stdin.write('QUIT\n'); this.p.kill(); }
}
for (const [hw, swap, a] of [['1.7', 'OFF', 'A'], ['1.0', 'OFF', 'B'], ['', 'OFF', 'A'], ['', 'ON', 'B'], ['1.0', 'ON', 'A']]) {
  const r = new Emu(hw);
  await r.wait(1000);
  await r.key('AB');                                         // side B elsewhere: the frequency tells the sides apart
  for (const c of '446000') await r.key(c);
  await r.wait(1700);
  await r.key('AB');
  if (swap === 'ON') check(await r.set('SWAP PTT', 'ON'), 'SWAP PTT ON');
  if (!hw && swap === 'ON') check(await r.set('BRIGHTNESS', '50%') , 'BRIGHTNESS set');
  await r.wait(300);
  const got = [await r.ptt('a'), await r.ptt('b'), await r.ptt('a')], b = a === 'A' ? 'B' : 'A';
  check(got.join() === [a, b, a].join(), `${hw ? 'hardware V' + hw : 'no record'}, SWAP PTT ${swap}: PA4, PA12, PA4 transmit on ${got}`);
  if (!hw && swap === 'OFF') { const row = await r.row('SWAP PTT'); check(row?.section === 'SYSTEM' && row.value === 'OFF', `SWAP PTT is in ${row?.section}, ${row?.value}`); }
  if (!hw && swap === 'ON') {
    const file = join(tmpdir(), `swapptt-${process.pid}.bin`);
    await r.wait(3000);
    r.p.stdin.write(`EXT ${file}\n`);
    await r.wait(200);
    r.end();
    const again = new Emu(hw, file);
    await again.wait(1000);
    const kept = (await again.row('SWAP PTT')).value, light = (await again.row('BRIGHTNESS')).value, side = await again.ptt('a');
    check(kept === 'ON' && side === 'B' && light === '50%', `switched off and on: SWAP PTT ${kept}, PA4 transmits on ${side}, BRIGHTNESS (the same byte) ${light}`);
    again.end();
    rmSync(file, { force: true });
    continue;
  }
  r.end();
}
console.log(bad ? bad + ' FAILED' : 'ALL OK');
process.exit(bad ? 1 : 0);
