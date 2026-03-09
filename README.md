# RC522 RFID Kernel Treiber + WebApp

Linux Kernel Treiber für den RC522 RFID-Leser mit React WebApp — entwickelt für den Raspberry Pi.

## Features

- **Kernel-Treiber** (`/dev/rc522`) für direkten SPI-Zugriff auf den RC522
- **UID lesen** — eindeutige Karten-ID ohne Authentifizierung
- **Block lesen** — MIFARE Classic Datenblöcke auslesen (mit Klartext-Anzeige)
- **Block schreiben** — Text eingeben, wird automatisch als Hex auf die Karte geschrieben
- **React WebApp** — übersichtliches Interface, erreichbar im Browser

## Voraussetzungen

- Raspberry Pi (getestet auf Pi 4/5, 64-bit OS)
- RC522 RFID-Modul per SPI angeschlossen
- SPI in `raspi-config` aktiviert

### RC522 Pinbelegung (SPI0)

| RC522 | Raspberry Pi        |
|-------|---------------------|
| SDA   | GPIO 8  (CE0, Pin 24) |
| SCK   | GPIO 11 (SCLK, Pin 23) |
| MOSI  | GPIO 10 (MOSI, Pin 19) |
| MISO  | GPIO 9  (MISO, Pin 21) |
| GND   | GND     (Pin 6)       |
| 3.3V  | 3.3V    (Pin 1)       |
| RST   | GPIO 25 (Pin 22)      |

## Installation

```bash
git clone https://github.com/DEIN-USERNAME/rc522-rfid.git
cd rc522-rfid
sudo ./install.sh
```

Nach der Installation ist die WebApp erreichbar unter:
```
http://<Pi-IP>:3001
```

## Interface `/dev/rc522`

Der Treiber spricht über einfache Text-Befehle:

| Befehl | Beispiel | Beschreibung |
|--------|----------|--------------|
| `cat /dev/rc522` | `UID: E3:E1:95:79` | UID lesen |
| `echo "READ 4" > /dev/rc522 && cat /dev/rc522` | `UID: ...  Block4: AA BB ...` | Block lesen |
| `echo "WRITE 4 48656C6C6F..." > /dev/rc522 && cat /dev/rc522` | `OK: Block4 geschrieben` | Block schreiben |

**Hinweis:** Block 0 (Herstellerdaten) und Sektor-Trailer (Block 3, 7, 11, ...) sind schreibgeschützt.

## Service verwalten

```bash
systemctl status rc522-webapp    # Status anzeigen
systemctl restart rc522-webapp   # Neu starten
journalctl -u rc522-webapp -f    # Logs verfolgen
```

## Projektstruktur

```
rc522-rfid/
├── rc522.c              # Kernel-Modul Quellcode
├── rc522-overlay.dts    # Device Tree Overlay
├── Makefile
├── install.sh           # Installations-Script
├── backend/
│   └── server.js        # Express API
└── frontend/
    └── src/
        └── App.jsx      # React WebApp
```

## Lizenz

MIT
