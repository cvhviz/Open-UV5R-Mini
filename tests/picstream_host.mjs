// The page's side of the streamed picture (web/lib/remote.js PicStream, used by web/remote.js): which "!pic s" it sends
// and when, against a pretend radio on a real LineLink (lines are read in the order they come, as on the radio's link).
//   - "!caps" once per link; "pic s 1 x" first when it says picx, the old "pic s 1" when it answers @err, and it is not
//     asked again; no answer at all is asked again at the next keep-alive
//   - a plain keep-alive "pic s x" every 2 s, not before; the sequence digit is checked across it (a line lost just
//     before a keep-alive still asks for every tile)
//   - a gap or a line the picture cannot read asks for every tile at once ("pic s 1 x"), also when it comes while a
//     plain keep-alive waits for its answer (before 2026-12-22 the answer's time overwrote the request)
//   - lines that come while "pic s 1 x" waits for its answer ask for nothing (the radio sends every tile after it);
//     a bad line right after the answer does
//   - "@stream 1" to a plain keep-alive (the radio started again) covers the lines before it
//   - a radio that answers "pic s" without "@stream": false (the page polls instead)
//   - "@caps picx picx2": "pic s 1 x2", then "pic s x2" (the ends of frames); "@caps picx" alone: no x2 ever;
//     "@caps picx picx2 picx3": "pic s 1 x3", then "pic s x3" (moves); picx2 alone: no x3 ever
//   - a move ("82 x y w h d", src/app/monpic.h): the rectangle's pixels d to the left, its last d columns kept, in the
//     order of the records; one off the screen or with d 0 or d >= w is a line it cannot read
//   - a line lost that gave an index a new color: the lines after it are not drawn (before 2026-12-22 they drew that
//     index in its old color) until the answer to "pic s 1 x", then the picture is right
//   - ends of frames on a link slower than the screen moves (a pretend radio sends a frame's tiles as they were at its
//     draw, then "81 N", a line a time as the link has room): every picture shown is the screen at one draw, and with
//     frames that come within HOLD_MS (1500) nothing else; on a link too slow for a frame in HOLD_MS, what there is
//     shows at least every HOLD_MS and two lines
// Run: node tests/picstream_host.mjs
import { LineLink, Picture, PicStream, HOLD_MS, streamsRich } from '../web/lib/remote.js';

let fails = 0;
const ok = (c, what) => { console.log((c ? 'ok   ' : 'FAIL ') + what); if (!c) fails++; };
const b64 = bytes => Buffer.from(bytes).toString('base64').replace(/=+$/, '');
const good = 'x' + b64([0x80, 1, 0, 0, 0, 0, 1]);    // tile 0, all black, black defined first
const bad = 'x!!!';                                  // not base64: the picture cannot read it

// the radio: answer(c) gives the text sent back for command c (lines with CR LF), or null for no answer
class Radio extends LineLink {
  constructor(answer) { super(); this.sent = []; this.answer = answer; }
  async write(b) {
    const c = new TextDecoder().decode(b).replace(/\r\n$/, '').slice(1);
    this.sent.push(c);
    const t = this.answer(c);
    if (t !== null) setTimeout(() => this.gotText(t), 0);
  }
}
const pic = seq => `~${(seq & 15).toString(16).toUpperCase()}${good}\r\n`;
function setup(answer) {
  const link = new Radio(answer), ps = new PicStream(), p = new Picture();
  link.onPic = l => ps.got(l, p);
  link.onLine = l => ps.heard(l);
  return { link, ps, p };
}
const picx = c => c === 'caps' ? '@caps picx\r\n@ok\r\n' : c.startsWith('pic s 1') ? '@stream 1 x\r\n@ok\r\n' : '@stream x\r\n@ok\r\n';

{
  const { link, ps } = setup(picx);
  ok(await ps.keep(link, 0), 'picx: the stream starts');
  ok(link.sent.join('|') === 'caps|pic s 1 x', 'picx: "!caps", then "pic s 1 x"');
  ok(await ps.keep(link, 1999) && link.sent.length === 2, 'no keep-alive before 2 s');
  await ps.keep(link, 2000);
  ok(link.sent[2] === 'pic s x', 'a plain keep-alive "pic s x" at 2 s, "!caps" not again');
}
{
  const { link, ps } = setup(c => c === 'caps' ? '@err ? (ping state screen pic)\r\n' : c === 'pic s 1' ? '@stream 1\r\n@ok\r\n' : '@stream\r\n@ok\r\n');
  await ps.keep(link, 0);
  await ps.keep(link, 2000);
  ok(link.sent.join('|') === 'caps|pic s 1|pic s', 'an older radio (@err to !caps): the old commands, !caps once');
}
{
  // "!caps" without any answer: the old picture now, "!caps" again at the next keep-alive
  const { link, ps } = setup(picx);
  const cmd = link.cmd.bind(link);
  link.cmd = c => c === 'caps' && link.sent.length < 1 ? (link.sent.push(c), Promise.reject(new Error('no reply'))) : cmd(c);
  await ps.keep(link, 0);
  ok(link.sent.join('|') === 'caps|pic s 1' && ps.picx === null, 'no answer to !caps: the old "pic s 1", not decided');
  await ps.keep(link, 2000);
  ok(link.sent.slice(2).join('|') === 'caps|pic s x', 'and "!caps" asked again at the next keep-alive');
}
{
  // a gap between two keep-alives' lines: line 5, the keep-alive, then line 7 (6 lost just before it)
  const { link, ps } = setup(picx);
  await ps.keep(link, 0);
  link.gotText(pic(4) + pic(5));
  await ps.keep(link, 2000);
  ok(!ps.due(2001), 'the keep-alive done, nothing due');
  link.gotText(pic(7));
  ok(ps.due(2001), 'a line lost just before a keep-alive: every tile asked for at once');
  await ps.keep(link, 2001);
  ok(link.sent[link.sent.length - 1] === 'pic s 1 x', 'with "pic s 1 x"');
}
{
  // a line it cannot read while a plain keep-alive waits for its answer
  const { link, ps } = setup(c => c === 'pic s x' ? `~3${bad}\r\n@stream x\r\n@ok\r\n` : picx(c));
  await ps.keep(link, 0);
  link.gotText(pic(1) + pic(2));
  await ps.keep(link, 2000);
  ok(ps.due(2001), 'a bad line before the keep-alive\'s answer: every tile is still asked for');
  await ps.keep(link, 2001);
  ok(link.sent[link.sent.length - 1] === 'pic s 1 x', 'with "pic s 1 x"');
}
{
  // lines while "pic s 1 x" waits: a gap and a bad line before the answer ask for nothing; a bad one after it does
  let after = '';
  const { link, ps } = setup(c => c === 'pic s 1 x' ? `~9${bad}\r\n~C${good}\r\n@stream x\r\n@ok\r\n${after}` : picx(c));
  await ps.keep(link, 0);
  ok(!ps.due(1), 'lines from before the answer to "pic s 1 x": nothing more asked for');
  link.gotText(pic(13) + pic(14));
  ok(!ps.due(1), 'the lines after it in order: nothing');
  after = `~1${bad}\r\n`;
  ps.needAll = true;
  await ps.keep(link, 1);
  ok(ps.due(2), 'a bad line right after the answer, in the same chunk: every tile again');
}
{
  // "@stream 1" to a plain keep-alive: the radio starts again and sends every tile, the lines before it are covered
  const { link, ps } = setup(c => c === 'pic s x' ? `~7${bad}\r\n@stream 1 x\r\n@ok\r\n` : picx(c));
  await ps.keep(link, 0);
  link.gotText(pic(1));
  await ps.keep(link, 2000);
  link.gotText(pic(2));
  ok(!ps.due(2001), '"@stream 1" to a keep-alive: the bad line before it and the new count ask for nothing');
}
{
  const { link, ps } = setup(c => c === 'caps' ? '@caps picx\r\n@ok\r\n' : '@ok\r\n');
  ok(await ps.keep(link, 0) === false, 'a radio without the stream: false');
}
{
  const { link, ps } = setup(c => c === 'caps' ? '@caps picx picx2\r\n@ok\r\n' : c.startsWith('pic s 1') ? '@stream 1 x2\r\n@ok\r\n' : '@stream x2\r\n@ok\r\n');
  await ps.keep(link, 0);
  await ps.keep(link, 2000);
  ok(link.sent.join('|') === 'caps|pic s 1 x2|pic s x2', 'picx2: "pic s 1 x2", then "pic s x2"');
}
{
  const { link, ps } = setup(c => c === 'caps' ? '@caps picx picx2 picx3\r\n@ok\r\n' : c.startsWith('pic s 1') ? '@stream 1 x3\r\n@ok\r\n' : '@stream x3\r\n@ok\r\n');
  await ps.keep(link, 0);
  await ps.keep(link, 2000);
  ok(link.sent.join('|') === 'caps|pic s 1 x3|pic s x3', 'picx3: "pic s 1 x3", then "pic s x3"');
  ok(streamsRich(['stream 1 x3']) && streamsRich(['stream x3']) && streamsRich(['stream x2']) && !streamsRich(['stream 1']),
     '  "stream x3" is the rich picture too');
}
{
  // moves: tile 0 in 8 colors a column (indices 1-8), then "82 0 0 8 8 3": columns 0-4 take 3-7, 5-7 stay; a second
  // move of 2 in rows 2-3 only, after it; then a frame's end shows it. A move off the screen cannot be read.
  const p = new Picture(), pal = [-1, 0x0000, 0xF800, 0x07E0, 0x001F, 0xFFE0, 0xF81F, 0x07FF, 0xFFFF];
  const defs = []; for (let i = 1; i <= 8; i++) defs.push(0x80, i, pal[i] >> 8, pal[i] & 255);
  const bits = []; for (let r = 0; r < 8; r++) { let w = 0; for (let x = 0; x < 8; x++) w |= x << 3 * x; bits.push(w & 255, w >> 8 & 255, w >> 16); }
  p.feed(['x' + b64([...defs, 7, 0, 1, 2, 3, 4, 5, 6, 7, 8, ...bits, 0x81, 1])]);
  const row = y => Array.from({ length: 8 }, (_, x) => pal.indexOf(p.pixel(x, y)));
  ok(row(0).join('') === '12345678', 'moves: the tile first, a color a column');
  p.feed(['x' + b64([0x82, 0, 0, 8, 8, 3, 0x82, 0, 2, 8, 2, 2])]);
  ok(row(0).join('') === '12345678' && !p.wantAll, '  a move is not shown before the end of its frame');
  p.feed(['x' + b64([0x81, 2])]);
  ok(row(0).join('') === '45678678' && row(2).join('') === '67867878' && row(4).join('') === '45678678',
     `  then each column d to the left, the last d kept, in order (${row(0).join('')}, ${row(2).join('')})`);
  // a move alone whose end does not come (lost on the way): it starts the hold, so it shows after HOLD_MS
  p.feed(['x' + b64([0x82, 0, 0, 8, 1, 1])], 10000);
  ok(row(0).join('') === '45678678' && !p.release(10000 + HOLD_MS - 1), '  a move alone waits for its end');
  ok(p.release(10000 + HOLD_MS) && row(0).join('') === '56786788', '  and shows after HOLD_MS without one (it starts the hold)');
  for (const bad of [[0x82, 120, 0, 9, 1, 1], [0x82, 0, 0, 8, 8, 0], [0x82, 0, 0, 8, 8, 8], [0x82, 0, 127, 8, 2, 1], [0x82, 0, 0, 8]]) {
    p.wantAll = false;
    p.feed(['x' + b64(bad)]);
    ok(p.wantAll, `  a move it cannot do is a line it cannot read (${bad.join(' ')})`);
  }
}
{
  // index 2 red on tile 0x23; the lost line gives index 2 green and puts it on 0x24; the next line puts it on 0x25
  let refill = '';
  const { link, ps, p } = setup(c => c === 'pic s 1 x' ? `@stream x\r\n@ok\r\n${refill}` : picx(c));
  await ps.keep(link, 0);
  const red = 0xF800, green = 0x07E0, at = t => p.pixel((t & 15) * 8, (t >> 4) * 8);
  link.gotText(`~0x${b64([0x80, 2, 0xF8, 0x00, 0, 0x23, 2])}\r\n`);
  // ~1 lost: x 80 02 07 E0 00 24 02
  link.gotText(`~2x${b64([0, 0x25, 2])}\r\n`);
  ok(at(0x23) === red && at(0x25) === 0, 'a line after a lost one that gave an index another color is not drawn');
  ok(ps.due(1), '  and every tile is asked for');
  refill = `~3x${b64([0x80, 2, 0x07, 0xE0, 0, 0x23, 2, 0, 0x24, 2, 0, 0x25, 2])}\r\n`;
  await ps.keep(link, 1);
  ok(at(0x23) === green && at(0x24) === green && at(0x25) === green, 'after the answer every tile is right');
}

// a pretend radio with frames: 256 tiles of one color each (indices 1-8), a band of 16 tiles that moves every 4 ticks
// and a meter tile every tick. A frame is the dirty tiles at its draw, sent as they were then, top to bottom, lines of
// up to room record bytes, then "81 N"; the link takes rate bytes a ms.
function framesRun(rate, room = 84, long = 20000) {
  const p = new Picture(), ps = new PicStream();
  const screen = new Uint8Array(256).fill(1), sent = new Uint8Array(256).fill(0);
  const pal = [0, 0x0000, 0xF800, 0x07E0, 0x001F, 0xFFE0, 0xF81F, 0x07FF, 0xFFFF];
  const shots = new Map();                     // draw -> the screen's pixels then
  const px = () => { const o = new Uint16Array(16384); for (let t = 0; t < 256; t++) for (let y = 0; y < 8; y++) for (let x = 0; x < 8; x++) o[((t >> 4) * 8 + y) * 128 + (t & 15) * 8 + x] = pal[screen[t]]; return o; };
  const same = (a, b) => a.every((v, i) => v === b[i]);
  let draw = 0, frame = null, queue = [], seq = 0, free = 0, shown = 0, wrong = 0, ends = 0, held = 0, lastShow = 0, longest = 0, lineMs = 0;
  let defs = [0x80, 1, 0, 0]; for (let i = 2; i <= 8; i++) defs.push(0x80, i, pal[i] >> 8, pal[i] & 255);
  const line = rec => `~${(seq++ & 15).toString(16).toUpperCase()}x${b64(rec)}`;
  for (let ms = 0; ms < long; ms += 10) {
    const tick = ms / 10, was = screen.slice();
    if (tick % 4 === 0) for (let k = 0; k < 16; k++) screen[64 + k] = 2 + (k + tick / 4) % 7;
    screen[200] = 2 + tick % 7;
    if (screen.some((v, i) => v !== was[i]) || !tick) { draw++; shots.set(draw, px()); }
    if (!frame) {                              // the next frame: what differs from what was sent, as it is now
      const tiles = [];
      for (let t = 0; t < 256; t++) if (screen[t] !== sent[t]) tiles.push([t, screen[t]]);
      if (tiles.length) frame = { n: draw, tiles };
    }
    while (free <= ms + 10 && (frame || queue.length)) {
      if (!queue.length) {
        const rec = defs.splice(0);
        while (frame.tiles.length && rec.length + 3 <= room) { const [t, c] = frame.tiles.shift(); rec.push(0, t, c); sent[t] = c; }
        if (!frame.tiles.length && rec.length + 2 <= room) { rec.push(0x81, frame.n & 255); frame.done = true; }
        queue.push({ l: line(rec), n: frame.done ? frame.n : -1 });
        if (frame.done) frame = null;
      }
      const q = queue.shift();
      free = Math.max(free, ms) + (q.l.length + 2) / rate;
      lineMs = Math.max(lineMs, (q.l.length + 2) / rate);
      const before = p.ends;
      if (ps.got(q.l.slice(1), p, free)) {
        const v = p.frames ? p.shown : p.px;
        shown++;
        if (p.ends > before) { ends++; if (!same(v, shots.get(q.n))) wrong++; }
        else if (p.frames) held++;
        if (p.frames) longest = Math.max(longest, free - lastShow);
        lastShow = free;
      }
    }
  }
  return { shown, wrong, ends, held, longest, lineMs };
}
{
  const r = framesRun(11);
  ok(r.ends > 100 && !r.wrong && !r.held, `the cable (11 bytes a ms): ${r.ends} ends of frames, every picture shown is the screen at one draw`);
  // frames of up to a second: whole ones only. Until 2026-12-23 HOLD_MS was 500 and this link showed half pictures
  // between them (the tearing seen on the Mac), which this test then asked for
  const s = framesRun(0.1, 12);
  ok(s.ends > 0 && !s.wrong, `a slow link (0.1 bytes a ms, short lines): ${s.ends} ends of frames, each shows the screen at one draw`);
  ok(!s.held && s.longest < HOLD_MS, `  and nothing else: no half picture (frames ${Math.round(s.longest)} ms apart at most, under HOLD_MS ${HOLD_MS})`);
  const v = framesRun(0.03, 12, 120000);
  ok(v.held > 0 && v.longest <= HOLD_MS + 2 * v.lineMs, `a link too slow for a frame in ${HOLD_MS} ms (0.03 bytes a ms, 2 minutes): what there is shows at least every ${HOLD_MS} ms and two lines (${v.held} times, ${Math.round(v.longest)} ms at most, a line ${Math.round(v.lineMs)} ms)`);
}

console.log(fails ? `FAIL: ${fails}` : 'picstream_host: all passed');
process.exit(fails ? 1 : 0);
