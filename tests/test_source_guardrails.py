#!/usr/bin/env python3
"""Static guardrails for the VISE/VODKA POI plugin."""
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / "src" / "plugin.cpp").read_text(encoding="utf-8")

assert "constexpr uint32_t kMarkerWaypoint = 0u;" in source
assert "return kMarkerWaypoint;" in source
assert "kMarkerFriendly" not in source and "kMarkerObjective" not in source
assert "static_assert(sizeof(Vector3) == 16" in source
assert "const uint64_t pedLo = pedResult[0];" in source
assert "const uint64_t pedHi = pedResult[1];" in source
assert "g_api.nativePush64(pedLo);\n    g_api.nativePush64(pedHi);\n    g_api.nativePush64(0); // alive = FALSE" in source
assert "kMaxActiveMarkers = 32" in source
assert "kAddPerFrame = 1" in source
assert "std::fixed << std::setprecision(1)" in source
assert "Using green waypoint pins." in source
assert "pin id=" in source

main = source[source.index("void scriptMain() {"):source.index("} // namespace")]
dllmain = source[source.index("BOOL APIENTRY DllMain"):]
assert "g_api.keyboardRegister(onKeyboard);" in main
assert "g_api.keyboardRegister(onKeyboard);" not in dllmain

workflow = (ROOT / ".github" / "workflows" / "build-vise.yml").read_text(encoding="utf-8")
assert "https://gta6help.com/map/data/places.csv" in workflow
assert "generate_gamefile_pois.py" in workflow
assert "--min-count 4500" in workflow
assert "GTA6MapBlips-VISE-Vodka-GAMEFILE-PINS" in workflow
print("Plugin guardrails passed: green pin style, 16-byte ABI, direct game coordinates, hosted build.")
