// The logo at power-on (src/app/app.c splash, since Bandit 1.16), in the built image in the emulator: on a radio that was sent no
// picture, also when another firmware's picture is in its flash; a picture sent over the link is shown instead, is read back as it
// was sent, and stays after a setting is changed; one sent as blank brings the logo back. "!set" says which it is (logo=1 or 0).
//   node tests/logo_emu.mjs
import { writeFileSync, readFileSync, mkdirSync } from 'node:fs';
import { Emu, check, bad } from './radioemu.mjs';
import { writeBoot } from '../web/lib/settings.js';

mkdirSync('build/tmp', { recursive: true });
const FILE = 'build/tmp/logo_ext.bin', AFTER = 'build/tmp/logo_after.bin', PIC = 0xC0000, LEN = 0x8000;
const picture = Uint8Array.from({ length: LEN }, (_, i) => i < 4096 ? 0xFF : (i * 7 + (i >> 8)) & 0xFF);   // its top is white
const start = async f => {
  const r = new Emu(f, ['--lcd', '--calls', 'ISL_LogoDraw,splash,ST7735S_PushPixel']);
  await r.state();
  const drew = n => r.events.some(e => e.startsWith('#call ' + n));
  r.logo = drew('ISL_LogoDraw');
  r.sent = drew('ST7735S_PushPixel');
  r.says = async () => (await r.cmd('set')).find(l => l.startsWith('conf'));
  return r;
};
const flash = Buffer.alloc(2 << 20, 0xFF);
flash.fill(0x5A, PIC, PIC + LEN);                    // a picture from before, as stock leaves one
writeFileSync(FILE, flash);

let r = await start(FILE);
check(r.logo, 'power-on: the logo, though a picture of another firmware is in the flash');
check(/ logo=1$/.test(await r.says()), 'and !set says so: ' + await r.says());
await writeBoot(r, picture);                         // reads it back and compares
check(/ logo=0$/.test(await r.says()), 'a picture sent and read back the same: ' + await r.says());
await r.set('BEEP', 'OFF').catch(async () => r.cmd('ping'));
await r.wait(6000);                                  // the settings are saved a while after
let f = await r.ext(AFTER);
check(Buffer.compare(f.subarray(PIC, PIC + LEN), Buffer.from(picture)) === 0, 'it is in the flash as it was sent');
r.end();

r = await start(AFTER);
check(!r.logo, 'the next power-on, after a setting was changed: no logo, the picture');
check(/ logo=0$/.test(await r.says()), '!set: ' + await r.says());
await writeBoot(r, new Uint8Array(LEN).fill(0xFF));
check(/ logo=1$/.test(await r.says()), 'sent as blank: ' + await r.says());
await r.ext(AFTER);
r.end();

r = await start(AFTER);
check(r.logo, 'the next power-on: the logo again');

// the other way in: programming over the cable (program.c 'P', as Bandit Control and the web page send it), here one block of
// printable bytes at 0x3040 and the end of the session
const block = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdef';
r.line('PROGRAMCOLORPROU');
await new Promise(ok => setTimeout(ok, 1500));
r.line('P0@ ' + block);
await new Promise(ok => setTimeout(ok, 1500));
r.line('E');
await new Promise(ok => setTimeout(ok, 1500));
check(/ logo=0$/.test(await r.says()), 'a block sent by cable programming: ' + await r.says());
f = await r.ext(AFTER);
check(f.subarray(PIC + 0x3040, PIC + 0x3060).toString('latin1') === block, 'it is in the flash');
r.end();
r = await start(AFTER);
check(!r.logo, 'the next power-on: the picture');
r.end();
console.log(bad ? `${bad} FAILED` : 'logo_emu: all passed');
process.exit(bad ? 1 : 0);
