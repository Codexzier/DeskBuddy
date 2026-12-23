# DeskBuddy Firmware

Firmware für das Freenove ESP32-S3 Display 2,8" (FNK0104B). Stand 0.1.0: Einrichtung (WLAN + PIN),
Weboberfläche im Layout A, Bilderrahmen, Augen mit Radar RD-03D, Bildschirm-Aus-Zeiten, Wetter (Open-Meteo),
MP3-Player über den eingebauten Lautsprecher, Steuerung der Lampe über den
[home-lightcontroller](https://github.com/Codexzier/home-lightcontroller) und Nachrichten per Sprachbefehl
(„Hi ESP“ → „newsletter“).

Planung: [docs/WEBOBERFLAECHE.md](../docs/WEBOBERFLAECHE.md), [docs/KONZEPT.md](../docs/KONZEPT.md),
Pins: [docs/HARDWARE.md](../docs/HARDWARE.md).

## Aufbau

| Datei | Aufgabe |
|---|---|
| `src/config.h` | Pins und feste Werte |
| `src/settings.*` | Einstellungen im NVS, Prüfung der Werte |
| `src/auth.*` | PIN (PBKDF2-Hash), Sitzungen, Sperre nach Fehlversuchen |
| `src/net.*` | WLAN: Access Point + Captive Portal, Heim-WLAN, Rückfall nach 2 min, NTP, mDNS |
| `src/web.*` | Webserver und REST-Schnittstelle |
| `src/photos.*` | Bilder auf microSD oder LittleFS, Index, Upload-Prüfung |
| `src/radar.*` | RD-03D an der UART-Buchse (UART0, 256 000 Baud) |
| `src/eyes.*` | Augen-Animation |
| `src/ui.*` | Display Layout A, Touch, Bilderrahmen, Bildschirm-Aus-Zeiten |
| `src/music.*` | MP3-Player (Ordner `/musik` auf microSD oder LittleFS, ESP32-audioI2S) |
| `src/codec.*` | Einrichtung des Audio-Codecs ES8311 (I2C 0x18) |
| `src/weather.*` | Wetter von Open-Meteo, alle 15 Minuten |
| `src/lamp.*` | Lampe über die REST-Schnittstelle des home-lightcontroller (Port 8088) |
| `src/voice.*` | Spracherkennung ESP-SR: Mikrofon über I2S1, Wake-Word „Hi ESP“, Befehl „newsletter“ |
| `src/news.*` | Podcast-Feed lesen (erste `<enclosure>`) und die neueste Folge abspielen |
| `src/assets.*` | Eingebettete Webseite und Töne ausliefern bzw. ins LittleFS schreiben |
| `data/sounds/` | Fehlerton (WAV), wird in die Firmware eingebettet und beim Start ins LittleFS geschrieben |
| `tools/sr_model.py` | PlatformIO-Ziel `uploadmodel` für das Sprachmodell |
| `data/www/` | Webseite, wird beim Build gzip-komprimiert in die Firmware eingebettet (`tools/embed_assets.py`) |
| `tools/web_export.py` | PlatformIO-Ziel `webexport`: Manifeste und Teile für den Web-Flasher |
| `tools/version.py` | Firmware-Version aus `DESKBUDDY_VERSION` (setzt der Release-Workflow aus dem Tag) |
| `tools/mock_server.py` | Test-Server, um die Webseite ohne Hardware am PC auszuprobieren |

## Bauen und flashen

**Am einfachsten:** im Browser über den Web-Flasher <https://codexzier.github.io/DeskBuddy/>
(Chrome, Edge oder Opera am Rechner). „Neu installieren“ für ein neues Board, „Update installieren“ für
ein Board mit älterer Version. Bilder und Musik bleiben beim Update erhalten.

Selbst bauen mit [PlatformIO](https://platformio.org/install) (VS Code-Erweiterung oder `pip install platformio`):

1. Im Ordner `firmware` die Firmware bauen und aufspielen (enthält auch die Webseite):
   `pio run -t upload`
2. Einmalig das Sprachmodell aufspielen (2,4 MB, dauert ca. 1 Minute):
   `pio run -t uploadmodel`
3. Seriellen Monitor öffnen (optional):
   `pio device monitor`

Ohne Schritt 2 läuft alles außer dem Sprachbefehl; die Musik-Seite zeigt dann „Sprachmodell fehlt“.
`pio run -t uploadfs` ist nicht mehr nötig: Die Webseite steckt seit dem Web-Flasher in der Firmware, LittleFS
enthält nur noch Bilder, Musik und Töne. Alte Webseiten-Dateien (`/www`) entfernt die Firmware beim Start.

**Partitionen (Stand 22.12.2026):** App 2 × 4 MB, LittleFS an **0x810000** (4,9 MB),
Sprachmodell an **0xCF0000** (3 MB). Wer von einer Version vor dem 22.12.2026 kommt, nimmt einmal
„Neu installieren“. WLAN und PIN bleiben erhalten, Bilder und Musik im LittleFS (ohne microSD) gehen dabei verloren.

### Web-Flasher und Releases

`pio run -t webexport` legt in `.pio/build/deskbuddy/web/` alles für den Web-Flasher ab:

| Datei | Inhalt |
|---|---|
| `manifest.json` | Neuinstallation: Bootloader (0x0), Partitionen (0x8000), `boot_app0` (0xE000), Programm (0x10000), Sprachmodell (0xCF0000) |
| `manifest-update.json` | Update: wie oben, ohne Sprachmodell |
| `firmware/*.bin` | die einzelnen Teile |
| `deskbuddy.merged.bin` | Bootloader bis Programm ab 0x0, für manuelles Flashen mit esptool |

Die Offsets kommen aus `partitions.csv`. Ein Release mit Tag (z. B. `v0.2.0`) startet den Workflow
`.github/workflows/release-firmware.yml`: Er baut die Firmware mit dieser Version, kopiert die Dateien nach
`docs/` auf `main` und hängt `deskbuddy-<Tag>.merged.bin` ans Release. GitHub Pages veröffentlicht danach die
neue Version.

## Ersteinrichtung

1. DeskBuddy einschalten. Das Display zeigt „Einrichtung“, einen QR-Code, Netzname und Passwort.
2. Mit dem Smartphone den QR-Code scannen oder das WLAN `DeskBuddy-XXXX` mit dem angezeigten Passwort wählen.
3. Die Einrichtungsseite öffnet sich von selbst. Falls nicht: im Browser `http://192.168.4.1` öffnen.
4. Heim-WLAN auswählen, Passwort eingeben, „Verbinden“ tippen.
5. PIN festlegen (4–8 Ziffern) und wiederholen, „Speichern“.
6. DeskBuddy startet neu. Das Smartphone zurück ins Heim-WLAN wechseln und `http://deskbuddy.local`
   (oder die angezeigte IP-Adresse) öffnen. Mit der PIN anmelden.

PIN vergessen: BOOT-Taste im laufenden Betrieb 10 Sekunden halten und am Display durch Tippen bestätigen.
WLAN, PIN und Einstellungen werden gelöscht, die Bilder bleiben.

## Musik, Wetter und Lampe einrichten

1. **Wetter:** In der Übersicht auf „Ort ändern“ klicken, Ort suchen, Treffer anklicken. Standard ist Flensburg.
2. **Musik:** Im Menü „Musik“ MP3-Dateien hochladen (bis 40 MB je Datei). Sie landen im Ordner `/musik`,
   bei eingesteckter microSD auf der Karte. Abspielen über die Webseite oder die Musikleiste am Display.
3. **Lampe:** Im Menü „Lampe“ rechts die Adresse des Raspberry Pi mit Port eintragen, z. B.
   `192.168.178.20:8088`. Empfänger `all` schaltet alle Lichterketten, sonst die MAC eines Empfängers.
   „Speichern“, danach erscheinen die Szenen. Musik-Szenen (brauchen das Mikrofon am Pi) werden ausgeblendet.
4. Die BOOT-Taste kurz drücken schaltet die Lampe um (während Nachrichten laufen: stoppt die Nachrichten).
5. **Nachrichten:** „Hi ESP“ sagen, auf die blaue LED und „Ich hoere zu“ am Display warten, dann „newsletter“.
   DeskBuddy spielt die neueste Folge der eingestellten Sendung (Standard: tagesschau in 100 Sekunden).
   Tippen aufs Display oder die BOOT-Taste stoppt. Sendung, eigener Feed und Ein/Aus stehen auf der Musik-Seite,
   dort gibt es auch „Jetzt abspielen“ zum Testen ohne Sprache.

## Webseite am PC ausprobieren (ohne Hardware)

1. `python3 tools/mock_server.py` starten (Python 3.9 oder neuer, keine Zusatzpakete).
2. Im Browser `http://localhost:8000` öffnen und mit PIN `2468` anmelden.
3. Für die Ersteinrichtung: `python3 tools/mock_server.py --setup`.

## Noch nicht auf echter Hardware getestet

Die Firmware baut ohne Fehler und Warnungen (pioarduino 55.03.34, Arduino-Core 3.3.4), Flash-Belegung der
App-Partition 78 % von 4 MB. Die Webseite ist im
Browser gegen den Test-Server geprüft. Am Gerät bitte zuerst prüfen:

- **Farben am Display:** Sind sie invertiert, in `src/config.h` `TFT_INVERT` auf `false` stellen.
- **Touch-Richtung** in allen vier Ausrichtungen.
- **Radar:** Schauen die Augen in die falsche Richtung, in der Webseite „Radar spiegeln“ einschalten.
- **Texte am Display** nutzen eine Schrift ohne Umlaute (spart ca. 1,5 MB Flash).
- **Ton:** Der Codec ES8311 ist auf MCLK = 256 × Abtastrate eingestellt (passend zur Audio-Bibliothek). Bleibt der
  Lautsprecher stumm oder klingt verzerrt, zeigt die Musik-Seite einen Hinweis, wenn der Codec nicht antwortet.
- **Wetter** wird per HTTP (nicht HTTPS) geholt, das spart Speicher.
- **Lampe:** Der Lightcontroller muss im selben Netz unter `IP:8088` erreichbar sein. `.local`-Namen werden per
  mDNS aufgelöst, eine feste IP ist zuverlässiger.
- **Sprachbefehl:** Mikrofon und Lautsprecher teilen sich die Takt-Pins des Codecs. Ohne Wiedergabe gibt I2S1
  (Mikrofon, 16 kHz) die Takte aus, während einer Wiedergabe I2S0 (Player). Am Gerät prüfen:
  - Wird „Hi ESP“ schlecht erkannt, im seriellen Monitor auf Fehler achten und in `src/codec.cpp`
    `MIC_DIGITAL_GAIN` anpassen (zu leise → größer, übersteuert → kleiner).
  - Nach einer Folge muss „Hi ESP“ wieder funktionieren (Takte zurück am Mikrofon).
  - Musik und Hinweistöne müssen weiter normal klingen.
- **Nachrichten-Feed** wird per HTTPS ohne Zertifikatsprüfung geladen (öffentliche Daten, spart Flash).
