#!/usr/bin/env python3
"""Generate GTA6MapBlips data from the Open GTA 6 Map public JSON datasets.

Source files:
  https://gta6.fbritoferreira.com/data/locations.json
  https://gta6.fbritoferreira.com/data/places.json
  https://gta6.fbritoferreira.com/data/categories.json

The source stores x/y in 1024-square map units. Conversion to GTA VI world
metres (documented by the source project):
  world_x = map_x * 32 - 16384
  world_y = 16384 - map_y * 32

Dataset licence: CC BY 4.0. Attribution is written into the output file.
"""
from __future__ import annotations

import argparse
import json
import math
import re
import sys
from collections import Counter
from pathlib import Path
from typing import Any

SOURCE_NAME = "Open GTA 6 Map (fbritoferreira)"
SOURCE_URL = "https://github.com/fbritoferreira/gta6"
LICENSE_URL = "https://creativecommons.org/licenses/by/4.0/"
MAP_URL = "https://gta6.fbritoferreira.com/"


def records_from_json(path: Path) -> list[dict[str, Any]]:
    with path.open("r", encoding="utf-8-sig") as f:
        data = json.load(f)
    if isinstance(data, list):
        return [x for x in data if isinstance(x, dict)]
    if isinstance(data, dict):
        for key in ("locations", "places", "categories", "items", "features", "data"):
            value = data.get(key)
            if isinstance(value, list):
                return [x for x in value if isinstance(x, dict)]
    raise ValueError(f"Unsupported JSON structure in {path}")


def category_map(path: Path | None) -> dict[str, str]:
    if not path:
        return {}
    with path.open("r", encoding="utf-8-sig") as f:
        raw = json.load(f)
    if isinstance(raw, list):
        rows = [x for x in raw if isinstance(x, dict)]
    elif isinstance(raw, dict):
        list_rows = next((raw[k] for k in ("categories", "data", "items") if isinstance(raw.get(k), list)), None)
        if list_rows is not None:
            rows = [x for x in list_rows if isinstance(x, dict)]
        else:
            rows = []
            for key, value in raw.items():
                if isinstance(value, dict):
                    item = dict(value)
                    item.setdefault("kind", key)
                    rows.append(item)
    else:
        raise ValueError("categories.json must contain an array or object")
    result: dict[str, str] = {}
    for row in rows:
        key = str(row.get("kind") or row.get("id") or row.get("slug") or "").strip()
        label = str(row.get("name") or row.get("label") or row.get("title") or key).strip()
        if key:
            result[key] = label or key
    return result


def safe_text(value: Any, default: str = "") -> str:
    text = str(value if value is not None else default)
    text = text.replace("|", "/").replace("\r", " ").replace("\n", " ")
    text = re.sub(r"\s+", " ", text).strip()
    return text or default


def norm_name(value: str) -> str:
    return re.sub(r"[^a-z0-9]+", " ", value.casefold()).strip()


def parse_xy(record: dict[str, Any]) -> tuple[float, float] | None:
    try:
        x = float(record.get("x"))
        y = float(record.get("y"))
    except (TypeError, ValueError):
        return None
    if not math.isfinite(x) or not math.isfinite(y):
        return None
    # The source README defines these as positions within a 1024-unit square.
    if not (-0.5 <= x <= 1024.5 and -0.5 <= y <= 1024.5):
        return None
    return x, y


def distance(a: tuple[float, float], b: tuple[float, float]) -> float:
    return math.hypot(a[0] - b[0], a[1] - b[1])


def display_name(row: dict[str, Any]) -> str:
    name = safe_text(row.get("name") or row.get("title") or row.get("label"))
    kind_type = safe_text(row.get("type"))
    if not name:
        name = kind_type or safe_text(row.get("kind"), "POI")
    # Include the source's displayed type when a generic name is used.
    if kind_type and norm_name(kind_type) != norm_name(name) and len(name) < 3:
        return safe_text(f"{kind_type} - {name}")
    return name


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--locations", required=True, type=Path)
    parser.add_argument("--places", required=True, type=Path)
    parser.add_argument("--categories", required=False, type=Path)
    parser.add_argument("--output", required=True, type=Path)
    parser.add_argument("--min-count", type=int, default=500,
                        help="Fail if fewer than this many valid POIs are generated (default: 500).")
    args = parser.parse_args()

    try:
        locations = records_from_json(args.locations)
        places = records_from_json(args.places)
        categories = category_map(args.categories)
        if not locations:
            raise ValueError("locations.json contains no location records")

        valid_locations: list[dict[str, Any]] = []
        locations_by_id: dict[str, dict[str, Any]] = {}
        for row in locations:
            coords = parse_xy(row)
            name = display_name(row)
            if not coords or not name:
                continue
            valid_locations.append(row)
            row_id = str(row.get("id") or "").strip()
            if row_id:
                locations_by_id[row_id] = row

        accepted: list[tuple[dict[str, Any], str]] = [(r, "location") for r in valid_locations]
        # The map site merges places that also appear in locations.json. Mirror
        # its documented same_as/name/near-coordinate duplicate rules here.
        loc_fingerprints: list[tuple[str, str, tuple[float, float]]] = []
        for row in valid_locations:
            xy = parse_xy(row)
            if xy:
                loc_fingerprints.append((str(row.get("kind") or "").casefold(),
                                         norm_name(display_name(row)), xy))

        skipped_place_dupes = 0
        valid_places = 0
        for row in places:
            xy = parse_xy(row)
            name = display_name(row)
            if not xy or not name:
                continue
            valid_places += 1
            same_as = str(row.get("same_as") or "").strip()
            if same_as and same_as in locations_by_id:
                skipped_place_dupes += 1
                continue
            kind = str(row.get("kind") or "").casefold()
            nname = norm_name(name)
            duplicate = False
            name_words = {w for w in nname.split() if len(w) >= 3}
            for loc_kind, loc_name, loc_xy in loc_fingerprints:
                d = distance(xy, loc_xy)
                if nname and nname == loc_name and d <= 1.0:
                    duplicate = True
                    break
                if kind and kind == loc_kind:
                    if d <= 0.00001:
                        duplicate = True
                        break
                    if d <= 0.5 and name_words.intersection(loc_name.split()):
                        duplicate = True
                        break
            if duplicate:
                skipped_place_dupes += 1
            else:
                accepted.append((row, "place"))

        # Deduplicate identical IDs and exact name/category/coordinate repeats.
        seen_ids: set[str] = set()
        seen_exact: set[tuple[str, str, int, int]] = set()
        output: list[str] = [
            "# GTA6MapBlips POI data — generated from Open GTA 6 Map",
            f"# Source: {MAP_URL} ({SOURCE_URL})",
            f"# Licence: Creative Commons Attribution 4.0 — {LICENSE_URL}",
            "# Changes: merged locations + places, omitted source-documented duplicates, converted map units to world metres.",
            "# Formula: world_x = map_x * 32 - 16384; world_y = 16384 - map_y * 32; z = 0.",
            "# Format: name|category|world_x|world_y|world_z|source_id",
        ]
        counts: Counter[str] = Counter()
        for row, origin in accepted:
            xy = parse_xy(row)
            if not xy:
                continue
            row_id = str(row.get("id") or "").strip()
            if row_id and row_id in seen_ids:
                continue
            kind = str(row.get("kind") or "other").strip()
            category_label = categories.get(kind, kind.replace("-", " ").replace("_", " ").title())
            item_type = safe_text(row.get("type"))
            category = category_label if not item_type else f"{category_label} / {item_type}"
            name = display_name(row)
            exact_key = (norm_name(name), kind.casefold(), round(xy[0] * 1000), round(xy[1] * 1000))
            if exact_key in seen_exact:
                continue
            seen_exact.add(exact_key)
            if row_id:
                seen_ids.add(row_id)
            world_x = xy[0] * 32.0 - 16384.0
            world_y = 16384.0 - xy[1] * 32.0
            # The plugin currently consumes 2-D map locations; z=0 places each
            # blip on the map plane and avoids inventing altitude data.
            output.append(f"{name}|{safe_text(category, 'POI')}|{world_x:.3f}|{world_y:.3f}|0.000|{safe_text(row_id)}")
            counts[origin] += 1

        total = len(output) - 6
        if total < args.min_count:
            raise ValueError(f"Only {total} valid POIs generated; expected at least {args.min_count}. Check source schema or download completeness.")

        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text("\n".join(output) + "\n", encoding="utf-8", newline="\n")
        print(f"Generated {total} POIs: {counts['location']} locations + {counts['place']} named places.")
        print(f"Skipped {skipped_place_dupes} duplicate named places; source rows: {len(locations)} locations, {len(places)} places.")
        print("POIs by category:")
        for category, amount in sorted(Counter(line.split('|', 2)[1].split(' / ', 1)[0]
                                                for line in output[6:]).items()):
            print(f"  {category}: {amount}")
        return 0
    except (OSError, ValueError, json.JSONDecodeError) as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
