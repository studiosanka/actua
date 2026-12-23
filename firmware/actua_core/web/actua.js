// Actua protocol in the browser (and Node, for the tests): frame codec, request/reply session, schema helpers.
// Wire format: firmware/actua_core/src/core/frame.h and docs/firmware-architecture.md.
(function (root) {
  'use strict';
  const PROTO = 1, HOST = 0x00, BROADCAST = 0xff;
  const T = { CMD: 1, REPLY: 2, EVENT: 3, STREAM: 4, LOG: 5 };
  const CMD = { PING: 0x0001, HELLO: 0x0002, SCHEMA: 0x0003, GET: 0x0010, SET: 0x0011 };
  const STATUS = ['ok', 'unknown id', 'bad length', 'out of range', 'read-only', 'command failed', 'bad request'];
  const FLAG = { PERSIST: 1, LIVE: 2, READONLY: 4 };

  function crc16(d) {
    let crc = 0xffff;
    for (const b of d) { crc ^= b << 8; for (let i = 0; i < 8; i++) crc = (crc & 0x8000) ? ((crc << 1) ^ 0x1021) & 0xffff : (crc << 1) & 0xffff; }
    return crc;
  }
  function cobsEncode(d) {
    const out = [0]; let idx = 0, code = 1;
    for (const b of d) {
      if (b === 0) { out[idx] = code; idx = out.length; code = 1; out.push(0); }
      else { out.push(b); code++; if (code === 0xff) { out[idx] = code; idx = out.length; code = 1; out.push(0); } }
    }
    out[idx] = code;
    return Uint8Array.from(out);
  }
  function cobsDecode(d) {
    const out = []; let i = 0;
    while (i < d.length) {
      const code = d[i++];
      if (code === 0 || i + code - 1 > d.length) return null;
      for (let k = 1; k < code; k++) out.push(d[i++]);
      if (code !== 0xff && i < d.length) out.push(0);
    }
    return Uint8Array.from(out);
  }
  // A leading 0x00 ends any stray text still in front of the frame (boot messages); receivers ignore empty frames.
  function buildFrame(type, src, dst, seq, id, payload = [], flags = 0) {
    const raw = [(PROTO << 4) | flags, type, src, dst, seq & 255, seq >> 8, id & 255, id >> 8, ...payload];
    const c = crc16(raw); raw.push(c & 255, c >> 8);
    const enc = cobsEncode(raw), out = new Uint8Array(enc.length + 2);
    out.set(enc, 1);
    return out;
  }
  function parseFrame(f) {
    const raw = cobsDecode(f);
    if (!raw || raw.length < 10) return null;
    if (crc16(raw.subarray(0, raw.length - 2)) !== (raw[raw.length - 2] | (raw[raw.length -1] << 8))) return null;
    if (raw[0] >> 4 !== PROTO) return null;
    return { flags: raw[0] & 15, type: raw[1], src: raw[2], dst: raw[3], seq: raw[4] | (raw[5] << 8), id: raw[6] | (raw[7] << 8), payload: raw.subarray(8, raw.length - 2) };
  }

  const SIZES = { u8: 1, i8: 1, bool: 1, u16: 2, i16: 2, u32: 4, i32: 4, f32: 4 };
  function pack(type, v) {
    const b = new DataView(new ArrayBuffer(SIZES[type]));
    ({ u8: () => b.setUint8(0, v), i8: () => b.setInt8(0, v), bool: () => b.setUint8(0, v ? 1 : 0), u16: () => b.setUint16(0, v, true),
       i16: () => b.setInt16(0, v, true), u32: () => b.setUint32(0, v, true), i32: () => b.setInt32(0, v, true), f32: () => b.setFloat32(0, v, true) })[type]();
    return Array.from(new Uint8Array(b.buffer));
  }
  function unpack(type, bytes) {
    const b = new DataView(Uint8Array.from(bytes).buffer);
    return ({ u8: () => b.getUint8(0), i8: () => b.getInt8(0), bool: () => b.getUint8(0) !== 0, u16: () => b.getUint16(0, true),
             i16: () => b.getInt16(0, true), u32: () => b.getUint32(0, true), i32: () => b.getInt32(0, true), f32: () => b.getFloat32(0, true) })[type]();
  }

  class Session {
    // transport: { write(Uint8Array) }. Feed received bytes with feed().
    constructor(transport) { this.t = transport; this.seq = 0; this.buf = []; this.waiting = new Map(); this.node = BROADCAST; this.onPacket = null; this.onTraffic = null; }
    feed(bytes) {
      for (const b of bytes) {
        if (b !== 0) { this.buf.push(b); continue; }
        const frame = Uint8Array.from(this.buf); this.buf = [];
        if (!frame.length) continue;
        const p = parseFrame(frame);
        if (!p) continue;
        if (this.onTraffic) this.onTraffic('rx', p);
        if (p.type === T.REPLY && this.waiting.has(p.seq)) { const w = this.waiting.get(p.seq); this.waiting.delete(p.seq); clearTimeout(w.timer); w.resolve(p); }
        else if (this.onPacket) this.onPacket(p);
      }
    }
    request(id, payload = [], timeout = 1500) {
      const seq = this.seq = (this.seq + 1) & 0xffff;
      return new Promise((resolve, reject) => {
        const timer = setTimeout(() => { this.waiting.delete(seq); reject(new Error('no reply to command 0x' + id.toString(16) + ' within ' + timeout + ' ms')); }, timeout);
        this.waiting.set(seq, { resolve, timer });
        if (this.onTraffic) this.onTraffic('tx', { type: T.CMD, dst: this.node, seq, id, payload });
        this.t.write(buildFrame(T.CMD, HOST, this.node, seq, id, payload));
      });
    }
    async ok(id, payload) {
      const p = await this.request(id, payload);
      if (p.payload[0]) throw new Error('0x' + id.toString(16) + ' failed: ' + (STATUS[p.payload[0]] || p.payload[0]));
      return p;
    }
    async connect() {
      const ping = await this.ok(CMD.PING, [0x61]); this.node = ping.src;
      const hello = await this.ok(CMD.HELLO);
      const info = { node: hello.payload[2], proto: hello.payload[1], fw: String.fromCharCode(...hello.payload.subarray(3)) };
      const bytes = []; let total = null;
      while (total === null || bytes.length < total) {
        const r = await this.ok(CMD.SCHEMA, [bytes.length & 255, bytes.length >> 8]);
        total = r.payload[1] | (r.payload[2] << 8);
        const chunk = r.payload.subarray(3);
        if (!chunk.length) break;
        bytes.push(...chunk);
      }
      info.schema = JSON.parse(new TextDecoder().decode(Uint8Array.from(bytes)));
      return info;
    }
    async getParam(p) { const r = await this.ok(CMD.GET, [p.id & 255, p.id >> 8]); return unpack(p.type, r.payload.subarray(1)); }
    async setParam(p, v) { return this.ok(CMD.SET, [p.id & 255, p.id >> 8, ...pack(p.type, v)]); }
    // Command args are described as "name:type,name:type"; values are given in order.
    async runCommand(c, values = []) {
      const spec = c.args ? c.args.split(',').map(s => s.split(':')) : [];
      const payload = []; spec.forEach(([, ty], i) => payload.push(...pack(ty, ty === 'f32' ? parseFloat(values[i]) : parseInt(values[i], 10))));
      return this.ok(c.id, payload);
    }
  }

  // Telemetry stream (type Stream, id 1), 23 bytes: u32 t_ms, f32 pos_deg, f32 target_deg, f32 speed_dps,
  // u8 flags (bit0 moving, bit1 enabled, bit2 fault), u8 tmc temperature level, f32 chip temperature C, u8 tmc status.
  function parseStream(payload) {
    if (payload.length < 23) return null;
    const v = new DataView(Uint8Array.from(payload).buffer);
    return { t: v.getUint32(0, true) / 1000, pos: v.getFloat32(4, true), target: v.getFloat32(8, true), speed: v.getFloat32(12, true),
             moving: !!(payload[16] & 1), enabled: !!(payload[16] & 2), fault: !!(payload[16] & 4), tmcTemp: payload[17],
             chipTemp: v.getFloat32(18, true), tmcStatus: payload[22] };
  }

  const api = { parseStream, crc16, cobsEncode, cobsDecode, buildFrame, parseFrame, pack, unpack, Session, T, CMD, STATUS, FLAG, HOST, BROADCAST };
  if (typeof module !== 'undefined' && module.exports) module.exports = api; else root.Actua = api;
})(typeof globalThis !== 'undefined' ? globalThis : this);
