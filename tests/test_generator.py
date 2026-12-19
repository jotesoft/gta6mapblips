#!/usr/bin/env python3
import csv
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
GEN = ROOT / "tools" / "generate_gamefile_pois.py"

with tempfile.TemporaryDirectory() as td:
    td = Path(td)
    source = td / "places.csv"
    output = td / "poi.txt"
    rows = [
        {"name":"Stunt jump", "category":"stunt-jumps", "categoryName":"Stunt jumps", "x":"-3972", "y":"8476", "source":"gtavimap", "verification":"game_files", "key":"game:jump-1", "area":"Lummox", "mapUrl":"https://example.invalid/1"},
        {"name":"Museum", "category":"places", "categoryName":"Places", "x":"-1000", "y":"2000", "source":"gtadb", "verification":"external_dataset", "key":"gtadb:1", "area":"VC", "mapUrl":""},
        {"name":"Approx pin", "category":"places", "categoryName":"Places", "x":"-990", "y":"1990", "source":"gtavimap", "verification":"screenshot_derived", "key":"game:approx", "area":"VC", "mapUrl":""},
    ]
    with source.open("w", encoding="utf-8", newline="") as f:
        w = csv.DictWriter(f, fieldnames=list(rows[0]))
        w.writeheader(); w.writerows(rows)
    run = subprocess.run([sys.executable, str(GEN), "--places-csv", str(source), "--output", str(output), "--min-count", "1"], capture_output=True, text=True)
    assert run.returncode == 0, run.stdout + run.stderr
    text = output.read_text(encoding="utf-8")
    # Direct x/y values are preserved exactly; no 1024-grid scaling or Y flip.
    assert "Stunt jump|Stunt jumps|-3972.000|8476.000|0.000" in text
    assert "Museum" not in text and "Approx pin" not in text

print("Direct game-coordinate POI generator tests passed.")
