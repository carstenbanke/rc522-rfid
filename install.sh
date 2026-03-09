#!/bin/bash
# ============================================================
#  RC522 RFID Kernel Treiber + WebApp — Installations-Script
#  Getestet auf: Raspberry Pi OS 64-bit, Kernel 6.x
# ============================================================

set -e

RED='\033[0;31m'
GREEN='\033[0;32m'
YELLOW='\033[1;33m'
BLUE='\033[0;34m'
NC='\033[0m'

info()  { echo -e "${GREEN}[✓]${NC} $1"; }
step()  { echo -e "${BLUE}[→]${NC} $1"; }
warn()  { echo -e "${YELLOW}[!]${NC} $1"; }
error() { echo -e "${RED}[✗]${NC} $1"; exit 1; }

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"

echo ""
echo "╔══════════════════════════════════════════╗"
echo "║   RC522 RFID Treiber + WebApp Setup      ║"
echo "╚══════════════════════════════════════════╝"
echo ""

# Root prüfen
if [ "$EUID" -ne 0 ]; then
    error "Bitte als root ausführen:  sudo ./install.sh"
fi

# ─────────────────────────────────────────────
# 1. System-Abhängigkeiten
# ─────────────────────────────────────────────
step "Installiere System-Abhängigkeiten..."
apt-get update -qq
apt-get install -y -qq \
    build-essential \
    raspberrypi-kernel-headers \
    device-tree-compiler \
    curl \
    git
info "System-Abhängigkeiten installiert"

# ─────────────────────────────────────────────
# 2. Node.js 20
# ─────────────────────────────────────────────
if ! command -v node &>/dev/null || [[ "$(node --version)" != v20* ]]; then
    step "Installiere Node.js 20..."
    curl -fsSL https://deb.nodesource.com/setup_20.x | bash - &>/dev/null
    apt-get install -y -qq nodejs
    info "Node.js $(node --version) installiert"
else
    info "Node.js $(node --version) bereits vorhanden"
fi

# ─────────────────────────────────────────────
# 3. Kernel-Modul bauen
# ─────────────────────────────────────────────
step "Baue Kernel-Modul rc522.ko..."
cd "$SCRIPT_DIR"
make clean &>/dev/null || true
make || error "Kernel-Modul Build fehlgeschlagen — sind die Kernel-Header installiert?"
info "Kernel-Modul gebaut"

# ─────────────────────────────────────────────
# 4. Kernel-Modul installieren
# ─────────────────────────────────────────────
step "Installiere Kernel-Modul..."
MODULE_DIR="/lib/modules/$(uname -r)/extra"
mkdir -p "$MODULE_DIR"
cp rc522.ko "$MODULE_DIR/"
depmod -a

if ! grep -qx "rc522" /etc/modules 2>/dev/null; then
    echo "rc522" >> /etc/modules
fi
info "Kernel-Modul installiert (/lib/modules/$(uname -r)/extra/rc522.ko)"

# ─────────────────────────────────────────────
# 5. Device Tree Overlay
# ─────────────────────────────────────────────
if [ -f "$SCRIPT_DIR/rc522-overlay.dts" ]; then
    step "Installiere Device Tree Overlay..."
    dtc -@ -I dts -O dtb \
        -o /boot/overlays/rc522.dtbo \
        "$SCRIPT_DIR/rc522-overlay.dts" 2>/dev/null \
        && info "Device Tree Overlay installiert" \
        || warn "dtc Fehler — Overlay ggf. manuell installieren"

    # Overlay in config.txt aktivieren falls noch nicht vorhanden
    CONFIG="/boot/firmware/config.txt"
    [ -f "$CONFIG" ] || CONFIG="/boot/config.txt"
    if ! grep -q "dtoverlay=rc522" "$CONFIG" 2>/dev/null; then
        echo "dtoverlay=rc522" >> "$CONFIG"
        info "dtoverlay=rc522 zu $CONFIG hinzugefügt"
    fi
fi

# ─────────────────────────────────────────────
# 6. Backend
# ─────────────────────────────────────────────
step "Installiere Backend-Abhängigkeiten..."
cd "$SCRIPT_DIR/backend"
npm install --omit=dev --silent
info "Backend bereit"

# ─────────────────────────────────────────────
# 7. Frontend bauen
# ─────────────────────────────────────────────
step "Baue React Frontend..."
cd "$SCRIPT_DIR/frontend"
npm install --silent
npm run build
info "Frontend gebaut"

# ─────────────────────────────────────────────
# 8. systemd Service
# ─────────────────────────────────────────────
step "Richte systemd Service ein..."
cat > /etc/systemd/system/rc522-webapp.service << EOF
[Unit]
Description=RC522 RFID WebApp
After=network.target

[Service]
Type=simple
User=root
WorkingDirectory=${SCRIPT_DIR}/backend
ExecStart=$(which node) server.js
Restart=on-failure
RestartSec=5
Environment=PORT=3001

[Install]
WantedBy=multi-user.target
EOF

systemctl daemon-reload
systemctl enable rc522-webapp.service
info "systemd Service eingerichtet (rc522-webapp)"

# ─────────────────────────────────────────────
# 9. Modul laden & Service starten
# ─────────────────────────────────────────────
step "Lade Kernel-Modul..."
rmmod rc522 2>/dev/null || true
modprobe rc522 2>/dev/null || insmod "$SCRIPT_DIR/rc522.ko" \
    || warn "Modul konnte nicht geladen werden — bitte neu starten"

step "Starte WebApp..."
systemctl restart rc522-webapp.service

# ─────────────────────────────────────────────
# Fertig
# ─────────────────────────────────────────────
IP=$(hostname -I | awk '{print $1}')
echo ""
echo "╔══════════════════════════════════════════╗"
echo -e "║   ${GREEN}Installation abgeschlossen!${NC}              ║"
echo "╚══════════════════════════════════════════╝"
echo ""
echo "  WebApp:    http://${IP}:3001"
echo "  Gerät:     /dev/rc522"
echo "  Status:    systemctl status rc522-webapp"
echo "  Logs:      journalctl -u rc522-webapp -f"
echo ""
echo "  Beim nächsten Start läuft alles automatisch."
echo ""
