#pragma once
// DeskBuddy – feste Werte: Pins (Freenove FNK0104B, siehe docs/HARDWARE.md) und Standards

#ifndef FIRMWARE_VERSION            // Release-Builds setzen die Version aus dem Git-Tag (tools/version.py)
#define FIRMWARE_VERSION "0.1.0"
#endif

// Display ILI9341V (SPI)
#define PIN_TFT_SCK   12
#define PIN_TFT_MOSI  11
#define PIN_TFT_MISO  13
#define PIN_TFT_DC    46
#define PIN_TFT_CS    10
#define PIN_TFT_BL    45
// IPS-Panel: Falls Farben invertiert erscheinen, auf false stellen.
#define TFT_INVERT    true

// Touch FT6336G (I2C, gleicher Bus wie Audio-Codec)
#define PIN_I2C_SDA   16
#define PIN_I2C_SCL   15
#define PIN_TOUCH_INT 17
#define PIN_TOUCH_RST 18

// microSD (SDMMC 4 Bit)
#define PIN_SD_CLK 38
#define PIN_SD_CMD 40
#define PIN_SD_D0  39
#define PIN_SD_D1  41
#define PIN_SD_D2  48
#define PIN_SD_D3  47

// Audio: I2S zum Codec ES8311
#define PIN_I2S_MCLK  4
#define PIN_I2S_BCLK  5
#define PIN_I2S_WS    7
#define PIN_I2S_DOUT  8    // ESP -> Codec (Lautsprecher)
#define PIN_I2S_DIN   6    // Codec -> ESP (Mikrofon)
#define MUSIC_DIR     "/musik"
#define MUSIC_MAX_BYTES (40UL * 1024UL * 1024UL)

// Nachrichten per Sprachbefehl: Wake-Word „Hi ESP“ (WakeNet9), Befehl „newsletter“ (MultiNet5, englisch)
#define NEWS_FEED_DEFAULT "https://www.tagesschau.de/multimedia/sendung/tagesschau_in_100_sekunden/podcast-ts100-audio-100~podcast.xml"
#define NEWS_FEED_MAX_SCAN (512UL * 1024UL)   // Feed nur bis zur ersten <enclosure> lesen, höchstens so viel
#define SR_SAMPLE_RATE 16000
#define SR_MODEL_PARTITION "model"
#define SOUND_ERROR "/sounds/fehler.wav"

// Sonstiges
#define PIN_BOOT_BTN  0
#define PIN_AMP_EN    1    // low = Verstärker an
#define PIN_STATUS_LED 42   // WS2812B

// Radar RD-03D an der UART-Buchse (UART0)
#define PIN_RADAR_RX  44   // ESP empfängt  <- Radar TX
#define PIN_RADAR_TX  43   // ESP sendet    -> Radar RX
#define RADAR_BAUD    256000

// Netzwerk
#define MDNS_NAME        "deskbuddy"
#define NTP_SERVER       "pool.ntp.org"
#define TZ_EUROPE_BERLIN "CET-1CEST,M3.5.0,M10.5.0/3"
#define WLAN_FALLBACK_MS (2UL * 60UL * 1000UL)   // nach 2 min ohne WLAN: Access Point

// PIN / Sitzungen
#define PIN_MIN_LEN        4
#define PIN_MAX_LEN        8
#define PIN_PBKDF2_ROUNDS  10000
#define SESSION_MAX        8
#define SESSION_SHORT_S    (12UL * 3600UL)
#define SESSION_LONG_S     (30UL * 24UL * 3600UL)
#define LOGIN_MAX_FAILS    5

// Bilder
#define PHOTO_DIR          "/bilder"
#define PHOTO_MAX_BYTES    (200 * 1024)
#define PHOTO_MIN_FREE     (1024 * 1024)

// Werkszustand: BOOT-Taste so lange halten (im laufenden Betrieb)
#define FACTORY_RESET_HOLD_MS 10000
