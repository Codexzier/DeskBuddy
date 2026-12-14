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
