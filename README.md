# GTA6MapBlips — VISE + Vodka, crash-fix / nearby POI build

A Windows x64 `.asi` plugin for **GTA VI build 1.0.2.1**, intended to run in
**VODKA with VISE**. It loads a populated POI database and keeps only the 32
nearest POIs active on the native pause map/minimap at once. It is not a desktop overlay.

## What this package builds

The GitHub Actions workflow does both jobs automatically:

1. Downloads the public `locations.json`, `places.json` and `categories.json`
   datasets from Open GTA 6 Map.
2. Converts their 1024-unit map coordinates to GTA VI world metres, merges
   named places while omitting duplicates, and writes a populated `poi.txt`.
3. Compiles `GTA6MapBlips.asi` with a hosted Windows 2022 compiler.
4. Packages the `.asi` together with the generated `poi.txt` in one install ZIP.

**The source ZIP itself is not the install ZIP.** The root `poi.txt.template`
is only a format example and is never copied into the runtime package. The
install ZIP is the `GTA6MapBlips-VISE-Vodka-Install` artifact produced by
GitHub Actions. The workflow refuses to package an empty or suspiciously small
POI file.

## Important data-source distinction

This uses **Open GTA 6 Map** data, not a direct GTA6MAP.IO export. GTA6MAP.IO
does not currently publish an equivalent downloadable public POI coordinate
file. Open GTA 6 Map publishes coordinates and categories as plain JSON under
CC BY 4.0. Its dataset includes collectibles, activities, services and named
places. The included attribution file explains the source and coordinate
conversion. This dataset will not necessarily match GTA6MAP.IO one-for-one.

Source dataset files:

- https://gta6.fbritoferreira.com/data/locations.json
- https://gta6.fbritoferreira.com/data/places.json
- https://gta6.fbritoferreira.com/data/categories.json

## Controls

- **K** — hide/show all POI markers.
- **L** — remove existing markers, reload `poi.txt`, then restore markers.

K and L are claimed while held so those keys do not also reach the game. ViceHook
requires `blockGameKey` to be called every frame while the key is held; the
plugin tracks key transitions and blocks the key from its script fibre. VISE's
freecam may also use K/L; avoid using these hotkeys while freecam is active.

## Build it without installing Visual Studio

The build runs on GitHub's hosted Windows 2022 runner. Your PC does not need
Visual Studio, MSVC, CMake, modsdk, or the ViceHook development SDK.

1. Create a GitHub repository named `GTA6MapBlips`.
2. Extract this source ZIP and upload **all** contents to the repository root.
   Make sure the hidden `.github` folder is included.
3. Open the repository's **Actions** tab. The workflow is named
   **Build GTA6MapBlips for VISE + Vodka (ABI crash-fix)**.
4. Run the workflow, or let it run automatically after the first push to
   `main`.
5. When it finishes successfully, open the workflow run and download the
   artifact named **GTA6MapBlips-VISE-Vodka-ABIFIX**.
6. Extract the downloaded artifact ZIP. It is the install package and contains
   the compiled `.asi`, the populated `poi.txt`, and attribution/install notes;
   there is no nested ZIP.

The workflow uses CMake and MSVC already present on the hosted runner. It
resolves the ViceHook exports dynamically at runtime, so it does not download
or link to a separate ViceHook SDK.

## Install into VISE on Vodka

Requirement: **VISE 0.7.1 for Windows x64 or newer**, installed/enabled for the
VODKA runner, with the bundled ViceHook compatibility bridge reporting 0.10.1
or newer. The plugin refuses to start if the bridge cannot identify the VODKA
host or report Story Mode readiness.

1. Close GTA VI and VODKA.
2. Extract the downloaded `GTA6MapBlips-VISE-Vodka-CRASHFIX` artifact ZIP into
   the VISE root folder and merge its `plugins` folder with the existing one.
3. Confirm these paths exist:

   ```text
   <VISE_ROOT>\plugins\GTA6MapBlips.asi
   <VISE_ROOT>\plugins\GTA6MapBlips\poi.txt
   ```

4. Start GTA VI through VODKA with VISE enabled, then enter Story Mode.
5. Wait for the plugin notification. The plugin requires the VISE Story Mode readiness signal
   and adds no more than one marker per frame.

Do not replace VISE's bundled `ViceHook.dll` with a standalone copy. This
plugin calls the compatibility exports already present in VISE.

## How coordinates are converted

The source map uses a 1024-unit square. The source project's documented
conversion is:

```text
map_x = (world_x + 16384) / 32
map_y = (16384 - world_y) / 32
```

The generator applies the inverse:

```text
world_x = map_x * 32 - 16384
world_y = 16384 - map_y * 32
```

The source data has 2-D positions, not altitude. The plugin writes `z = 0`;
this does not claim to know each point's ground elevation.

## Crash-fix changes in this revision

- Corrected the map-marker ABI payload: ViceHook `Vector3` is a 16-byte,
  two-cell value, not a 12-byte C++ struct. `mapMarkerAdd` now receives all
  four float lanes, with the unused lane zeroed.
- Preserved correct GTA VI entity marshalling: `Entity`/`Ped` is a 16-byte
  reference (two 64-bit cells); `GET_ENTITY_COORDS` receives both cells plus
  its `alive` boolean.
- Requires the 0.10.1 bridge, `getLayerName` and `gameStoryKnown` exports; if
  the host cannot be identified as VODKA or Story Mode readiness cannot be
  verified, the plugin remains inert instead of guessing.
- Checks the running game executable timestamp (1794606036 / 1.0.2.1),
  ViceHook bridge version (0.10.1+), VODKA host identity, Story Mode readiness,
  and required native availability before use.
- Waits for the Story Mode script to be known and an additional 12-second
  startup grace period before making player-position or map-marker calls.
- Registers the K/L keyboard callback from the script fibre, not `DllMain`.
- Uses ViceHook's documented visible marker styles directly and avoids an
  extra sprite-native call.
- Limits active markers to 32, creates one marker per frame, and refreshes
  only after meaningful player movement.

## Marker behaviour and limitations

- `mapMarkerAdd` and `mapMarkerRemove` are the ViceHook map-marker exports;
  the API places markers on the game's pause map and minimap.
- The plugin uses ViceHook's built-in friendly, objective and safehouse marker
  styles. It does not call a second sprite native.
- The plugin groups points into the built-in visible friendly, objective and safehouse marker styles.
- The map marker API reports `0` when the game refuses to create a marker.
  The plugin counts failures and reports them.
- This crash-fix candidate has passed local C++ syntax checks, source
  guardrails, and POI-converter fixture tests. It has **not** been built by your GitHub
  Actions run or tested inside your VODKA game session. Treat it as a conservative test
  build, not a confirmed in-game fix. A successful GitHub build confirms
  compilation and packaging, not in-game validation.
- Intended for offline Story Mode. Back up saves before using mods.

## References

- VISE releases (Windows runner bundle ships the ViceHook 0.10.1 bridge):
  https://github.com/letilav0/VISE/releases
- ViceHook API reference, including map markers and key blocking:
  https://projects.ethanaldrich.net/vicehook/api.html
- Open GTA 6 Map dataset and coordinate conversion:
  https://github.com/fbritoferreira/gta6
- Open GTA 6 Map data licence: CC BY 4.0.
