#!/bin/sh
# design.py -> schematic -> placed board -> routed board -> checks.
# Needs KiCad 9 (kicad-cli, pcbnew python module). FREEROUTING=/path/freerouting-2.0.1.jar routes again;
# without it the stored session 03_Electronic_Design/KiCad/tcu.ses is used.
set -e
cd "$(dirname "$0")/../.."
SES=03_Electronic_Design/KiCad/tcu.ses
T=$(mktemp -d)
tools/kicad/check_sch.sh
python3 tools/kicad/gen_pcb.py place "$T/tcu.dsn" 2>&1 | grep -v assert
if [ -n "$FREEROUTING" ]; then
    (cd "$T" && timeout 90 java -jar "$FREEROUTING" -de tcu.dsn -do tcu.ses -mp 15 -mt 1 --gui.enabled=false > log 2>&1)
    cp "$T/tcu.ses" "$SES"
fi
python3 tools/kicad/gen_pcb.py route "$SES" 2>&1 | grep -v assert
tools/kicad/drc.sh
