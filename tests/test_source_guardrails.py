#!/usr/bin/env python3
"""Static regression tests for the crash-sensitive ViceHook integration."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
source = (ROOT / "src" / "plugin.cpp").read_text(encoding="utf-8")

# GTA VI Entity/Ped values are two 64-bit cells; Vector3 occupies 16 bytes.
assert "const uint64_t pedLo = pedResult[0];" in source
assert "const uint64_t pedHi = pedResult[1];" in source
assert "g_api.nativePush64(pedLo);\n    g_api.nativePush64(pedHi);\n    g_api.nativePush64(0); // alive = FALSE" in source
assert "static_assert(sizeof(Vector3) == 16" in source
assert "const Vector3 position{poi.x, poi.y, poi.z, 0.0f};" in source
assert "pedCell" not in source and "kNativeSetBlipSprite" not in source

# Fail closed on unsupported API/game versions and wait until story scripts are ready.
for required in ("kRequiredHookVersion = 0x000A01u", "kExpectedGameVersion = 1794606036u",
                 "g_api.nativeExists(kNativePlayerPedId)", "g_api.nativeExists(kNativeGetEntityCoords)",
                 "g_api.gameStoryKnown()", "kStartupGraceMs = 12000",
                 "if (!g_api.gameStoryKnown)"):
    assert required in source, f"Missing startup guard: {required}"

# Keep the startup footprint bounded and avoid doing registrations from DllMain.
assert "kMaxActiveMarkers = 32" in source
assert "kAddPerFrame = 1" in source
main = source[source.index("void scriptMain() {"):source.index("} // namespace")]
dllmain = source[source.index("BOOL APIENTRY DllMain"):]
assert "g_api.keyboardRegister(onKeyboard);" in main
assert "g_api.keyboardRegister(onKeyboard);" not in dllmain

workflow = (ROOT / ".github" / "workflows" / "build-vise.yml").read_text(encoding="utf-8")
assert "GTA6MapBlips-VISE-Vodka-ABIFIX" in workflow
assert "path: artifact/**" in workflow
assert "Compress-Archive" not in workflow
print("Plugin crash-regression guardrails passed.")
