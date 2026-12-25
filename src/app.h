#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include <mutex>

namespace Gdiplus { class Graphics; }

// ------------------------------------------------------------------ layout
constexpr float WIN_W = 1120.0f;
constexpr float WIN_H = 720.0f;
constexpr float SIDEBAR_W = 236.0f;
constexpr float CONTENT_X = 272.0f;
constexpr float CONTENT_W = 812.0f;

// ------------------------------------------------------------------ data model
enum class SourceState { NotFound, LauncherOnly, Installed };

struct SourceInfo {
    std::wstring id;            // steam / epic / rockstar
    std::wstring name;          // Steam / Epic Games / Rockstar Games
    SourceState state = SourceState::NotFound;
    bool launcherFound = false; // launcher executable exists
    std::wstring launcherPath;
    std::wstring installPath;
    std::wstring exePath;
    std::wstring launchUri;
    std::wstring installUri;
    std::wstring appId;         // Epic AppName or similar
};

struct GameInstall {
    bool found = false;
    std::wstring sourceId;      // steam / epic / rockstar / local / manual
    std::wstring sourceName;
    std::wstring installPath;
    std::wstring exePath;
    std::wstring launchUri;
};

struct Detection {
    bool scanned = false;
    GameInstall best;
    SourceInfo sources[3];      // 0 = Steam, 1 = Epic Games, 2 = Rockstar Games
};

struct Config {
    std::wstring manualPath;
    std::wstring args;
};

struct LogEntry {
    std::wstring text;
    int level = 0;              // 0 info, 1 success, 2 error, 3 warn
};

struct RuntimeData {
    bool busy = false;
    int state = 0;              // 0 idle, 1 scanning, 2 launching/installing, 3 error, 4 success
    std::wstring title;
    std::wstring sub;
    float progress = 0.0f;      // 0..1, negative = indeterminate
    Detection detection;
    std::vector<LogEntry> logs;
};

struct RuntimeShared {
    std::mutex mtx;
    RuntimeData data;
    void Snapshot(RuntimeData& out) {
        std::lock_guard<std::mutex> lk(mtx);
        out = data;
    }
};

// ------------------------------------------------------------------ UI ids
enum UiId {
    ID_NONE = 0,
    ID_NAV_LAUNCH = 100,
    ID_NAV_SETTINGS,
    ID_NAV_ABOUT,
    ID_BTN_MIN,
    ID_BTN_CLOSE,
    ID_BTN_RESCAN = 110,
    ID_BTN_LAUNCH,
    ID_BTN_FOLDER,
    ID_BTN_INSTALL,
    ID_BTN_BUY,
    ID_BTN_DOWNLOAD,
    ID_SRC_STEAM = 120,
    ID_SRC_EPIC,
    ID_SRC_ROCKSTAR,
    ID_BTN_SAVE = 130,
    ID_BTN_RESET,
    ID_BTN_BROWSE,
    ID_BTN_CLEAR_PATH,
    ID_BTN_ABOUT_BUY = 140,
    ID_BTN_ABOUT_DOWNLOAD,
    ID_BTN_OPEN_CONFIG,
    ID_IN_PATH = 200,
    ID_IN_ARGS
};

enum Page { PAGE_LAUNCH = 0, PAGE_SETTINGS = 1, PAGE_ABOUT = 2 };

inline bool IsInputId(int id) { return id == ID_IN_PATH || id == ID_IN_ARGS; }

struct AppState {
    float winW = WIN_W;
    float winH = WIN_H;
    float dpiScale = 1.0f;
    double now = 0.0;
    double dt = 0.016;
    float mouseX = -10000.0f;
    float mouseY = -10000.0f;
    bool mouseDown = false;

    int page = PAGE_LAUNCH;
    int prevPage = PAGE_LAUNCH;
    float pageT = 1.0f;

    int focus = 0;
    int caret = 0;

    RuntimeData rt;
    Config cfg;
    std::wstring configPath;
    std::wstring exeDir;

    // settings drafts
    std::wstring pathInput;
    std::wstring argsInput;
    float savedFlash = 0.0f;

    bool gameRunning = false;
    bool firstScanDone = false;
};

namespace ui {

// One-time initialization of fonts. Fonts intentionally live until process exit.
void InitFonts();

// Draws the whole window in logical coordinates (0..1120, 0..720).
void Render(Gdiplus::Graphics& g, AppState& app);

// Returns the hit id under logical point, or ID_NONE.
int HitTest(float x, float y);

void FocusInput(AppState& app, int id);
void ClearFocus(AppState& app);
bool HasFocus(const AppState& app);
int FocusedId(const AppState& app);
void FocusNext(AppState& app, bool shift);
void OnChar(AppState& app, wchar_t ch);
void OnKeyDown(AppState& app, WPARAM key);

} // namespace ui
