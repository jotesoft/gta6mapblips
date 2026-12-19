// GTA6MapBlips — VISE / ViceHook compatibility plugin for VODKA.
// Target: GTA VI runner build 1.0.2.1.  K toggles markers; L reloads POIs.
//
// This build resolves the VISE-bundled ViceHook compatibility exports at
// runtime. It does not link against, or require downloading, a separate SDK.

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <utility>
#include <vector>

namespace {

constexpr size_t kMaxPois = 20000;
constexpr size_t kAddPerFrame = 8;
constexpr size_t kRemovePerFrame = 24;

// ViceHook marker-style hashes used by the compatibility API.
constexpr uint32_t kMarkerFriendly  = 0xFAAB68A9u;
constexpr uint32_t kMarkerObjective = 0x1857A152u;
constexpr uint32_t kMarkerSafehouse = 0xFA79D23Fu;

struct Vector3 { float x, y, z; };
using ScriptMain = void(*)();
using KeyboardHandler = void(__cdecl*)(DWORD, WORD, BYTE, BOOL, BOOL, BOOL, BOOL);

struct ViceHookApi {
    using ScriptRegister = void(__cdecl*)(HMODULE, ScriptMain);
    using ScriptUnregister = void(__cdecl*)(HMODULE);
    using ScriptWait = void(__cdecl*)(DWORD);
    using KeyboardRegister = void(__cdecl*)(KeyboardHandler);
    using KeyboardUnregister = void(__cdecl*)(KeyboardHandler);
    using BlockGameKey = void(__cdecl*)(int);
    using MapMarkerAdd = int(__cdecl*)(Vector3, uint32_t);
    using MapMarkerRemove = BOOL(__cdecl*)(int);
    using MapMarkerColour = BOOL(__cdecl*)(int, uint32_t);
    using MapMarkerScale = BOOL(__cdecl*)(int, float);
    using ShowNotification = void(__cdecl*)(const char*);
    using LogLine = void(__cdecl*)(const char*);
    using GetLayerName = int(__cdecl*)(char*, int);

    HMODULE module = nullptr;
    ScriptRegister scriptRegister = nullptr;
    ScriptUnregister scriptUnregister = nullptr;
    ScriptWait scriptWait = nullptr;
    KeyboardRegister keyboardRegister = nullptr;
    KeyboardUnregister keyboardUnregister = nullptr;
    BlockGameKey blockGameKey = nullptr;
    MapMarkerAdd mapMarkerAdd = nullptr;
    MapMarkerRemove mapMarkerRemove = nullptr;
    MapMarkerColour mapMarkerColour = nullptr;
    MapMarkerScale mapMarkerScale = nullptr;
    ShowNotification showNotification = nullptr;
    LogLine logLine = nullptr;
    GetLayerName getLayerName = nullptr;
} g_api;

HMODULE g_pluginModule = nullptr;
std::wstring g_poiPath;
std::atomic<bool> g_toggleRequested{false};
std::atomic<bool> g_reloadRequested{false};
std::atomic<bool> g_kHeld{false};
std::atomic<bool> g_lHeld{false};

// Script-fibre state only.
bool g_visible = true;
bool g_reloading = false;
bool g_removePending = false;
size_t g_addCursor = 0;
size_t g_removeCursor = 0;
size_t g_markerFailures = 0;

struct Poi {
    std::string name;
    std::string category;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    int markerId = 0;
};
std::vector<Poi> g_pois;

std::string lower(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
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

void notify(const std::string& message) {
    const std::string full = "GTA6MapBlips: " + message;
    if (g_api.showNotification) g_api.showNotification(full.c_str());
    if (g_api.logLine) {
        const std::string log = "[GTA6MapBlips] " + message;
        g_api.logLine(log.c_str());
    }
    OutputDebugStringA((full + "\n").c_str());
}

bool resolveViceHookApi() {
    // VISE loads its ViceHook compatibility bridge before scanning plugins.
    HMODULE module = GetModuleHandleW(L"ViceHook.dll");
    if (!module) return false;
    g_api.module = module;

#define RESOLVE_REQUIRED(type, member, exportName) \
    g_api.member = reinterpret_cast<ViceHookApi::type>(GetProcAddress(module, exportName)); \
    if (!g_api.member) return false
#define RESOLVE_OPTIONAL(type, member, exportName) \
    g_api.member = reinterpret_cast<ViceHookApi::type>(GetProcAddress(module, exportName))

    RESOLVE_REQUIRED(ScriptRegister, scriptRegister, "scriptRegister");
    RESOLVE_REQUIRED(ScriptUnregister, scriptUnregister, "scriptUnregister");
    RESOLVE_REQUIRED(ScriptWait, scriptWait, "scriptWait");
    RESOLVE_REQUIRED(KeyboardRegister, keyboardRegister, "keyboardHandlerRegister");
    RESOLVE_REQUIRED(KeyboardUnregister, keyboardUnregister, "keyboardHandlerUnregister");
    RESOLVE_REQUIRED(BlockGameKey, blockGameKey, "blockGameKey");
    RESOLVE_REQUIRED(MapMarkerAdd, mapMarkerAdd, "mapMarkerAdd");
    RESOLVE_REQUIRED(MapMarkerRemove, mapMarkerRemove, "mapMarkerRemove");
    RESOLVE_REQUIRED(ShowNotification, showNotification, "showNotification");
    RESOLVE_REQUIRED(LogLine, logLine, "logLine");
    RESOLVE_OPTIONAL(MapMarkerColour, mapMarkerColour, "mapMarkerColour");
    RESOLVE_OPTIONAL(MapMarkerScale, mapMarkerScale, "mapMarkerScale");
    RESOLVE_OPTIONAL(GetLayerName, getLayerName, "getLayerName");

#undef RESOLVE_REQUIRED
#undef RESOLVE_OPTIONAL
    return true;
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
    // VISE's root is stable even when plugins are shadow-loaded for hot reload.
    HMODULE viseCore = GetModuleHandleW(L"vise_core.dll");
    if (!viseCore) return false;
    const std::wstring root = moduleDirectory(viseCore);
    if (root.empty()) return false;
    g_poiPath = root + L"\\plugins\\GTA6MapBlips\\poi.txt";
    return true;
}

bool isVodkaHost() {
    // VISE exposes this helper in its ViceHook compatibility layer. If an
    // older bridge lacks it, VISE itself is the host gate and we proceed.
    if (!g_api.getLayerName) return true;
    char name[256]{};
    const int length = g_api.getLayerName(name, static_cast<int>(sizeof(name)));
    name[sizeof(name) - 1] = '\0'; // The API returns the full length; cap may truncate.
    if (length <= 0 || name[0] == '\0') return true;
    return lower(std::string(name)).find("vodka") != std::string::npos;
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
    if (poi.x < -25000.0f || poi.x > 25000.0f || poi.y < -25000.0f || poi.y > 25000.0f ||
        poi.z < -2000.0f || poi.z > 10000.0f) return false;
    return !poi.name.empty();
}

bool loadPoiFile() {
    if (g_poiPath.empty() && !resolvePoiPath()) {
        notify("Could not locate VISE root. Check the install layout.");
        return false;
    }
    std::ifstream file(std::filesystem::path(g_poiPath), std::ios::in);
    if (!file.is_open()) {
        notify("poi.txt not found in VISE\\plugins\\GTA6MapBlips\\poi.txt");
        return false;
    }

    std::vector<Poi> loaded;
    loaded.reserve(4096);
    std::string line;
    size_t invalid = 0;
    size_t total = 0;
    while (std::getline(file, line)) {
        Poi poi;
        if (parsePoiLine(line, poi)) {
            ++total;
            if (loaded.size() < kMaxPois) loaded.push_back(std::move(poi));
        } else {
            const std::string clean = trim(line);
            if (!clean.empty() && clean.front() != '#') ++invalid;
        }
    }
    if (loaded.empty()) {
        notify("POI data file contains no valid locations. Rebuild/download the populated install ZIP.");
        return false;
    }
    g_pois = std::move(loaded);
    g_addCursor = 0;
    g_removeCursor = 0;
    g_markerFailures = 0;
    std::string summary = "Loaded " + std::to_string(g_pois.size()) + " POIs";
    if (total > kMaxPois) summary += " (limited to " + std::to_string(kMaxPois) + ")";
    if (invalid) summary += "; skipped " + std::to_string(invalid) + " invalid rows";
    notify(summary + ". Adding map markers in batches.");
    return true;
}

uint32_t markerStyleFor(const Poi& poi) {
    const std::string key = lower(poi.category + " " + poi.name);
    if (key.find("safehouse") != std::string::npos || key.find("safe house") != std::string::npos ||
        key.find("hideout") != std::string::npos || key.find("property") != std::string::npos ||
        key.find("home") != std::string::npos || key.find("apartment") != std::string::npos)
        return kMarkerSafehouse;

    if (key.find("collect") != std::string::npos || key.find("stunt") != std::string::npos ||
        key.find("jump") != std::string::npos || key.find("challenge") != std::string::npos ||
        key.find("activity") != std::string::npos || key.find("mission") != std::string::npos ||
        key.find("crime") != std::string::npos || key.find("loot") != std::string::npos ||
        key.find("safe") != std::string::npos || key.find("card") != std::string::npos)
        return kMarkerObjective;

    return kMarkerFriendly;
}

uint32_t markerColourFor(const Poi& poi) {
    const std::string key = lower(poi.category + " " + poi.name);
    if (key.find("atm") != std::string::npos || key.find("bank") != std::string::npos ||
        key.find("cash") != std::string::npos)
        return joaat("COLOR_GREEN");
    if (key.find("collect") != std::string::npos || key.find("stunt") != std::string::npos ||
        key.find("jump") != std::string::npos || key.find("loot") != std::string::npos)
        return joaat("COLOR_YELLOW");
    if (key.find("vehicle") != std::string::npos || key.find("car") != std::string::npos ||
        key.find("race") != std::string::npos || key.find("garage") != std::string::npos)
        return joaat("COLOR_ORANGE");
    if (key.find("safehouse") != std::string::npos || key.find("property") != std::string::npos ||
        key.find("home") != std::string::npos)
        return joaat("COLOR_GOLD");
    return joaat("COLOR_LIGHT_BLUE");
}

int addMarker(const Poi& poi) {
    const Vector3 position{poi.x, poi.y, poi.z};
    const int markerId = g_api.mapMarkerAdd(position, markerStyleFor(poi));
    if (markerId <= 0) return 0;
    if (g_api.mapMarkerColour) g_api.mapMarkerColour(markerId, markerColourFor(poi));
    if (g_api.mapMarkerScale) g_api.mapMarkerScale(markerId, 1.0f);
    return markerId;
}

void onKeyboard(DWORD key, WORD, BYTE, BOOL, BOOL, BOOL wasDownBefore, BOOL isUpNow) {
    if (key == 'K') {
        g_kHeld.store(!isUpNow, std::memory_order_relaxed);
        if (!isUpNow) g_api.blockGameKey('K'); // Block the transition frame too.
        if (!isUpNow && !wasDownBefore) g_toggleRequested.store(true, std::memory_order_relaxed);
    } else if (key == 'L') {
        g_lHeld.store(!isUpNow, std::memory_order_relaxed);
        if (!isUpNow) g_api.blockGameKey('L');
        if (!isUpNow && !wasDownBefore) g_reloadRequested.store(true, std::memory_order_relaxed);
    }
}

void removeMarkersBatch() {
    size_t budget = kRemovePerFrame;
    while (budget-- > 0 && g_removeCursor > 0) {
        Poi& poi = g_pois[--g_removeCursor];
        if (poi.markerId > 0) {
            g_api.mapMarkerRemove(poi.markerId);
            poi.markerId = 0;
        }
    }
    if (g_removeCursor == 0) {
        g_removePending = false;
        if (g_reloading) {
            g_pois.clear();
            loadPoiFile();
            g_visible = true;
            g_reloading = false;
            g_addCursor = 0;
            notify("Reload finished. Markers are being restored.");
        } else if (g_visible) {
            // The player may press K again while the hide operation is still
            // removing a large batch. Restore from the beginning afterwards.
            g_addCursor = 0;
        }
    }
}

void scriptMain() {
    if (!isVodkaHost()) {
        notify("This build is for VODKA through VISE. Another host was detected; no POIs loaded.");
        for (;;) g_api.scriptWait(1000);
    }
    if (!resolvePoiPath()) {
        notify("Could not locate the VISE folder. Check the install layout.");
    } else {
        loadPoiFile();
    }

    for (;;) {
        // ViceHook requires blockGameKey to be called every frame while a key
        // is held; the keyboard callback only tracks transitions.
        if (g_kHeld.load(std::memory_order_relaxed)) g_api.blockGameKey('K');
        if (g_lHeld.load(std::memory_order_relaxed)) g_api.blockGameKey('L');

        const bool reloadPressed = g_reloadRequested.exchange(false, std::memory_order_relaxed);
        if (reloadPressed && !g_reloading) {
            g_reloading = true;
            g_visible = false;
            g_removePending = true;
            g_removeCursor = g_pois.size();
            notify("Reload requested (L). Removing existing markers...");
        }

        const bool togglePressed = g_toggleRequested.exchange(false, std::memory_order_relaxed);
        if (togglePressed && !g_reloading) {
            g_visible = !g_visible;
            if (!g_visible) {
                g_removePending = true;
                g_removeCursor = g_pois.size();
                notify("POI markers hidden (K).");
            } else if (!g_removePending) {
                g_addCursor = 0;
                notify("POI markers shown (K).");
            } else {
                notify("POI markers will return after current removal finishes.");
            }
        }

        if (g_removePending) {
            removeMarkersBatch();
            g_api.scriptWait(0);
            continue;
        }

        if (g_visible) {
            size_t budget = kAddPerFrame;
            while (budget-- > 0 && g_addCursor < g_pois.size()) {
                Poi& poi = g_pois[g_addCursor++];
                if (poi.markerId == 0) {
                    poi.markerId = addMarker(poi);
                    if (poi.markerId == 0) ++g_markerFailures;
                }
            }
        }

        if (g_addCursor == g_pois.size() && g_markerFailures > 0) {
            notify(std::to_string(g_markerFailures) + " markers were rejected by the game map API.");
            g_markerFailures = 0;
        }
        g_api.scriptWait(0);
    }
}

} // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(module);
        g_pluginModule = module;
        if (!resolveViceHookApi()) {
            OutputDebugStringA("GTA6MapBlips: required VISE/ViceHook exports not found.\n");
            return FALSE;
        }
        // VISE's ViceHook bridge documents these registrations for plugin attach.
        g_api.scriptRegister(module, scriptMain);
        g_api.keyboardRegister(onKeyboard);
    } else if (reason == DLL_PROCESS_DETACH) {
        if (g_api.keyboardUnregister) g_api.keyboardUnregister(onKeyboard);
        if (g_api.scriptUnregister && g_pluginModule) g_api.scriptUnregister(g_pluginModule);
    }
    return TRUE;
}
