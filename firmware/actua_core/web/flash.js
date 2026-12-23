'use strict';
// Flash panel: writes a release image to an ESP32-C6 over Web Serial with esptool-js (vendored in vendor/).
// The page's normal connection is closed first (a port can only be open once), and after flashing the board
// re-enumerates, so the user reconnects with the normal Connect button. A chosen node id is applied then.
(function () {
  const $ = (id) => document.getElementById(id);
  let releases = [];

  async function loadManifest() {
    const sel = $('fwSel');
    try {
      const r = await fetch('firmware/manifest.json', { cache: 'no-store' });
      if (!r.ok) throw new Error('HTTP ' + r.status);
      releases = (await r.json()).releases || [];
    } catch (e) {
      sel.innerHTML = '<option>no firmware found</option>';
      $('fwInfo').textContent = 'Could not read firmware/manifest.json (' + e.message + '). Serve this folder over http://localhost, or run tools/make_release.py.';
      $('btnFlash').disabled = true;
      return;
    }
    sel.innerHTML = '';
    releases.forEach((rel, i) => { const o = document.createElement('option'); o.value = i; o.textContent = rel.name; sel.appendChild(o); });
    sel.onchange = showInfo; showInfo();
  }
  function showInfo() {
    const r = releases[$('fwSel').value];
    $('fwInfo').textContent = r ? r.built + ' · ' + (r.size / 1024).toFixed(0) + ' KB · sha256 ' + r.sha256.slice(0, 12) + '…' + (r.notes ? ' · ' + r.notes : '') : '';
  }
  const hexOf = (buf) => Array.from(new Uint8Array(buf)).map(b => b.toString(16).padStart(2, '0')).join('');
  const say = (t, bad) => { const e = $('flashMsg'); e.textContent = t; e.className = bad ? 'err' : 'note'; };

  async function flash() {
    const rel = releases[$('fwSel').value];
    if (!rel) return;
    const node = $('fwNode').value.trim();
    if (node !== '' && !(+node >= 1 && +node <= 254)) { say('Node id must be 1 to 254, or empty to keep the default.', true); return; }
    if (!confirm('Write ' + rel.name + ' to a board? This replaces the firmware on it (saved settings are kept unless you factory reset).')) return;
    $('btnFlash').disabled = true; $('fwBar').value = 0;
    try {
      say('Downloading firmware...');
      const bin = await (await fetch('firmware/' + rel.file, { cache: 'no-store' })).arrayBuffer();
      if (hexOf(await crypto.subtle.digest('SHA-256', bin)) !== rel.sha256) throw new Error('checksum mismatch, the file does not match the manifest');
      if (window.actuaDisconnect) await window.actuaDisconnect();
      const esp = await import('./vendor/esptool-js.js');
      say('Choose the board\'s port in the browser prompt. If the board does not show up, hold BOOT while plugging it in.');
      const port = await navigator.serial.requestPort();
      const transport = new esp.Transport(port, false);
      const term = { clean() {}, writeLine: (s) => { $('flashLog').textContent += s + '\n'; }, write: (s) => { $('flashLog').textContent += s; } };
      $('flashLog').textContent = '';
      const loader = new esp.ESPLoader({ transport, baudrate: 460800, terminal: term });
      say('Connecting to the chip...');
      const chip = await loader.main();
      if (!/ESP32-C6/i.test(chip)) throw new Error('this firmware is for the ESP32-C6, the board reports ' + chip);
      say('Writing...');
      const data = new Uint8Array(bin);
      await loader.writeFlash({
        fileArray: [{ data, address: 0 }], flashMode: 'keep', flashFreq: 'keep', flashSize: 'keep', eraseAll: false, compress: true,
        reportProgress: (i, written, total) => { $('fwBar').value = written / total; },
      });
      await loader.after('hard_reset');
      try { await transport.disconnect(); } catch (e) {}
      if (node !== '') localStorage.setItem('actuaPendingNode', node);
      $('fwBar').value = 1;
      say('Done. The board is restarting: click Connect.' + (node !== '' ? ' Node id ' + node + ' will be applied when you connect.' : ''));
    } catch (e) {
      say('Flash failed: ' + e.message, true);
    }
    $('btnFlash').disabled = false;
  }

  $('btnFlash').onclick = flash;
  if (!('serial' in navigator)) $('btnFlash').disabled = true;
  loadManifest();
})();
