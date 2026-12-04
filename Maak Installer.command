#!/usr/bin/env bash
# Dubbelklik: bouwt OGV Pitch Shifter (Apple Silicon + Intel) en maakt de .pkg-installer in dist/
cd "$(dirname "$0")"
./installer/mac/make_installer.sh
read -n 1 -s -r -p "Druk op een toets om dit venster te sluiten..."
