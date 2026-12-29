#!/bin/sh
# Regenerates the schematic, checks the netlist against design.py and runs the ERC.
set -e
cd "$(dirname "$0")/../.."
T=$(mktemp -d)
env -u LD_LIBRARY_PATH python3 tools/kicad/gen_sch.py
kicad-cli sch export netlist 03_Electronic_Design/KiCad/tcu.kicad_sch -o "$T/tcu.net" > /dev/null
env -u LD_LIBRARY_PATH python3 tools/kicad/check_netlist.py "$T/tcu.net"
kicad-cli sch erc 03_Electronic_Design/KiCad/tcu.kicad_sch -o "${1:-$T/erc.rpt}" --severity-all | tail -1
grep -oE "^\[[a-z_]+\]" "${1:-$T/erc.rpt}" | sort | uniq -c || true
