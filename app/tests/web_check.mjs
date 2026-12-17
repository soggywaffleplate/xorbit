// The browser emulator's app.wasm run in node, as web/emu/worklet.js runs it: two copies on the same timeline, one has
// a K knob turned while a note plays; their sound must differ after it (and be the same before).
//   node tests/web_check.mjs build/web/emu/app.wasm
import { readFileSync } from 'node:fs';
const wasm = readFileSync(process.argv[2]);
async function boot() {
  const s = { mem: null, t: 0 };
  const wasi = { clock_time_get: (id, p, out) => { new DataView(s.mem.buffer).setBigUint64(out, BigInt(Math.round(s.t * 1e9)), true); return 0; },
    fd_write: (fd, iov, n, out) => { new DataView(s.mem.buffer).setUint32(out, 0, true); return 0; }, proc_exit: () => {} };
  const stub = new Proxy(wasi, { get: (o, k) => (k in o ? o[k] : () => 0) });
  const env = new Proxy({}, { get: () => () => 0 });
  const { instance } = await WebAssembly.instantiate(wasm, { wasi_snapshot_preview1: stub, env });
  s.ex = instance.exports; s.mem = s.ex.memory; if (s.ex._initialize) s.ex._initialize();
  s.ex.web_master(2800); s.ex.web_boot();
  s.run = (sec) => { const out = []; for (let i = 0; i < Math.round(sec * 44100 / 128); i++) { s.ex.web_render(128); s.t += 128 / 44100; out.push(...new Float32Array(s.mem.buffer, s.ex.web_out_l(), 128)); } return out; };
  return s;
}
const diff = (a, b) => { let d = 0; for (let i = 0; i < a.length; i++) d += Math.abs(a[i] - b[i]); return d / a.length; };
const A = await boot(), B = await boot();
for (const s of [A, B]) { s.run(4.8); s.ex.web_keys(1 << 7); }   // (after the intro: it takes no input)
const a0 = A.run(0.4), b0 = B.run(0.4);
for (let k = 0; k < 3; k++) { B.ex.web_enc(3, 1); A.run(0.08); B.run(0.08); }   // K1 (the first number), three detents, in B only
A.run(0.4); B.run(0.4);
const a1 = A.run(0.5), b1 = B.run(0.5);
console.log('before the turn', diff(a0, b0).toFixed(4), '| after', diff(a1, b1).toFixed(4));
process.exit(diff(a0, b0) < 1e-6 && diff(a1, b1) > 0.005 ? 0 : 1);
