#!/usr/bin/env python3
"""Offline tests for the public-data POI converter."""
import json
import subprocess
import sys
import tempfile
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
GENERATOR = ROOT / "tools" / "generate_openmap_pois.py"


def run() -> None:
    with tempfile.TemporaryDirectory() as tmp:
        folder = Path(tmp)
        locations = [
            {"id": "atm-001", "kind": "services", "type": "ATM", "name": "ATM Downtown", "x": 512, "y": 512},
            {"id": "jump-001", "kind": "activities", "type": "Stunt Jump", "name": "Stunt Jump 1", "x": 500, "y": 480},
            {"id": "bad-001", "kind": "activities", "type": "Unknown", "name": "Bad coordinate", "x": 5000, "y": 480},
        ]
        places = [
            {"id": "place-001", "kind": "shops", "type": "Shopping", "name": "Marina Mall", "x": 520, "y": 500},
            {"id": "place-duplicate", "kind": "services", "type": "ATM", "name": "ATM Downtown", "x": 512.1, "y": 512.1, "same_as": "atm-001"},
        ]
        categories = [
            {"kind": "services", "name": "Services"},
            {"kind": "activities", "name": "Activities"},
            {"kind": "shops", "name": "Shops"},
        ]
        for filename, payload in (
            ("locations.json", locations),
            ("places.json", places),
            ("categories.json", categories),
        ):
            (folder / filename).write_text(json.dumps(payload), encoding="utf-8")

        output = folder / "poi.txt"
        subprocess.run(
            [sys.executable, str(GENERATOR),
             "--locations", str(folder / "locations.json"),
             "--places", str(folder / "places.json"),
             "--categories", str(folder / "categories.json"),
             "--output", str(output), "--min-count", "2"],
            check=True,
        )

        rows = [line for line in output.read_text(encoding="utf-8").splitlines()
                if line and not line.startswith("#")]
        assert len(rows) == 3, f"Expected 3 valid rows after same_as de-duplication, got {len(rows)}"
        assert rows[0].split("|")[2:5] == ["0.000", "0.000", "0.000"]
        x2, y2 = map(float, rows[1].split("|")[2:4])
        assert abs(x2 - (-384.0)) < 0.001
        assert abs(y2 - 1024.0) < 0.001
        assert rows[0].split("|")[1] == "Services / ATM"
        assert "Creative Commons Attribution 4.0" in output.read_text(encoding="utf-8")

    # Guard against accidentally restoring a source-only empty poi.txt.
    assert (ROOT / "poi.txt.template").exists()
    assert not (ROOT / "poi.txt").exists()
    workflow = (ROOT / ".github" / "workflows" / "build-vise.yml").read_text(encoding="utf-8")
    for required in ("windows-2022", "locations.json", "places.json",
                     "generate_openmap_pois.py", "GTA6MapBlips-VISE-Vodka-Install.zip"):
        assert required in workflow, f"Workflow missing {required}"
    print("POI converter tests passed.")


if __name__ == "__main__":
    run()
