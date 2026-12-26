// The question of UPDATE ("AVAILABLE", src/app/updater.c) in the emulator, answered on the radio's own keys: EXIT is no and MENU
// yes, for a short press and a longer one, and a key pressed over the link is neither. From 2026-12-23, when EXIT held became
// the key help, EXIT came when it was let go, and UPDATE takes only a key that is down: it was not heard at all.
//   node tests/updexit_emu.mjs
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import { LineLink } from '../web/lib/remote.js';
import { PYTHON, ISA } from './python.mjs';

let bad = 0;
const check = (ok, what) => { bad += !ok; console.log((ok ? 'ok    ' : 'FAIL  ') + what); };
class Emu extends LineLink {
  constructor() {
    super();
    this.p = spawn(PYTHON, ['emu/boot_chain.py', '--isa', ISA, '--serve', '--calib'], { stdio: ['pipe', 'pipe', 'inherit'] });
    createInterface({ input: this.p.stdout }).on('line', l => { if (l !== '.' && l[0] !== '#') this.gotText(l + '\n'); });
  }
  async write(b) { this.p.stdin.write(new TextDecoder().decode(b).replace(/\r\n/, '\n') + '\n\n'); }
  cmd(c) { return super.cmd(c, 300000); }
  async up() { return Number(/up_ms (\d+)/.exec((await this.cmd('state'))[0])[1]); }
  async wait(ms) { const t = await this.up(); while (await this.up() - t < ms) for (let i = 0; i < 10; i++) await this.cmd('ping'); }
}
const r = new Emu(), MENU = 5, EXIT = 8;
await r.wait(3000);
for (const [what, press, want] of [
  ['EXIT, a short press', `KEY ${EXIT} 80`, 'no'], ['EXIT, 300 ms', `KEY ${EXIT} 300`, 'no'], ['MENU, a short press', `KEY ${MENU} 80`, 'go'],
  ['EXIT over the link', '!key EXIT 80', 'ask'], ['MENU over the link', '!key MENU 80', 'ask'],
]) {
  await r.cmd('up bye');
  await r.wait(300);
  await r.cmd('up ask 0 1 TEST');
  await r.wait(600);
  if (press[0] === '!') await r.cmd(press.slice(1)); else r.p.stdin.write(press + '\n');
  await r.wait(900);
  const now = (await r.cmd('up state')).join();
  check(now === 'up ' + want, `${what}: ${now}`);
}
r.p.stdin.write('QUIT\n');
r.p.kill();
console.log(bad ? `${bad} failed` : 'all right');
process.exit(bad ? 1 : 0);
