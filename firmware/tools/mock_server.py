#!/usr/bin/env python3
"""Test-Server für die DeskBuddy-Weboberfläche ohne Hardware.

Liefert die Dateien aus data/www und ahmt die REST-Schnittstelle der Firmware nach
(Anmeldung mit PIN, Einstellungen, Bilder-Upload, Einrichtung, Wetter, Musik, Lampe, Nachrichten).

  python3 tools/mock_server.py              # normaler Betrieb, PIN 2468
  python3 tools/mock_server.py --setup      # Ersteinrichtung (WLAN + PIN)
  python3 tools/mock_server.py --port 8080

Dann im Browser http://localhost:8000 öffnen.
"""
import argparse
import datetime as dt
import email
import email.policy
import json
import os
import re
import secrets
import time
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "data", "www")

STATE = {
    "setup": False,
    "pin": "2468",
    "sessions": set(),
    "fails": 0,
    "lock_until": 0,
    "test": "leer",
    "test_ssid": "",
    "settings": {
        "display": {"ausrichtung": "hochkant", "helligkeit": 80},
        "bildschirm": {"aus_aktiv": False, "aus_von": "22:00", "aus_bis": "07:00", "wach_s": 180},
        "bilderrahmen": {"intervall_s": 30, "reihenfolge": "datum_auf", "darstellung": "fuellen"},
        "augen": {"radar": True, "spiegeln": False, "farbe": "#00E5FF"},
        "wetter": {"ort": "Flensburg", "lat": 54.7833, "lon": 9.4333},
        "lampe": {"adresse": "", "farbe": "#FF9329", "ziel": "all"},
        "musik": {"lautstaerke": 10},
        "nachrichten": {"sprache": True,
                        "feed": "https://www.tagesschau.de/multimedia/sendung/tagesschau_in_100_sekunden/podcast-ts100-audio-100~podcast.xml"},
        "ansicht": "augen",
    },
    "music": {"titel": [{"name": "Beispiel - Morgenlied.mp3", "kb": 4210}, {"name": "Beispiel - Regen.mp3", "kb": 6120}],
              "index": -1, "spielt": False, "pausiert": False, "start": 0.0, "pos": 0},
    "lamp": {"an": False, "szene": None},
    "news": {"status": "bereit", "titel": "", "fehler": "", "seit": 0.0},
    "photos": [],
    "next_id": 1,
    "files": {},
}


def jpeg_info(b):
    """Breite, Höhe, progressiv – wie in der Firmware."""
    if b[:2] != b"\xff\xd8":
        return None
    i = 2
    while i + 4 < len(b):
        if b[i] != 0xFF:
            i += 1
            continue
        m = b[i + 1]
        if m == 0xD8 or 0xD0 <= m <= 0xD7 or m == 0x01 or m == 0xFF:
            i += 1 if m == 0xFF else 2
            continue
        ln = (b[i + 2] << 8) | b[i + 3]
        if m in (0xC0, 0xC1, 0xC2):
            h = (b[i + 5] << 8) | b[i + 6]
            w = (b[i + 7] << 8) | b[i + 8]
            return w, h, m == 0xC2
        i += 2 + ln
    return None


def validate_settings(body):
    s = json.loads(json.dumps(STATE["settings"]))
    err = {}
    d = body.get("display", {})
    if "ausrichtung" in d:
        if d["ausrichtung"] in ("hochkant", "quer", "hochkant180", "quer180"):
            s["display"]["ausrichtung"] = d["ausrichtung"]
        else:
            err["display.ausrichtung"] = "hochkant, quer, hochkant180 oder quer180"
    if "helligkeit" in d:
        if isinstance(d["helligkeit"], int) and 10 <= d["helligkeit"] <= 100:
            s["display"]["helligkeit"] = d["helligkeit"]
        else:
            err["display.helligkeit"] = "10 bis 100"
    b = body.get("bildschirm", {})
    if "aus_aktiv" in b:
        s["bildschirm"]["aus_aktiv"] = bool(b["aus_aktiv"])
    for k in ("aus_von", "aus_bis"):
        if k in b:
            if re.fullmatch(r"([01]\d|2[0-3]):[0-5]\d", str(b[k])):
                s["bildschirm"][k] = b[k]
            else:
                err["bildschirm." + k] = "Uhrzeit hh:mm"
    if s["bildschirm"]["aus_von"] == s["bildschirm"]["aus_bis"]:
        err["bildschirm.aus_bis"] = "Von und Bis dürfen nicht gleich sein"
    if "wach_s" in b:
        if isinstance(b["wach_s"], int) and 30 <= b["wach_s"] <= 1800:
            s["bildschirm"]["wach_s"] = b["wach_s"]
        else:
            err["bildschirm.wach_s"] = "30 bis 1800 Sekunden"
    r = body.get("bilderrahmen", {})
    if "intervall_s" in r:
        if isinstance(r["intervall_s"], int) and 5 <= r["intervall_s"] <= 300:
            s["bilderrahmen"]["intervall_s"] = r["intervall_s"]
        else:
            err["bilderrahmen.intervall_s"] = "5 bis 300 Sekunden"
    if "reihenfolge" in r:
        if r["reihenfolge"] in ("datum_auf", "datum_ab", "name_auf", "name_ab"):
            s["bilderrahmen"]["reihenfolge"] = r["reihenfolge"]
        else:
            err["bilderrahmen.reihenfolge"] = "ungültig"
    if "darstellung" in r:
        if r["darstellung"] in ("fuellen", "einpassen"):
            s["bilderrahmen"]["darstellung"] = r["darstellung"]
        else:
            err["bilderrahmen.darstellung"] = "fuellen oder einpassen"
    a = body.get("augen", {})
    for k in ("radar", "spiegeln"):
        if k in a:
            s["augen"][k] = bool(a[k])
    if "farbe" in a:
        if re.fullmatch(r"#[0-9A-Fa-f]{6}", str(a["farbe"])):
            s["augen"]["farbe"] = a["farbe"].upper()
        else:
            err["augen.farbe"] = "Farbe #RRGGBB"
    w = body.get("wetter", {})
    if "ort" in w:
        if isinstance(w["ort"], str) and 1 <= len(w["ort"]) <= 40:
            s["wetter"]["ort"] = w["ort"]
        else:
            err["wetter.ort"] = "1 bis 40 Zeichen"
    for k, lim in (("lat", 90), ("lon", 180)):
        if k in w:
            if isinstance(w[k], (int, float)) and -lim <= w[k] <= lim:
                s["wetter"][k] = round(float(w[k]), 4)
            else:
                err["wetter." + k] = "-%d bis %d" % (lim, lim)
    la = body.get("lampe", {})
    if "adresse" in la:
        a = str(la["adresse"]).strip()
        if a == "" or re.fullmatch(r"[A-Za-z0-9.-]{1,63}(:\d{1,5})?", a):
            s["lampe"]["adresse"] = a
        else:
            err["lampe.adresse"] = "Adresse wie 192.168.178.20:8088"
    if "farbe" in la:
        if re.fullmatch(r"#[0-9A-Fa-f]{6}", str(la["farbe"])):
            s["lampe"]["farbe"] = la["farbe"].upper()
        else:
            err["lampe.farbe"] = "Farbe #RRGGBB"
    if "ziel" in la:
        z = str(la["ziel"])
        if z == "all" or re.fullmatch(r"([0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}", z):
            s["lampe"]["ziel"] = z.upper() if z != "all" else z
        else:
            err["lampe.ziel"] = "all oder MAC wie AA:BB:CC:DD:EE:FF"
    mu = body.get("musik", {})
    if "lautstaerke" in mu:
        if isinstance(mu["lautstaerke"], int) and 0 <= mu["lautstaerke"] <= 21:
            s["musik"]["lautstaerke"] = mu["lautstaerke"]
        else:
            err["musik.lautstaerke"] = "0 bis 21"
    n = body.get("nachrichten", {})
    if "sprache" in n:
        s["nachrichten"]["sprache"] = bool(n["sprache"])
    if "feed" in n:
        f = str(n["feed"]).strip()
        if re.fullmatch(r"https?://[^\s\"]{4,192}", f):
            s["nachrichten"]["feed"] = f
        else:
            err["nachrichten.feed"] = "Adresse eines Podcast-Feeds (https://…, bis 200 Zeichen)"
    return s, err


def news_json():
    n = STATE["news"]
    # Ablauf nachahmen: 2 s laden, 100 s spielen
    if n["status"] == "laedt" and time.time() - n["seit"] > 2:
        n.update(status="spielt", titel="tagesschau in 100 Sekunden, 22.12.2026 07:00 Uhr", seit=time.time())
    if n["status"] == "spielt" and time.time() - n["seit"] > 100:
        n["status"] = "bereit"
    on = STATE["settings"]["nachrichten"]["sprache"]
    zustand = "pausiert" if n["status"] == "spielt" else ("lauscht" if on else "aus")
    return {"status": n["status"], "titel": n["titel"], "fehler": n["fehler"], "feed": STATE["settings"]["nachrichten"]["feed"],
            "sprache": {"aktiv": on, "zustand": zustand, "modell": True, "wake_word": "Hi ESP", "befehl": "newsletter"}}


SCENES = [{"id": "s1", "name": "Gemütlich"}, {"id": "s2", "name": "Lesen"}, {"id": "s3", "name": "Regenbogen"}]


def music_json():
    m = STATE["music"]
    if news_json()["status"] == "spielt":
        n = STATE["news"]
        return {"codec": True, "spielt": True, "pausiert": False, "index": -1, "quelle": "nachrichten", "titel": n["titel"],
                "position_s": int(time.time() - n["seit"]), "dauer_s": 100, "lautstaerke": STATE["settings"]["musik"]["lautstaerke"],
                "ordner": "/musik", "titelliste": m["titel"], "speicher_ort": "microSD", "speicher_frei": 8 * 1024 ** 3}
    pos = m["pos"]
    if m["spielt"]:
        pos += int(time.time() - m["start"])
    dauer = 0
    if m["index"] >= 0:
        dauer = m["titel"][m["index"]]["kb"] // 16  # ~128 kbit/s
        if pos >= dauer:
            pos = dauer
    return {"codec": True, "spielt": m["spielt"], "pausiert": m["pausiert"], "index": m["index"], "quelle": "titel" if m["index"] >= 0 else "",
            "titel": m["titel"][m["index"]]["name"] if m["index"] >= 0 else "", "position_s": pos, "dauer_s": dauer,
            "lautstaerke": STATE["settings"]["musik"]["lautstaerke"], "ordner": "/musik",
            "titelliste": m["titel"], "speicher_ort": "microSD",
            "speicher_frei": 8 * 1024 ** 3 - 120 * 1024 ** 2 - sum(t["kb"] for t in m["titel"]) * 1024}


def music_play(i):
    m = STATE["music"]
    if not m["titel"]:
        return
    m["index"] = i % len(m["titel"])
    m.update(spielt=True, pausiert=False, start=time.time(), pos=0)


def weather_json():
    w = STATE["settings"]["wetter"]
    return {"ort": w["ort"], "gueltig": True, "fehler": "", "temperatur": 4.3, "code": 3, "text": "Bewölkt", "tag": True,
            "feuchte": 87, "wind": 18.4, "alter_s": 120,
            "tage": [{"max": 6, "min": 1, "code": 3, "text": "Bewölkt"},
                     {"max": 5, "min": 0, "code": 61, "text": "Leichter Regen"},
                     {"max": 3, "min": -2, "code": 71, "text": "Leichter Schneefall"}]}


def lamp_json():
    adr = STATE["settings"]["lampe"]["adresse"]
    l = STATE["lamp"]
    return {"eingerichtet": bool(adr), "erreichbar": bool(adr), "an": l["an"], "szene": l["szene"], "fehler": "",
            "szenen": SCENES if adr else []}


def parse_multipart(handler):
    raw = handler.body()
    msg = email.message_from_bytes(b"Content-Type: " + handler.headers["Content-Type"].encode() + b"\r\n\r\n" + raw,
                                   policy=email.policy.HTTP)
    fields, files = {}, {}
    for part in msg.iter_parts():
        name = part.get_param("name", header="content-disposition")
        fn = part.get_filename()
        payload = part.get_payload(decode=True)
        if fn:
            files[fn] = payload
        else:
            fields[name] = payload.decode("utf-8")
    return fields, files


def sorted_photos():
    order = STATE["settings"]["bilderrahmen"]["reihenfolge"]
    p = list(STATE["photos"])
    if order.startswith("datum"):
        p.sort(key=lambda x: (x["aufgenommen"], x["id"]))
    else:
        p.sort(key=lambda x: (x["name"].lower(), x["id"]))
    if order.endswith("_ab"):
        p.reverse()
    return p


class Handler(SimpleHTTPRequestHandler):
    def __init__(self, *a, **kw):
        super().__init__(*a, directory=ROOT, **kw)

    def log_message(self, fmt, *args):
        pass

    # Hilfen
    def send_json(self, code, obj, headers=None):
        data = json.dumps(obj, ensure_ascii=False).encode()
        self.send_response(code)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(data)))
        for k, v in (headers or {}).items():
            self.send_header(k, v)
        self.end_headers()
        self.wfile.write(data)

    def body(self):
        n = int(self.headers.get("Content-Length") or 0)
        return self.rfile.read(n) if n else b""

    def jbody(self):
        try:
            return json.loads(self.body() or b"{}")
        except ValueError:
            return {}

    def token(self):
        m = re.search(r"db_sess=([0-9a-f]{32})", self.headers.get("Cookie", ""))
        return m.group(1) if m else ""

    def authed(self):
        if self.token() in STATE["sessions"]:
            return True
        self.send_json(401, {"fehler": "Bitte anmelden"})
        return False

    # GET
    def do_GET(self):
        path = self.path.split("?")[0]
        if path == "/":
            self.path = "/setup.html" if STATE["setup"] else "/index.html"
            return super().do_GET()
        if path == "/api/setup/status":
            return self.send_json(200, {"modus": "einrichtung", "pin_vorhanden": bool(STATE["pin"]) and not STATE["setup"],
                                        "ap_ssid": "DeskBuddy-A1B2", "test": STATE["test"],
                                        "info": "192.168.178.42" if STATE["test"] == "ok" else "Passwort falsch oder Netz nicht erreichbar",
                                        "ssid": STATE["test_ssid"]})
        if path == "/api/setup/wlan-scan":
            return self.send_json(200, {"fertig": True, "netze": [
                {"ssid": "FRITZ!Box 7590", "rssi": -48, "offen": False},
                {"ssid": "Nachbar-WLAN", "rssi": -81, "offen": False},
                {"ssid": "Gast", "rssi": -67, "offen": True}]})
        if path == "/api/status":
            if not self.authed():
                return
            total = 8 * 1024 ** 3
            used = 120 * 1024 ** 2 + sum(p["kb"] for p in STATE["photos"]) * 1024
            return self.send_json(200, {
                "ansicht": STATE["settings"]["ansicht"], "uhrzeit": dt.datetime.now().strftime("%Y-%m-%dT%H:%M:%S"),
                "zeit_gueltig": True, "wlan": {"ssid": "FRITZ!Box 7590", "rssi": -58, "ip": "192.168.178.42", "rueckfall": False},
                "speicher": {"ort": "microSD", "gesamt": total, "belegt": used}, "bilder": len(STATE["photos"]),
                "radar": True, "version": "0.1.0", "frei_heap": 182000})
        if path == "/api/einstellungen":
            if self.authed():
                self.send_json(200, STATE["settings"])
            return
        if path in ("/api/wetter", "/api/musik", "/api/lampe", "/api/nachrichten"):
            if not self.authed():
                return
            fn = {"/api/wetter": weather_json, "/api/musik": music_json, "/api/lampe": lamp_json,
                  "/api/nachrichten": news_json}[path]
            return self.send_json(200, fn())
        if path == "/api/bilder":
            if not self.authed():
                return
            out = []
            for p in sorted_photos():
                q = dict(p)
                q["hoch"] = "%04d_h.jpg" % p["id"]
                q["quer"] = "%04d_q.jpg" % p["id"]
                out.append(q)
            used = sum(p["kb"] for p in STATE["photos"]) * 1024
            return self.send_json(200, {"bilder": out, "speicher": {"ort": "microSD", "gesamt": 8 * 1024 ** 3, "belegt": 120 * 1024 ** 2 + used}})
        m = re.fullmatch(r"/bilder/(\d{4,}_[hq]\.jpg)", path)
        if m:
            if not self.authed():
                return
            data = STATE["files"].get(m.group(1))
            if data is None:
                return self.send_json(404, {"fehler": "Bild nicht gefunden"})
            self.send_response(200)
            self.send_header("Content-Type", "image/jpeg")
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)
            return
        return super().do_GET()

    # POST / PUT / DELETE
    def do_POST(self):
        path = self.path.split("?")[0]
        if path == "/api/login":
            b = self.jbody()
            now = time.time()
            if now < STATE["lock_until"]:
                return self.send_json(429, {"fehler": "Zu viele Fehlversuche. Gesperrt für %d s" % (STATE["lock_until"] - now)})
            if b.get("pin") != STATE["pin"]:
                STATE["fails"] += 1
                if STATE["fails"] >= 5:
                    STATE["fails"] = 0
                    STATE["lock_until"] = now + 60
                    return self.send_json(429, {"fehler": "Zu viele Fehlversuche. Gesperrt für 60 s"})
                return self.send_json(403, {"fehler": "PIN falsch"})
            STATE["fails"] = 0
            tok = secrets.token_hex(16)
            STATE["sessions"].add(tok)
            age = 30 * 86400 if b.get("merken") else 12 * 3600
            return self.send_json(200, {"ok": True}, {"Set-Cookie": "db_sess=%s; Path=/; Max-Age=%d; HttpOnly; SameSite=Strict" % (tok, age)})
        if path == "/api/logout":
            STATE["sessions"].discard(self.token())
            return self.send_json(200, {"ok": True}, {"Set-Cookie": "db_sess=; Path=/; Max-Age=0"})
        if path == "/api/setup/wlan":
            b = self.jbody()
            STATE["test_ssid"] = b.get("ssid", "")
            STATE["test"] = "fehler" if b.get("passwort") == "falsch" else "ok"
            return self.send_json(200, {"ok": True})
        if path == "/api/setup/pin":
            b = self.jbody()
            if STATE["test"] != "ok":
                return self.send_json(409, {"fehler": "Zuerst WLAN verbinden"})
            if not re.fullmatch(r"\d{4,8}", b.get("pin", "")):
                return self.send_json(400, {"fehler": "PIN muss 4 bis 8 Ziffern haben"})
            if b.get("pin") != b.get("pin2"):
                return self.send_json(400, {"fehler": "PINs stimmen nicht überein"})
            STATE["pin"] = b["pin"]
            STATE["setup"] = False
            return self.send_json(200, {"ok": True, "ip": "192.168.178.42", "adresse": "http://deskbuddy.local"})
        if path == "/api/ansicht":
            if not self.authed():
                return
            v = self.jbody().get("ansicht")
            if v not in ("augen", "bilderrahmen"):
                return self.send_json(400, {"fehler": "augen oder bilderrahmen"})
            STATE["settings"]["ansicht"] = v
            return self.send_json(200, {"ok": True})
        if path in ("/api/abmelden-alle", "/api/neustart", "/api/wlan/neu"):
            if not self.authed():
                return
            if path == "/api/abmelden-alle":
                STATE["sessions"] = {self.token()}
            return self.send_json(200, {"ok": True})
        if path == "/api/werkszustand":
            if not self.authed():
                return
            if self.jbody().get("pin") != STATE["pin"]:
                return self.send_json(403, {"fehler": "PIN falsch"})
            return self.send_json(200, {"ok": True})
        if path == "/api/bilder":
            if not self.authed():
                return
            fields, files = parse_multipart(self)
            for key, (w, h) in (("hoch.jpg", (240, 320)), ("quer.jpg", (320, 240))):
                data = files.get(key)
                if not data:
                    return self.send_json(400, {"fehler": key + " fehlt"})
                if len(data) > 200 * 1024:
                    return self.send_json(400, {"fehler": "Datei größer als 200 KB"})
                info = jpeg_info(data)
                if not info:
                    return self.send_json(400, {"fehler": "Kein gültiges JPEG"})
                if info[2]:
                    return self.send_json(400, {"fehler": "Progressives JPEG wird nicht unterstützt"})
                if info[:2] != (w, h):
                    return self.send_json(400, {"fehler": "Maße müssen %d × %d sein (ist %d × %d)" % (w, h, *info[:2])})
            pid = STATE["next_id"]
            STATE["next_id"] += 1
            STATE["files"]["%04d_h.jpg" % pid] = files["hoch.jpg"]
            STATE["files"]["%04d_q.jpg" % pid] = files["quer.jpg"]
            now = dt.datetime.now().strftime("%Y-%m-%dT%H:%M:%S")
            STATE["photos"].append({"id": pid, "name": fields.get("name", ""), "aufgenommen": fields.get("aufgenommen") or now,
                                    "hochgeladen": now, "kb": (len(files["hoch.jpg"]) + len(files["quer.jpg"]) + 1023) // 1024})
            return self.send_json(200, {"ok": True, "id": pid})
        if path == "/api/musik/steuerung":
            if not self.authed():
                return
            b = self.jbody()
            m = STATE["music"]
            a = b.get("aktion")
            n = len(m["titel"])
            if a != "lautstaerke" and STATE["news"]["status"] in ("laedt", "spielt"):
                STATE["news"]["status"] = "bereit"   # Titel ersetzt die Nachrichten
            if a == "play":
                music_play(int(b.get("index", 0)))
            elif a == "umschalten":
                if m["spielt"]:
                    m["pos"] = music_json()["position_s"]
                    m.update(spielt=False, pausiert=True)
                elif m["pausiert"]:
                    m.update(spielt=True, pausiert=False, start=time.time())
                else:
                    music_play(max(m["index"], 0))
            elif a in ("vor", "zurueck") and n:
                music_play(m["index"] + (1 if a == "vor" else -1))
            elif a == "stopp":
                m.update(spielt=False, pausiert=False, pos=0)
            elif a == "lautstaerke":
                v = b.get("wert")
                if not isinstance(v, int) or not 0 <= v <= 21:
                    return self.send_json(400, {"fehler": "Lautstärke 0 bis 21"})
                STATE["settings"]["musik"]["lautstaerke"] = v
            else:
                return self.send_json(400, {"fehler": "Unbekannte Aktion"})
            return self.send_json(200, {"ok": True})
        if path == "/api/musik":
            if not self.authed():
                return
            _, files = parse_multipart(self)
            if not files:
                return self.send_json(400, {"fehler": "Keine Datei"})
            for fn, data in files.items():
                if not fn.lower().endswith(".mp3"):
                    return self.send_json(400, {"fehler": "Nur MP3-Dateien"})
                if len(data) > 40 * 1024 * 1024:
                    return self.send_json(400, {"fehler": "Datei größer als 40 MB"})
                tl = [t for t in STATE["music"]["titel"] if t["name"] != fn]
                tl.append({"name": fn, "kb": (len(data) + 1023) // 1024})
                tl.sort(key=lambda t: t["name"].lower())
                STATE["music"]["titel"] = tl
            return self.send_json(200, {"ok": True})
        if path == "/api/nachrichten":
            if not self.authed():
                return
            a = self.jbody().get("aktion")
            n = STATE["news"]
            if a == "abspielen":
                if "eigen-fehler" in STATE["settings"]["nachrichten"]["feed"]:
                    n.update(status="fehler", fehler="Keine Folge im Feed gefunden")
                else:
                    STATE["music"].update(spielt=False, pausiert=False)
                    n.update(status="laedt", fehler="", seit=time.time())
            elif a == "stopp":
                if n["status"] in ("laedt", "spielt"):
                    n["status"] = "bereit"
            else:
                return self.send_json(400, {"fehler": "Unbekannte Aktion"})
            return self.send_json(200, {"ok": True})
        if path == "/api/lampe":
            if not self.authed():
                return
            if not STATE["settings"]["lampe"]["adresse"]:
                return self.send_json(409, {"fehler": "Lampe nicht eingerichtet"})
            b = self.jbody()
            l = STATE["lamp"]
            a = b.get("aktion")
            if a in ("an", "farbe"):
                if a == "farbe" and not re.fullmatch(r"#[0-9A-Fa-f]{6}", str(b.get("farbe"))):
                    return self.send_json(400, {"fehler": "Farbe #RRGGBB"})
                l.update(an=True, szene=None)
            elif a == "aus":
                l.update(an=False, szene=None)
            elif a == "umschalten":
                l.update(an=not l["an"], szene=None)
            elif a == "szene":
                if not any(x["id"] == b.get("id") for x in SCENES):
                    return self.send_json(400, {"fehler": "Szene fehlt"})
                l.update(an=True, szene=b["id"])
            elif a != "aktualisieren":
                return self.send_json(400, {"fehler": "Unbekannte Aktion"})
            return self.send_json(200, {"ok": True})
        self.send_json(404, {"fehler": "Unbekannt"})

    def do_PUT(self):
        path = self.path.split("?")[0]
        if not self.authed():
            return
        if path == "/api/einstellungen":
            s, err = validate_settings(self.jbody())
            if err:
                return self.send_json(400, {"fehler": "Ungültige Werte", "fehler_felder": err})
            STATE["settings"] = s
            return self.send_json(200, s)
        if path == "/api/pin":
            b = self.jbody()
            if b.get("alt") != STATE["pin"]:
                return self.send_json(403, {"fehler": "Alte PIN falsch"})
            if not re.fullmatch(r"\d{4,8}", b.get("neu", "")):
                return self.send_json(400, {"fehler": "PIN muss 4 bis 8 Ziffern haben"})
            STATE["pin"] = b["neu"]
            STATE["sessions"] = {self.token()}
            return self.send_json(200, {"ok": True})
        self.send_json(404, {"fehler": "Unbekannt"})

    def do_DELETE(self):
        m = re.fullmatch(r"/api/bilder/(\d+)", self.path)
        if not self.authed():
            return
        if self.path.startswith("/api/musik?"):
            from urllib.parse import parse_qs, urlsplit
            name = parse_qs(urlsplit(self.path).query).get("datei", [""])[0]
            tl = STATE["music"]["titel"]
            if not any(t["name"] == name for t in tl):
                return self.send_json(404, {"fehler": "Titel nicht gefunden"})
            STATE["music"]["titel"] = [t for t in tl if t["name"] != name]
            STATE["music"].update(index=-1, spielt=False, pausiert=False, pos=0)
            return self.send_json(200, {"ok": True})
        if not m:
            return self.send_json(404, {"fehler": "Unbekannt"})
        pid = int(m.group(1))
        before = len(STATE["photos"])
        STATE["photos"] = [p for p in STATE["photos"] if p["id"] != pid]
        if len(STATE["photos"]) == before:
            return self.send_json(404, {"fehler": "Bild nicht gefunden"})
        return self.send_json(200, {"ok": True})


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--port", type=int, default=8000)
    ap.add_argument("--setup", action="store_true", help="Ersteinrichtung zeigen")
    args = ap.parse_args()
    STATE["setup"] = args.setup
    print("DeskBuddy-Testserver: http://localhost:%d  (PIN %s)" % (args.port, STATE["pin"]))
    ThreadingHTTPServer(("127.0.0.1", args.port), Handler).serve_forever()


if __name__ == "__main__":
    main()
