#!/usr/bin/env python3
"""Generate GTA6MapBlips POIs from direct GTA VI world-coordinate CSV data.

Input: GTA6Help /map/data/places.csv
Only rows sourced from GTAVIMap and marked verification=game_files are used.
Their x/y columns are already GTA VI in-game metres: x east, y north.
No image-map scaling, axis flip, latitude conversion, or map projection is applied.
"""
from __future__ import annotations

import argparse
import csv
import math
import re
import sys
from collections import Counter
from pathlib import Path
from typing import Any

DATA_URL = "https://gta6help.com/map/data/places.csv"
DATA_PAGE = "https://gta6help.com/map/data/"
GTAVIMAP_URL = "https://jeanropke.github.io/GTAVIMap/"


def safe_text(value: Any, default: str = "") -> str:
    text = str(value if value is not None else default)
    text = text.replace("|", "/").replace("\r", " ").replace("\n", " ")
    text = re.sub(r"\s+", " ", text).strip()
    return text or default


def parse_number(row: dict[str, str], field: str) -> float | None:
    try:
        value = float(row.get(field, ""))
    except (TypeError, ValueError):
        return None
    return value if math.isfinite(value) else None


def read_places(path: Path) -> list[dict[str, str]]:
    with path.open("r", encoding="utf-8-sig", newline="") as handle:
        reader = csv.DictReader(handle)
        required = {"name", "category", "x", "y", "source", "verification"}
        fields = set(reader.fieldnames or [])
        missing = required - fields
        if missing:
            raise ValueError("places.csv missing required columns: " + ", ".join(sorted(missing)))
        return list(reader)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--places-csv", required=True, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--min-count", type=int, default=4500)
    args = parser.parse_args()

    try:
        rows = read_places(args.places_csv)
        output = [
            "# GTA6MapBlips — direct GTA VI world coordinates",
            f"# Dataset: {DATA_PAGE}",
            f"# Location source: GTAVIMap ({GTAVIMAP_URL}); records filtered to source=gtavimap and verification=game_files.",
            "# Coordinates are already in GTA VI game metres: X east, Y north. No conversion was applied.",
            "# Z is set to 0 because this dataset supplies 2-D map coordinates only.",
            "# Format: name|category|world_x|world_y|world_z|key|area|source|verification|map_url",
        ]
        seen: set[tuple[str, float, float]] = set()
        counts: Counter[str] = Counter()
        dropped = Counter()

        for row in rows:
            source = safe_text(row.get("source")).lower()
            verification = safe_text(row.get("verification")).lower()
            if source != "gtavimap" or verification != "game_files":
                dropped[f"{source or 'missing-source'}:{verification or 'missing-verification'}"] += 1
                continue

            x = parse_number(row, "x")
            y = parse_number(row, "y")
            # Broad but map-relevant bounds. The documented Leonida bounds
            # are narrower; use margin to tolerate map-edge POIs.
            if x is None or y is None or not (-12000 <= x <= 5000 and -10000 <= y <= 12000):
                dropped["invalid-or-out-of-range-coordinate"] += 1
                continue

            name = safe_text(row.get("name"), "POI")
            category = safe_text(row.get("categoryName") or row.get("category"), "POI")
            key = safe_text(row.get("key"))
            identity = (key or name.casefold(), round(x, 2), round(y, 2))
            if identity in seen:
                dropped["duplicate"] += 1
                continue
            seen.add(identity)

            area = safe_text(row.get("area"))
            map_url = safe_text(row.get("mapUrl"))
            # The plugin consumes the first five fields; trailing metadata is
            # retained for diagnostics and future UI labels.
            output.append(
                f"{name}|{category}|{x:.3f}|{y:.3f}|0.000|{key}|{area}|{source}|{verification}|{map_url}"
            )
            counts[category] += 1

        total = len(output) - 6
        if total < args.min_count:
            raise ValueError(
                f"Only {total} direct game-file POIs generated; expected at least {args.min_count}. "
                "Refusing to make a partial or wrong-coordinate package."
            )

        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text("\n".join(output) + "\n", encoding="utf-8", newline="\n")
        print(f"Generated {total} POIs with direct in-game coordinates; no map-coordinate conversion used.")
        print("Categories:")
        for category, number in sorted(counts.items()):
            print(f"  {category}: {number}")
        print("Filtered rows:")
        for reason, number in sorted(dropped.items()):
            print(f"  {reason}: {number}")
        return 0
    except (OSError, ValueError, csv.Error) as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
