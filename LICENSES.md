# Data attribution and licensing notes

## POI coordinates

The build downloads `https://gta6help.com/map/data/places.csv` and filters to
records with `source=gtavimap` and `verification=game_files`.

GTA6Help documents these positions as coming from GTAVIMap by jeanropke and
stored in whole GTA VI in-game metres. Their terms state: "You may reuse the
data collected by GTAVIMap, subject to the rights of the game's owners."
Credit: GTAVIMap by jeanropke, https://jeanropke.github.io/GTAVIMap/; data
index and provenance documentation: https://gta6help.com/map/data/.

Do not describe the GTAVIMap rows as CC BY 4.0. GTA6Help's CC BY 4.0 licence
covers its own metadata and fields, and the separate GTA VI Landmarks dataset;
it does not relicense the GTAVIMap rows. See the live source terms before
redistributing the generated POI database.

## ViceHook API

ViceHook is an independent script-hook/ASI-loader project. Its documented
`mapMarkerAdd` API is used through the VISE compatibility bridge. Consult the
upstream API and project licence:
https://projects.ethanaldrich.net/vicehook/api.html

## Game assets

No Rockstar game assets, map tile images, screenshots or proprietary icons are
bundled. GTA VI, Leonida, its names and game assets belong to Rockstar Games
and Take-Two Interactive.
