# GTA6MapBlips — VISE + ViceHook compatibility build for Vodka

This replaces the earlier **modsdk DLL** project. The output is a native Windows x64 **`GTA6MapBlips.asi`** plugin built against the official ViceHook SDK and intended to run through **VISE's ViceHook compatibility bridge** on Vodka.

## Controls

- **K** — hide/show loaded POI markers.
- **L** — reload `poi.txt` (old markers are removed in batches, then the file is read again).

**Hotkey note:** VISE uses `K` and `L` as freecam look controls while freecam is active. This plugin claims those keys on key-down, so avoid using GTA6MapBlips hotkeys while VISE freecam is engaged.

The hotkeys are handled by ViceHook's keyboard handler. Game map marker creation/removal runs on the registered script fibre, because ViceHook documents map marker calls as fibre-only.

## Why this targets ViceHook compatibility

VISE documents a clean-room ViceHook compatibility layer. For ViceHook `.asi` plugins, VISE loads its `ViceHook.dll` bridge before scanning the `plugins/` directory. The bridge implements the ViceHook 0.10.1 API surface, including the 0.10.0 `mapMarkerAdd`/`mapMarkerRemove` functions. This project statically imports only that compatible API surface. Newer marker decoration functions (`mapMarkerSprite`, `mapMarkerColour`, `mapMarkerScale`) are optional `GetProcAddress` lookups, never required imports.

The marker API creates actual game map/minimap blips, rather than a desktop overlay. It uses the four marker styles documented as visible in GTA VI 1.0.2.1: waypoint, friendly, objective and safehouse.

## Build without a local compiler

The included GitHub Actions workflow builds on `windows-2022`, so you do **not** need to install Visual Studio or a 2 GB+ compiler toolchain on your PC.

1. Create a GitHub repository (for example `GTA6MapBlips`).
2. Extract this source ZIP and upload the contents of this folder to the repository root. Keep the hidden `.github` folder.
3. Open **Actions** → **Build GTA6MapBlips for VISE + Vodka** → **Run workflow**.
4. When it succeeds, download the `GTA6MapBlips-VISE-Install` artifact. It contains `GTA6MapBlips-VISE-Install.zip`.
5. Extract that install ZIP into your VISE root folder, preserving its `plugins` folder layout.

The workflow downloads the official ViceHook 0.19.0 release bundle on the hosted runner, checks its published SHA-256, and links against its `SDK/inc` + `SDK/lib/ViceHook.lib`. It does not bundle ViceHook or VISE runtime binaries.

## Install into VISE on Vodka

VISE must already be installed/enabled for the Vodka runner. Ensure VISE's clean-room `ViceHook.dll` compatibility bridge is present in one of the VISE-supported locations:

- `<VISE_ROOT>\ViceHook.dll`
- `<VISE_ROOT>\compat\ViceHook.dll`
- `<VISE_ROOT>\plugins\ViceHook.dll`

Copy the compiled install artifact into `<VISE_ROOT>`. The final layout is:

```text
<VISE_ROOT>\
  plugins\
    GTA6MapBlips.asi
    GTA6MapBlips\
      poi.txt
```

Do **not** overwrite VISE's bridge with the standalone ViceHook release DLL. VISE resolves the plugin's `ViceHook.dll` imports to its own bridge. VODKA's Native Mods folder is not the VISE `plugins/` folder; enable/manage VISE through Vodka's **Mods → VISE** integration. If VISE plugins do not load, see VISE's compatibility-layer troubleshooting notes for stale `bin\ViceHook.dll` / `bin\ViceMenu.asi` conflicts.

## POI file format

`poi.txt` uses UTF-8, one POI per line:

```text
name|category|world_x|world_y|world_z|icon_name
```

- `world_x`, `world_y`, `world_z` must be GTA VI world coordinates in metres.
- `icon_name` is optional. Example icon keys include `blip_cash`, `blip_weapon_pistol`, `blip_car`, and `blip_objective`.
- The plugin limits input to 10,000 points and creates/removes at most a small batch each frame to avoid a large one-frame spike.
- K/L changes are applied by the game script fibre, never by trying to create/remove markers from the keyboard callback.

### Important: GTA6MAP.IO data is still a separate task

The shipped `poi.txt` contains comments only. The map website's displayed positions are not automatically GTA VI world coordinates. They need a verified POI export and a calibrated map-pixel-to-world transform before they can be imported accurately. The converter under `tools/` supports CSV/JSON/GeoJSON world coordinates or affine conversion using a CSV of surveyed control points. It does not guess coordinates or scrape protected data.

Affine control-point CSV columns:

```csv
map_x,map_y,world_x,world_y
```

Convert already-world-coordinate data:

```powershell
python tools/convert_pois.py pois.csv poi.txt --mode world
```

Convert website/map coordinates after collecting at least three non-collinear surveyed controls:

```powershell
python tools/convert_pois.py pois.csv poi.txt --mode affine --control-points control_points.csv
```

## Compatibility / limitations

- Target host: VODKA running VISE.
- Target GTA VI build: Xbox Series 1.0.2.1 / PE timestamp `1794606036`.
- Plugin target: Windows x64 `.asi`.
- VISE's documented ViceHook compatibility bridge guarantees the API through ViceHook 0.10.1. The plugin only statically imports functions from that range; richer sprite/colour/scale decoration is optional and may be unavailable through that bridge. When unavailable, the game's documented marker styles still create map/minimap markers.
- VISE's own documentation confirms the bridge and loading layout, but this plugin has not yet been tested in the user's actual Vodka game session. A successful cloud build proves compilation, not in-game behavior.

## References

- VISE modding guide: https://github.com/letilav0/VISE/blob/main/docs/modding-guide.md
- VISE ViceHook compatibility layer: https://github.com/letilav0/VISE/blob/main/docs/compat-layer.md
- ViceHook plugin SDK/API: https://github.com/0x000NULL/vicehook/blob/main/sdk/inc/main.h
- ViceHook 0.19.0 release and SDK bundle: https://projects.ethanaldrich.net/vicehook/releases/v0.19.0/
- GTA VI map blips research: https://kerosene.gg/research/world/minimap-blips/
