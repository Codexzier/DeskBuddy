# DeskBuddy – Konzept

Hardware-Grundlage: [HARDWARE.md](HARDWARE.md) (Freenove ESP32-S3 Display 2,8", FNK0104B).

## Funktion: Nachrichten per Sprachbefehl (Variante A)

Ziel: Der Nutzer sagt das Wake-Word und dann **„newsletter“** (festgelegt am 18.12.2026). DeskBuddy lädt die neueste Folge eines
Nachrichten-Podcasts und spielt sie über den Lautsprecher ab. Es werden **fertige MP3-Dateien** aus einem
Podcast-RSS-Feed abgespielt. **Text-zu-Sprache ist nicht Teil dieser Variante.**

### Ablauf

```
Mikrofon (ES8311) ─► AFE (Rauschunterdrückung) ─► WakeNet: Wake-Word erkannt
   │                                                  │
   │                         Figur hört zu, RGB-LED blau, Ton „Pling“
   ▼                                                  ▼
MultiNet: Befehl „newsletter“ (offline, ca. 5 s Zeitfenster)
   │
   ▼
HTTPS: RSS-Feed laden ─► erstes <item> ─► <enclosure url="…mp3">
   │
   ▼
Spracherkennung pausieren ─► MP3 streamen (ESP32-audioI2S, Weiterleitungen folgen)
   │
   ▼
Ende der Folge oder Touch/BOOT-Taste = Stopp ─► Spracherkennung wieder an
```

### Bausteine

| Baustein | Umsetzung | Hardware |
|---|---|---|
| Audio-Eingang | I2S DIN GPIO 6, ES8311 per I2C (16/15) auf Mikrofon-Aufnahme konfigurieren, 16 kHz, 16 Bit, mono | Mikrofon, ES8311 |
| Wake-Word | ESP-SR **WakeNet** mit fertigem Modell, Start mit **„Hi ESP“** (`wn9_hiesp`); deutsch gibt es **„Hallo ESP“** (`wn10_de_halloesp`, nur WakeNet10) | ESP32-S3, PSRAM |
| Befehl | ESP-SR **MultiNet** (`mn7_en` oder `mn6_en`), bis 300 Befehle ohne Training | ESP32-S3, PSRAM |
| Feed laden | `HTTPClient` + `WiFiClientSecure`, Feed als Strom lesen und nur bis zur ersten `enclosure` parsen (Feeds können mehrere 100 KB groß sein) | WLAN |
| Abspielen | vorhandener MP3-Player (`Audio::connecttohost(url)` aus ESP32-audioI2S), Verstärker an mit GPIO 1 = low | ES8311, FM8002E, Lautsprecher |
| Rückmeldung | Figur-Animation „hört zu“ / „spricht“, RGB-LED GPIO 42 als Status, Lautstärke per Touch | Display, LED |

### Feeds (konfigurierbar in `config.h`)

| Sendung | Länge | Aktualisierung | Feed |
|---|---|---|---|
| tagesschau in 100 Sekunden | ca. 100 s | mehrmals täglich | `https://www.tagesschau.de/multimedia/sendung/tagesschau_in_100_sekunden/podcast-ts100-audio-100~podcast.xml` |
| Deutschlandfunk „Der Tag“ | länger | täglich 17 Uhr | `https://www.deutschlandfunk.de/podcast-104.xml` |

Die Feed-URLs stammen aus dem Podcast-Verzeichnis podnews.net (Stand 14.12.2026) und sind vor dem Einbau
am Gerät zu prüfen. Ein eigener DLF-Feed nur mit den stündlichen Kurznachrichten ist nicht bestätigt.
Mehrere Feeds sind über weitere Befehle möglich, zum Beispiel ein zweiter Befehl für „Der Tag“.

### Wichtige Einschränkungen

1. **MultiNet versteht nur Englisch und Chinesisch.** Ein deutsches Befehlswort „Nachrichten“ würde offline
   nicht zuverlässig erkannt. **Entschieden:** Der Befehl ist das englische Wort **„newsletter“**. Es wird in
   MultiNet als Befehl eingetragen und startet die Wiedergabe der neuesten Folge.
2. **Eigenes Wake-Word „Hey Buddy“** braucht ein trainiertes Modell (Espressif-Dienst oder TTS-Training,
   für Deutsch noch nicht verfügbar). Für den Start reicht ein fertiges Wort.
3. **ESP-SR läuft am stabilsten unter ESP-IDF.** Der Arduino-Core 3.x bringt die Bibliothek `ESP_SR` mit
   (nur ESP32-S3), dort sind Wake-Word und Modellauswahl aber eingeschränkt. Bei der Umsetzung zuerst
   prüfen, ob „Hi ESP“ + englische Befehle mit der Arduino-Bibliothek reichen. Sonst auf ESP-IDF mit
   Arduino als Komponente wechseln.
4. **Speicher:** Die Modelle liegen in einer eigenen Flash-Partition (`model`, ca. 2–4 MB) und brauchen
   PSRAM zur Laufzeit. Bei 16 MB Flash und 8 MB PSRAM passt das, die Partitionstabelle muss aber angepasst werden.
5. **Gleichzeitiges Hören und Abspielen:** Mikrofon und Lautsprecher hängen am selben Codec. Während der
   Wiedergabe wird die Erkennung pausiert. „Stopp“ geht dann über Touch oder die BOOT-Taste
   (ein „Stopp“ per Sprache während der Wiedergabe bräuchte Echo-Unterdrückung und ist ein späterer Schritt).
6. **CPU-Last:** Spracherkennung und 3D-Figur teilen sich die zwei Kerne. Die Erkennung läuft auf Kern 0,
   das Rendering auf Kern 1. Beim Zuhören kann die Figur mit weniger Bildern pro Sekunde laufen.

### Umsetzung (Stand 22.12.2026)

Umgesetzt in `firmware/src/voice.*` und `firmware/src/news.*`, Bedienung auf der Musik-Seite der Weboberfläche.

- **Arduino-Bibliothek reicht** (Punkt 3): `ESP_SR` aus dem Arduino-Core 3.3.4 bringt genau WakeNet9 „Hi ESP“
  und MultiNet5 englisch mit. Kein Wechsel auf ESP-IDF nötig.
- **Befehl:** „newsletter“ als Phoneme `NoZLfTk` (CMU-Wörterbuch, Werkzeug `multinet_g2p.py` aus esp-sr),
  zusätzlich `NYoZLfTk` für die Aussprache „njuːz“.
- **Speicher** (Punkt 4): App-Partitionen auf 4 MB vergrößert (Firmware jetzt 3,3 MB), Sprachmodell
  `srmodels.bin` (2,4 MB) in der Partition `model` an 0xCF0000, aufspielen mit `pio run -t uploadmodel`.
- **Hören und Abspielen** (Punkt 5): Der Player sendet über I2S0, das Mikrofon empfängt über I2S1 mit 16 kHz.
  Beide brauchen dieselben Takt-Pins; die Firmware schaltet sie über die GPIO-Matrix um. Während einer
  Wiedergabe (Musik, Nachrichten, Fehlerton) ist die Erkennung pausiert.
- **Rückmeldung:** RGB-LED blau und „Ich hoere zu …“ am Display, solange auf den Befehl gewartet wird.
  Bei laufenden Nachrichten zeigt das Display die Augen mit „Tippen = Stopp“, auch im Bilderrahmen.
- **Kein „Pling“ nach dem Wake-Word:** Der Ton würde die Takt-Pins vom Mikrofon wegnehmen und den Anfang des
  Befehls verschlucken. Fehlerton (`data/sounds/fehler.wav`) gibt es, wenn Feed oder Folge nicht klappen.
- **Feed:** wird per HTTPS als Strom gelesen, höchstens 512 KB, bis zur ersten `<enclosure>`. Sendung oder
  eigener Feed sind auf der Webseite einstellbar (Standard: tagesschau in 100 Sekunden).

### Abnahmekriterien

- „Hi ESP“ wird im Raum aus ca. 1 m Abstand in mindestens 8 von 10 Versuchen erkannt.
- Nach dem Befehl beginnt die Wiedergabe der neuesten Folge innerhalb von 5 Sekunden.
- Touch oder BOOT-Taste stoppt die Wiedergabe, danach reagiert das Wake-Word wieder.
- Ohne WLAN oder bei Feed-Fehler zeigt die Figur eine Meldung und spielt einen Fehlerton.

## Anwendung: Digitaler Bilderrahmen

Ziel: DeskBuddy zeigt hochgeladene Bilder im Wechsel (Standard alle **30 Sekunden**, einstellbar 5–300 Sekunden). Hochladen, Sortieren
und Löschen erfolgen über eine eigene Webseite, die DeskBuddy im WLAN bereitstellt.

### Bedienung am Gerät

- Der Bilderrahmen ist ein eigener Modus neben der Figur. Er wird per Touch-Menü oder Webseite gestartet.
- Wischen nach links oder rechts zeigt das nächste oder vorherige Bild, Tippen beendet den Modus.
- Ohne Bilder zeigt DeskBuddy die Augen (siehe [Ruheansicht](#ruheansicht-augen-folgen-dem-radar)). Ein Tippen blendet
  10 Sekunden lang die Adresse der Webseite ein.
- Bildschirm-Aus-Zeiten gelten auch hier, siehe [WEBOBERFLAECHE.md](WEBOBERFLAECHE.md#bildschirmzeiten-bildschirm-aus).

### Webseite

Hosting, Einrichtung, PIN-Zugang und Einstellungen sind in [WEBOBERFLAECHE.md](WEBOBERFLAECHE.md) beschrieben.
Upload geht vom PC (Dateiauswahl oder Drag & Drop) und vom Smartphone (Galerie oder Kamera).

**Tab „Digital Bilder“**

| Element | Funktion |
|---|---|
| Button „Neues Bild hochladen“ | Dateiauswahl, mehrere Dateien möglich, mit Vorschau der optimierten Fassung und Fortschrittsbalken |
| Wechselintervall | Schieberegler + Eingabe in Sekunden, Standard 30, erlaubt **5 bis 300 s** |
| Reihenfolge | Auswahl: Datum & Uhrzeit (alt → neu / neu → alt), Dateiname (A → Z / Z → A) |
| Darstellung | „Füllen“ (zuschneiden, Standard) oder „Einpassen“ (schwarze Ränder) |
| Bilderliste | Miniatur, Dateiname, Datum & Uhrzeit, Größe in KB, Button „Löschen“ mit Rückfrage |
| Speicheranzeige | belegt / frei, Anzahl der Bilder |

### Wo die Skalierung passiert: im Browser

Die Bilder werden **im Browser** optimiert, bevor sie hochgeladen werden. Der ESP32 speichert nur noch das fertige Bild.

Gründe:

- Ein Handyfoto mit 12 MP braucht entpackt etwa 36 MB RAM. Der ESP32-S3 hat 8 MB PSRAM und kann so große
  Bilder nicht sinnvoll skalieren.
- Der Browser kann alle gängigen Formate öffnen (JPEG, PNG, WebP, je nach Browser auch HEIC) und beachtet die
  EXIF-Drehung (`createImageBitmap(file, {imageOrientation: "from-image"})`).
- Die Übertragung ist kleiner (ca. 30 KB statt mehrerer MB) und damit schneller und stabiler.

Ablauf im Browser:

1. Datei mit `createImageBitmap` laden.
2. Zweimal auf ein `<canvas>` zeichnen: **240 × 320** (hochkant) und **320 × 240** (quer).
   Bei „Füllen“ wird mittig zugeschnitten, bei „Einpassen“ werden Ränder ergänzt. Beide Fassungen werden gespeichert,
   damit ein Wechsel der Display-Ausrichtung (Standard hochkant) ohne neuen Upload funktioniert.
3. Als **JPEG** mit Qualität 0,85 exportieren (`canvas.toBlob(…, "image/jpeg", 0.85)`), Ergebnis ca. 20–40 KB.
   Baseline-JPEG, nicht progressiv, damit der Decoder auf dem ESP es lesen kann.
4. Aufnahmedatum aus EXIF lesen (`DateTimeOriginal`, kleiner eigener Leser ohne Bibliothek). Fehlt es,
   wird `file.lastModified` genommen.
5. Hochladen als `multipart/form-data` mit beiden Fassungen, dem Originaldateinamen und dem Datum.

Der ESP prüft trotzdem: Dateityp JPEG, Größe höchstens 200 KB je Fassung, Maße genau 240 × 320 (Feld `hoch`) und 320 × 240 (Feld `quer`).
Alles andere lehnt er mit einer Fehlermeldung ab.

### Speicherort und Grenzen

| Speicher | Platz | Bilder (ca. 30 KB je Bild) | Bewertung |
|---|---|---|---|
| **microSD** (`/bilder/`) | je nach Karte, z. B. 8 GB | mehrere 10 000 (je Bild zwei Fassungen) | **Empfohlen.** Über SDMMC (GPIO 38–41, 47, 48), stört das Display nicht |
| Flash, LittleFS-Partition | ca. 4–6 MB (16 MB minus 2 × App für Updates und Sprachmodelle) | ca. 75 | Notlösung ohne SD-Karte |

- Die Firmware nutzt die SD-Karte, wenn eine steckt, sonst LittleFS. Die Webseite zeigt an, welcher Speicher verwendet wird.
- SD-Karte FAT32-formatiert. Dateinamen auf der Karte vergibt der ESP (`0001_h.jpg` und `0001_q.jpg`, `0002_h.jpg`, …). Der
  Originalname wird nur im Index gespeichert, so gibt es keine Probleme mit Umlauten oder Sonderzeichen.
- Grenzen: höchstens 200 KB je Bild, Upload wird bei weniger als 1 MB freiem Platz abgelehnt, Liste der Webseite
  wird ab 500 Bildern seitenweise geladen.

### Daten

`/bilder/index.json`:

```json
[
  { "id": 12, "hoch": "0012_h.jpg", "quer": "0012_q.jpg", "name": "Urlaub Strand.jpg",
    "aufgenommen": "2026-08-03T14:22:00", "hochgeladen": "2026-12-14T12:01:33", "kb": 31 }
]
```

- Sortierung „Datum & Uhrzeit“ nutzt `aufgenommen`, Sortierung „Dateiname“ nutzt `name` (ohne Groß-/Kleinschreibung).
- Einstellungen (Intervall, Reihenfolge, Darstellung, Ausrichtung) liegen im NVS (`Preferences`) und bleiben
  nach einem Neustart erhalten. Schlüssel und Bereiche: [WEBOBERFLAECHE.md](WEBOBERFLAECHE.md#5-einstellungen).
- Für den Upload-Zeitstempel holt DeskBuddy die Uhrzeit per NTP (`Europe/Berlin`).

### Schnittstelle (REST)

| Methode | Pfad | Zweck |
|---|---|---|
| GET | `/api/bilder` | Liste aller Bilder in der eingestellten Reihenfolge, dazu Speicherbelegung |
| POST | `/api/bilder` | neues Bild hochladen (multipart: `hoch`, `quer`, `name`, `aufgenommen`) |
| DELETE | `/api/bilder/{id}` | Bild und Indexeintrag löschen |
| GET | `/bilder/{datei}` | Bild selbst, wird auch als Miniatur in der Liste angezeigt |

Einstellungen (Intervall, Reihenfolge, Darstellung) laufen über `/api/einstellungen`, siehe
[WEBOBERFLAECHE.md](WEBOBERFLAECHE.md#6-schnittstelle-rest). Alle Aufrufe brauchen eine PIN-Sitzung.

### Anzeige auf dem ESP

- JPEG-Decoder `JPEGDEC` (schnell, nutzt die SIMD-Befehle des S3). Ein 240 × 320-Bild braucht ca. 50–100 ms.
- Das nächste Bild wird schon im Voraus in einen Puffer im PSRAM dekodiert. Der Wechsel ist dann sofort
  sichtbar, optional mit Überblendung.
- Ein Mutex schützt die Bildliste, damit Hochladen oder Löschen während der Anzeige nichts durcheinanderbringt.
  Wird das gerade gezeigte Bild gelöscht, kommt sofort das nächste.

### Sicherheit

- Die Webseite ist nur im eigenen WLAN erreichbar und durch eine PIN geschützt, die bei der Einrichtung festgelegt
  wird (siehe [WEBOBERFLAECHE.md](WEBOBERFLAECHE.md#3-zugang-mit-pin)).

### Abnahmekriterien

- Ein Handyfoto (JPEG, 12 MP, hochkant) wird hochgeladen und erscheint richtig gedreht und ohne Verzerrung in 240 × 320.
- Jede gespeicherte Fassung ist kleiner als 60 KB.
- Nach dem Umstellen auf Quer erscheint dasselbe Bild ohne neuen Upload richtig im Querformat.
- Ohne Änderung wechseln die Bilder alle 30 Sekunden. Ein geändertes Intervall gilt ohne Neustart.
- Die Reihenfolge nach Datum & Uhrzeit und nach Dateiname stimmt in beide Richtungen.
- Ein gelöschtes Bild verschwindet aus der Liste, von der Karte und aus dem Wechsel.
- Nach einem Neustart sind Bilder und Einstellungen noch da.

### Ähnliche bekannte Anwendungen

1. **Nixplay** – WLAN-Bilderrahmen, Bilder per App und Web hochladen, Wechselintervall einstellbar.
2. **Aura Frame** – WLAN-Bilderrahmen mit App, Bilder werden für den Rahmen optimiert.
3. **Google Nest Hub (Fotorahmen-Modus)** – Smart Display, das im Ruhezustand Fotos wechselt.

## Ruheansicht: Augen folgen dem Radar

Ziel: Wenn kein Bilderrahmen läuft (oder keine Bilder vorhanden sind), zeigt DeskBuddy zwei animierte Augen.
Sie schauen zu der Person, die der Radarsensor **RD-03D** erkennt.

Anschluss und Pins: [HARDWARE.md](HARDWARE.md#radarsensor-rd-03d). Kurz: UART-Buchse, GPIO 44 (RX) / 43 (TX),
5 V von Pin 1 der Buchse, funktioniert nur bei USB-Versorgung zuverlässig.

### Darstellung

- Zwei abgerundete Augen mit Pupillen, 2D gezeichnet in einen Puffer im PSRAM, 30 Bilder pro Sekunde.
- Blinzeln zufällig alle 3–7 Sekunden, Augenlider für Stimmungen (wach, müde, überrascht).
- Farbe einstellbar (Standard Cyan). Ausrichtung hochkant oder quer wie das Display.
- Die 3D-Figur bleibt als eigene Ansicht erhalten; die Augen sind die Standard-Ruheansicht.

### Radar → Blickrichtung

| Radarwert | Wirkung |
|---|---|
| Winkel `atan2(x, y)` von −60° bis +60° | Pupillen links/rechts (linear auf den Augenbereich abgebildet) |
| Entfernung `√(x² + y²)` | nah (< 0,5 m): Augen weit offen, Pupillen groß; fern (> 3 m): Pupillen kleiner |
| mehrere Ziele (bis 3) | das nächste Ziel zählt, Wechsel erst wenn ein anderes Ziel 0,3 m näher ist |
| neues Ziel nach langer Pause | kurz „überrascht“ (weit offen) |

- Glättung: Messwerte kommen ca. 10-mal pro Sekunde, die Pupille folgt mit Filter (α ≈ 0,2) und begrenzter
  Geschwindigkeit, damit sie nicht zittert.
- Der RD-03D misst nur in **einer Ebene** (links/rechts und Entfernung, keine Höhe). Oben/unten bleibt fest.
- Einbau: Radar mit der Antennenfläche nach vorn, waagerecht zur Hochkant-Ausrichtung. Sitzt er seitenverkehrt,
  hilft die Einstellung „Radar spiegeln“. Wird das Gerät quer gestellt, dreht sich das Radar mit und misst dann
  oben/unten statt links/rechts; für Querbetrieb muss das Radar passend eingebaut werden.

### Ohne Ziel

- Der RD-03D arbeitet mit Bewegung (Doppler). **Wer still am Schreibtisch sitzt, verschwindet oft aus der Messung.**
- Darum: Ziel weg → 3 Sekunden letzte Position halten → langsam zur Mitte → gelegentliche Blicke zur Seite.
- Nach 5 Minuten ohne Ziel: Augen halb geschlossen („müde“). Nächste Bewegung weckt sie.
- Keine Radardaten (Sensor fehlt, Akkubetrieb ohne 5 V): Augen laufen nur mit eigener Animation, kein Fehler am Display.

### Auslesen in der Firmware

```cpp
// Serial = USB-CDC (Log), Serial0 = UART0 auf der UART-Buchse
Serial0.setRxBufferSize(512);
Serial0.begin(256000, SERIAL_8N1, 44, 43);   // RX 44 ◄ Radar TX, TX 43 ► Radar RX
delay(500);
const uint8_t multi[] = {0xFD,0xFC,0xFB,0xFA, 0x02,0x00, 0x90,0x00, 0x04,0x03,0x02,0x01};
Serial0.write(multi, sizeof multi);           // Mehrziel-Modus (0x80 = Einzelziel)
```

- Datenrahmen 30 Byte: Kopf `AA FF 03 00`, drei Ziele zu je 8 Byte, Ende `55 CC`. Leeres Ziel = 8 Null-Bytes.
- Je Ziel: X (mm), Y (mm), Geschwindigkeit, Auflösung, jeweils 16 Bit Little Endian.
- **Vorzeichen ist kein Zweierkomplement:** oberstes Bit gesetzt = positiv, sonst negativ, die unteren 15 Bit sind der Betrag.
- Eigene Task auf Kern 0, liest den Puffer, sucht den Kopf, prüft das Ende und schreibt das Ergebnis mutex-geschützt
  für die Zeichen-Task auf Kern 1.
- Die Werte und den Befehl vor dem Einbau mit dem echten Sensor prüfen: Es gibt eine V2 des Moduls mit
  geänderter Firmware.

### Abnahmekriterien

- Eine Person läuft in 1–2 m Abstand von links nach rechts, die Pupillen folgen ohne Zittern.
- Bei zwei Personen schauen die Augen zur näheren.
- Ohne Radar (Stecker gezogen) laufen die Augen weiter, ohne Fehlermeldung.

### Ähnliche bekannte Anwendungen

1. **Emo (Living.ai)** – Desktop-Roboter mit animierten Augen, der Personen mit dem Blick folgt.
2. **Eilik (Energize Lab)** – kleiner Schreibtisch-Roboter mit Display-Augen und Stimmungen.
3. **FluxGarage RoboEyes** – quelloffene Bibliothek für animierte Roboteraugen auf kleinen Displays (Vorbild für Blinzeln und Stimmungen).
