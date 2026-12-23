// Runs the browser protocol code against the host simulator: node web/test_actua.js ./tests/sim_node
const { spawn } = require('child_process');
const A = require('./actua.js');
let fails = 0;
const check = (name, ok, detail = '') => { console.log((ok ? 'PASS  ' : 'FAIL  ') + name + (detail ? '  (' + detail + ')' : '')); if (!ok) fails++; };

(async () => {
  const sim = spawn(process.argv[2]);
  const s = new A.Session({ write: (b) => sim.stdin.write(Buffer.from(b)) });
  sim.stdout.on('data', (d) => s.feed(d));
  try {
    const info = await s.connect();
    check('connect: ping, hello, schema', info.proto === 1 && info.schema.params.length === 7, `node ${info.node}, fw ${info.fw}, ${info.schema.params.length} params, ${info.schema.cmds.length} commands`);
    const by = Object.fromEntries(info.schema.params.map(p => [p.name, p]));
    check('read a parameter', (await s.getParam(by['demo.value'])) === 100);
    await s.setParam(by['demo.value'], 456);
    check('set and read back', (await s.getParam(by['demo.value'])) === 456);
    let refused = '';
    try { await s.setParam(by['demo.value'], 5000); } catch (e) { refused = e.message; }
    check('out of range refused', /out of range/.test(refused), refused);
    refused = '';
    try { await s.setParam(by['device.uptime_s'], 1); } catch (e) { refused = e.message; }
    check('read-only refused', /read-only/.test(refused), refused);
    await s.setParam(by['demo.enable'], true);
    check('bool round trip', (await s.getParam(by['demo.enable'])) === true);
    const rb = info.schema.cmds.find(c => c.name === 'reboot');
    check('command runs', !!(await s.runCommand(rb)));
    const streams = [];
    s.onPacket = (p) => { if (p.type === A.T.STREAM) streams.push(A.parseStream(p.payload)); };
    await s.runCommand(info.schema.cmds.find(c => c.name === 'stream'), [20]);
    await s.getParam(by['demo.value']);
    await new Promise(r => setTimeout(r, 200));
    const st = streams[streams.length - 1];
    check('telemetry stream decodes', st && st.pos === 12.5 && st.target === 90 && st.speed === -3.25 && st.moving && st.enabled && !st.fault && st.tmcTemp === 1 && st.chipTemp === 41.5 && st.tmcStatus === 16, st ? JSON.stringify(st) : 'no stream packet');
    check('codec round trips a frame with zeros', (() => { const f = A.buildFrame(1, 0, 5, 0, 0, [0, 0, 1, 0]); const p = A.parseFrame(f.subarray(1, f.length - 1)); return p && p.payload.length === 4; })());
  } catch (e) { console.log('FAIL  ' + e.message); fails++; }
  sim.kill();
  console.log(fails ? fails + ' check(s) failed' : 'all checks passed');
  process.exit(fails ? 1 : 0);
})();
