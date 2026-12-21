# DeskBuddy Firmware

Firmware für das Freenove ESP32-S3 Display 2,8" (FNK0104B). Stand 0.1.0: Einrichtung (WLAN + PIN),
Weboberfläche im Layout A, Bilderrahmen, Augen mit Radar RD-03D, Bildschirm-Aus-Zeiten, Wetter (Open-Meteo),
MP3-Player über den eingebauten Lautsprecher und Steuerung der Lampe über den
[home-lightcontroller](https://github.com/Codexzier/home-lightcontroller).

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
| `data/www/` | Webseite (wird als LittleFS-Abbild geflasht) |
| `tools/mock_server.py` | Test-Server, um die Webseite ohne Hardware am PC auszuprobieren |

## Bauen und flashen

Voraussetzung: [PlatformIO](https://platformio.org/install) (VS Code-Erweiterung oder `pip install platformio`).

1. Im Ordner `firmware` die Firmware bauen und aufspielen:
   `pio run -t upload`
2. Danach die Webseite (LittleFS-Abbild) aufspielen:
   `pio run -t uploadfs`
3. Seriellen Monitor öffnen (optional):
   `pio device monitor`

Wichtig: Schritt 2 ist nötig, sonst zeigt DeskBuddy keine Webseite. Für den Web-Flasher bedeutet das:
Zusätzlich zu Bootloader, Partitionstabelle, `boot_app0` und App muss `littlefs.bin` an Adresse **0x610000**
ins Manifest.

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
4. Die BOOT-Taste kurz drücken schaltet die Lampe um.

## Webseite am PC ausprobieren (ohne Hardware)

1. `python3 tools/mock_server.py` starten (Python 3.9 oder neuer, keine Zusatzpakete).
2. Im Browser `http://localhost:8000` öffnen und mit PIN `2468` anmelden.
3. Für die Ersteinrichtung: `python3 tools/mock_server.py --setup`.

## Noch nicht auf echter Hardware getestet

Die Firmware baut ohne Fehler und Warnungen (pioarduino 55.03.34, Arduino-Core 3.3.4), Flash-Belegung der
App-Partition 89 %. Die Webseite ist im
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
