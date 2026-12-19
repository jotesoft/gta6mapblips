# Licences and attribution

## GTA6MapBlips code

Original project source code. No third-party code library is bundled in this
repository. The compiled plugin resolves VISE's ViceHook compatibility exports
at runtime and does not redistribute VISE, ViceHook, modsdk, or their SDKs.

## POI data

The build workflow downloads location data from Open GTA 6 Map:
https://github.com/fbritoferreira/gta6

The source project licenses its data under Creative Commons Attribution 4.0
International (CC BY 4.0):
https://creativecommons.org/licenses/by/4.0/

Required credit: "Map data from Open GTA 6 Map (fbritoferreira), CC BY 4.0"
with a link to the source project. `ATTRIBUTION.txt` is included in the install
package and the generated `poi.txt` carries the attribution in its comments.

The build modifies the source data by merging locations and places, omitting
duplicates according to the source map's documented merge rules, converting
map-unit coordinates into GTA VI world metres, and setting the unavailable
altitude to zero.

This project does not include a direct export of GTA6MAP.IO's data. It uses the
independently published Open GTA 6 Map dataset.
