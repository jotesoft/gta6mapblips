#!/usr/bin/env bash
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
clang++ -std=c++17 -fsyntax-only -Wall -Wextra -Wpedantic \
  -I"$ROOT/tests/stub" "$ROOT/src/plugin.cpp"
python "$ROOT/tools/generate_gamefile_pois.py" --help >/dev/null
python "$ROOT/tests/test_generator.py"
python "$ROOT/tests/test_source_guardrails.py"
echo "Local source checks passed (C++ syntax and direct-coordinate POI converter fixtures; not an in-game test)."
