// DeskBuddy Weboberfläche (Layout A). Kein Framework, keine Internet-Abhängigkeit.
'use strict';

const $ = (s) => document.querySelector(s);
const $$ = (s) => [...document.querySelectorAll(s)];
let settings = null;
let statusTimer = null;
let clockBase = null; // { device: Date, local: ms }
let currentPage = '';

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
  statusTimer = setInterval(() => {
    refreshStatus();
    if (currentPage === 'musik') { loadMusic(false); loadNews(); }
    if (currentPage === 'lampe') loadLamp();
  }, 5000);
}

function route() {
  const page = (location.hash || '#uebersicht').slice(1);
  $$('nav a').forEach((a) => a.classList.toggle('active', a.dataset.page === page));
  $$('main .page').forEach((p) => p.classList.toggle('hidden', p.dataset.page !== page));
  if (page === 'bilder') loadPhotos();
  if (page === 'anzeige') fillSettings();
  if (page === 'uebersicht') loadWeather();
  if (page === 'musik') { loadMusic(true); fillNewsForm(); loadNews(); }
  if (page === 'lampe') { fillLampForm(); loadLamp(); }
  currentPage = page;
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
  $('#hdrTime').title = s.zeit_gueltig ? 'Uhrzeit per NTP, Europe/Berlin' : 'noch keine Uhrzeit (NTP) – Bildschirm-Aus-Zeiten ruhen';
  $('#wifiInfo').textContent = online ? 'Verbunden mit ' + s.wlan.ssid + ' (' + s.wlan.ip + ')' : 'Nicht verbunden';
}

function tickClock() {
  if (!clockBase) { $('#hdrTime').textContent = '--'; return; }
  const d = new Date(clockBase.device.getTime() + (Date.now() - clockBase.local));
  const day = d.toLocaleDateString('de-DE', { weekday: 'short', day: '2-digit', month: '2-digit' });
  const time = d.toLocaleTimeString('de-DE', { hour: '2-digit', minute: '2-digit' });
  $('#hdrTime').textContent = day + ' ' + time;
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

function uploadForm(fd, onProgress) { return uploadTo('/api/bilder', fd, onProgress); }

function uploadTo(url, fd, onProgress) {
  return new Promise((resolve, reject) => {
    const x = new XMLHttpRequest();
    x.open('POST', url);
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

// ------------------------------------------------------------------ Wetter

const WX_ICONS = [[[0, 1], '☀️', '🌙'], [[2], '⛅', '☁️'], [[3], '☁️', '☁️'], [[45, 48], '🌫️', '🌫️'],
  [[71, 73, 75, 77, 85, 86], '❄️', '❄️'], [[95, 96, 99], '⛈️', '⛈️']];
function wxIcon(code, day = true) {
  if (code == null || code < 0) return '';
  for (const [codes, d, n] of WX_ICONS) if (codes.includes(code)) return day ? d : n;
  return '🌧️';
}

async function loadWeather() {
  let w;
  try { w = await api('GET', '/api/wetter'); } catch (e) { return; }
  $('#wxPlace').textContent = '· ' + w.ort;
  if (!w.gueltig) {
    $('#wxTemp').textContent = '--';
    $('#wxText').textContent = w.fehler ? 'noch keine Daten (' + w.fehler + ')' : 'noch keine Daten';
    $('#wxIcon').textContent = '';
    $('#wxDays').innerHTML = '';
    return;
  }
  $('#wxIcon').textContent = wxIcon(w.code, w.tag);
  $('#wxTemp').textContent = Math.round(w.temperatur) + ' °C';
  $('#wxText').innerHTML = '';
  $('#wxText').append(w.text, document.createElement('br'), 'Luftfeuchte ' + w.feuchte + ' % · Wind ' + w.wind + ' km/h');
  const names = ['Heute', 'Morgen', 'Übermorgen'];
  $('#wxDays').innerHTML = '';
  (w.tage || []).forEach((t, i) => {
    const d = document.createElement('div');
    d.title = t.text;
    const n = document.createElement('b');
    n.textContent = names[i];
    d.append(n, document.createElement('br'), wxIcon(t.code) + ' ' + t.max + '° / ' + t.min + '°');
    $('#wxDays').appendChild(d);
  });
}

async function searchPlace() {
  const q = $('#wxSearch').value.trim();
  const box = $('#wxResults');
  if (q.length < 2) return;
  box.innerHTML = '<div class="muted small">Suche …</div>';
  try {
    const r = await fetch('https://geocoding-api.open-meteo.com/v1/search?count=6&language=de&name=' + encodeURIComponent(q));
    const d = await r.json();
    box.innerHTML = '';
    (d.results || []).forEach((p) => {
      const b = document.createElement('button');
      b.type = 'button';
      const n = document.createElement('span');
      n.textContent = p.name;
      const info = document.createElement('span');
      info.className = 'muted small';
      info.textContent = [p.admin1, p.country].filter(Boolean).join(', ');
      b.append(n, info);
      b.addEventListener('click', async () => {
        if (await saveSettings({ wetter: { ort: p.name.slice(0, 40), lat: +p.latitude.toFixed(4), lon: +p.longitude.toFixed(4) } })) {
          $('#wxDialog').close();
          $('#wxPlace').textContent = '· ' + p.name;
          $('#wxText').textContent = 'wird geladen …';
          setTimeout(loadWeather, 4000);
        }
      });
      box.appendChild(b);
    });
    if (!box.children.length) box.innerHTML = '<div class="muted small">Kein Ort gefunden.</div>';
  } catch (e) {
    box.innerHTML = '<div class="err-text">Ortssuche nicht erreichbar (Internet nötig).</div>';
  }
}

function bindWeather() {
  $('#wxChange').addEventListener('click', () => { $('#wxResults').innerHTML = ''; $('#wxDialog').showModal(); $('#wxSearch').focus(); });
  $('#wxGo').addEventListener('click', searchPlace);
  $('#wxSearch').addEventListener('keydown', (e) => { if (e.key === 'Enter') { e.preventDefault(); searchPlace(); } });
}

// ------------------------------------------------------------------ Musik

let musicCount = -1;
const fmtTime = (s) => Math.floor(s / 60) + ':' + String(s % 60).padStart(2, '0');

async function loadMusic(full) {
  let m;
  try { m = await api('GET', '/api/musik'); } catch (e) { return; }
  $('#muTitle').textContent = m.titel ? m.titel.replace(/\.mp3$/i, '') : '–';
  $('#muTime').textContent = m.dauer_s ? fmtTime(m.position_s) + ' / ' + fmtTime(m.dauer_s) : (m.pausiert ? 'pausiert' : '');
  $('#muProg').value = m.dauer_s ? m.position_s / m.dauer_s : 0;
  $('#muPlay').textContent = m.spielt ? '⏸' : '▶';
  if (document.activeElement !== $('#muVol')) $('#muVol').value = m.lautstaerke;
  $('#muVolVal').textContent = $('#muVol').value;
  $('#muDir').textContent = m.ordner + ' (' + m.speicher_ort + ', ' + fmtBytes(m.speicher_frei) + ' frei)';
  $('#muErr').textContent = m.codec ? '' : 'Audio-Codec antwortet nicht – Lautsprecher bleibt stumm.';
  if (!full && m.titelliste.length === musicCount) {
    $$('#muList tr').forEach((tr, i) => tr.classList.toggle('on', i === m.index));
    return;
  }
  musicCount = m.titelliste.length;
  const tbl = $('#muList');
  tbl.innerHTML = '';
  $('#muEmpty').classList.toggle('hidden', m.titelliste.length > 0);
  m.titelliste.forEach((t, i) => {
    const tr = document.createElement('tr');
    tr.classList.toggle('on', i === m.index);
    const name = document.createElement('td');
    name.textContent = t.name.replace(/\.mp3$/i, '');
    const size = document.createElement('td');
    size.className = 'muted small act';
    size.textContent = fmtBytes(t.kb * 1024);
    const act = document.createElement('td');
    act.className = 'act';
    const play = document.createElement('button');
    play.className = 'btn small';
    play.textContent = '▶ Abspielen';
    play.addEventListener('click', () => musicCmd({ aktion: 'play', index: i }));
    const del = document.createElement('button');
    del.className = 'btn small danger';
    del.textContent = 'Löschen';
    del.style.marginLeft = '6px';
    del.addEventListener('click', async () => {
      if (!confirm('„' + t.name + '“ löschen?')) return;
      try { await api('DELETE', '/api/musik?datei=' + encodeURIComponent(t.name)); setTimeout(() => loadMusic(true), 400); } catch (e) { toast(e.message, true); }
    });
    act.append(play, del);
    tr.append(name, size, act);
    tbl.appendChild(tr);
  });
}

async function musicCmd(body) {
  try { await api('POST', '/api/musik/steuerung', body); setTimeout(() => loadMusic(false), 400); } catch (e) { toast(e.message, true); }
}

function uploadMusic(files) {
  const queue = $('#muQueue');
  (async () => {
    for (const f of files) {
      const row = document.createElement('div');
      row.className = 'item';
      const label = document.createElement('div');
      label.textContent = f.name;
      const prog = document.createElement('progress');
      prog.max = 1;
      prog.value = 0;
      row.append(label, prog);
      queue.prepend(row);
      try {
        if (!/\.mp3$/i.test(f.name)) throw new Error('nur MP3');
        if (f.size > 40 * 1024 * 1024) throw new Error('größer als 40 MB');
        const fd = new FormData();
        fd.append('datei', f, f.name);
        await uploadTo('/api/musik', fd, (p) => { prog.value = p; });
        label.textContent = '✓ ' + f.name;
        prog.value = 1;
      } catch (err) {
        label.textContent = '✗ ' + f.name + ': ' + err.message;
        label.style.color = 'var(--err)';
        prog.remove();
      }
    }
    setTimeout(() => loadMusic(true), 500);
  })();
}

function bindMusic() {
  $('#muPrev').addEventListener('click', () => musicCmd({ aktion: 'zurueck' }));
  $('#muPlay').addEventListener('click', () => musicCmd({ aktion: 'umschalten' }));
  $('#muNext').addEventListener('click', () => musicCmd({ aktion: 'vor' }));
  $('#muStop').addEventListener('click', () => musicCmd({ aktion: 'stopp' }));
  $('#muVol').addEventListener('input', () => { $('#muVolVal').textContent = $('#muVol').value; });
  $('#muVol').addEventListener('change', () => musicCmd({ aktion: 'lautstaerke', wert: +$('#muVol').value }));
  $('#muPick').addEventListener('click', () => $('#muFile').click());
  $('#muFile').addEventListener('change', (e) => { uploadMusic([...e.target.files]); e.target.value = ''; });
  const drop = $('#muDrop');
  ['dragenter', 'dragover'].forEach((ev) => drop.addEventListener(ev, (e) => { e.preventDefault(); drop.classList.add('over'); }));
  ['dragleave', 'drop'].forEach((ev) => drop.addEventListener(ev, (e) => { e.preventDefault(); drop.classList.remove('over'); }));
  drop.addEventListener('drop', (e) => { const f = [...e.dataTransfer.files]; if (f.length) uploadMusic(f); });
}

// ------------------------------------------------------------------ Nachrichten

const NEWS_VOICE = {
  aus: ['', 'Sprachbefehl ausgeschaltet'],
  modell_fehlt: ['err', 'Sprachmodell fehlt – einmalig „pio run -t uploadmodel“ ausführen'],
  fehler: ['err', 'Spracherkennung startet nicht (Mikrofon/Codec prüfen)'],
  startet: ['warn', 'Spracherkennung startet …'],
  lauscht: ['ok', 'Hört auf „Hi ESP“'],
  hoert: ['ok', 'Hört zu: jetzt „newsletter“ sagen'],
  pausiert: ['warn', 'Pausiert, solange etwas abgespielt wird'],
};

function fillNewsForm() {
  if (!settings || !settings.nachrichten) return;
  const n = settings.nachrichten;
  $('#nwVoiceOn').checked = n.sprache;
  const sel = $('#nwFeedSel');
  const known = [...sel.options].some((o) => o.value === n.feed);
  sel.value = known ? n.feed : 'eigen';
  $('#nwFeed').value = known ? '' : n.feed;
  $('#nwFeedWrap').classList.toggle('hidden', known);
}

async function loadNews() {
  let n;
  try { n = await api('GET', '/api/nachrichten'); } catch (e) { return; }
  const [cls, text] = NEWS_VOICE[n.sprache.zustand] || ['', n.sprache.zustand];
  $('#nwDot').className = 'dot ' + cls;
  $('#nwVoice').textContent = text;
  const st = { bereit: '', laedt: 'Folge wird geladen …', spielt: 'Spielt: ' + n.titel, fehler: '' }[n.status];
  $('#nwState').textContent = st || (n.titel && n.status === 'bereit' ? 'Zuletzt: ' + n.titel : '');
  $('#nwErr').textContent = n.status === 'fehler' ? n.fehler : '';
  $('#nwStop').disabled = !(n.status === 'laedt' || n.status === 'spielt');
}

async function newsCmd(aktion) {
  $('#nwErr').textContent = '';
  try { await api('POST', '/api/nachrichten', { aktion }); setTimeout(() => { loadNews(); loadMusic(false); }, 1500); } catch (e) { $('#nwErr').textContent = e.message; }
}

function bindNews() {
  $('#nwPlay').addEventListener('click', () => newsCmd('abspielen'));
  $('#nwStop').addEventListener('click', () => newsCmd('stopp'));
  $('#nwVoiceOn').addEventListener('change', async () => {
    if (!(await saveSettings({ nachrichten: { sprache: $('#nwVoiceOn').checked } }))) fillNewsForm();
    setTimeout(loadNews, 800);
  });
  $('#nwFeedSel').addEventListener('change', async () => {
    const v = $('#nwFeedSel').value;
    $('#nwFeedWrap').classList.toggle('hidden', v !== 'eigen');
    if (v === 'eigen') { $('#nwFeed').focus(); return; }
    if (!(await saveSettings({ nachrichten: { feed: v } }))) fillNewsForm();
  });
  $('#nwFeed').addEventListener('change', async () => {
    const v = $('#nwFeed').value.trim();
    if (!v) return;
    if (!(await saveSettings({ nachrichten: { feed: v } }))) $('#nwErr').textContent = $('#setErr').textContent;
  });
}

// ------------------------------------------------------------------ Lampe

function fillLampForm() {
  if (!settings) return;
  $('#laAddr').value = settings.lampe.adresse;
  $('#laTarget').value = settings.lampe.ziel;
  $('#laColor').value = settings.lampe.farbe.toLowerCase();
}

async function loadLamp() {
  let l;
  try { l = await api('GET', '/api/lampe'); } catch (e) { return; }
  const dot = $('#laDot');
  if (!l.eingerichtet) {
    dot.className = 'dot';
    $('#laState').textContent = 'Noch nicht eingerichtet – rechts die Adresse des Lightcontrollers eintragen.';
  } else if (!l.erreichbar) {
    dot.className = 'dot err';
    $('#laState').textContent = 'Lightcontroller nicht erreichbar';
  } else {
    dot.className = 'dot ' + (l.an ? 'ok' : '');
    const sc = l.szenen.find((s) => s.id === l.szene);
    $('#laState').textContent = l.an ? (sc ? 'An · Szene „' + sc.name + '“' : 'An') : 'Aus';
  }
  $('#laErr').textContent = l.fehler && l.eingerichtet ? l.fehler : '';
  const box = $('#laScenes');
  box.innerHTML = '';
  l.szenen.forEach((s) => {
    const b = document.createElement('button');
    b.className = 'btn' + (s.id === l.szene ? ' on' : '');
    b.textContent = s.name;
    b.addEventListener('click', () => lampCmd({ aktion: 'szene', id: s.id }));
    box.appendChild(b);
  });
  if (!l.szenen.length) box.innerHTML = '<span class="muted small">keine Szenen</span>';
}

async function lampCmd(body) {
  try { await api('POST', '/api/lampe', body); setTimeout(loadLamp, 800); } catch (e) { $('#laErr').textContent = e.message; }
}

function bindLamp() {
  $('#laOn').addEventListener('click', () => lampCmd({ aktion: 'an' }));
  $('#laOff').addEventListener('click', () => lampCmd({ aktion: 'aus' }));
  $('#laColorBtn').addEventListener('click', async () => {
    const farbe = $('#laColor').value.toUpperCase();
    await saveSettings({ lampe: { farbe } });
    lampCmd({ aktion: 'farbe', farbe });
  });
  $('#laForm').addEventListener('submit', async (e) => {
    e.preventDefault();
    $('#laFormErr').textContent = '';
    const ok = await saveSettings({ lampe: { adresse: $('#laAddr').value.trim(), ziel: $('#laTarget').value.trim() || 'all' } });
    if (!ok) { $('#laFormErr').textContent = $('#setErr').textContent; return; }
    fillLampForm();
    lampCmd({ aktion: 'aktualisieren' });
  });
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
bindWeather();
bindMusic();
bindNews();
bindLamp();
bindPhotos();
bindSystem();
startApp();
