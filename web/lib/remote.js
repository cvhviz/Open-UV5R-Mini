// The radio's remote-control monitor (src/app/monitor.c) from the browser: the same text protocol as
// tools/radiomon.py and tools/radio_mcp.py. Commands are "!..." lines; replies are "@..." lines ending with "@ok" or
// "@err ..."; unasked "#..." lines are events. Two links: the K1 cable (Web Serial, 115200) and Bluetooth LE (Web
// Bluetooth, the radio's Nordic UART Service, while BT SERIAL is open or BLUETOOTH is on in its menu).

export const NUS = '6e400001-b5a3-f393-e0a9-e50e24dcca9e';
const NUS_RX = '6e400002-b5a3-f393-e0a9-e50e24dcca9e';   // we write
const NUS_TX = '6e400003-b5a3-f393-e0a9-e50e24dcca9e';   // the radio notifies
const enc = new TextEncoder(), dec = new TextDecoder();

export class LineLink {
  constructor() { this.buf = ''; this.waiting = null; this.closed = false; this.onEvent = () => {}; this.onLine = () => {}; this.onReply = () => {}; this.onPic = null; this.onAudio = null; this.busy = Promise.resolve(); this.lent = null; }
  // The bytes as they come off the link. While the CPS has them lent (lend) they go to it instead of becoming lines.
  onBytes(b) {
    if (this.lent) { this.lent.arrive(b); return; }
    this.gotText(dec.decode(b, { stream: true }));
  }
  gotText(t) {
    this.buf += t;
    let i;
    while ((i = this.buf.search(/\r?\n/)) >= 0) {
      const line = this.buf.slice(0, i); this.buf = this.buf.slice(i + (this.buf[i] === '\r' ? 2 : 1));
      if (!line) continue;
      this.onLine(line);
      if (line[0] === '~') { this.onPic?.(line.slice(1)); continue; }   // the picture's changes, unasked (!pic s)
      if (line[0] === '%') { this.onAudio?.(line.slice(1)); continue; }   // what the radio hears (AUDIO LINK, lib/audio.js)
      if (line[0] === '#') { this.onEvent(line.slice(1)); continue; }
      if (line[0] !== '@') continue;
      if (!this.waiting) { this.onReply(line.slice(1)); continue; }
      if (line === '@ok' || line.startsWith('@err')) {
        const w = this.waiting; this.waiting = null; clearTimeout(w.t);
        line === '@ok' ? w.res(w.lines) : w.rej(Object.assign(new Error(line.slice(1)), { lines: w.lines }));
      } else this.waiting.lines.push(line.slice(1));
    }
  }
  // one command at a time; the radio's first command after a pause is sometimes lost, so one retry on a timeout
  cmd(c, ms = 3000) {
    const run = async () => {
      if (this.lent) throw new Error('the CPS has the link');
      for (let tryN = 0; ; tryN++) {
        if (this.closed) throw new Error('the link was closed');
        try {
          return await new Promise((res, rej) => {
            this.waiting = { res, rej, lines: [], t: setTimeout(() => { this.waiting = null; rej(new Error('no reply')); }, ms) };
            this.write(enc.encode('!' + c + '\r\n')).catch(e => {
              if (this.waiting) { clearTimeout(this.waiting.t); this.waiting = null; }
              rej(this.closed ? new Error('the link was closed') : e);
            });
          });
        } catch (e) { if (tryN || e.message !== 'no reply') throw e; }
      }
    };
    return this.exclusive(run);
  }
  // fn alone on the link; inside it, send() lines and take the answers with onReply
  exclusive(fn) {
    const p = this.busy.then(fn, fn);
    this.busy = p.catch(() => {});
    return p;
  }
  send(c) {
    if (this.lent) return Promise.reject(new Error('the CPS has the link'));
    return this.write(enc.encode('!' + c + '\r\n'));
  }
  // Hand the raw bytes to the CPS (lib/cps.js speaks the radio's programming protocol) for a while, and take them back
  // with release(). The port stays open. Nothing else may send in the meantime: cmd() and send() refuse, and the page
  // stops its polling.
  lend() {
    if (this.closed) throw new Error('the link was closed');
    if (this.lent) throw new Error('the CPS already has the link');
    this.buf = '';
    this.lent = new RawLink(this);
    return this.lent;
  }
  unlend(raw) {
    if (this.lent !== raw) return;
    this.lent = null;
    this.buf = '';
  }
}

// A link lent to the CPS: the interface lib/cps.js expects, read(ms) and write(bytes), over the same open port.
// release() gives the line protocol back, also after an error or a cancel.
export class RawLink {
  constructor(link) { this.link = link; this.parts = []; this.waiters = []; this.done = false; }
  arrive(b) {
    if (this.done || !b || !b.length) return;
    this.parts.push(new Uint8Array(b));
    this.waiters.splice(0).forEach(w => w());
  }
  async read(ms) {
    if (this.done) throw new Error('the link is no longer lent to the CPS');
    if (!this.parts.length && ms > 0) {
      await new Promise(res => { const t = setTimeout(res, ms); this.waiters.push(() => { clearTimeout(t); res(); }); });
    }
    const parts = this.parts.splice(0);
    let n = 0;
    for (const p of parts) n += p.length;
    const out = new Uint8Array(n);
    let o = 0;
    for (const p of parts) { out.set(p, o); o += p.length; }
    return out;
  }
  async write(b) {
    if (this.done) throw new Error('the link is no longer lent to the CPS');
    return this.link.write(b);
  }
  release() {
    if (this.done) return;
    this.done = true;
    this.parts.length = 0;
    this.waiters.splice(0).forEach(w => w());      // a read still waiting is answered with nothing
    this.link.unlend(this);
  }
}

export class SerialRemote extends LineLink {
  async open(port = null) {
    this.port = port || await navigator.serial.requestPort();
    await this.port.open({ baudRate: 115200 });
    try { await this.port.setSignals({ dataTerminalReady: false, requestToSend: false }); } catch { /* */ }
    this.writer = this.port.writable.getWriter();
    this.reader = this.port.readable.getReader();
    this.loop = (async () => {
      // a noise byte (framing, overrun, break) ends the stream but not the port: read on from its new one
      while (!this.closed && this.port.readable) {
        try {
          if (!this.reader) this.reader = this.port.readable.getReader();
          for (;;) { const { value, done } = await this.reader.read(); if (done) break; this.onBytes(value); }
          break;
        } catch { /* */ }
        try { this.reader.releaseLock(); } catch { /* */ }
        this.reader = null;
      }
    })();
    this.name = 'cable';
  }
  async write(b) {
    if (this.closed) throw new Error('the link was closed');
    if (!this.port.writable) throw new Error('the cable is gone: plug it in again and connect');
    await this.writer.write(b);
  }
  async close() {                       // each step by itself: one that fails must not leave the port open
    this.closed = true;
    try { await this.reader?.cancel(); } catch { /* */ }
    await this.loop;
    try { this.reader?.releaseLock(); } catch { /* */ }
    try { this.writer.releaseLock(); } catch { /* */ }
    try { await this.port.close(); } catch { /* */ }
  }
}

function within(ms, p) {
  let t;
  return Promise.race([p, new Promise((_, rej) => { t = setTimeout(() => rej(new Error('no reply')), ms); })]).finally(() => clearTimeout(t));
}

export class BleRemote extends LineLink {
  // a radio this page may already use (after a reload; not every browser tells)
  static async known(id) {
    try { return (await navigator.bluetooth.getDevices()).find(d => d.id === id) || null; } catch { return null; }
  }
  async open(dev = null) {
    this.dev = dev || await navigator.bluetooth.requestDevice({ filters: [{ services: [NUS] }], optionalServices: [NUS] })
      .catch(() => navigator.bluetooth.requestDevice({ acceptAllDevices: true, optionalServices: [NUS] }));
    this.onGone = () => { if (this.closed || this.hold) return; this.closed = true; this.onEvent('Bluetooth link closed'); this.onClosed?.(); };
    this.dev.addEventListener('gattserverdisconnected', this.onGone);
    let gatt;
    try { gatt = await this.dev.gatt.connect(); } catch (e) {     // one remembered from before a refresh has to be heard first
      if (!dev?.watchAdvertisements) throw e;
      const stop = new AbortController();
      await new Promise((res, rej) => {
        const t = setTimeout(() => rej(e), 12000);
        dev.addEventListener('advertisementreceived', () => { clearTimeout(t); res(); }, { once: true });
        dev.watchAdvertisements({ signal: stop.signal }).catch(() => rej(e));
      }).finally(() => stop.abort());
      gatt = await this.dev.gatt.connect();
    }
    await this.attach(gatt);
    this.ble = true;
    this.name = this.dev.name || 'Bluetooth';
  }
  async attach(gatt) {
    const svc = await gatt.getPrimaryService(NUS);
    this.rx = await svc.getCharacteristic(NUS_RX);
    this.tx = await svc.getCharacteristic(NUS_TX);
    this.tx.addEventListener('characteristicvaluechanged', e => {
      const v = e.target.value;          // a DataView: as bytes
      this.onBytes(new Uint8Array(v.buffer, v.byteOffset, v.byteLength));
    });
    await this.tx.startNotifications();
  }
  // Links can stop in the middle of much data, some with the browser none the wiser: a new one to the same radio. hold: one that
  // closes by itself meanwhile is not the end (lib/updater.js).
  async revive() {
    for (let n = 0; n < 2 && !this.closed; n++) {
      try { this.dev.gatt.disconnect(); } catch { /* */ }
      await new Promise(r => setTimeout(r, 700));
      try {
        await within(5000, (async () => this.attach(await this.dev.gatt.connect()))());
        this.buf = '';
        return;
      } catch { /* */ }
    }
    this.hold = false;
    this.onGone();
    throw new Error('the Bluetooth link was lost');
  }
  async write(b) {                      // 20 bytes a write (the default ATT MTU)
    for (let i = 0; i < b.length; i += 20) await within(3000, this.rx.writeValueWithoutResponse(b.subarray(i, i + 20)));
  }
  async close() {
    this.closed = true;
    this.dev?.removeEventListener('gattserverdisconnected', this.onGone);
    try { this.dev.gatt.disconnect(); } catch { /* */ }
  }
}

// The picture from "!pic" lines (src/app/monpic.h): "pRRRRGGGG..." the palette (RGB565), "t IIC ..." / "t IIPPPP<base64>"
// 8x8 tiles. Keeps the tiles; draw() paints the whole 128x128.
// The rich lines ("!pic s x", asked for with streamCommand): "x" and base64 of records, true colors (feedX). The kind of
// line says which picture it is: an old line after rich ones (the radio went back to the old picture) starts it again.
// With frames ("!pic s x2"): once the radio has sent the end of a frame ("81 N") it shows whole frames only, the screen
// as it was at one draw, and what came after the last end only when no end has come for HOLD_MS (a slow link still
// moves). After a lost line (gap) it shows what it had and reads no rich line until the radio sends everything again
// (thaw): before 2026-12-22 the lines in between drew indices whose colors were in the lost line in their old colors.
// With moves ("!pic s x3") a record "82" between two frames moves a rectangle of what came so far (a name that scrolls).
// HOLD_MS was 500 until 2026-12-23: a frame takes longer than that whenever it is big (every tile after "pic s 1", a new
// screen: about 1.1 s on the cable) or the link is slow (Bluetooth), and what was shown then was half the old picture
// and half the new one, the tearing seen on the Mac.
export const HOLD_MS = 1500;
export class Picture {
  constructor() {
    this.pal = [0]; this.tiles = Array.from({ length: 256 }, () => ({ p: [0, 0, 0, 0], b: new Uint8Array(16) }));
    this.rich = false;                             // the last picture lines were "x" lines
    this.px = new Uint16Array(16384);              // rich: RGB565, y * 128 + x, as the lines came
    this.shown = new Uint16Array(16384);           // rich: what is shown, with frames or after a gap
    this.xpal = new Uint16Array(256); this.xdef = new Uint8Array(256);
    this.wantAll = false;                          // a line it could not read: the page asks for every tile again
    this.richReset();
  }
  richReset() {
    this.frames = false;                           // an end of frame came: whole frames only
    this.frozen = false;                           // a gap: shown stays until thaw()
    this.heldAt = -1;                              // frames: when the first tile after the last shown frame came
    this.frame = -1;                               // the last end of frame read (its N)
    this.ends = 0;                                 // ends of frames read
  }
  feed(lines, now = Date.now()) {
    let seen = false;
    for (const l of lines) {
      if (l[0] === 'x') { if (this.feedX(l.slice(1), now)) seen = true; continue; }
      if (this.rich && (l[0] === 'p' || l[0] === 't')) {   // the old picture again: it comes whole
        this.rich = false; this.pal = [0]; this.richReset();
        this.tiles = Array.from({ length: 256 }, () => ({ p: [0, 0, 0, 0], b: new Uint8Array(16) }));
      }
      if (l[0] === 'p') this.pal = (l.slice(1).match(/.{4}/g) || []).map(h => parseInt(h, 16));
      else if (l[0] === 't') for (const w of l.split(' ').slice(1)) {
        const t = this.tiles[parseInt(w.slice(0, 2), 16)];
        if (!t) continue;
        seen = true;
        if (w.length === 15) {               // two colours, one bit a pixel
          t.p = [parseInt(w[3], 16), parseInt(w[2], 16), 0, 0];
          const one = atob(w.slice(4));
          for (let r = 0; r < 8; r++) {
            let v = one.charCodeAt(r), o = 0;
            for (let x = 0; x < 8; x++) o |= (v >> x & 1) << 2 * x;
            t.b[2 * r] = o & 255; t.b[2 * r + 1] = o >> 8;
          }
        } else if (w.length === 3) { t.p = Array(4).fill(parseInt(w[2], 16)); t.b = new Uint8Array(16); }
        else if (w.length === 28) {
          const v = parseInt(w.slice(2, 6), 16);
          t.p = [v & 15, v >> 4 & 15, v >> 8 & 15, v >> 12];
          t.b = Uint8Array.from(atob(w.slice(6)), c => c.charCodeAt(0));
        }
      }
    }
    return seen;
  }
  // One rich line after its "x": records "80 i HI LO" (a palette index), "k t i0..ik bits" (a tile of k + 1 colors,
  // 0-4 bits a pixel), "10 t" + 64 indices, "11 t c0 c1" + 32 bytes of 4-bit steps, "81 N" the end of frame N, "82 x y
  // w h d" the rectangle's pixels d to the left, its last d columns kept (src/app/monpic.h). A kind it does not know,
  // a record cut short or a rectangle off the screen: the rest of the line is left and wantAll set.
  // True: what is shown changed.
  feedX(s, now = Date.now()) {
    let b;
    try { b = Uint8Array.from(atob(s), c => c.charCodeAt(0)); } catch { this.wantAll = true; return false; }
    if (!this.rich) { this.rich = true; this.px.fill(0); this.shown.fill(0); this.xdef.fill(0); this.richReset(); }
    if (this.frozen) return false;
    const col = i => { if (this.xdef[i]) return this.xpal[i]; this.wantAll = true; return 0; };
    let i = 0, seen = false, whole = false;
    while (i < b.length) {
      const k = b[i];
      if (k === 0x80) {
        if (i + 4 > b.length) break;
        this.xpal[b[i + 1]] = b[i + 2] << 8 | b[i + 3]; this.xdef[b[i + 1]] = 1; i += 4; continue;
      }
      if (k === 0x81) {                    // the end of a frame: what came so far is the screen at one draw
        if (i + 2 > b.length) break;
        this.frame = b[i + 1]; this.ends++; this.frames = true; this.heldAt = -1;
        this.shown.set(this.px); whole = true; i += 2; continue;
      }
      if (k === 0x82) {                    // a move: x + j takes x + j + d, j < w - d, in each row of the rectangle
        if (i + 6 > b.length) break;
        const x = b[i + 1], y = b[i + 2], w = b[i + 3], h = b[i + 4], d = b[i + 5];
        if (!h || !d || d >= w || x + w > 128 || y + h > 128) break;
        for (let r = y; r < y + h; r++) this.px.copyWithin(r * 128 + x, r * 128 + x + d, r * 128 + x + w);
        i += 6; seen = true;
        if (this.frames && this.heldAt < 0) this.heldAt = now;
        continue;
      }
      if (k > 0x11 || i + 2 > b.length) break;
      const x0 = (b[i + 1] & 15) * 8, y0 = (b[i + 1] >> 4) * 8;
      const n = k <= 0x0F ? k + 1 : 0;
      const bpp = k === 0x10 ? 8 : k === 0x11 ? 4 : n < 2 ? 0 : n < 3 ? 1 : n < 5 ? 2 : n < 9 ? 3 : 4;
      const head = 2 + (k <= 0x0F ? n : k === 0x11 ? 2 : 0), len = head + 8 * bpp;
      if (i + len > b.length) break;
      const d = b.subarray(i + head, i + len);
      let list = null, ends = null;
      if (k <= 0x0F) list = Array.from(b.subarray(i + 2, i + 2 + n), col);
      else if (k === 0x11) ends = [col(b[i + 2]), col(b[i + 3])];
      for (let r = 0; r < 8; r++) {
        const w = bpp === 3 ? d[3 * r] | d[3 * r + 1] << 8 | d[3 * r + 2] << 16 : 0;
        for (let x = 0; x < 8; x++) {
          let v;
          if (bpp === 0) v = 0;
          else if (bpp === 1) v = d[r] >> x & 1;
          else if (bpp === 2) v = d[2 * r + (x >> 2)] >> 2 * (x & 3) & 3;
          else if (bpp === 3) v = w >> 3 * x & 7;
          else if (bpp === 4) v = d[4 * r + (x >> 1)] >> 4 * (x & 1) & 15;
          else v = d[8 * r + x];
          this.px[(y0 + r) * 128 + x0 + x] = k === 0x10 ? col(v) : k === 0x11 ? mix(ends[0], ends[1], v, 15)
            : v < n ? list[v] : (this.wantAll = true, list[0]);
        }
      }
      i += len; seen = true;
      if (this.frames && this.heldAt < 0) this.heldAt = now;
    }
    if (i < b.length) this.wantAll = true;
    if (!this.frames) return seen;
    return this.release(now) || whole;
  }
  // frames: no end for HOLD_MS since the first tile after the last frame shown: what there is now. True: shown changed
  release(now) {
    if (!this.rich || !this.frames || this.frozen || this.heldAt < 0 || now - this.heldAt < HOLD_MS) return false;
    this.shown.set(this.px); this.heldAt = -1;
    return true;
  }
  // a line was lost or could not be read: what is shown stays, and the rich lines wait for every tile again (thaw)
  gap() {
    if (!this.rich || this.frozen) return;
    if (!this.frames) this.shown.set(this.px);
    this.frozen = true;
  }
  // the radio's answer that it sends every tile again (its colors too): the lines after it are read
  thaw() {
    if (!this.frozen) return;
    this.frozen = false; this.xdef.fill(0); this.heldAt = -1;
  }
  pixel(x, y) {
    if (this.rich) return (this.frames || this.frozen ? this.shown : this.px)[y * 128 + x];
    const t = this.tiles[(y >> 3) * 16 + (x >> 3)];
    return this.pal[t.p[t.b[(y & 7) * 2 + (x >> 2 & 1)] >> (x & 3) * 2 & 3]] || 0;
  }
  draw(canvas) {
    const g = canvas.getContext('2d'), img = g.createImageData(128, 128);
    for (let y = 0, o = 0; y < 128; y++) for (let x = 0; x < 128; x++, o += 4) {
      const v = this.pixel(x, y);
      img.data[o] = (v >> 11) * 255 / 31; img.data[o + 1] = (v >> 5 & 63) * 255 / 63; img.data[o + 2] = (v & 31) * 255 / 31;
      img.data[o + 3] = 255;
    }
    if (canvas.width !== 128) canvas.width = canvas.height = 128;
    g.putImageData(img, 0, 0);
  }
}

// THEME_Mix (src/ui/theme.h): per 5/6/5-bit field of RGB565, (b * (d - n) + a * n) / d
export function mix(b, a, n, d) {
  const f = (s, m) => ((((b >> s & m) * (d - n) + (a >> s & m) * n) / d) | 0) << s;
  return f(11, 31) | f(5, 63) | f(0, 31);
}

// The rich picture is asked for, never the default: only a radio that answers "!caps" with "picx" gets "pic s x", with
// "picx2" "pic s x2" (the ends of frames; a client that does not know them drops their lines, so the radio sends them
// only to one that asks), and with "picx3" "pic s x3" (frames and moves, record "82"). The answer says which it streams:
// "stream x3" / "stream 1 x3" with moves, "stream x2" / "stream 1 x2" rich with frames, "stream x" (or "stream 1 x")
// rich, "stream" / "stream 1" the old lines. The page goes by the lines themselves (Picture.feed), as the picture can
// change kind between two answers; streamsRich is for other clients that want the answer's word (the tests pin it).
export const offersRich = lines => lines.some(l => /^caps\b.*\bpicx\b/.test(l));
export const offersFrames = lines => lines.some(l => /^caps\b.*\bpicx2\b/.test(l));
export const offersMoves = lines => lines.some(l => /^caps\b.*\bpicx3\b/.test(l));
export const streamCommand = (again, rich, frames = false, moves = false) =>
  (again ? 'pic s 1' : 'pic s') + (rich ? frames ? moves ? ' x3' : ' x2' : ' x' : '');
export const streamsRich = lines => lines.some(l => /^stream\b.*\bx[23]?$/.test(l));

// The page's side of "!pic s" (web/remote.js; tests/picstream_host.mjs): when to send the keep-alive and when to ask
// for every tile. A sequence gap or a line the picture could not read asks for all of it at the next poll, and the
// picture keeps what it shows until then (Picture.gap). The digit is checked across plain keep-alives (the radio's
// counter goes on). After an answer that sends every tile ("pic s 1", or "@stream 1": the radio started again) the
// lines from before it ask for nothing: the new start covers them.
export class PicStream {
  constructor() { this.stream = false; this.at = 0; this.seq = -1; this.needAll = false; this.covered = false; this.picx = null; this.picx2 = false; this.picx3 = false; this.pic = null; }
  // one picture line (after its "~"): false when it changed nothing to draw
  got(l, pic, now = Date.now()) {
    const n = parseInt(l[0], 16);
    this.pic = pic;
    if (this.seq >= 0 && n !== (this.seq + 1 & 15)) this.lost();
    this.seq = n;
    const seen = pic.feed([l.slice(1)], now);
    if (pic.wantAll) { pic.wantAll = false; this.lost(); }
    return seen;
  }
  lost() { if (!this.covered) this.needAll = true; this.pic?.gap(); }
  // every line off the link, in order (LineLink.onLine): the answer to "pic s 1" ends the lines it covers
  heard(line) {
    if (line.startsWith('@stream') && (this.covered || /^@stream 1\b/.test(line))) {
      this.covered = this.needAll = false; this.seq = -1; this.pic?.thaw();
    }
  }
  due(now) { return !this.stream || this.needAll || now - this.at >= 2000; }
  // the keep-alive if it is due; false: the radio has no "!pic s"
  async keep(link, now) {
    if (!this.due(now)) return true;
    // "!caps" once per link; no answer at all is asked again next time, "@err" (an older radio) is the old picture
    if (this.picx === null) {
      const c = await link.cmd('caps').catch(e => e.message === 'no reply' ? null : []);
      this.picx = c && offersRich(c);
      this.picx2 = !!c && offersFrames(c);
      this.picx3 = !!c && offersMoves(c);
    }
    const again = !this.stream || this.needAll;
    this.needAll = false;
    this.covered = again;
    let l;
    try { l = await link.cmd(streamCommand(again, this.picx, this.picx2, this.picx3)); } finally { this.covered = false; }
    if (!l.some(x => x.startsWith('stream'))) return false;
    this.stream = true; this.at = now;
    return true;
  }
}

// "!screen" lines: "RR|text of 21 columns|" with RR the pixel row in hex
export function parseScreen(lines) {
  const rows = [];
  for (const l of lines) {
    const m = /^([0-9A-F]{2})\|(.*)\|$/.exec(l);
    if (m) rows.push({ y: parseInt(m[1], 16), text: m[2] });
  }
  return rows;
}
