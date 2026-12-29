#!/bin/sh
# Production and review files from the KiCad project.
set -e
cd "$(dirname "$0")/../../03_Electronic_Design"
B=KiCad/tcu.kicad_pcb
rm -rf PCB/Gerbers && mkdir -p Schematics PCB/Gerbers PCB/Assembly PCB/Renders
kicad-cli sch export pdf KiCad/tcu.kicad_sch -o Schematics/TCU_Schematic.pdf > /dev/null
kicad-cli sch export netlist KiCad/tcu.kicad_sch -o Schematics/TCU_Netlist.net > /dev/null
sed -i "s#$PWD/##g" Schematics/TCU_Netlist.net
kicad-cli sch erc KiCad/tcu.kicad_sch --severity-all -o Schematics/ERC_Report.txt > /dev/null
kicad-cli pcb drc $B --schematic-parity --severity-all -o PCB/DRC_Report.txt > /dev/null
kicad-cli pcb export gerbers $B -o PCB/Gerbers/ --layers F.Cu,In1.Cu,In2.Cu,B.Cu,F.Paste,B.Paste,F.SilkS,B.SilkS,F.Mask,B.Mask,Edge.Cuts --subtract-soldermask > /dev/null
kicad-cli pcb export drill $B -o PCB/Gerbers/ --excellon-separate-th --generate-map --map-format gerberx2 > /dev/null
kicad-cli pcb export pos $B -o PCB/Assembly/TCU_PickAndPlace.csv --format csv --units mm --side both --exclude-dnp > /dev/null
kicad-cli pcb export ipcd356 $B -o PCB/Assembly/TCU_Testpoints.ipc > /dev/null
rm -rf PCB/TCU_Layers.pdf PCB/Layers
kicad-cli pcb export pdf $B -o PCB/Layers --layers F.Cu,In1.Cu,In2.Cu,B.Cu --mode-multipage --common-layers Edge.Cuts --include-border-title > /dev/null
kicad-cli pcb export pdf $B -o PCB/Assembly/TCU_Assembly_Drawing.pdf --layers F.Fab,F.SilkS,Edge.Cuts --mode-single --black-and-white > /dev/null
for s in top bottom; do kicad-cli pcb render $B -o PCB/Renders/$s.png --side $s -w 1500 --height 1050 --zoom 1.3 --background opaque > /dev/null; done
kicad-cli pcb render $B -o PCB/Renders/perspective.png --perspective --rotate 320,0,25 -w 1600 --height 1000 --zoom 0.85 --background opaque > /dev/null
(cd PCB && rm -f TCU_Gerbers.zip && python3 -c "
import pathlib, zipfile
z = zipfile.ZipFile('TCU_Gerbers.zip', 'w', zipfile.ZIP_DEFLATED)
[z.write(f, f.name) for f in sorted(pathlib.Path('Gerbers').iterdir())]")
# project archive for EasyEDA Pro
python3 - <<'P'
import pathlib, zipfile
k = pathlib.Path("KiCad")
out = pathlib.Path("../simulation/easyeda")
out.mkdir(parents=True, exist_ok=True)
with zipfile.ZipFile(out / "TCU_KiCad_for_EasyEDA_Pro.zip", "w", zipfile.ZIP_DEFLATED) as z:
    for f in sorted(k.rglob("*")):
        if f.is_file() and f.suffix in (".kicad_pro", ".kicad_sch", ".kicad_pcb", ".kicad_sym", ".kicad_mod") or f.name.endswith("lib-table"):
            z.write(f, f.relative_to(k))
P
