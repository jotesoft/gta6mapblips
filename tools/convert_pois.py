#!/usr/bin/env python3
"""Convert CSV/GeoJSON POIs to GTA6MapBlips pipe-delimited world-coordinate data.

World mode: input x/y are already GTA VI world coordinates.
Affine mode: input map_x/map_y are website/map coordinates and are converted using
             >=3 non-collinear calibration pairs in a control-points CSV.

Output format: name|category|world_x|world_y|z|icon
"""

from __future__ import annotations

import argparse
import csv
import json
import math
import sys
from pathlib import Path
from typing import Any, Iterable


def norm_key(value: str) -> str:
    return value.strip().lower().replace(" ", "_").replace("-", "_")


def first_value(mapping: dict[str, Any], *keys: str, default: Any = "") -> Any:
    normalised = {norm_key(str(k)): v for k, v in mapping.items()}
    for key in keys:
        k = norm_key(key)
        if k in normalised and normalised[k] is not None:
            return normalised[k]
    return default


def clean_text(value: Any) -> str:
    text = str(value if value is not None else "").strip()
    return text.replace("|", "/").replace("\r", " ").replace("\n", " ")


def to_float(value: Any, field_name: str) -> float:
    try:
        result = float(value)
    except (TypeError, ValueError) as exc:
        raise ValueError(f"Invalid {field_name}: {value!r}") from exc
    if not math.isfinite(result):
        raise ValueError(f"Non-finite {field_name}: {value!r}")
    return result


def read_csv_rows(path: Path) -> list[dict[str, Any]]:
    with path.open("r", encoding="utf-8-sig", newline="") as handle:
        return list(csv.DictReader(handle))


def flatten_geojson(obj: Any) -> list[dict[str, Any]]:
    """Accept FeatureCollection, Feature, common {pois:[...]} or bare list JSON."""
    if isinstance(obj, list):
        return [item for item in obj if isinstance(item, dict)]
    if not isinstance(obj, dict):
        raise ValueError("JSON root must be an object, array, or GeoJSON FeatureCollection")

    if obj.get("type") == "FeatureCollection":
        features = obj.get("features", [])
        rows = []
        for feature in features:
            if not isinstance(feature, dict):
                continue
            props = dict(feature.get("properties") or {})
            geometry = feature.get("geometry") or {}
            coords = geometry.get("coordinates") or []
            if isinstance(coords, (list, tuple)) and len(coords) >= 2:
                props.setdefault("coord_x", coords[0])
                props.setdefault("coord_y", coords[1])
                if len(coords) > 2:
                    props.setdefault("z", coords[2])
            rows.append(props)
        return rows

    if obj.get("type") == "Feature":
        return flatten_geojson({"type": "FeatureCollection", "features": [obj]})

    for key in ("pois", "locations", "markers", "items", "data"):
        if isinstance(obj.get(key), list):
            return [item for item in obj[key] if isinstance(item, dict)]

    # A single POI record.
    return [obj]


def solve_3x3(matrix: list[list[float]], vector: list[float]) -> list[float]:
    """Gauss-Jordan solve for a 3x3 system; rejects singular calibration sets."""
    augmented = [matrix[i][:] + [vector[i]] for i in range(3)]
    for col in range(3):
        pivot = max(range(col, 3), key=lambda row: abs(augmented[row][col]))
        if abs(augmented[pivot][col]) < 1e-12:
            raise ValueError("Calibration points are collinear or too close together")
        augmented[col], augmented[pivot] = augmented[pivot], augmented[col]
        divisor = augmented[col][col]
        for j in range(col, 4):
            augmented[col][j] /= divisor
        for row in range(3):
            if row == col:
                continue
            factor = augmented[row][col]
            for j in range(col, 4):
                augmented[row][j] -= factor * augmented[col][j]
    return [augmented[i][3] for i in range(3)]


def fit_affine(points: list[dict[str, Any]]) -> tuple[list[float], list[float]]:
    if len(points) < 3:
        raise ValueError("At least three calibration points are required")

    # Least-squares affine fit: world_x = a*map_x + b*map_y + c;
    #                         world_y = d*map_x + e*map_y + f.
    sums = [[0.0] * 3 for _ in range(3)]
    rhs_x = [0.0] * 3
    rhs_y = [0.0] * 3
    for row in points:
        mx = to_float(first_value(row, "map_x", "source_x", "x"), "map_x")
        my = to_float(first_value(row, "map_y", "source_y", "y"), "map_y")
        wx = to_float(first_value(row, "world_x", "game_x", "gta_x"), "world_x")
        wy = to_float(first_value(row, "world_y", "game_y", "gta_y"), "world_y")
        v = [mx, my, 1.0]
        for i in range(3):
            rhs_x[i] += v[i] * wx
            rhs_y[i] += v[i] * wy
            for j in range(3):
                sums[i][j] += v[i] * v[j]
    return solve_3x3(sums, rhs_x), solve_3x3(sums, rhs_y)


def apply_affine(x: float, y: float, ax: list[float], ay: list[float]) -> tuple[float, float]:
    return ax[0] * x + ax[1] * y + ax[2], ay[0] * x + ay[1] * y + ay[2]


def extract_records(input_path: Path) -> list[dict[str, Any]]:
    suffix = input_path.suffix.lower()
    if suffix == ".csv":
        return read_csv_rows(input_path)
    if suffix in (".json", ".geojson"):
        with input_path.open("r", encoding="utf-8-sig") as handle:
            return flatten_geojson(json.load(handle))
    raise ValueError("Input must be .csv, .json, or .geojson")


def get_coords(record: dict[str, Any], mode: str) -> tuple[float, float, float]:
    if mode == "world":
        x = first_value(record, "world_x", "game_x", "gta_x", "x", "coord_x")
        y = first_value(record, "world_y", "game_y", "gta_y", "y", "coord_y")
    else:
        x = first_value(record, "map_x", "source_x", "coord_x", "x")
        y = first_value(record, "map_y", "source_y", "coord_y", "y")
    z = first_value(record, "z", "world_z", "game_z", default=0)
    if x == "" or y == "":
        raise ValueError("POI is missing coordinate fields")
    return to_float(x, "x"), to_float(y, "y"), to_float(z, "z")


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("input", type=Path, help="POI source CSV, JSON, or GeoJSON")
    parser.add_argument("output", type=Path, help="Output poi.txt path")
    parser.add_argument("--mode", choices=("world", "affine"), default="world",
                        help="world=coordinates already GTA VI world coords; affine=map coords converted using control points")
    parser.add_argument("--control-points", type=Path,
                        help="CSV with map_x,map_y,world_x,world_y; required for --mode affine")
    parser.add_argument("--default-category", default="POI", help="Category used when a record has none")
    args = parser.parse_args()

    try:
        rows = extract_records(args.input)
        if not rows:
            raise ValueError("No POI records were found in the input")

        affine_x = affine_y = None
        if args.mode == "affine":
            if not args.control_points:
                raise ValueError("--control-points is required with --mode affine")
            controls = read_csv_rows(args.control_points)
            affine_x, affine_y = fit_affine(controls)

        output_lines = [
            "# GTA6MapBlips POI data",
            "# name|category|world_x|world_y|world_z|icon_name",
            "# Coordinates must be GTA VI world metres; generated by convert_pois.py",
        ]
        rejected = 0
        for index, row in enumerate(rows, start=1):
            try:
                x, y, z = get_coords(row, args.mode)
                if args.mode == "affine":
                    assert affine_x is not None and affine_y is not None
                    x, y = apply_affine(x, y, affine_x, affine_y)
                name = clean_text(first_value(row, "name", "title", "label", "display_name", default=f"POI {index}"))
                category = clean_text(first_value(row, "category", "type", "kind", "group", default=args.default_category))
                icon = clean_text(first_value(row, "icon", "icon_name", "sprite", default=""))
                if not (-25000 <= x <= 25000 and -25000 <= y <= 25000):
                    raise ValueError(f"Converted coordinates outside expected GTA VI bounds: {x:.2f}, {y:.2f}")
                output_lines.append(f"{name}|{category}|{x:.3f}|{y:.3f}|{z:.3f}|{icon}")
            except (ValueError, TypeError) as exc:
                rejected += 1
                print(f"[skip] record {index}: {exc}", file=sys.stderr)

        written = len(output_lines) - 3
        if written == 0:
            raise ValueError("No valid POIs could be converted")
        args.output.parent.mkdir(parents=True, exist_ok=True)
        args.output.write_text("\n".join(output_lines) + "\n", encoding="utf-8")
        print(f"Wrote {written} POIs to {args.output} ({rejected} skipped).")
        if args.mode == "affine":
            print("Affine transform fitted from the supplied control points.")
            print(f"world_x = {affine_x[0]:.9f}*map_x + {affine_x[1]:.9f}*map_y + {affine_x[2]:.9f}")
            print(f"world_y = {affine_y[0]:.9f}*map_x + {affine_y[1]:.9f}*map_y + {affine_y[2]:.9f}")
        return 0
    except (OSError, ValueError, json.JSONDecodeError) as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 2


if __name__ == "__main__":
    raise SystemExit(main())
