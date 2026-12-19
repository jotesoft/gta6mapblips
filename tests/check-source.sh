#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
clang++ -std=c++17 -fsyntax-only -Wall -Wextra -Wpedantic \
  -I"$ROOT/tests/stub" "$ROOT/src/plugin.cpp"
python "$ROOT/tools/convert_pois.py" --help >/dev/null
python - <<PY
from pathlib import Path
p = Path(r"$ROOT/.github/workflows/build-vise.yml")
s = p.read_text(encoding="utf-8")
required = ["windows-2022", "ViceHook-0.19.0-windows-x64.zip", "GTA6MapBlips.asi", "GTA6MapBlips-VISE-Install"]
missing = [item for item in required if item not in s]
if missing:
    raise SystemExit(f"Workflow missing expected entries: {missing}")
print("Workflow structure checks passed.")
PY
