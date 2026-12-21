# DeskBuddy – Konzept

Hardware-Grundlage: [HARDWARE.md](HARDWARE.md) (Freenove ESP32-S3 Display 2,8", FNK0104B).

## Funktion: Nachrichten per Sprachbefehl (Variante A)

Ziel: Der Nutzer sagt das Wake-Word und dann „Nachrichten“. DeskBuddy lädt die neueste Folge eines
Nachrichten-Podcasts und spielt sie über den Lautsprecher ab. Es werden **fertige MP3-Dateien** aus einem
Podcast-RSS-Feed abgespielt. **Text-zu-Sprache ist nicht Teil dieser Variante.**

### Ablauf

```
Mikrofon (ES8311) ─► AFE (Rauschunterdrückung) ─► WakeNet: Wake-Word erkannt
   │                                                  │
   │                         Figur hört zu, RGB-LED blau, Ton „Pling“
   ▼                                                  ▼
MultiNet: Befehl „Nachrichten“ (offline, ca. 5 s Zeitfenster)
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

1. **MultiNet versteht nur Englisch und Chinesisch.** Ein deutsches Befehlswort „Nachrichten“ wird offline
   nicht zuverlässig erkannt. Möglichkeiten, Empfehlung zuerst:
   - **a)** Englischer Befehl, zum Beispiel „news“ oder „play news“. Funktioniert sofort.
   - **b)** Ohne MultiNet: Das Wake-Word allein startet die Nachrichten. Spart Speicher, aber nur ein Befehl ist möglich.
   - **c)** „Nachrichten“ als lautschriftnahe englische Schreibweise in MultiNet eintragen (zum Beispiel
     „nah krish ten“). Das muss ausprobiert werden, eine Erkennungsrate ist nicht zugesagt.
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

### Abnahmekriterien

- „Hi ESP“ wird im Raum aus ca. 1 m Abstand in mindestens 8 von 10 Versuchen erkannt.
- Nach dem Befehl beginnt die Wiedergabe der neuesten Folge innerhalb von 5 Sekunden.
- Touch oder BOOT-Taste stoppt die Wiedergabe, danach reagiert das Wake-Word wieder.
- Ohne WLAN oder bei Feed-Fehler zeigt die Figur eine Meldung und spielt einen Fehlerton.

## Anwendung: Digitaler Bilderrahmen

Ziel: DeskBuddy zeigt hochgeladene Bilder im Wechsel (Standard alle **30 Sekunden**). Hochladen, Sortieren
und Löschen erfolgen über eine eigene Webseite, die DeskBuddy im WLAN bereitstellt.

### Bedienung am Gerät

- Der Bilderrahmen ist ein eigener Modus neben der Figur. Er wird per Touch-Menü oder Webseite gestartet.
- Wischen nach links oder rechts zeigt das nächste oder vorherige Bild, Tippen beendet den Modus.
- Ohne Bilder zeigt DeskBuddy einen Hinweis mit der Adresse der Webseite.
- Optional: Nachts (feste Uhrzeiten) wird das Hintergrundlicht über GPIO 45 gedimmt oder abgeschaltet.

### Webseite

- Erreichbar unter `http://deskbuddy.local` (mDNS) oder über die IP-Adresse, die DeskBuddy beim Start anzeigt.
- Die Seiten liegen als HTML/JS/CSS im Flash (LittleFS) und brauchen kein Internet.
- Webserver: `ESPAsyncWebServer`. Andere Tabs (Wetter, Lampe, Einstellungen) kommen später hinzu.

**Tab „Digital Bilder“**

| Element | Funktion |
|---|---|
| Button „Neues Bild hochladen“ | Dateiauswahl, mehrere Dateien möglich, mit Vorschau der optimierten Fassung und Fortschrittsbalken |
| Wechselintervall | Eingabe in Sekunden, Standard 30, erlaubt 5 s bis 24 h |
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
2. Auf ein `<canvas>` mit **240 × 320** zeichnen (bzw. 320 × 240, wenn das Display quer betrieben wird).
   Bei „Füllen“ wird mittig zugeschnitten, bei „Einpassen“ werden Ränder ergänzt. Die Ausrichtung des Displays
   ist eine Einstellung.
3. Als **JPEG** mit Qualität 0,85 exportieren (`canvas.toBlob(…, "image/jpeg", 0.85)`), Ergebnis ca. 20–40 KB.
   Baseline-JPEG, nicht progressiv, damit der Decoder auf dem ESP es lesen kann.
4. Aufnahmedatum aus EXIF lesen (`DateTimeOriginal`, z. B. mit der kleinen Bibliothek `exifr`). Fehlt es,
   wird `file.lastModified` genommen.
5. Hochladen als `multipart/form-data` mit dem Originaldateinamen und dem Datum.

Der ESP prüft trotzdem: Dateityp JPEG, Größe höchstens 200 KB, Maße genau 240 × 320 oder 320 × 240.
Alles andere lehnt er mit einer Fehlermeldung ab.

### Speicherort und Grenzen

| Speicher | Platz | Bilder (ca. 30 KB je Bild) | Bewertung |
|---|---|---|---|
| **microSD** (`/bilder/`) | je nach Karte, z. B. 8 GB | mehrere 10 000 | **Empfohlen.** Über SDMMC (GPIO 38–41, 47, 48), stört das Display nicht |
| Flash, LittleFS-Partition | ca. 4–6 MB (16 MB minus 2 × App für Updates und Sprachmodelle) | ca. 150 | Notlösung ohne SD-Karte |

- Die Firmware nutzt die SD-Karte, wenn eine steckt, sonst LittleFS. Die Webseite zeigt an, welcher Speicher verwendet wird.
- SD-Karte FAT32-formatiert. Dateinamen auf der Karte vergibt der ESP (`0001.jpg`, `0002.jpg`, …). Der
  Originalname wird nur im Index gespeichert, so gibt es keine Probleme mit Umlauten oder Sonderzeichen.
- Grenzen: höchstens 200 KB je Bild, Upload wird bei weniger als 1 MB freiem Platz abgelehnt, Liste der Webseite
  wird ab 500 Bildern seitenweise geladen.

### Daten

`/bilder/index.json`:

```json
[
  { "id": 12, "datei": "0012.jpg", "name": "Urlaub Strand.jpg",
    "aufgenommen": "2026-08-03T14:22:00", "hochgeladen": "2026-12-14T12:01:33", "kb": 31 }
]
```

- Sortierung „Datum & Uhrzeit“ nutzt `aufgenommen`, Sortierung „Dateiname“ nutzt `name` (ohne Groß-/Kleinschreibung).
- Einstellungen (Intervall, Reihenfolge, Darstellung, Ausrichtung) liegen im NVS (`Preferences`) und bleiben
  nach einem Neustart erhalten.
- Für den Upload-Zeitstempel holt DeskBuddy die Uhrzeit per NTP (`Europe/Berlin`).

### Schnittstelle (REST)

| Methode | Pfad | Zweck |
|---|---|---|
| GET | `/api/bilder` | Liste aller Bilder in der eingestellten Reihenfolge, dazu Speicherbelegung |
| POST | `/api/bilder` | neues Bild hochladen (multipart: `bild`, `name`, `aufgenommen`) |
| DELETE | `/api/bilder/{id}` | Bild und Indexeintrag löschen |
| GET | `/bilder/{datei}` | Bild selbst, wird auch als Miniatur in der Liste angezeigt |
| GET / PUT | `/api/bilderrahmen` | Einstellungen lesen / speichern (`intervall_s`, `reihenfolge`, `darstellung`, `ausrichtung`) |

### Anzeige auf dem ESP

- JPEG-Decoder `JPEGDEC` (schnell, nutzt die SIMD-Befehle des S3). Ein 240 × 320-Bild braucht ca. 50–100 ms.
- Das nächste Bild wird schon im Voraus in einen Puffer im PSRAM dekodiert. Der Wechsel ist dann sofort
  sichtbar, optional mit Überblendung.
- Ein Mutex schützt die Bildliste, damit Hochladen oder Löschen während der Anzeige nichts durcheinanderbringt.
  Wird das gerade gezeigte Bild gelöscht, kommt sofort das nächste.

### Sicherheit

- Die Webseite ist nur im eigenen WLAN erreichbar. Optional schützt ein Passwort (HTTP Basic Auth) die Änderungen
  (Upload, Löschen, Einstellungen).

### Abnahmekriterien

- Ein Handyfoto (JPEG, 12 MP, hochkant) wird hochgeladen und erscheint richtig gedreht und ohne Verzerrung in 240 × 320.
- Die gespeicherte Datei ist kleiner als 60 KB.
- Ohne Änderung wechseln die Bilder alle 30 Sekunden. Ein geändertes Intervall gilt ohne Neustart.
- Die Reihenfolge nach Datum & Uhrzeit und nach Dateiname stimmt in beide Richtungen.
- Ein gelöschtes Bild verschwindet aus der Liste, von der Karte und aus dem Wechsel.
- Nach einem Neustart sind Bilder und Einstellungen noch da.

### Ähnliche bekannte Anwendungen

1. **Nixplay** – WLAN-Bilderrahmen, Bilder per App und Web hochladen, Wechselintervall einstellbar.
2. **Aura Frame** – WLAN-Bilderrahmen mit App, Bilder werden für den Rahmen optimiert.
3. **Google Nest Hub (Fotorahmen-Modus)** – Smart Display, das im Ruhezustand Fotos wechselt.
