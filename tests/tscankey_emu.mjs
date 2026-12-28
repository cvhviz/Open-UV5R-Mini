// TONE SCAN as a BUTTON MAP action (Bandit 1.24, as Sean's 534eac1): offered for the keys, and on = it opens the tone
// scan screen, as the menu's link does; EXIT comes back to the main screen.
//   node tests/tscankey_emu.mjs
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
await r.set('= PRESS', 'TONE SCAN');
await r.key('EQ');
await r.wait(800);
let s = await r.state();
check(/screen (TSCAN|COPY)/.test(s), `= opens the tone scan: ${s}`);
await r.key('EXIT');
await r.wait(500);
s = await r.state();
check(s.includes('screen MAIN'), `EXIT comes back: ${s}`);
await r.set('= PRESS', 'SCAN');
r.end();
console.log(bad ? `${bad} FAILED` : 'ALL OK');
process.exit(bad ? 1 : 0);
