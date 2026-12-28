// The picture with the light out (Bandit 1.24; the user, 2026-12-28: the last screen ghosts once the light has faded).
// After the backlight's time the light fades out, and only then is the picture switched off (DISPOFF); a key shows the
// picture again (DISPON) before the light comes on, as the panel is white when lit with nothing shown. The emulator's
// --pins events: #pb (PB7 is the backlight) and #panel ms show 0/1.
//   node tests/ghost_emu.mjs
import { spawn } from 'node:child_process';
import { createInterface } from 'node:readline';
import { LineLink } from '../web/lib/remote.js';
import { readConf, readSection, readOptions, putSetting } from '../web/lib/settings.js';
import { PYTHON, ISA } from './python.mjs';

let bad = 0;
const check = (ok, what) => { bad += !ok; console.log((ok ? 'ok    ' : 'FAIL  ') + what); };

class Emu extends LineLink {
	constructor() {
		super();
		this.events = [];
		this.onEvent = e => {
			if (e.startsWith('pb ')) this.events.push(['light', (parseInt(e.slice(3), 16) >> 7 & 1)]);
			else if (/^panel \d+ show /.test(e)) this.events.push(['shown', Number(e.split(' ')[3])]);
		};
		this.p = spawn(PYTHON, ['emu/boot_chain.py', '--isa', ISA, '--serve', '--pins'], { stdio: ['pipe', 'pipe', 'inherit'] });
		createInterface({ input: this.p.stdout }).on('line', l => { if (l !== '.') this.gotText(l + '\n'); });
	}
	async write(b) { this.p.stdin.write(new TextDecoder().decode(b).replace(/\r\n/, '\n') + '\n\n'); }
	cmd(c) { return super.cmd(c, 300000); }
	async state() { return (await this.cmd('state'))[0]; }
	async up() { return Number(/up_ms (\d+)/.exec(await this.state())[1]); }
	async wait(ms) { const t = await this.up(); while (await this.up() - t < ms) for (let i = 0; i < 10; i++) await this.cmd('ping'); }
	async key(k, ms = 70) { await this.cmd(`key ${k} ${ms}`); await this.wait(ms + 200); }
	async set(n, what) {
		for (const s of (await readConf(this)).sections) {
			const r = (await readSection(this, s.id)).find(x => x.name === n);
			if (!r) continue;
			const got = await putSetting(this, r.id, (await readOptions(this, r)).indexOf(what));
			return check(got.value === what, `${n}: ${got.value}`);
		}
		check(false, `no setting ${n}`);
	}
	end() { this.p.stdin.write('QUIT\n'); this.p.kill(); }
}

const r = new Emu();
await r.cmd('ping');
await r.wait(1500);
const light = () => r.events.filter(e => e[0] === 'light').at(-1)?.[1];
const shown = () => r.events.filter(e => e[0] === 'shown').at(-1)?.[1] ?? 1;
check(light() === 1 && shown() === 1, 'at power-on the light is on and the picture shown');

await r.set('BACKLIGHT', '5S');
r.events = [];
await r.wait(7000);
check(light() === 0 && shown() === 0, `after the backlight's time: light ${light()}, picture ${shown()}`);
const off = r.events.findIndex(e => e[0] === 'light' && e[1] === 0), hid = r.events.findIndex(e => e[0] === 'shown' && e[1] === 0);
check(off >= 0 && hid > off, 'the picture goes after the light has gone, not before (no white flash, the fade is seen)');

r.events = [];
await r.key('UP');
check(light() === 1 && shown() === 1, `a key: light ${light()}, picture ${shown()}`);
const on = r.events.findIndex(e => e[0] === 'light' && e[1] === 1), back = r.events.findIndex(e => e[0] === 'shown' && e[1] === 1);
check(back >= 0 && back < on, 'the picture comes back before the light');

r.events = [];
await r.wait(7000);
check(light() === 0 && shown() === 0, 'and goes again the next time');
await r.key('UP');
await r.key('EXIT');
check(light() === 1 && shown() === 1, 'keys while it is lit leave it shown');

r.end();
console.log(bad ? `${bad} FAILED` : 'ALL OK');
process.exit(bad ? 1 : 0);
