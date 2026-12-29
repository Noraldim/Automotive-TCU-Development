#!/usr/bin/env python3
"""Line and branch coverage of the portable firmware by the software-in-the-loop tests (gcc + gcov)."""
import json
import os
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
B = ROOT / "build/cov"


def main():
    flags = "--coverage -O0"
    subprocess.run(["cmake", "-S", ROOT / "04_Embedded_Software", "-B", B, f"-DCMAKE_C_FLAGS={flags}", "-DCMAKE_BUILD_TYPE=Debug"], check=True, stdout=subprocess.DEVNULL)
    subprocess.run(["cmake", "--build", B, "-j"], check=True, stdout=subprocess.DEVNULL)
    for f in B.rglob("*.gcda"):
        f.unlink()
    par = ["-n", "4"] if subprocess.run([sys.executable, "-c", "import xdist"], stderr=subprocess.DEVNULL).returncode == 0 else []
    env = {**os.environ, "TCU_SIL_LIB": str(B / "libtcu.so"), "PYTHONPATH": str(ROOT)}
    subprocess.run([sys.executable, "-m", "pytest", "-q", *par, "--ignore=04_Embedded_Software/Tests/test_wokwi.py", "04_Embedded_Software/Tests"], check=True, cwd=ROOT, env=env)
    out, total = {}, [0, 0, 0, 0]
    for f in sorted(B.rglob("*.gcda")):
        t = subprocess.run(["gcov", "-b", "-n", "-o", f.parent, f], capture_output=True, text=True, cwd=B).stdout
        for name, body in re.findall(r"File '([^']+)'\n(.*?)(?=\nFile |\Z)", t, re.S):
            p = pathlib.Path(name)
            if p.suffix != ".c" or "Platform" in name or ROOT not in p.parents:
                continue
            ln = re.search(r"Lines executed:([\d.]+)% of (\d+)", body)
            br = re.search(r"Taken at least once:([\d.]+)% of (\d+)", body)
            n, m = int(ln[2]), int(br[2]) if br else 0
            h, g = round(float(ln[1]) * n / 100), round(float(br[1]) * m / 100) if br else 0
            out[str(p.relative_to(ROOT / "04_Embedded_Software"))] = {"lines": n, "lines_hit": h, "branches": m, "branches_hit": g}
            total = [a + b for a, b in zip(total, (n, h, m, g))]
    for k, v in out.items():
        print(f"{k:32} lines {100 * v['lines_hit'] / v['lines']:5.1f} %   branches {100 * v['branches_hit'] / max(1, v['branches']):5.1f} %")
    print(f"{'Total':32} lines {100 * total[1] / total[0]:5.1f} %   branches {100 * total[3] / total[2]:5.1f} %")
    (B / "coverage.json").write_text(json.dumps(out, indent=1))


if __name__ == "__main__":
    main()
