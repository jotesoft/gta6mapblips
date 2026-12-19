// GTA6MapBlips — VISE + ViceHook compatibility plugin for VODKA.
// GTA VI Xbox Series build 1.0.2.1 (PE timestamp 1794606036).
// K: toggle POI markers. L: reload POI data.
//
// Uses only the ViceHook 0.10.0-era marker/script/key exports that VISE's
// current ViceHook compatibility bridge implements. Newer marker decoration
// exports are resolved optionally at runtime and are never statically imported.

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstdint>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

#include "main.h" // From the official ViceHook SDK (SDK/inc).

namespace {

constexpr size_t kMaxPois = 10000;
constexpr size_t kAddPerFrame = 8;
constexpr size_t kRemovePerFrame = 16;

std::wstring g_poiPath;
std::atomic<bool> g_toggleRequested{false};
std::atomic<bool> g_reloadRequested{false};

bool g_visible = true;            // Script fibre only.
bool g_reloading = false;         // Script fibre only.
size_t g_addCursor = 0;            // Script fibre only.
size_t g_removeCursor = 0;         // Script fibre only.
size_t g_markerFailures = 0;       // Script fibre only.

struct Poi {
    std::string name;
    std::string category;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    std::string icon;
    int markerId = 0;
};

std::vector<Poi> g_pois;

// These exports were added after ViceHook 0.10.1. VISE's clean-room
// compatibility bridge guarantees the older mapMarkerAdd/Remove API, so
// richer sprite/colour/scale support is optional and discovered dynamically.
typedef BOOL (*MapMarkerSpriteFn)(int markerId, uint32_t spriteHash);
typedef BOOL (*MapMarkerColourFn)(int markerId, uint32_t colourHash);
typedef BOOL (*MapMarkerScaleFn)(int markerId, float scale);
MapMarkerSpriteFn g_mapMarkerSprite = nullptr;
MapMarkerColourFn g_mapMarkerColour = nullptr;
MapMarkerScaleFn g_mapMarkerScale = nullptr;

std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

std::string trim(const std::string& value) {
    const size_t first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const size_t last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

std::vector<std::string> splitPipe(const std::string& line) {
    std::vector<std::string> fields;
    size_t start = 0;
    for (;;) {
        const size_t delimiter = line.find('|', start);
        if (delimiter == std::string::npos) {
            fields.push_back(trim(line.substr(start)));
            break;
        }
        fields.push_back(trim(line.substr(start, delimiter - start)));
        start = delimiter + 1;
    }
    return fields;
}

bool parseFloat(const std::string& value, float& output) {
    if (value.empty()) return false;
    char* end = nullptr;
    const float parsed = std::strtof(value.c_str(), &end);
    if (end == value.c_str() || *end != '\0' || !std::isfinite(parsed)) return false;
    output = parsed;
    return true;
}

uint32_t joaat(const std::string& text) {
    uint32_t hash = 0;
    for (const unsigned char raw : text) {
        const unsigned char c = static_cast<unsigned char>(std::tolower(raw));
        hash += c;
        hash += (hash << 10);
        hash ^= (hash >> 6);
    }
    hash += (hash << 3);
    hash ^= (hash >> 11);
    hash += (hash << 15);
    return hash;
}

void notify(const std::string& message) {
    showNotification(("GTA6MapBlips: " + message).c_str());
    logLine(("[GTA6MapBlips] " + message).c_str());
}

std::wstring moduleDirectory(HMODULE module) {
    if (!module) return {};
    std::vector<wchar_t> buffer(32768, L'\0');
    const DWORD length = GetModuleFileNameW(module, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (length == 0 || length >= buffer.size()) return {};
    std::wstring path(buffer.data(), length);
    const size_t slash = path.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return {};
    path.resize(slash);
    return path;
}

bool resolvePoiPath() {
    // Under VISE, plugins are shadow-loaded for fault isolation/hot reload.
    // Resolve data from the stable VISE root rather than the shadow-copy path.
    HMODULE viseCore = GetModuleHandleW(L"vise_core.dll");
    if (viseCore) {
        const std::wstring root = moduleDirectory(viseCore);
        if (!root.empty()) {
            g_poiPath = root + L"\\plugins\\GTA6MapBlips\\poi.txt";
            return true;
        }
    }

    // Direct ViceHook installs (outside VISE) keep the data folder beside
    // the layer's mods folder. This fallback does not affect VISE installs.
    HMODULE viceHook = GetModuleHandleW(L"ViceHook.dll");
    const std::wstring root = moduleDirectory(viceHook);
    if (!root.empty()) {
        g_poiPath = root + L"\\GTA6MapBlips\\poi.txt";
        return true;
    }
    return false;
}

void resolveOptionalMarkerDecorations() {
    HMODULE viceHook = GetModuleHandleW(L"ViceHook.dll");
    if (!viceHook) return;
    g_mapMarkerSprite = reinterpret_cast<MapMarkerSpriteFn>(GetProcAddress(viceHook, "mapMarkerSprite"));
    g_mapMarkerColour = reinterpret_cast<MapMarkerColourFn>(GetProcAddress(viceHook, "mapMarkerColour"));
    g_mapMarkerScale = reinterpret_cast<MapMarkerScaleFn>(GetProcAddress(viceHook, "mapMarkerScale"));
}

bool isVodkaHost() {
    using GetLayerNameFn = int (*)(char*, int);
    HMODULE viceHook = GetModuleHandleW(L"ViceHook.dll");
    if (!viceHook) return false;
    const auto getLayerName = reinterpret_cast<GetLayerNameFn>(GetProcAddress(viceHook, "getLayerName"));
    if (!getLayerName) return true; // Older/limited bridge: do not block loading.
    char name[256]{};
    getLayerName(name, static_cast<int>(sizeof(name)));
    const std::string layer = lower(name);
    return layer.empty() || layer.find("vodka") != std::string::npos;
}

bool parsePoiLine(const std::string& line, Poi& poi) {
    const std::string clean = trim(line);
    if (clean.empty() || clean.front() == '#') return false;
    const auto fields = splitPipe(clean);
    if (fields.size() < 5) return false;

    poi.name = fields[0];
    poi.category = fields[1];
    if (!parseFloat(fields[2], poi.x) || !parseFloat(fields[3], poi.y) || !parseFloat(fields[4], poi.z))
        return false;
    poi.icon = fields.size() >= 6 ? fields[5] : std::string();

    // Broad guard against pixels, lat/long, and malformed exports. These are
    // intentionally not treated as a coordinate conversion.
    if (poi.x < -25000.0f || poi.x > 25000.0f || poi.y < -25000.0f || poi.y > 25000.0f ||
        poi.z < -2000.0f || poi.z > 10000.0f) return false;
    return !poi.name.empty();
}

bool loadPoiFile() {
    if (g_poiPath.empty() && !resolvePoiPath()) {
        notify("Could not locate VISE/ViceHook folder. See install instructions.");
        return false;
    }

    std::ifstream file(std::filesystem::path(g_poiPath), std::ios::in);
    if (!file.is_open()) {
        notify("poi.txt not found: put it in VISE\\plugins\\GTA6MapBlips\\poi.txt");
        return false;
    }

    g_pois.clear();
    std::string line;
    size_t invalid = 0;
    while (std::getline(file, line) && g_pois.size() < kMaxPois) {
        Poi poi;
        if (parsePoiLine(line, poi)) g_pois.push_back(std::move(poi));
        else {
            const std::string clean = trim(line);
            if (!clean.empty() && clean.front() != '#') ++invalid;
        }
    }

    g_addCursor = 0;
    g_removeCursor = 0;
    g_markerFailures = 0;
    notify("Loaded " + std::to_string(g_pois.size()) + " POIs (" +
           std::to_string(invalid) + " invalid rows).");
    return true;
}

uint32_t markerStyleFor(const Poi& poi) {
    const std::string key = lower(poi.category + " " + poi.name);
    if (key.find("safehouse") != std::string::npos || key.find("safe house") != std::string::npos ||
        key.find("hideout") != std::string::npos || key.find("property") != std::string::npos)
        return VH_MARKER_SAFEHOUSE;
    if (key.find("mission") != std::string::npos || key.find("objective") != std::string::npos ||
        key.find("collectible") != std::string::npos || key.find("stunt") != std::string::npos ||
        key.find("challenge") != std::string::npos)
        return VH_MARKER_OBJECTIVE;
    if (key.find("waypoint") != std::string::npos || key.find("destination") != std::string::npos)
        return VH_MARKER_WAYPOINT;
    return VH_MARKER_FRIENDLY;
}

uint32_t markerSpriteFor(const Poi& poi) {
    if (!poi.icon.empty()) return joaat(poi.icon);
    const std::string key = lower(poi.category + " " + poi.name);
    if (key.find("atm") != std::string::npos || key.find("bank") != std::string::npos ||
        key.find("cash") != std::string::npos || key.find("safe") != std::string::npos)
        return joaat("blip_cash");
    if (key.find("weapon") != std::string::npos || key.find("gun") != std::string::npos)
        return joaat("blip_weapon_pistol");
    if (key.find("vehicle") != std::string::npos || key.find("car") != std::string::npos ||
        key.find("garage") != std::string::npos || key.find("race") != std::string::npos)
        return joaat("blip_car");
    if (key.find("taxi") != std::string::npos || key.find("bus") != std::string::npos)
        return joaat("blip_taxi");
    return joaat("blip_objective");
}

uint32_t markerColourFor(const Poi& poi) {
    const std::string key = lower(poi.category + " " + poi.name);
    if (key.find("atm") != std::string::npos || key.find("bank") != std::string::npos ||
        key.find("cash") != std::string::npos)
        return VH_MARKER_COLOUR_GREEN;
    if (key.find("collectible") != std::string::npos || key.find("stunt") != std::string::npos)
        return VH_MARKER_COLOUR_YELLOW;
    if (key.find("vehicle") != std::string::npos || key.find("car") != std::string::npos ||
        key.find("race") != std::string::npos)
        return VH_MARKER_COLOUR_ORANGE;
    if (key.find("safehouse") != std::string::npos || key.find("property") != std::string::npos)
        return VH_MARKER_COLOUR_GOLD;
    return VH_MARKER_COLOUR_LIGHT_BLUE;
}

int addMarker(const Poi& poi) {
    const Vector3 position{poi.x, poi.y, poi.z};
    const int markerId = mapMarkerAdd(position, markerStyleFor(poi));
    if (markerId <= 0) return 0;

    // Richer exports are available in recent standalone ViceHook builds.
    // VISE's documented compatibility bridge currently guarantees the 0.10.1
    // ABI; it may not expose these newer decorations, so every call is optional.
    if (g_mapMarkerSprite) g_mapMarkerSprite(markerId, markerSpriteFor(poi));
    if (g_mapMarkerColour) g_mapMarkerColour(markerId, markerColourFor(poi));
    if (g_mapMarkerScale) g_mapMarkerScale(markerId, 1.15f);
    return markerId;
}

void onKeyboard(DWORD key, WORD, BYTE, BOOL, BOOL, BOOL wasDownBefore, BOOL isUpNow) {
    if (isUpNow || wasDownBefore) return; // One action on the initial key-down only.

    if (key == 'K') {
        blockGameKey('K');
        g_toggleRequested.store(true, std::memory_order_relaxed);
    } else if (key == 'L') {
        blockGameKey('L');
        g_reloadRequested.store(true, std::memory_order_relaxed);
    }
}

void scriptMain() {
    if (!isVodkaHost()) {
        notify("This build is intended for VODKA via VISE. Detected a different host; POIs were not loaded.");
        for (;;) WAIT(1000);
    }

    resolveOptionalMarkerDecorations();
    if (!resolvePoiPath()) {
        notify("Could not find VISE root. Ensure VISE is installed and enabled for Vodka.");
    } else {
        loadPoiFile();
    }

    for (;;) {
        const bool reloadPressed = g_reloadRequested.exchange(false, std::memory_order_relaxed);
        if (reloadPressed && !g_reloading) {
            g_reloading = true;
            g_visible = false;
            g_removeCursor = g_pois.size();
            notify("Reload requested (L). Clearing old markers...");
        }

        const bool togglePressed = g_toggleRequested.exchange(false, std::memory_order_relaxed);
        if (togglePressed && !g_reloading) {
            g_visible = !g_visible;
            if (!g_visible) {
                g_removeCursor = g_pois.size();
                notify("Markers hidden (K).");
            } else {
                g_addCursor = 0;
                notify("Markers shown (K).");
            }
        }

        if (g_reloading || !g_visible) {
            size_t budget = kRemovePerFrame;
            while (budget-- > 0 && g_removeCursor > 0) {
                Poi& poi = g_pois[--g_removeCursor];
                if (poi.markerId > 0) {
                    mapMarkerRemove(poi.markerId);
                    poi.markerId = 0;
                }
            }

            if (g_reloading && g_removeCursor == 0) {
                g_pois.clear();
                loadPoiFile();
                g_visible = true;
                g_reloading = false;
                g_addCursor = 0;
                notify("Reload complete. Markers are being added in batches.");
            }

            WAIT(0);
            continue;
        }

        size_t budget = kAddPerFrame;
        while (budget-- > 0 && g_addCursor < g_pois.size()) {
            Poi& poi = g_pois[g_addCursor++];
            if (poi.markerId == 0) {
                poi.markerId = addMarker(poi);
                if (poi.markerId == 0) ++g_markerFailures;
            }
        }

        if (g_addCursor == g_pois.size() && g_markerFailures > 0) {
            notify(std::to_string(g_markerFailures) + " markers could not be created. See ViceHook.log.");
            g_markerFailures = 0; // Avoid repeating the notification every frame.
        }

        WAIT(0);
    }
}

} // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(module);
        // These registrations are documented as safe from DllMain.
        scriptRegister(module, scriptMain);
        keyboardHandlerRegister(onKeyboard);
    } else if (reason == DLL_PROCESS_DETACH) {
        keyboardHandlerUnregister(onKeyboard);
    }
    return TRUE;
}
