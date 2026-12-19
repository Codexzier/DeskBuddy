// DeskBuddy Weboberfläche (Layout A). Kein Framework, keine Internet-Abhängigkeit.
'use strict';

const $ = (s) => document.querySelector(s);
const $$ = (s) => [...document.querySelectorAll(s)];
let settings = null;
let statusTimer = null;
let clockBase = null; // { device: Date, local: ms }

// ------------------------------------------------------------------ API

async function api(method, url, body) {
  const opt = { method, headers: {} };
  if (body !== undefined) {
    opt.headers['Content-Type'] = 'application/json';
    opt.body = JSON.stringify(body);
  }
  const res = await fetch(url, opt);
  let data = null;
  try { data = await res.json(); } catch (e) { data = {}; }
  if (res.status === 401) { showLogin(); throw new Error(data.fehler || 'Bitte anmelden'); }
  if (!res.ok) { const err = new Error(data.fehler || 'Fehler ' + res.status); err.data = data; throw err; }
  return data;
}

function toast(msg, isErr) {
  const t = document.createElement('div');
  t.className = 'toast' + (isErr ? ' err' : '');
  t.textContent = msg;
  $('#toasts').appendChild(t);
  setTimeout(() => t.remove(), 3000);
}

function seg(el, value) { $$(el + ' button').forEach((b) => b.classList.toggle('on', b.dataset.v === value)); }
function segValue(el) { const b = $(el + ' button.on'); return b ? b.dataset.v : null; }
function bindSeg(el, onChange) {
  $$(el + ' button').forEach((b) => b.addEventListener('click', (e) => { e.preventDefault(); seg(el, b.dataset.v); if (onChange) onChange(b.dataset.v); }));
}

function fmtBytes(n) {
  if (n >= 1e9) return (n / 1e9).toFixed(1) + ' GB';
  if (n >= 1e6) return (n / 1e6).toFixed(1) + ' MB';
  return Math.round(n / 1e3) + ' KB';
}
function fmtDuration(s) { return s < 60 ? s + ' s' : (s % 60 ? Math.floor(s / 60) + ' min ' + (s % 60) + ' s' : s / 60 + ' min'); }
function fmtDate(iso) {
  if (!iso) return '';
  const d = new Date(iso);
  return isNaN(d) ? iso : d.toLocaleDateString('de-DE') + ' ' + d.toLocaleTimeString('de-DE', { hour: '2-digit', minute: '2-digit' });
}

// ------------------------------------------------------------------ Anmeldung

function showLogin() {
  clearInterval(statusTimer);
  $('#app').classList.add('hidden');
  $('#login').classList.remove('hidden');
  $('#pinInput').value = '';
  $('#pinInput').focus();
}

function buildKeypad() {
  const keys = ['1', '2', '3', '4', '5', '6', '7', '8', '9', '⌫', '0', 'OK'];
  const kp = $('#keypad');
  keys.forEach((k) => {
    const b = document.createElement('button');
    b.type = k === 'OK' ? 'submit' : 'button';
    b.textContent = k;
    if (k !== 'OK') b.addEventListener('click', () => {
      const inp = $('#pinInput');
      inp.value = k === '⌫' ? inp.value.slice(0, -1) : (inp.value + k).slice(0, 8);
    });
    kp.appendChild(b);
  });
  $('#loginForm').addEventListener('submit', async (e) => {
    e.preventDefault();
    $('#loginErr').textContent = '';
    try {
      await api('POST', '/api/login', { pin: $('#pinInput').value, merken: $('#remember').checked });
      startApp();
    } catch (err) {
      $('#loginErr').textContent = err.message;
      $('#pinInput').value = '';
    }
  });
}

// ------------------------------------------------------------------ App / Navigation

async function startApp() {
  try {
    settings = await api('GET', '/api/einstellungen');
  } catch (e) { return; }
  $('#login').classList.add('hidden');
  $('#app').classList.remove('hidden');
  fillSettings();
  route();
  refreshStatus();
  clearInterval(statusTimer);
  statusTimer = setInterval(refreshStatus, 5000);
}

function route() {
  const page = (location.hash || '#uebersicht').slice(1);
  $$('nav a').forEach((a) => a.classList.toggle('active', a.dataset.page === page));
  $$('main .page').forEach((p) => p.classList.toggle('hidden', p.dataset.page !== page));
  if (page === 'bilder') loadPhotos();
  if (page === 'anzeige') fillSettings();
}
window.addEventListener('hashchange', route);

async function refreshStatus() {
  let s;
  try { s = await api('GET', '/api/status'); } catch (e) { return; }
  const online = !!s.wlan.ip;
  $('#hdrWifiDot').className = 'dot ' + (s.wlan.rueckfall ? 'warn' : online ? 'ok' : 'err');
  $('#hdrWifi').textContent = online ? s.wlan.ssid + ' ' + s.wlan.rssi + ' dBm' : 'kein WLAN';
  const pct = s.speicher.gesamt ? Math.round((100 * s.speicher.belegt) / s.speicher.gesamt) : 0;
  $('#hdrStore').textContent = s.speicher.ort + ' ' + pct + ' %';
  $('#version').textContent = 'v' + s.version;
  if (s.zeit_gueltig && s.uhrzeit) clockBase = { device: new Date(s.uhrzeit), local: Date.now() };
  tickClock();

  seg('#viewSeg', s.ansicht);
  $('#ovWifi').textContent = online ? s.wlan.rssi + ' dBm' : 'getrennt';
  $('#ovIp').textContent = online ? s.wlan.ssid + ' · ' + s.wlan.ip : (s.wlan.rueckfall ? 'Access Point aktiv' : '');
  $('#ovStore').textContent = pct + ' %';
  $('#ovStoreInfo').textContent = s.speicher.ort + ': ' + fmtBytes(s.speicher.belegt) + ' von ' + fmtBytes(s.speicher.gesamt);
  $('#ovPhotos').textContent = s.bilder;
  $('#ovRadar').textContent = s.radar ? 'verbunden' : 'keine Daten';
  $('#ovVersion').textContent = s.version;
  $('#ovHeap').textContent = 'freier Speicher ' + fmtBytes(s.frei_heap);
  $('#ovTimeInfo').textContent = s.zeit_gueltig ? 'per NTP, Europe/Berlin' : 'noch keine Uhrzeit (NTP) – Bildschirm-Aus-Zeiten ruhen';
  $('#wifiInfo').textContent = online ? 'Verbunden mit ' + s.wlan.ssid + ' (' + s.wlan.ip + ')' : 'Nicht verbunden';
}

function tickClock() {
  if (!clockBase) { $('#hdrTime').textContent = '--'; $('#ovTime').textContent = '--'; return; }
  const d = new Date(clockBase.device.getTime() + (Date.now() - clockBase.local));
  const day = d.toLocaleDateString('de-DE', { weekday: 'short', day: '2-digit', month: '2-digit' });
  const time = d.toLocaleTimeString('de-DE', { hour: '2-digit', minute: '2-digit' });
  $('#hdrTime').textContent = day + ' ' + time;
  $('#ovTime').textContent = time;
}
setInterval(tickClock, 10000);

// ------------------------------------------------------------------ Einstellungen

function fillSettings() {
  if (!settings) return;
  const s = settings;
  seg('#orientSeg', s.display.ausrichtung);
  $('#bright').value = s.display.helligkeit;
  $('#offOn').checked = s.bildschirm.aus_aktiv;
  $('#offFrom').value = s.bildschirm.aus_von;
  $('#offTo').value = s.bildschirm.aus_bis;
  $('#wake').value = s.bildschirm.wach_s;
  $('#interval').value = s.bilderrahmen.intervall_s;
  $('#intervalNum').value = s.bilderrahmen.intervall_s;
  $('#radarOn').checked = s.augen.radar;
  $('#mirror').checked = s.augen.spiegeln;
  $('#eyeColor').value = s.augen.farbe.toLowerCase();
  $('#order').value = s.bilderrahmen.reihenfolge;
  seg('#fitSeg', s.bilderrahmen.darstellung);
  seg('#viewSeg', s.ansicht);
  updateLabels();
}

function updateLabels() {
  $('#brightVal').textContent = $('#bright').value + ' %';
  $('#wakeVal').textContent = fmtDuration(+$('#wake').value);
  $('#intVal').textContent = $('#interval').value + ' Sekunden';
}

async function saveSettings(partial) {
  $('#setErr').textContent = '';
  try {
    settings = await api('PUT', '/api/einstellungen', partial);
    fillSettings();
    toast('Gespeichert');
    return true;
  } catch (err) {
    const f = (err.data && err.data.fehler_felder) || {};
    $('#setErr').textContent = Object.values(f).join(' · ') || err.message;
    toast(err.message, true);
    return false;
  }
}

function bindSettings() {
  ['#bright', '#wake', '#interval'].forEach((id) => $(id).addEventListener('input', updateLabels));
  $('#interval').addEventListener('input', () => { $('#intervalNum').value = $('#interval').value; });
  $('#intervalNum').addEventListener('input', () => { $('#interval').value = $('#intervalNum').value; updateLabels(); });
  bindSeg('#orientSeg');
  $('#saveSettings').addEventListener('click', () => saveSettings({
    display: { ausrichtung: segValue('#orientSeg'), helligkeit: +$('#bright').value },
    bildschirm: { aus_aktiv: $('#offOn').checked, aus_von: $('#offFrom').value, aus_bis: $('#offTo').value, wach_s: +$('#wake').value },
    bilderrahmen: { intervall_s: +$('#intervalNum').value },
    augen: { radar: $('#radarOn').checked, spiegeln: $('#mirror').checked, farbe: $('#eyeColor').value.toUpperCase() },
  }));
  bindSeg('#viewSeg', async (v) => {
    try { await api('POST', '/api/ansicht', { ansicht: v }); settings.ansicht = v; } catch (e) { toast(e.message, true); }
  });
  $('#order').addEventListener('change', async () => {
    if (await saveSettings({ bilderrahmen: { reihenfolge: $('#order').value } })) loadPhotos();
  });
  bindSeg('#fitSeg', (v) => saveSettings({ bilderrahmen: { darstellung: v } }));
}

// ------------------------------------------------------------------ Bilder

async function loadPhotos() {
  let data;
  try { data = await api('GET', '/api/bilder'); } catch (e) { return; }
  const grid = $('#grid');
  grid.innerHTML = '';
  $('#gridEmpty').classList.toggle('hidden', data.bilder.length > 0);
  const sp = data.speicher;
  $('#photoStore').textContent = data.bilder.length + ' Bilder · ' + sp.ort + ': ' + fmtBytes(sp.belegt) + ' belegt, ' + fmtBytes(sp.gesamt - sp.belegt) + ' frei';
  data.bilder.forEach((b) => {
    const t = document.createElement('div');
    t.className = 'tile';
    const img = document.createElement('img');
    img.loading = 'lazy';
    img.src = '/bilder/' + b.hoch;
    img.alt = b.name;
    const meta = document.createElement('div');
    meta.className = 'meta';
    const nm = document.createElement('div');
    nm.className = 'name';
    nm.textContent = b.name;
    nm.title = b.name;
    const info = document.createElement('div');
    info.className = 'muted';
    info.textContent = fmtDate(b.aufgenommen) + ' · ' + b.kb + ' KB';
    meta.append(nm, info);
    const del = document.createElement('button');
    del.className = 'btn danger del';
    del.textContent = 'Löschen';
    del.addEventListener('click', async () => {
      if (!confirm('Bild „' + b.name + '“ löschen?')) return;
      try { await api('DELETE', '/api/bilder/' + b.id); loadPhotos(); } catch (e) { toast(e.message, true); }
    });
    t.append(img, meta, del);
    grid.appendChild(t);
  });
}

// Liest DateTimeOriginal (0x9003) aus dem EXIF-Block eines JPEG. Ergebnis "YYYY-MM-DDTHH:MM:SS" oder null.
async function exifDate(file) {
  try {
    const buf = await file.slice(0, 262144).arrayBuffer();
    const v = new DataView(buf);
    if (v.getUint16(0) !== 0xffd8) return null;
    let p = 2;
    while (p + 4 < v.byteLength) {
      const marker = v.getUint16(p);
      const len = v.getUint16(p + 2);
      if (marker === 0xffe1 && v.getUint32(p + 4) === 0x45786966) {
        const t = p + 10; // TIFF-Kopf
        const le = v.getUint16(t) === 0x4949;
        const u16 = (o) => v.getUint16(t + o, le);
        const u32 = (o) => v.getUint32(t + o, le);
        const findTag = (ifd, tag) => {
          const n = u16(ifd);
          for (let i = 0; i < n; i++) {
            const e = ifd + 2 + i * 12;
            if (u16(e) === tag) return e;
          }
          return -1;
        };
        const ifd0 = u32(4);
        const exifPtr = findTag(ifd0, 0x8769);
        let e = -1;
        if (exifPtr >= 0) e = findTag(u32(exifPtr + 8), 0x9003);
        if (e < 0) e = findTag(ifd0, 0x0132); // DateTime als Ersatz
        if (e < 0) return null;
        const off = u32(e + 8);
        let s = '';
        for (let i = 0; i < 19; i++) s += String.fromCharCode(v.getUint8(t + off + i));
        const m = s.match(/^(\d{4}):(\d{2}):(\d{2}) (\d{2}):(\d{2}):(\d{2})$/);
        return m ? `${m[1]}-${m[2]}-${m[3]}T${m[4]}:${m[5]}:${m[6]}` : null;
      }
      if ((marker & 0xff00) !== 0xff00) break;
      p += 2 + len;
    }
  } catch (e) { /* kein EXIF */ }
  return null;
}

function localIso(ms) {
  const d = new Date(ms);
  const z = (n) => String(n).padStart(2, '0');
  return `${d.getFullYear()}-${z(d.getMonth() + 1)}-${z(d.getDate())}T${z(d.getHours())}:${z(d.getMinutes())}:${z(d.getSeconds())}`;
}

// Zeichnet das Bild in w × h (Füllen = mittig zuschneiden, Einpassen = schwarze Ränder) und liefert ein JPEG ≤ 200 KB.
async function renderJpeg(bmp, w, h, fit) {
  const c = document.createElement('canvas');
  c.width = w;
  c.height = h;
  const g = c.getContext('2d');
  g.fillStyle = '#000';
  g.fillRect(0, 0, w, h);
  g.imageSmoothingQuality = 'high';
  const scale = fit === 'einpassen' ? Math.min(w / bmp.width, h / bmp.height) : Math.max(w / bmp.width, h / bmp.height);
  const dw = bmp.width * scale, dh = bmp.height * scale;
  g.drawImage(bmp, (w - dw) / 2, (h - dh) / 2, dw, dh);
  for (const q of [0.85, 0.75, 0.6]) {
    const blob = await new Promise((r) => c.toBlob(r, 'image/jpeg', q));
    if (blob && blob.size <= 200 * 1024) return blob;
  }
  throw new Error('Bild zu groß');
}

function uploadForm(fd, onProgress) {
  return new Promise((resolve, reject) => {
    const x = new XMLHttpRequest();
    x.open('POST', '/api/bilder');
    x.upload.onprogress = (e) => e.lengthComputable && onProgress(e.loaded / e.total);
    x.onload = () => {
      let d = {};
      try { d = JSON.parse(x.responseText); } catch (e) { /* leer */ }
      if (x.status === 401) { showLogin(); reject(new Error('Bitte anmelden')); }
      else if (x.status >= 200 && x.status < 300) resolve(d);
      else reject(new Error(d.fehler || 'Fehler ' + x.status));
    };
    x.onerror = () => reject(new Error('Verbindung unterbrochen'));
    x.send(fd);
  });
}

async function uploadFiles(files) {
  const fit = segValue('#fitSeg') || 'fuellen';
  const queue = $('#queue');
  for (const file of files) {
    const row = document.createElement('div');
    row.className = 'item';
    const label = document.createElement('div');
    label.textContent = file.name;
    const prog = document.createElement('progress');
    prog.max = 1;
    prog.value = 0;
    row.append(label, prog);
    queue.prepend(row);
    try {
      let bmp;
      try { bmp = await createImageBitmap(file, { imageOrientation: 'from-image' }); }
      catch (e) { throw new Error('Format nicht unterstützt'); }
      const hoch = await renderJpeg(bmp, 240, 320, fit);
      const quer = await renderJpeg(bmp, 320, 240, fit);
      bmp.close && bmp.close();
      const date = (await exifDate(file)) || localIso(file.lastModified || Date.now());
      const fd = new FormData();
      fd.append('name', file.name);
      fd.append('aufgenommen', date);
      fd.append('hoch', hoch, 'hoch.jpg');
      fd.append('quer', quer, 'quer.jpg');
      await uploadForm(fd, (f) => { prog.value = f; });
      prog.value = 1;
      label.textContent = '✓ ' + file.name;
    } catch (err) {
      label.textContent = '✗ ' + file.name + ': ' + err.message;
      label.style.color = 'var(--err)';
      prog.remove();
    }
  }
  loadPhotos();
  refreshStatus();
}

function bindPhotos() {
  $('#pickBtn').addEventListener('click', () => $('#fileInput').click());
  $('#fileInput').addEventListener('change', (e) => { uploadFiles([...e.target.files]); e.target.value = ''; });
  const drop = $('#drop');
  ['dragenter', 'dragover'].forEach((ev) => drop.addEventListener(ev, (e) => { e.preventDefault(); drop.classList.add('over'); }));
  ['dragleave', 'drop'].forEach((ev) => drop.addEventListener(ev, (e) => { e.preventDefault(); drop.classList.remove('over'); }));
  drop.addEventListener('drop', (e) => {
    const files = [...e.dataTransfer.files].filter((f) => f.type.startsWith('image/'));
    if (files.length) uploadFiles(files);
  });
  // Bilder irgendwo auf die Seite ziehen: nicht im Browser öffnen
  window.addEventListener('dragover', (e) => e.preventDefault());
  window.addEventListener('drop', (e) => e.preventDefault());
}

// ------------------------------------------------------------------ WLAN & PIN

function bindSystem() {
  $('#logoutBtn').addEventListener('click', async () => { try { await api('POST', '/api/logout'); } catch (e) { /* egal */ } showLogin(); });
  $('#pinForm').addEventListener('submit', async (e) => {
    e.preventDefault();
    $('#pinErr').textContent = '';
    const neu = $('#pinNew').value;
    if (!/^\d{4,8}$/.test(neu)) { $('#pinErr').textContent = 'Die neue PIN muss 4 bis 8 Ziffern haben.'; return; }
    if (neu !== $('#pinNew2').value) { $('#pinErr').textContent = 'Die neuen PINs stimmen nicht überein.'; return; }
    try {
      await api('PUT', '/api/pin', { alt: $('#pinOld').value, neu });
      e.target.reset();
      toast('PIN geändert. Andere Geräte sind abgemeldet.');
    } catch (err) { $('#pinErr').textContent = err.message; }
  });
  $('#logoutAll').addEventListener('click', async () => {
    try { await api('POST', '/api/abmelden-alle'); toast('Andere Geräte abgemeldet'); } catch (e) { toast(e.message, true); }
  });
  $('#reboot').addEventListener('click', async () => {
    if (!confirm('DeskBuddy neu starten?')) return;
    try { await api('POST', '/api/neustart'); toast('Neustart …'); } catch (e) { toast(e.message, true); }
  });
  $('#wifiNew').addEventListener('click', async () => {
    if (!confirm('WLAN neu einrichten? DeskBuddy startet als Access Point und ist bis zur Einrichtung nicht im Heim-WLAN erreichbar.')) return;
    try { await api('POST', '/api/wlan/neu'); toast('Neustart in die Einrichtung …'); } catch (e) { toast(e.message, true); }
  });
  $('#factory').addEventListener('click', async () => {
    const pin = prompt('Werkszustand: WLAN, PIN und Einstellungen werden gelöscht. Zum Bestätigen PIN eingeben:');
    if (!pin) return;
    try { await api('POST', '/api/werkszustand', { pin }); toast('Werkszustand – Neustart …'); } catch (e) { toast(e.message, true); }
  });
}

// ------------------------------------------------------------------ Start

buildKeypad();
bindSettings();
bindPhotos();
bindSystem();
startApp();
