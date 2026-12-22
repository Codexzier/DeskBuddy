# DeskBuddy – Weboberfläche, Einrichtung und Einstellungen

Hardware-Grundlage: [HARDWARE.md](HARDWARE.md). Funktionen: [KONZEPT.md](KONZEPT.md).

DeskBuddy stellt im eigenen WLAN eine Webseite bereit. Darüber werden WLAN und PIN eingerichtet, Bilder für den
Bilderrahmen hochgeladen und alle Einstellungen geändert. Die Seite funktioniert am PC und am Smartphone.

## 1. Webseite hosten

| Punkt | Umsetzung |
|---|---|
| Webserver | `ESPAsyncWebServer` (gepflegter Fork `ESP32Async/ESPAsyncWebServer`) auf Port 80 |
| Dateien | HTML, CSS und JS liegen in LittleFS (`/www/`). Kein CDN, kein Internet nötig. Das Aufnahmedatum liest ein kleiner eigener EXIF-Leser im Browser. gzip-Kompression ist eine spätere Optimierung. |
| Aufbau | Eine Seite mit Tabs (kein Framework, reines HTML/JS), mobil zuerst gestaltet, Daten per JSON-REST (Abschnitt 6) |
| Adresse | `http://deskbuddy.local` (mDNS) oder die IP-Adresse. Manche Android-Geräte lösen `.local` nicht auf, dann gilt die IP. |
| Adresse finden | Das Display zeigt nach dem Start und nach Antippen des Info-Symbols die IP-Adresse und einen QR-Code mit der URL. |
| Aktualisieren | Die Webseiten-Dateien kommen mit dem Firmware-Image (LittleFS-Abbild im Web-Flasher). |

## 2. Ersteinrichtung: erst WLAN, dann PIN

Startet DeskBuddy ohne gespeicherte WLAN-Daten (neues Gerät oder Flash gelöscht), läuft die Einrichtung.
Sie lässt sich nicht überspringen: Ohne PIN ist die Einrichtung nicht abgeschlossen.

```
Start ohne WLAN-Daten
   │
   ▼
Access Point „DeskBuddy-XXXX“ (XXXX = Ende der MAC), WPA2, Zufallspasswort mit 8 Zeichen
Display zeigt: Netzname, Passwort, QR-Code zum Verbinden
   │
   ▼
Smartphone/PC verbindet sich ─► Captive Portal (DNS-Server leitet alles auf 192.168.4.1)
   │
   ▼
Schritt 1 „WLAN“: Liste der gefundenen Netze (Name, Signal), Passwort, verstecktes Netz manuell
   │  ESP testet die Verbindung (AP + STA gleichzeitig, max. 15 s)
   │  Fehler ─► Meldung „Passwort falsch“ / „Netz nicht erreichbar“, zurück zu Schritt 1
   ▼
Schritt 2 „PIN festlegen“: PIN zweimal eingeben (4 bis 8 Ziffern)
   │  Warnung bei 0000, 1234 usw., aber erlaubt
   ▼
Schritt 3 „Fertig“: zeigt neue Adresse (deskbuddy.local und IP), Hinweis „Zurück ins Heim-WLAN wechseln“
   │
   ▼
Neustart im Heim-WLAN, Display zeigt IP und QR-Code
```

- Das Zufallspasswort des Access Points verhindert, dass jemand in Funkreichweite die Einrichtung übernimmt.
- WLAN-Daten und PIN werden erst nach Schritt 2 gemeinsam gespeichert.
- **Heim-WLAN später nicht erreichbar** (Router getauscht): Nach 2 Minuten ohne Verbindung öffnet DeskBuddy wieder den
  Access Point. Die vorhandene PIN bleibt gültig und wird zum Ändern des WLANs abgefragt.
- **PIN vergessen / Werkszustand:** BOOT-Taste im laufenden Betrieb 10 Sekunden halten, dann am Display mit Touch
  bestätigen. Gelöscht werden WLAN-Daten, PIN und Einstellungen. Bilder bleiben erhalten.
  (Nicht beim Einschalten halten: Dann startet der ESP32 im Download-Modus.)
- Passt zur Entscheidung zum Web-Flasher: kein Improv-WiFi, „Gerät löschen“ beim Flashen führt in diese Einrichtung.

## 3. Zugang mit PIN

| Punkt | Umsetzung |
|---|---|
| Anmeldung | Startseite zeigt ein Ziffernfeld (`inputmode="numeric"`), PIN wird per `POST /api/login` geprüft |
| Sitzung | Bei Erfolg ein Zufalls-Token (128 Bit, `esp_fill_random`) als Cookie `HttpOnly; SameSite=Strict`. Gültig 12 h, mit „Angemeldet bleiben“ 30 Tage. Tokens liegen im RAM (max. 8), nach einem Neustart neu anmelden. |
| Geschützt | Alle `/api/*`-Aufrufe außer Login und Einrichtung. Ohne gültige Sitzung: `401`, Seite springt zur Anmeldung. Bilder (`/bilder/*`) ebenfalls nur mit Sitzung. |
| Speicherung | Nie im Klartext: PBKDF2-HMAC-SHA256 mit 16 Byte Salt, 10 000 Runden (mbedTLS, SHA-Hardwarebeschleunigung). Laufzeit am Gerät messen, Ziel unter 0,3 s. |
| Falsche PIN | Nach 5 Fehlversuchen 1 Minute Sperre, danach jeweils doppelt so lang bis max. 1 Stunde. Das Display zeigt kurz „Falsche PIN“. |
| PIN ändern | Einstellungen ▸ Sicherheit: alte PIN + neue PIN zweimal. Danach werden alle anderen Sitzungen beendet. |

**Grenze:** Die Seite läuft über HTTP. Im eigenen WLAN ist das üblich, die PIN geht aber unverschlüsselt durchs
WLAN. HTTPS mit selbst signiertem Zertifikat ist nicht geplant (Browser-Warnungen, Speicherbedarf).

## 4. Seitenaufbau (Layout A, gewählt am 19.12.2026)

Ausgelegt für einen Bildschirm mit **1280 × 720** ohne Scrollen der ganzen Seite. Nur lange Listen (Bilder)
scrollen innerhalb ihres Bereichs. Auf dem Smartphone rutscht das Menü nach oben als Leiste.

```
┌──────────────────────────────────────────────────────────────────────────────┐
│ DeskBuddy        ● WLAN -58 dBm   Fr 19.12. 14:32   Speicher SD 12 %  [Abmelden] │  Kopfzeile 56 px
├───────────────┬──────────────────────────────────────────────────────────────┤
│ ▸ Übersicht    │                                                              │
│   Bilder       │                Inhalt der gewählten Seite                    │
│   Musik        │                                                              │
│   Lampe        │      (Karten, Formulare, Bilderliste mit eigenem Scrollen)    │
│   Anzeige &    │                                                              │
│   Zeiten       │                                                              │
│   WLAN & PIN   │                                                              │
│                │                                                              │
│ v0.1.0         │                                                              │
└───────────────┴──────────────────────────────────────────────────────────────┘
  Menü 220 px              Inhaltsbereich 1060 × 664 px
```

| Menüpunkt | Inhalt |
|---|---|
| Übersicht | aktuelle Ansicht (Augen / Bilderrahmen) mit Umschalter, Wetter mit Ortssuche, WLAN-Signal, Speicher, Radar-Status, Firmware-Version |
| Bilder | Upload (Knopf + Drag & Drop), Bilderliste als Raster mit Miniaturen, Reihenfolge, Darstellung (wie in [KONZEPT.md](KONZEPT.md#anwendung-digitaler-bilderrahmen)) |
| Musik | Wiedergabe (zurück, Play/Pause, vor, Stopp, Lautstärke), MP3-Upload (Knopf + Drag & Drop, bis 40 MB je Datei), Titelliste mit Abspielen und Löschen; Karte „Nachrichten“: Zustand der Spracherkennung, Sprachbefehl ein/aus, Sendung oder eigener Feed, „Jetzt abspielen“, Stopp |
| Lampe | An/Aus, Farbe, Szenen des Lightcontrollers; Adresse des Lightcontrollers (`IP:8088`) und Empfänger (`all` oder MAC) |
| Anzeige & Zeiten | Ausrichtung, Helligkeit, Bildschirm-Aus-Zeiten, Wachzeit nach Touch, Bildwechsel-Intervall, Augen/Radar (Abschnitt 5) |
| WLAN & PIN | PIN ändern, alle Geräte abmelden, WLAN neu einrichten, Neustart, Werkszustand |

### Display (Layout A)

```
Hochkant 240 × 320              Quer 320 × 240
┌────────────────────┐          ┌──────────────────────────────┐
│14:32  ☁ 4°C     ▂▄▆│ 24 px    │14:32   ☁ 4°C              ▂▄▆│ 24 px
├────────────────────┤          ├──────────────────────────────┤
│                    │          │                              │
│    ▄▄▄▄    ▄▄▄▄    │          │        ▄▄▄▄      ▄▄▄▄         │
│    ████    ████    │ 248 px   │        ████      ████         │ 176 px
│    ▀▀▀▀    ▀▀▀▀    │          │        ▀▀▀▀      ▀▀▀▀         │
│                    │          │                              │
├────────────────────┤          ├──────────────────────────────┤
│   ◀◀    ▶ ‖    ▶▶   │ 48 px    │      ◀◀       ▶ ‖       ▶▶     │ 40 px
└────────────────────┘          └──────────────────────────────┘
```

- Oben die Statusleiste mit Uhrzeit, Wetter und WLAN-Signal, in der Mitte groß die Augen (oder die 3D-Figur),
  unten die Musikleiste mit zurück, Play/Pause und vor.
- Im Bilderrahmen füllt das Foto den ganzen Bildschirm. Ein Tippen blendet Status- und Musikleiste für
  5 Sekunden über dem Foto ein.

### Bilder hochladen von PC oder Smartphone

- Ein Knopf „Bilder hochladen“ öffnet die Dateiauswahl (`<input type="file" accept="image/*" multiple>`).
  - **Smartphone:** Auswahl aus der Galerie oder direkt mit der Kamera. iOS liefert HEIC-Fotos bei dieser Auswahl
    automatisch als JPEG.
  - **PC:** Dateiauswahl oder Bilder per Drag & Drop auf die Seite ziehen. HEIC kann der Browser am PC meist nicht
    öffnen, dann erscheint ein Hinweis „Format nicht unterstützt“.
- Skalierung, Zuschnitt und EXIF-Drehung passieren im Browser (siehe KONZEPT.md). Die Bilder werden nacheinander
  hochgeladen, jedes mit Vorschau und Fortschrittsbalken.
- **Neu:** Der Browser erzeugt aus jedem Foto **beide Fassungen**, hochkant 240 × 320 und quer 320 × 240
  (je ca. 30 KB). So passt jedes Bild sofort, wenn die Ausrichtung des Displays umgestellt wird, ohne neuen Upload.

## 5. Einstellungen

Alle Änderungen gelten sofort, ohne Neustart, und bleiben im NVS (`Preferences`, Namespace `deskbuddy`) gespeichert.

### Display

| Einstellung | Werte | Standard | NVS-Schlüssel |
|---|---|---|---|
| Ausrichtung | Hochkant, Quer, Hochkant 180°, Quer 180° | **Hochkant** | `ausr` (0–3) |
| Helligkeit | 10–100 % (PWM GPIO 45) | 80 % | `hell` |

Beim Umstellen der Ausrichtung dreht die Firmware das Display (`setRotation`) und rechnet die Touch-Koordinaten
passend um. Der Bilderrahmen nimmt ab dann die passende Fassung jedes Bildes.

### Bildschirmzeiten (Bildschirm aus)

| Einstellung | Werte | Standard | NVS-Schlüssel |
|---|---|---|---|
| Bildschirm zeitweise aus | an / aus | aus (Vorschlag 22:00–07:00 schon eingetragen) | `aus_an` |
| Aus von | Uhrzeit hh:mm | 22:00 | `aus_von` (Minuten ab Mitternacht) |
| Aus bis | Uhrzeit hh:mm | 07:00 | `aus_bis` |
| Nach Berührung an für | 30 s bis 30 min | **3 min** | `wach_s` |

Verhalten:

- Im Aus-Zeitraum ist das Hintergrundlicht aus (GPIO 45 = 0) und das Zeichnen pausiert. Das spart Strom und CPU.
- Der Zeitraum darf über Mitternacht gehen (22:00–07:00). „Von“ gleich „Bis“ wird abgelehnt.
- **Touch im Aus-Zeitraum:** Bildschirm geht für die eingestellte Dauer an (Standard 3 Minuten). Die erste
  Berührung weckt nur und löst keine Aktion aus. Jede weitere Berührung startet die Zeit neu.
- Sprachbefehl und Wiedergabe („newsletter“, Musik) funktionieren weiter, der Bildschirm bleibt dabei aus.
- Die Zeit kommt per NTP (`Europe/Berlin`, Sommerzeit automatisch). Ohne gültige Uhrzeit gilt der Zeitraum nicht,
  der Start-Tab zeigt dann einen Hinweis.
- Spätere Erweiterung: Radar erkennt Anwesenheit und weckt den Bildschirm ebenfalls.

### Bilderrahmen

| Einstellung | Werte | Standard | NVS-Schlüssel |
|---|---|---|---|
| Wechselintervall | **5 bis 300 Sekunden** (Schieberegler + Zahlenfeld) | 30 s | `bild_int` |
| Reihenfolge, Darstellung | siehe KONZEPT.md | Datum alt → neu, Füllen | `bild_ord`, `bild_dar` |

### Augen und Radar

| Einstellung | Werte | Standard | NVS-Schlüssel |
|---|---|---|---|
| Augen folgen dem Radar | an / aus | an | `radar_an` |
| Radar spiegeln (links/rechts) | an / aus | aus | `radar_spg` |
| Augenfarbe | Farbauswahl | Cyan | `aug_farbe` |

Details zur Augen-Animation: [KONZEPT.md](KONZEPT.md#ruheansicht-augen-folgen-dem-radar).

### Sicherheit und System

- PIN ändern, Abmelden, alle Geräte abmelden
- WLAN ändern (öffnet Schritt 1 der Einrichtung, PIN bleibt)
- Neustart, Werkszustand (mit Rückfrage)

## 6. Schnittstelle (REST)

| Methode | Pfad | Zweck | Sitzung nötig |
|---|---|---|---|
| GET | `/api/setup/status` | Einrichtungsmodus, PIN vorhanden, Stand des WLAN-Tests | nur im Einrichtungs- oder Rückfallmodus |
| GET | `/api/setup/wlan-scan` | gefundene Netze (`?neu=1` sucht neu) | nur im Einrichtungs- oder Rückfallmodus |
| POST | `/api/setup/wlan` | WLAN testen (`ssid`, `passwort`) | nur im Einrichtungs- oder Rückfallmodus |
| POST | `/api/setup/pin` | PIN festlegen (`pin`, `pin2`) bzw. vorhandene PIN bestätigen (`pin`), speichern, Neustart | nur im Einrichtungs- oder Rückfallmodus |
| POST | `/api/login` | PIN prüfen, Cookie setzen (`pin`, `merken`) | nein |
| POST | `/api/logout` | Sitzung beenden | ja |
| POST | `/api/abmelden-alle` | alle anderen Sitzungen beenden | ja |
| GET | `/api/status` | Ansicht, Uhrzeit, WLAN, Speicher, Bilder, Radar, Version | ja |
| GET / PUT | `/api/einstellungen` | alle Einstellungen als JSON (siehe unten) | ja |
| PUT | `/api/pin` | PIN ändern (`alt`, `neu`) | ja |
| POST | `/api/ansicht` | `augen` oder `bilderrahmen` anzeigen | ja |
| POST | `/api/wlan/neu` | beim nächsten Start Einrichtung (PIN bleibt), Neustart | ja |
| POST | `/api/werkszustand` | WLAN, PIN, Einstellungen löschen (`pin`), Neustart | ja |
| POST | `/api/neustart` | Neustart | ja |
| GET / POST | `/api/bilder` | Liste / Upload (multipart: `name`, `aufgenommen`, Dateien `hoch.jpg`, `quer.jpg`) | ja |
| DELETE | `/api/bilder/{id}` | Bild löschen | ja |
| GET | `/bilder/{datei}` | Bild, z. B. `0012_h.jpg` | ja |
| GET | `/api/wetter` | aktuelles Wetter und 3 Tage (Open-Meteo, alle 15 min) | ja |
| GET | `/api/musik` | Wiedergabestand, Lautstärke, Titelliste, freier Speicher | ja |
| POST | `/api/musik` | MP3 hochladen (multipart, Feld `datei`) | ja |
| DELETE | `/api/musik?datei=` | Titel löschen | ja |
| POST | `/api/musik/steuerung` | `aktion`: `play` (`index`), `umschalten`, `vor`, `zurueck`, `stopp`, `lautstaerke` (`wert` 0–21) | ja |
| GET | `/api/lampe` | eingerichtet, erreichbar, an, aktive Szene, Szenenliste | ja |
| POST | `/api/lampe` | `aktion`: `an`, `aus`, `umschalten`, `farbe` (`farbe`), `szene` (`id`), `aktualisieren` | ja |
| GET | `/api/nachrichten` | `status` (`bereit`, `laedt`, `spielt`, `fehler`), Titel der Folge, Fehler, Feed; `sprache.zustand` (`aus`, `modell_fehlt`, `fehler`, `startet`, `lauscht`, `hoert`, `pausiert`) | ja |
| POST | `/api/nachrichten` | `aktion`: `abspielen` (wie der Sprachbefehl), `stopp` | ja |

Umsetzung: [firmware/](../firmware/README.md).

```json
{
  "display":       { "ausrichtung": "hochkant", "helligkeit": 80 },
  "bildschirm":    { "aus_aktiv": false, "aus_von": "22:00", "aus_bis": "07:00", "wach_s": 180 },
  "bilderrahmen":  { "intervall_s": 30, "reihenfolge": "datum_auf", "darstellung": "fuellen" },
  "augen":         { "radar": true, "spiegeln": false, "farbe": "#00E5FF" },
  "wetter":        { "ort": "Flensburg", "lat": 54.7833, "lon": 9.4333 },
  "lampe":         { "adresse": "192.168.178.20:8088", "farbe": "#FF9329", "ziel": "all" },
  "musik":         { "lautstaerke": 10 },
  "nachrichten":   { "sprache": true, "feed": "https://www.tagesschau.de/…/podcast-ts100-audio-100~podcast.xml" }
}
```

Der ESP prüft jeden Wert (Bereiche wie oben) und antwortet bei Fehlern mit `400` und einer Meldung pro Feld.

## Abnahmekriterien

- Neues Gerät: Smartphone verbindet sich per QR-Code mit dem Access Point, das Einrichtungsfenster öffnet sich
  von selbst, nach WLAN und PIN ist DeskBuddy unter `deskbuddy.local` bzw. der angezeigten IP erreichbar.
- Ohne PIN-Anmeldung liefert jeder `/api/*`-Aufruf `401`. Nach 5 falschen PINs ist die Anmeldung gesperrt.
- Ein Foto vom Smartphone und eines vom PC lassen sich hochladen und erscheinen im Bilderrahmen.
- Nach dem Umstellen auf Quer sind Display, Touch und Bilder sofort richtig gedreht. Nach einem Neustart bleibt Quer.
- Intervall 5 s und 300 s werden angenommen, 4 s und 301 s abgelehnt.
- Im Aus-Zeitraum ist der Bildschirm dunkel, ein Tippen schaltet ihn für 3 Minuten an.

## Ähnliche bekannte Anwendungen

1. **WLED** – ESP-Firmware mit Access-Point-Einrichtung, eigener Weboberfläche und Einstellungsseiten im Gerät.
2. **Tasmota** – ESP-Firmware mit WLAN-Einrichtung über Captive Portal und Web-Einstellungen, optional Passwort.
3. **ESPHome** (Komponenten `captive_portal` und `web_server`) – Einrichtung per Access Point und Weboberfläche auf dem ESP.
