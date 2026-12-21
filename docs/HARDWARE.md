# Hardware: Freenove ESP32-S3 Display 2,8" (FNK0104B, Touch)

Quellen (gelesen am 12.12.2026):

- Freenove-Repository [Freenove_ESP32_S3_Display](https://github.com/Freenove/Freenove_ESP32_S3_Display):
  `Schematic/2.8inch_ESP32-S3_Display_Schematic.pdf`, `Datasheet/ES3C28P_ES2N28P_Specification_V1.0.pdf`
  (Kapitel 4.2 „ESP32-S3 pin allocation“), `Tutorial_With_Touch/Tutorial.pdf` und die Beispiel-Sketches
  (Block `FNK0104AB_2P8_240x320_ILI9341`).
- Die Platine ist baugleich mit dem LCDWIKI-Modul **ES3C28P** (mit Touch); FNK0104A ist die Variante ohne Touch.

> **Wichtig:** Die Pinbelegung in `Codexzier/SmartDisplay` (`docs/PINOUT.md`, Branch `claude/deskbuddy`)
> gehört zu einer **anderen Platine** (Waveshare ESP32-S3-Touch-LCD-2 V2, mit IMU und Kamera).
> Für das Freenove-Board gilt sie nicht: Hier liegt I2C auf **GPIO 16/15**, GPIO 47/48 sind Datenleitungen
> der SD-Karte, und es gibt **keinen Beschleunigungssensor und keinen Kamera-Anschluss**.
> Achtung auch bei den Freenove-Beispielen: Sie enthalten zusätzlich die Pins der 3,5"/4,0"-Boards
> (dort I2C 38/39, LED 40). Für das 2,8"-Board immer den Block `FNK0104AB_2P8_240x320_ILI9341` verwenden.

## Eckdaten

| | |
|---|---|
| Controller | ESP32-S3, 2× LX7 bis 240 MHz, 512 KB SRAM, **8 MB OPI-PSRAM**, **16 MB Flash** |
| Funk | WLAN 2,4 GHz (b/g/n), Bluetooth 5 LE |
| Display | 2,8" IPS, 240×320, ILI9341V, 4-Draht-SPI |
| Touch | kapazitiv, FT6336G (I2C 0x38) |
| Strom | USB-C (5 V) oder 3,7-V-LiPo (Laden über TP4054) |

## Onboard-Komponenten und Pins

### Sensoren / Eingänge

| Komponente | Chip | Pins | Bemerkung |
|---|---|---|---|
| Touchscreen | FT6336G | SDA 16, SCL 15, INT 17, RST 18 | I2C-Adresse **0x38**, Interrupt low-aktiv |
| Mikrofon | MEMS LMA2718B381 | über Audio-Codec ES8311 | analog an den Codec, digital per I2S DIN (Codec → ESP, GPIO 6) |
| Akkuspannung | Spannungsteiler 200k/200k | ADC GPIO 9 | Messwert × 2 = Akkuspannung |
| BOOT-Taste | – | GPIO 0 | nach dem Start als normale Taste nutzbar (low = gedrückt) |
| Ladezustand | TP4054 (CHRG) | **kein GPIO** | Laden lässt sich nur indirekt über die Akkuspannung erkennen |

### Aktoren / Ausgänge

| Komponente | Chip | Pins | Bemerkung |
|---|---|---|---|
| Display | ILI9341V | CS 10, DC 46, SCK 12, MOSI 11, MISO 13, RST = CHIP_PU | Reset teilt sich das Display mit dem ESP32 |
| Hintergrundlicht | BSS138 | GPIO 45 | high = an, per PWM dimmbar |
| RGB-LED | WS2812B | GPIO 42 | eine adressierbare LED |
| Audio-Codec | ES8311 | I2S: MCLK 4, BCLK 5, WS 7, DOUT (ESP → Codec) 8, DIN (Codec → ESP, Mikrofon) 6; I2C SDA 16, SCL 15 | I2C-Adresse **0x18** |
| Lautsprecher-Verstärker | FM8002E | Enable GPIO 1 (**low = an**) | max. 1,5 W an 8 Ω bzw. 2 W an 4 Ω, Stecker PH 1,25 mm 2-polig |

### Speicher und Schnittstellen

| Komponente | Pins | Bemerkung |
|---|---|---|
| microSD (SDMMC, 4 Bit) | CLK 38, CMD 40, D0 39, D1 41, D2 48, D3 47 | für MP3-Dateien, Bilder, Schriften |
| USB (nativ) | 19 / 20 | Programmieren und serieller Monitor („USB CDC On Boot“ = Enabled) |
| UART-Buchse P2 (4P, 1,25 mm) | Pin 1 = **+5 V**, Pin 2 = GND, Pin 3 = TX (GPIO 43), Pin 4 = RX (GPIO 44) | frei nutzbar, wenn kein externer USB-Seriell-Adapter dranhängt; für den Radarsensor RD-03D vorgesehen |
| I2C-Buchse P4 (4P, 1,25 mm) | Pin 1 = 3,3 V, Pin 2 = GND, Pin 3 = SCL 15, Pin 4 = SDA 16 | **derselbe Bus** wie Touch und Codec, Pull-ups 4,7 kΩ auf 3,3 V |
| Erweiterungsbuchse „IO“ P3 (4P, 1,25 mm) | Pin 1 = GPIO 2, Pin 2 = GPIO 3, Pin 3 = GPIO 14, Pin 4 = GPIO 21 | die einzigen wirklich freien GPIOs; **keine Versorgung, kein GND an dieser Buchse** |
| Akku-Buchse (2P, 1,25 mm) | – | 3,7-V-LiPo, Polung beachten |

Intern belegt (nicht verwenden): GPIO 26–37 (Flash und PSRAM).

**Nicht vorhanden:** Beschleunigungssensor/IMU, Kamera-Anschluss, Helligkeitssensor, Vibrationsmotor, Echtzeituhr mit Batterie.

## Zusätzliche Sensoren AHT21 und ENS160

| Sensor | Misst | I2C-Adresse | Spannung |
|---|---|---|---|
| AHT21 | Temperatur, Luftfeuchte | **0x38 (fest)** | 2,0–5,5 V |
| ENS160 | TVOC, eCO2, Luftqualitätsindex (AQI 1–5) | 0x53 (ADDR high, Standard auf den meisten Modulen) oder 0x52 | 1,8 V Kern, Module meist 3,3–5 V mit Regler |

**Ergebnis: Am Onboard-I2C-Bus (16/15) gibt es einen Adresskonflikt.** Der AHT21 hat fest die Adresse 0x38,
genau wie der Touch-Controller FT6336G. Die Adresse des AHT21 lässt sich nicht ändern. Der ENS160 allein
(0x52/0x53) würde passen, der ES8311 (0x18) kollidiert mit keinem der beiden.

**Empfehlung:** Beide Sensoren an einen **zweiten I2C-Bus** auf der Erweiterungsbuchse hängen. Der ESP32-S3
hat zwei I2C-Controller; jeder GPIO kann per GPIO-Matrix SDA/SCL sein.

| Sensor-Modul | Board |
|---|---|
| SDA | GPIO 21 (Erweiterungsbuchse Pin 4) |
| SCL | GPIO 14 (Erweiterungsbuchse Pin 3) |
| VIN | 3,3 V (I2C-Buchse Pin 1) |
| GND | GND (I2C-Buchse Pin 2) |

Die Erweiterungsbuchse hat keine Versorgungspins (Schaltplan geprüft am 18.12.2026). 3,3 V und GND kommen
deshalb von der I2C-Buchse; dort nur die Pins 1 und 2 belegen, SDA/SCL der I2C-Buchse bleiben frei.

```cpp
TwoWire sensorBus = TwoWire(1);           // Wire (Bus 0) bleibt bei Touch + Codec auf 16/15
sensorBus.begin(21, 14, 100000);          // SDA 21, SCL 14
// AHT21 an 0x38, ENS160 an 0x53 auf sensorBus
```

Damit bleiben GPIO 2 und 3 für die Lampe oder Weiteres frei.

Hinweise:

- **Spannung:** Mit 3,3 V versorgen, dann liegen auch die Pull-ups auf 3,3 V. Viele Kombi-Module
  „ENS160 + AHT21“ haben eigene Pull-ups und einen Regler; bei 3,3 V-Versorgung ist das unkritisch.
  Pin 1 ist auf der Platine markiert; vor dem ersten Anschließen trotzdem mit dem Multimeter nachmessen.
- **ENS160:** braucht nach dem Einschalten ca. 3 Minuten Aufwärmzeit, im allerersten Betrieb etwa 24–48 h
  bis die Werte stabil sind. Temperatur und Feuchte vom AHT21 an den ENS160 zur Kompensation übergeben.
- **Einbau:** Der Sensor sollte einige Zentimeter vom Board und vom Akku entfernt sitzen, sonst misst der
  AHT21 die Abwärme von ESP32 und Display mit.
- **Notlösung ohne zweiten Bus:** Ein I2C-Multiplexer (TCA9548A, 0x70) am Onboard-Bus würde den Konflikt auch
  lösen, kostet aber ein Bauteil mehr. Der zweite Bus ist einfacher.

## Passende DeskBuddy-Funktionen

| Funktion | Genutzte Hardware | Machbarkeit |
|---|---|---|
| Animierte 3D-Figur | Display (SPI), PSRAM als Framebuffer (240×320×2 B = 150 KB) | gut; Software-Rendering mit wenigen hundert Dreiecken bei 15–25 fps realistisch |
| Figur reagiert auf Berührung (streicheln, antippen, wischen) | Touch FT6336G | gut |
| Wetter anzeigen (aktuell + Vorhersage) | WLAN, z. B. Open-Meteo-API ohne Schlüssel | gut |
| Raumklima (Temperatur, Luftfeuchte, Luftqualität) neben dem Außenwetter | AHT21 + ENS160 | gut; Figur kann reagieren („Lüften!“ bei schlechtem AQI, schwitzen/frieren) |
| MP3-Musik abspielen | microSD + ES8311 + FM8002E + Lautsprecher, Bibliothek ESP32-audioI2S | gut; Freenove-Beispiel `Sketch_07.1_Music` spielt MP3 von SD |
| Internetradio | WLAN + Audio | gut |
| Sprachbefehle („Licht an“, „Wetter?“) | Mikrofon über ES8311 | möglich: lokal per Wake-Word/Befehlserkennung (ESP-SR, nur ESP-IDF) oder über einen Cloud-/LLM-Dienst; Freenove liefert eine Xiaozhi-AI-Firmware mit. Konzept „Nachrichten per Sprachbefehl“: [KONZEPT.md](KONZEPT.md) |
| Figur spricht/gibt Töne | Lautsprecher | gut (Sound-Effekte von SD, TTS über Dienst) |
| Lampe steuern | WLAN (HTTP/MQTT, z. B. Shelly, Tasmota, WLED, Home Assistant, Hue-Bridge) oder BLE | gut; per Touch, Sprache oder Automatik (z. B. Lampe an bei Dunkelheit laut Uhrzeit) |
| Lampe direkt verdrahtet (Relais/MOSFET) | GPIO 2 oder 3 | möglich, aber nur mit Kleinspannung bzw. fertigem Relaismodul |
| Stimmungs-/Statuslicht | RGB-LED WS2812B | gut (z. B. Farbe = Luftqualität) |
| Nachtmodus, Display dimmen | Hintergrundlicht PWM GPIO 45 | gut (zeitgesteuert, da kein Lichtsensor) |
| Akkubetrieb mit Anzeige | Akku-ADC GPIO 9 | gut; Ladezustand nur über Spannung schätzbar |
| Uhr, Wecker, Timer, Pomodoro | WLAN (NTP) + Audio | gut |
| Taste für Schnellaktion | BOOT-Taste GPIO 0 | gut (z. B. Lampe umschalten, Stummschalten; 10 s halten = Werkszustand) |
| Augen folgen Personen | Radar RD-03D an UART-Buchse | gut bei USB-Versorgung; still sitzende Personen erkennt das Radar schlecht |

Nicht sinnvoll machbar ohne Zusatzhardware: Bewegungserkennung durch Anheben/Schütteln (keine IMU),
Gesichts-/Personenerkennung (keine Kamera), automatische Helligkeit (kein Lichtsensor).
Für Anwesenheit und Blickrichtung ist der mmWave-Radarsensor RD-03D an der UART-Buchse vorgesehen (nächster Abschnitt).

## Radarsensor RD-03D

Ai-Thinker RD-03D: 24-GHz-Radar, verfolgt bis zu 3 Personen mit X/Y-Position in mm, ca. 10 Messungen pro Sekunde,
bis ca. 8 m, Blickfeld ca. ±60°. Versorgung **5 V**, Spitzenstrom über 200 mA, UART mit **3,3-V-Pegel**
(kein Pegelwandler nötig), 256 000 Baud 8N1. Stecker 4P, 1,25 mm (Molex-PicoBlade-kompatibel).

**Prüfung der Pins (Schaltplan, 18.12.2026): Ja, es gibt einen freien UART mit 5 V.** Die UART-Buchse P2 führt
UART0 und +5 V heraus. Das ist die beste Wahl, weil das Log über USB-CDC läuft und UART0 damit frei ist.

| RD-03D | UART-Buchse P2 | ESP32-S3 |
|---|---|---|
| 5V | Pin 1 (+5 V) | – |
| GND | Pin 2 | – |
| TX | Pin 4 (RXD0, 100 Ω in Reihe) | GPIO 44 (RX) |
| RX | Pin 3 (TXD0, 100 Ω in Reihe) | GPIO 43 (TX) |

Wichtig:

- **Nur mit USB-Versorgung zuverlässig.** Das +5-V-Netz kommt bei USB von VBUS. Im Akkubetrieb schaltet der
  MOSFET Q3 den Akku direkt auf +5 V, dann liegen nur 3,0–4,2 V an. Das ist für den RD-03D zu wenig. Die Firmware
  erkennt fehlende Datenrahmen und schaltet die Augen auf eigene Animation.
- **Netzteil mit mindestens 1 A** verwenden: Radar, Display, ESP32 und laute Musik zusammen können über 500 mA ziehen.
- Die Pinreihenfolge am RD-03D unterscheidet sich je nach Modulversion. Immer den Aufdruck am Modul lesen und das
  Kabel selbst crimpen bzw. umpinnen; ein 1:1-Kabel passt nicht.
- Beim Einschalten gibt der ROM-Bootloader Text auf GPIO 43 aus. Der Sensor ignoriert das; Befehle erst ca. 500 ms
  nach dem Start senden.
- Die UART-Buchse ist dann belegt. Zum Programmieren und für das Log reicht USB-C.
- **Ausweichlösung:** UART1 per GPIO-Matrix auf GPIO 2/3 (Erweiterungsbuchse). 5 V und GND trotzdem von der
  UART-Buchse Pin 1/2 holen. Dann sind aber keine freien GPIOs mehr für Lampe/Relais übrig.

Software und Augen-Animation: [KONZEPT.md](KONZEPT.md#ruheansicht-augen-folgen-dem-radar).

### Weiterverwendung aus SmartDisplay

Im Repo `Codexzier/SmartDisplay` (Branch `claude/deskbuddy`) gibt es bereits einen Software-Renderer
für eine 3D-Figur (`deskbuddy_render.cpp`, Werkzeug `tools/bake_model.py`). Er wurde für ein Waveshare-Board
geschrieben; Auflösung (240×320) und PSRAM passen, beim Portieren müssen nur Display-Treiber (ILI9341 statt
ST7789) und Pins angepasst werden.

## Ähnliche bekannte Produkte

1. **Emo (Living.ai)** – Desktop-Roboter mit animiertem Gesicht, reagiert auf Berührung und Sprache, zeigt
   Wetter und steuert smarte Lampen.
2. **Xiaozhi AI (xiaozhi-esp32)** – quelloffener Sprachassistent auf ESP32-S3 mit Display und animiertem
   Gesicht; Freenove liefert dafür eine fertige Firmware für genau dieses Board.
3. **GeekMagic SmallTV** – kleine ESP-basierte Schreibtisch-Anzeige für Wetter, Uhr und Animationen
   (ohne Audio und Sprachsteuerung).
