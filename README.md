# GTA6MapBlips — VISE + VODKA, direct-coordinate pin build

A Windows x64 `.asi` plugin for GTA VI Story Mode under VODKA + VISE. It
creates native pause-map/minimap markers for the nearest 32 supported POIs.

## What changed in this revision

The previous build had two visible shortcomings:

1. It assigned `VH_MARKER_FRIENDLY` and `VH_MARKER_OBJECTIVE`, which ViceHook
documents as small blue and pink dots. This revision uses style `0`,
`VH_MARKER_WAYPOINT`, documented as a green pin.
2. It used the Open GTA 6 Map 1024-square coordinate dataset and converted it
into world coordinates. This revision instead uses direct in-game metre
coordinates from GTA6Help's `places.csv`, filtered to `source=gtavimap` and
`verification=game_files`. These coordinates require no scaling, Y flip, or
map projection.

The blue/pink dots in the previous release were the API's intended styles,
not random game-generated icons. This build replaces them with green pins.

## Data source and accuracy

The cloud build downloads:

`https://gta6help.com/map/data/places.csv`

It keeps only records where:

- `source == gtavimap`
- `verification == game_files`

GTA6Help documents 5,112 such records in its dataset. These are coordinates
from game files through GTAVIMap, expressed in whole GTA VI game metres:
X grows east, Y grows north, and (0,0) is the centre of the 32,768 m world
grid. The build does not convert them. This is more direct than converting
community map tile positions, but GTA6Help notes that no position is confirmed
by its own team against a final in-game walk-through.

This is not a direct GTA6MAP.IO export. GTA6MAP.IO does not currently publish
a comparable open CSV/JSON export with in-game coordinates.

## Build without a local compiler

The source ZIP is a cloud-build project, not a ready-to-install binary.

1. Create a GitHub repository.
2. Extract this ZIP and upload every file and folder, including `.github`.
3. Open **Actions** and run **Build GTA6MapBlips for VISE + Vodka (game-coordinate pin fix)**.
4. Download the artifact `GTA6MapBlips-VISE-Vodka-GAMEFILE-PINS`.
5. Extract that artifact into your VISE root and merge the `plugins` folder.

GitHub's Windows runner provides MSVC/CMake. No Visual Studio, CMake or SDK
installation is required on your PC.

The workflow fails rather than package an incomplete data set if fewer than
4,500 valid game-file POIs are generated.

## Install layout

```text
<VISE_ROOT>\
  plugins\
    GTA6MapBlips.asi
    GTA6MapBlips\
      poi.txt
```

Use the VISE/ViceHook bridge already bundled with VISE. Do not replace it with
a separate ViceHook DLL. Start VODKA, enter Story Mode, and wait for the
plugin's loaded/nearest-POI notification.

## Controls

- **K** — hide/show the active nearby marker set.
- **L** — remove markers and reload `poi.txt`.

The plugin keeps at most 32 nearest POIs active, adds one pin per frame, and
refreshes the set after the player moves at least 500 m. VISE freecam may also
use K/L; do not use these keys while freecam is active.

## Marker appearance

The compatible VISE bridge exposes ViceHook's map marker API available since
0.10.0. Style `0` is `VH_MARKER_WAYPOINT`, which the API describes as a green
pin. The friendly/objective styles are small blue/pink dots and are not used
in this revision. This bridge does not expose the later `mapMarkerSprite`
(0.14.0) API, so this compatible build uses one consistent green pin style;
custom per-category icons and arbitrary marker-name strings are not included.

## Diagnostics

The plugin logs the player XY, nearest POI name and XY, calculated distance,
and each created marker's name/category/coordinates through ViceHook's log.
This makes it possible to compare a marker's exact in-game coordinates with
the source record. If a pin still points to an empty location, retain the
GTA6MapBlips log lines for the nearest POI and report the POI name plus your
approximate in-game area.

## Validation status

Local checks cover the POI CSV filter, direct-coordinate preservation, source
static guardrails, marker style selection and build-workflow paths. They do not
compile a Windows `.asi` here or prove the markers in a live VODKA session.
The GitHub Action must complete and the new plugin must be tested in Story
Mode. Keep the previous build disabled until this revision is built and
verified.

## Attribution

Map data: GTA6Help, https://gta6help.com/map/data/ (dataset metadata and
additional fields), using GTAVIMap coordinates by jeanropke,
https://jeanropke.github.io/GTAVIMap/ (`source=gtavimap`,
`verification=game_files`). The underlying game and location data remain
subject to their respective sources' terms and Rockstar Games' rights.

This is a fan-made offline Story Mode mod and is not affiliated with Rockstar
Games or Take-Two Interactive.
