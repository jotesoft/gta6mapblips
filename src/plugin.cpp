// GTA6MapBlips — conservative VISE/ViceHook plugin for VODKA.
// Loads the full POI database from disk but keeps only the 32 nearest markers
// active at once. All native/world work is deferred until VISE/ViceHook confirms
// the supported GTA VI build and the Story Mode script is available.
// K toggles the current nearby set; L reloads the POI file.

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <sstream>
#include <iomanip>
#include <utility>
#include <vector>

namespace {

constexpr size_t kMaxPois = 20000;
// Kerosene's in-game marker research verified roughly 30–60 simultaneous
// markers. Stay inside that tested range instead of creating 20,000 blips.
constexpr size_t kMaxActiveMarkers = 32;
constexpr size_t kAddPerFrame = 1;
constexpr size_t kRemovePerFrame = 4;
constexpr float kRefreshDistance = 500.0f;
constexpr float kRefreshDistanceSq = kRefreshDistance * kRefreshDistance;
constexpr ULONGLONG kRefreshIntervalMs = 15000;
constexpr ULONGLONG kStartupGraceMs = 12000;
constexpr uint32_t kRequiredHookVersion = 0x000A01u; // VISE's current 0.10.1 bridge
constexpr uint32_t kExpectedGameVersion = 1794606036u; // Xbox Series 1.0.2.1 executable timestamp

// ViceHook documents style 0 as VH_MARKER_WAYPOINT: a visible green map pin.
// Friendly/objective styles are only small blue/pink dots, which caused the
// confusing appearance in the previous build.
constexpr uint32_t kMarkerWaypoint = 0u;

// GTA VI 1.0.2.1 native IDs (64-bit handler IDs, not GTA V name hashes).
constexpr uint64_t kNativePlayerPedId = 0x6471F11FF69D8A77ULL;
constexpr uint64_t kNativeGetEntityCoords = 0x6C660BB25792A0F9ULL;

// ViceHook's Vector3 occupies two 64-bit VM cells (16 bytes): x/y in
// cell 0 and z in cell 1. Keep the unused fourth lane so mapMarkerAdd's
// by-value ABI matches the bridge exactly.
struct Vector3 {
    float x;
    float y;
    float z;
    float unused;
};
static_assert(sizeof(Vector3) == 16, "ViceHook Vector3 must occupy 16 bytes");
using ScriptMain = void(*)();
using KeyboardHandler = void(__cdecl*)(DWORD, WORD, BYTE, BOOL, BOOL, BOOL, BOOL);

struct ViceHookApi {
    using ScriptRegister = void(__cdecl*)(HMODULE, ScriptMain);
    using ScriptUnregister = void(__cdecl*)(HMODULE);
    using ScriptWait = void(__cdecl*)(DWORD);
    using KeyboardRegister = void(__cdecl*)(KeyboardHandler);
    using KeyboardUnregister = void(__cdecl*)(KeyboardHandler);
    using BlockGameKey = void(__cdecl*)(int);
    using NativeInit = void(__cdecl*)(uint64_t);
    using NativePush64 = void(__cdecl*)(uint64_t);
    using NativeCall = uint64_t*(__cdecl*)();
    using NativeExists = BOOL(__cdecl*)(uint64_t);
    using GetHookVersion = uint32_t(__cdecl*)();
    using GetGameVersion = uint32_t(__cdecl*)();
    using GameStoryKnown = BOOL(__cdecl*)();
    using MapMarkerAdd = int(__cdecl*)(Vector3, uint32_t);
    using MapMarkerRemove = BOOL(__cdecl*)(int);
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
    NativeInit nativeInit = nullptr;
    NativePush64 nativePush64 = nullptr;
    NativeCall nativeCall = nullptr;
    NativeExists nativeExists = nullptr;
    GetHookVersion getHookVersion = nullptr;
    GetGameVersion getGameVersion = nullptr;
    GameStoryKnown gameStoryKnown = nullptr;
    MapMarkerAdd mapMarkerAdd = nullptr;
    MapMarkerRemove mapMarkerRemove = nullptr;
    ShowNotification showNotification = nullptr;
    LogLine logLine = nullptr;
    GetLayerName getLayerName = nullptr;
} g_api;

HMODULE g_pluginModule = nullptr;
bool g_apiResolved = false;
std::wstring g_poiPath;
std::atomic<bool> g_toggleRequested{false};
std::atomic<bool> g_reloadRequested{false};
std::atomic<bool> g_kHeld{false};
std::atomic<bool> g_lHeld{false};
std::atomic<bool> g_keyboardRegistered{false};

bool g_visible = true;
bool g_reloading = false;
bool g_removePending = false;
bool g_rebuildAfterRemove = false;
bool g_reloadAfterRemove = false;
bool g_waitingForWorld = true;
size_t g_addCursor = 0;
size_t g_removeCursor = 0;
size_t g_markerFailures = 0;
ULONGLONG g_lastRefreshMs = 0;
Vector3 g_lastPlayerPosition{};
Vector3 g_pendingPlayerPosition{};
bool g_haveLastPlayerPosition = false;

struct Poi {
    std::string name;
    std::string category;
    float x = 0.0f;
    float y = 0.0f;
    float z = 0.0f;
    int markerId = 0;
};
std::vector<Poi> g_pois;
std::vector<size_t> g_activeIndices;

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
    RESOLVE_REQUIRED(NativeInit, nativeInit, "nativeInit");
    RESOLVE_REQUIRED(NativePush64, nativePush64, "nativePush64");
    RESOLVE_REQUIRED(NativeCall, nativeCall, "nativeCall");
    RESOLVE_REQUIRED(NativeExists, nativeExists, "nativeExists");
    RESOLVE_REQUIRED(GetHookVersion, getHookVersion, "getHookVersion");
    RESOLVE_REQUIRED(GetGameVersion, getGameVersion, "getGameVersion");
    RESOLVE_OPTIONAL(GameStoryKnown, gameStoryKnown, "gameStoryKnown");
    RESOLVE_REQUIRED(MapMarkerAdd, mapMarkerAdd, "mapMarkerAdd");
    RESOLVE_REQUIRED(MapMarkerRemove, mapMarkerRemove, "mapMarkerRemove");
    RESOLVE_REQUIRED(ShowNotification, showNotification, "showNotification");
    RESOLVE_REQUIRED(LogLine, logLine, "logLine");
    RESOLVE_REQUIRED(GetLayerName, getLayerName, "getLayerName");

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
    HMODULE viseCore = GetModuleHandleW(L"vise_core.dll");
    if (!viseCore) return false;
    const std::wstring root = moduleDirectory(viseCore);
    if (root.empty()) return false;
    g_poiPath = root + L"\\plugins\\GTA6MapBlips\\poi.txt";
    return true;
}

bool isVodkaHost() {
    char name[256]{};
    const int length = g_api.getLayerName(name, static_cast<int>(sizeof(name)));
    name[sizeof(name) - 1] = '\0';
    if (length <= 0 || name[0] == '\0') return false;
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
    g_activeIndices.clear();
    g_addCursor = 0;
    g_removeCursor = 0;
    g_markerFailures = 0;
    std::string summary = "Loaded " + std::to_string(g_pois.size()) + " POIs; only the nearest " +
                          std::to_string(kMaxActiveMarkers) + " are active at once";
    if (total > kMaxPois) summary += " (database capped at " + std::to_string(kMaxPois) + ")";
    if (invalid) summary += "; skipped " + std::to_string(invalid) + " invalid rows";
    notify(summary + ". Waiting for Story Mode before creating markers.");
    return true;
}

uint32_t markerStyleFor(const Poi&) {
    // Style 0 is VH_MARKER_WAYPOINT (green pin), not the blue/pink dot styles.
    return kMarkerWaypoint;
}

float floatFromCell(uint32_t bits) {
    float value = 0.0f;
    std::memcpy(&value, &bits, sizeof(value));
    return value;
}

bool getPlayerPosition(Vector3& position) {
    // GTA VI Entity/Ped values are 16-byte references, not 32-bit GTA V
    // handles. Preserve both result cells when passing the entity argument.
    g_api.nativeInit(kNativePlayerPedId);
    uint64_t* pedResult = g_api.nativeCall();
    if (!pedResult) return false;
    const uint64_t pedLo = pedResult[0];
    const uint64_t pedHi = pedResult[1];
    if (pedLo == 0 && pedHi == 0) return false;

    // GET_ENTITY_COORDS(Entity, alive): two cells for Entity, one for bool.
    g_api.nativeInit(kNativeGetEntityCoords);
    g_api.nativePush64(pedLo);
    g_api.nativePush64(pedHi);
    g_api.nativePush64(0); // alive = FALSE
    uint64_t* coords = g_api.nativeCall();
    if (!coords) return false;

    // GTA VI's script VM packs Vector3 as x/y in cell 0 and z in cell 1.
    position.x = floatFromCell(static_cast<uint32_t>(coords[0] & 0xffffffffULL));
    position.y = floatFromCell(static_cast<uint32_t>(coords[0] >> 32));
    position.z = floatFromCell(static_cast<uint32_t>(coords[1] & 0xffffffffULL));
    return std::isfinite(position.x) && std::isfinite(position.y) && std::isfinite(position.z) &&
           std::fabs(position.x) < 25000.0f && std::fabs(position.y) < 25000.0f;
}

int addMarker(const Poi& poi) {
    // mapMarkerAdd's documented style selects an already-tested visible marker
    // family. Avoid a second direct blip native call in this compatibility build.
    const Vector3 position{poi.x, poi.y, poi.z, 0.0f};
    const int markerId = g_api.mapMarkerAdd(position, markerStyleFor(poi));
    if (markerId > 0 && g_api.logLine) {
        std::ostringstream line;
        line << "[GTA6MapBlips] pin id=" << markerId << " name=" << poi.name
             << " category=" << poi.category << " world_xy=" << poi.x << "," << poi.y;
        g_api.logLine(line.str().c_str());
    }
    return markerId;
}

void buildNearestSet(const Vector3& playerPosition) {
    std::vector<std::pair<float, size_t>> distances;
    distances.reserve(g_pois.size());
    for (size_t i = 0; i < g_pois.size(); ++i) {
        const float dx = g_pois[i].x - playerPosition.x;
        const float dy = g_pois[i].y - playerPosition.y;
        distances.emplace_back(dx * dx + dy * dy, i);
    }
    const size_t count = std::min(kMaxActiveMarkers, distances.size());
    if (count < distances.size()) {
        std::partial_sort(distances.begin(), distances.begin() + count, distances.end(),
                          [](const auto& a, const auto& b) { return a.first < b.first; });
    } else {
        std::sort(distances.begin(), distances.end(),
                  [](const auto& a, const auto& b) { return a.first < b.first; });
    }
    g_activeIndices.clear();
    g_activeIndices.reserve(count);
    for (size_t i = 0; i < count; ++i) g_activeIndices.push_back(distances[i].second);
    g_addCursor = 0;
    g_lastPlayerPosition = playerPosition;
    g_haveLastPlayerPosition = true;
    g_lastRefreshMs = GetTickCount64();
    g_waitingForWorld = false;
    std::ostringstream summary;
    summary << "Selected " << count << " game-coordinate POIs from " << g_pois.size()
            << ". Player XY=" << std::fixed << std::setprecision(1)
            << playerPosition.x << "," << playerPosition.y;
    if (!g_activeIndices.empty()) {
        const Poi& nearest = g_pois[g_activeIndices.front()];
        const float dx = nearest.x - playerPosition.x;
        const float dy = nearest.y - playerPosition.y;
        summary << ". Nearest: " << nearest.name << " [" << nearest.x << "," << nearest.y
                << "] at " << std::sqrt(dx * dx + dy * dy) << "m";
    }
    summary << ". Using green waypoint pins.";
    notify(summary.str());
}

void onKeyboard(DWORD key, WORD, BYTE, BOOL, BOOL, BOOL wasDownBefore, BOOL isUpNow) {
    if (key == 'K') {
        g_kHeld.store(!isUpNow, std::memory_order_relaxed);
        if (!isUpNow && !wasDownBefore) g_toggleRequested.store(true, std::memory_order_relaxed);
    } else if (key == 'L') {
        g_lHeld.store(!isUpNow, std::memory_order_relaxed);
        if (!isUpNow && !wasDownBefore) g_reloadRequested.store(true, std::memory_order_relaxed);
    }
}

void beginRemove(bool rebuild, bool reload) {
    g_removePending = true;
    g_rebuildAfterRemove = rebuild;
    g_reloadAfterRemove = reload;
    g_removeCursor = g_activeIndices.size();
}

void removeMarkersBatch() {
    size_t budget = kRemovePerFrame;
    while (budget-- > 0 && g_removeCursor > 0) {
        const size_t index = g_activeIndices[--g_removeCursor];
        if (index < g_pois.size()) {
            Poi& poi = g_pois[index];
            if (poi.markerId > 0) {
                g_api.mapMarkerRemove(poi.markerId);
                poi.markerId = 0;
            }
        }
    }
    if (g_removeCursor != 0) return;

    g_removePending = false;
    if (g_reloadAfterRemove) {
        g_reloadAfterRemove = false;
        g_rebuildAfterRemove = false;
        g_activeIndices.clear();
        g_pois.clear();
        loadPoiFile();
        g_waitingForWorld = true;
        g_haveLastPlayerPosition = false;
        g_reloading = false;
        return;
    }
    if (g_rebuildAfterRemove) {
        g_rebuildAfterRemove = false;
        buildNearestSet(g_pendingPlayerPosition);
        return;
    }
    if (g_visible) g_addCursor = 0;
}

void scriptMain() {
    // Let VISE finish attaching its compatibility bridge before making any
    // queries. This keeps all nontrivial plugin work out of the loader path.
    g_api.scriptWait(1000);

    const uint32_t hookVersion = g_api.getHookVersion();
    if (hookVersion < kRequiredHookVersion) {
        notify("ViceHook bridge is too old; this build requires VISE's 0.10.1 bridge. No game natives were called.");
        for (;;) g_api.scriptWait(1000);
    }

    const uint32_t gameVersion = g_api.getGameVersion();
    if (gameVersion != kExpectedGameVersion) {
        notify("Unsupported GTA VI build. This plugin requires build 1.0.2.1 (1794606036); no natives were called.");
        for (;;) g_api.scriptWait(1000);
    }

    if (!isVodkaHost()) {
        notify("This build is for VODKA through VISE. Another host was detected; no POIs loaded.");
        for (;;) g_api.scriptWait(1000);
    }

    // Validate required native IDs after ViceHook has started. Fail closed if
    // the expected game-native table isn't available.
    if (!g_api.gameStoryKnown) {
        notify("Story readiness export is unavailable; refusing to call game natives during loading.");
        for (;;) g_api.scriptWait(1000);
    }

    if (!g_api.nativeExists(kNativePlayerPedId) || !g_api.nativeExists(kNativeGetEntityCoords)) {
        notify("Required player-position natives are unavailable; markers remain disabled.");
        for (;;) g_api.scriptWait(1000);
    }

    // Register hotkeys from the script fibre, not DllMain.
    g_api.keyboardRegister(onKeyboard);
    g_keyboardRegistered.store(true, std::memory_order_release);

    if (!resolvePoiPath()) notify("Could not locate the VISE folder. Check the install layout.");
    else loadPoiFile();

    // Wait until the game's story scripts are known, then give world streaming
    // extra time before the first position query or marker operation.
    const ULONGLONG startupTick = GetTickCount64();
    for (;;) {
        const bool storyReady = g_api.gameStoryKnown();
        const bool graceElapsed = (GetTickCount64() - startupTick) >= kStartupGraceMs;
        if (storyReady && graceElapsed) break;
        g_api.scriptWait(1000);
    }

    // No marker or position native is called during the loading screen.
    for (;;) {
        if (g_kHeld.load(std::memory_order_relaxed)) g_api.blockGameKey('K');
        if (g_lHeld.load(std::memory_order_relaxed)) g_api.blockGameKey('L');

        const bool reloadPressed = g_reloadRequested.exchange(false, std::memory_order_relaxed);
        if (reloadPressed && !g_reloading) {
            g_reloading = true;
            beginRemove(false, true);
            notify("Reload requested (L). Removing nearby markers before reading the POI file.");
        }

        const bool togglePressed = g_toggleRequested.exchange(false, std::memory_order_relaxed);
        if (togglePressed && !g_reloading) {
            g_visible = !g_visible;
            if (!g_visible) {
                beginRemove(false, false);
                notify("Nearby POI markers hidden (K).");
            } else if (!g_removePending) {
                g_addCursor = 0;
                notify("Nearby POI markers shown (K).");
            }
        }

        if (g_removePending) {
            removeMarkersBatch();
            g_api.scriptWait(0);
            continue;
        }

        if (g_waitingForWorld) {
            Vector3 player{};
            if (getPlayerPosition(player)) {
                buildNearestSet(player);
            } else {
                g_api.scriptWait(500);
                continue;
            }
        }

        // Recompute only after the player has travelled a meaningful distance.
        // This keeps the active marker count bounded and avoids per-frame native calls.
        if (g_visible && g_haveLastPlayerPosition &&
            (GetTickCount64() - g_lastRefreshMs) >= kRefreshIntervalMs) {
            Vector3 player{};
            if (getPlayerPosition(player)) {
                const float dx = player.x - g_lastPlayerPosition.x;
                const float dy = player.y - g_lastPlayerPosition.y;
                if (dx * dx + dy * dy >= kRefreshDistanceSq) {
                    g_pendingPlayerPosition = player;
                    beginRemove(true, false);
                    g_api.scriptWait(0);
                    continue;
                }
                g_lastRefreshMs = GetTickCount64();
            }
        }

        if (g_visible) {
            size_t budget = kAddPerFrame;
            while (budget-- > 0 && g_addCursor < g_activeIndices.size()) {
                const size_t index = g_activeIndices[g_addCursor++];
                if (index < g_pois.size()) {
                    Poi& poi = g_pois[index];
                    if (poi.markerId == 0) {
                        poi.markerId = addMarker(poi);
                        if (poi.markerId == 0) ++g_markerFailures;
                    }
                }
            }
        }

        if (g_addCursor >= g_activeIndices.size() && g_markerFailures > 0) {
            notify(std::to_string(g_markerFailures) + " nearby markers were rejected by the game map API.");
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
            // Stay inert rather than failing DLL initialization. VISE can then
            // report the plugin as loaded without taking the game down.
            OutputDebugStringA("GTA6MapBlips: required VISE/ViceHook exports not found; plugin disabled.\n");
            return TRUE;
        }
        g_apiResolved = true;
        // ViceHook documents scriptRegister as loader-lock-safe; the fiber is
        // queued and begins on the game's script tick, not inside DllMain.
        g_api.scriptRegister(module, scriptMain);
    } else if (reason == DLL_PROCESS_DETACH) {
        if (g_apiResolved && g_api.keyboardUnregister && g_keyboardRegistered.load(std::memory_order_acquire))
            g_api.keyboardUnregister(onKeyboard);
        if (g_apiResolved && g_api.scriptUnregister && g_pluginModule) g_api.scriptUnregister(g_pluginModule);
    }
    return TRUE;
}
