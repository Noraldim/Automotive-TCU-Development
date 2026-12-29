#!/bin/sh
# Design rule check including comparison with the schematic. Usage: drc.sh [report]
cd "$(dirname "$0")/../../03_Electronic_Design/KiCad" || exit 1
R=${1:-$(mktemp)}
kicad-cli pcb drc tcu.kicad_pcb --schematic-parity --severity-all -o "$R" | grep Found
grep -oE "^\[[a-z_]+\]" "$R" | sort | uniq -c
