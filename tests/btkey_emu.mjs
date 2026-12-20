// BLUETOOTH changed with the keys, in the built image in the emulator: the row shows the new value at once, the
// controller starts only once the keys have been let go for a while (its start stops the loop that reads them), and
// UP or DOWN held on the row does not start and stop it ten times a second.
//   node tests/btkey_emu.mjs
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import { LineLink } from '../web/lib/remote.js';
import { readConf, readSection } from '../web/lib/settings.js';
import { PYTHON, ISA } from './python.mjs';

let bad = 0;
const check = (ok, what) => { bad += !ok; console.log((ok ? 'ok    ' : 'FAIL  ') + what); return ok; };
class Emu extends LineLink {
  constructor() {
    super();
    this.bt = [];
    this.p = spawn(PYTHON, ['emu/boot_chain.py', '--isa', ISA, '--serve', '--bt', '--calib'], { stdio: ['pipe', 'pipe', 'inherit'] });
    createInterface({ input: this.p.stdout }).on('line', l => {
      if (l.startsWith('#bt ')) this.bt.push(+l.slice(4));
      else if (l !== '.' && l[0] !== '#') this.gotText(l + '\n');
    });
  }
  async write(b) { this.p.stdin.write(new TextDecoder().decode(b).replace(/\r\n/, '\n') + '\n\n'); }
  cmd(c) { return super.cmd(c, 300000); }
  async state() { return (await this.cmd('state'))[0]; }
  async up() { return Number(/up_ms (\d+)/.exec(await this.state())[1]); }
  async wait(ms) { const t = await this.up(); while (await this.up() - t < ms) for (let i = 0; i < 5; i++) await this.cmd('ping'); }
  async key(k, ms = 70) { await this.cmd(`key ${k} ${ms}`); await this.wait(ms + 150); }
  async value() {
    for (const s of (await readConf(this)).sections) for (const x of await readSection(this, s.id)) if (x.name === 'BLUETOOTH') return x.value;
  }
  end() { this.p.stdin.write('QUIT\n'); this.p.kill(); }
}
const r = new Emu();
await r.cmd('ping');
check(await r.value() === 'OFF' && !r.bt.length, 'BLUETOOTH is OFF at first');

// MENU, the BLUETOOTH section (the sixth), its BLUETOOTH row, MENU to change it
await r.key('MENU');
for (let i = 0; i < 5; i++) await r.key('DOWN');
await r.key('MENU');
await r.key('MENU');
let t = await r.up();
await r.cmd('key UP 70');
await r.wait(150);
check(!r.bt.length, `UP: the controller has not started ${await r.up() - t} ms on: ${r.bt}`);
await r.cmd('key MENU 70');                 // taken while it waits, and the wait starts again
await r.wait(150);
check(!r.bt.length, `nor with MENU pressed right after, ${await r.up() - t} ms on: ${r.bt}`);
await r.wait(900);
check(r.bt.join() === '1', 'it starts once the keys are let go: ' + r.bt);
check(await r.value() === 'ON', 'and the row says ON (the value was not put back while it waited)');

// DOWN held: the value goes back and forth ten times a second, the controller follows once at the end
await r.key('MENU');
const n = r.bt.length;
await r.cmd('key DOWN 2000');
await r.wait(1900);
check(r.bt.length === n, 'DOWN held: nothing starts or stops meanwhile: ' + r.bt);
await r.wait(1200);
const v = await r.value();
check(r.bt.length <= n + 1 && r.bt.at(-1) === (v === 'ON' ? 1 : 0), `let go: the controller is as the row says (${v}): ${r.bt}`);

// PTT is a key too: pressed before the wait is over, nothing starts or stops until it has been let go (the start
// stops the loop, and with it the time-out timer and PTT's release, in the middle of the transmission)
const m = r.bt.length;
t = await r.up();
await r.cmd('key UP 70');
await r.wait(60);
const at = await r.up() - t;
r.p.stdin.write('PTT a 1500\n');
await r.wait(1200);
check(at < 400 && r.bt.length === m, `PTT ${at} ms after UP, held: nothing starts or stops meanwhile: ${r.bt}`);
await r.wait(1500);
const w = await r.value();
check(r.bt.length === m + 1 && r.bt.at(-1) === (w === 'ON' ? 1 : 0), `PTT let go: the controller is as the row says (${w}): ${r.bt}`);
await r.key('EXIT');
r.end();
console.log(bad ? `btkey_emu: ${bad} FAILED` : 'btkey_emu: all passed');
process.exit(bad ? 1 : 0);
