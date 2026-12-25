#include "app.h"
#include "brand.h"
#include "ui_internal.h"
#include "detect.h"
#include "config.h"
#include "util.h"

#include <windows.h>
#include <windowsx.h>
#include <gdiplus.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <shlobj.h>
#include <objbase.h>
#include <dwmapi.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <functional>
#include <string>
#include <thread>
#include <vector>

namespace {

const int kIconResId = 101;
const wchar_t* kWndClass = L"GtaVLauncherWnd";
const wchar_t* kAppTitle = L"GTA V Launcher";
const wchar_t* kUrlBuy = L"https://steambalance.cc/";
const wchar_t* kUrlDownload = L"https://gofrag.ru/eksheny/gta-5";
const UINT WM_APP_RUNTIME = WM_APP + 1;
const UINT WM_APP_START = WM_APP + 2;
const UINT_PTR kTimerId = 1;

struct Runtime {
    HINSTANCE inst = nullptr;
    HWND hwnd = nullptr;
    AppState app;
    RuntimeShared shared;
    std::thread worker;
    std::atomic<bool> abortFlag{false};
    std::atomic<bool> workerDone{true};
    bool closing = false;

    LARGE_INTEGER freq{};
    LARGE_INTEGER startCounter{};
    LARGE_INTEGER lastCounter{};
    double lastGamePoll = -100.0;

    HBITMAP backBuf = nullptr;
    int backW = 0;
    int backH = 0;

    HCURSOR curArrow = nullptr;
    HCURSOR curHand = nullptr;
    HCURSOR curIBeam = nullptr;
    bool trackingMouse = false;
    ULONG_PTR gdiplusToken = 0;
};

Runtime R;

bool WorkerBusy() { return R.worker.joinable() && !R.workerDone.load(); }

void RefreshRt() { R.shared.Snapshot(R.app.rt); }

void TrimLogs(std::vector<LogEntry>& logs) {
    const size_t kMax = 80;
    if (logs.size() > kMax) logs.erase(logs.begin(), logs.begin() + (logs.size() - kMax));
}

// Worker-side log callback: updates shared data and wakes the UI thread.
void WorkerLog(const std::wstring& text, int level) {
    {
        std::lock_guard<std::mutex> lk(R.shared.mtx);
        auto& logs = R.shared.data.logs;
        logs.push_back({text, level});
        TrimLogs(logs);
    }
    if (R.hwnd) PostMessageW(R.hwnd, WM_APP_RUNTIME, 0, 0);
}

// UI-side log: updates immediately without waiting for a paint/message cycle.
void LocalLog(const std::wstring& text, int level) {
    {
        std::lock_guard<std::mutex> lk(R.shared.mtx);
        auto& logs = R.shared.data.logs;
        logs.push_back({text, level});
        TrimLogs(logs);
    }
    RefreshRt();
}

void BeginWorker(const std::function<void()>& work) {
    if (R.worker.joinable()) {
        if (R.workerDone.load()) R.worker.join();
        else return;
    }
    R.abortFlag.store(false);
    R.workerDone.store(false);
    R.worker = std::thread([work]() {
        work();
        R.workerDone.store(true);
        if (R.hwnd) PostMessageW(R.hwnd, WM_APP_RUNTIME, 0, 0);
    });
}

void StopWorkerNow() {
    if (R.worker.joinable()) {
        R.abortFlag.store(true);
        R.worker.join();
        R.workerDone.store(true);
    }
}

// ------------------------------------------------------------------ actions
void StartScan() {
    if (WorkerBusy()) return;
    if (R.worker.joinable()) R.worker.join();

    {
        std::lock_guard<std::mutex> lk(R.shared.mtx);
        RuntimeData& d = R.shared.data;
        d.busy = true;
        d.state = 1;
        d.title = L"Сканируем компьютер…";
        d.sub = L"Проверяем Steam, Epic Games и Rockstar Games";
        d.progress = 0.0f;
        d.detection = Detection{};
        d.logs.clear();
        d.logs.push_back({L"Сканирование компьютера…", 0});
    }
    RefreshRt();

    Config cfg = R.app.cfg;
    auto cancelled = []() { return R.abortFlag.load(); };
    auto progress = [](const std::wstring& s, float p) {
        {
            std::lock_guard<std::mutex> lk(R.shared.mtx);
            RuntimeData& d = R.shared.data;
            d.progress = p;
            if (!s.empty()) d.sub = s;
        }
        if (R.hwnd) PostMessageW(R.hwnd, WM_APP_RUNTIME, 0, 0);
    };

    BeginWorker([cfg, cancelled, progress]() {
        Detection det = detect::ScanAll(cfg, WorkerLog, progress, cancelled);
        bool aborted = cancelled();
        {
            std::lock_guard<std::mutex> lk(R.shared.mtx);
            RuntimeData& d = R.shared.data;
            if (aborted) {
                d.logs.push_back({L"Сканирование отменено", 3});
            } else {
                d.detection = det;
                if (det.best.found) {
                    d.logs.push_back({L"GTA 5 найдена: " + det.best.installPath, 1});
                } else {
                    int idx = detect::SourceIndexForInstall(det);
                    if (idx >= 0) {
                        d.logs.push_back({L"GTA 5 не установлена, но найден лаунчер " + det.sources[idx].name +
                                          L". Можно установить игру.", 3});
                    } else {
                        d.logs.push_back({L"GTA 5 не найдена. Проверьте Настройки или воспользуйтесь ссылками.", 3});
                    }
                }
            }
            TrimLogs(d.logs);
            d.busy = false;
            d.state = 0;
            d.title.clear();
            d.sub.clear();
            d.progress = 0.0f;
        }
        if (R.hwnd) PostMessageW(R.hwnd, WM_APP_RUNTIME, 0, 0);
    });
}

void StartLaunchBest() {
    if (WorkerBusy()) return;
    RuntimeData cur;
    R.shared.Snapshot(cur);
    if (!cur.detection.best.found) return;
    GameInstall best = cur.detection.best;
    std::wstring args = util::Trim(R.app.cfg.args);

    {
        std::lock_guard<std::mutex> lk(R.shared.mtx);
        RuntimeData& d = R.shared.data;
        d.busy = true;
        d.state = 2;
        d.title = L"Запуск GTA 5…";
        d.sub = L"Передаём эстафету " + (best.sourceName.empty() ? std::wstring(L"лаунчеру") : best.sourceName) +
                L" — окно игры может появиться через несколько секунд.";
        d.progress = -1.0f;
        d.logs.push_back({L"Запуск GTA 5" + (args.empty() ? std::wstring(L"…") : L" с аргументами: " + args), 0});
        TrimLogs(d.logs);
    }
    RefreshRt();

    BeginWorker([best, args]() {
        std::wstring err;
        bool ok = detect::LaunchInstall(best, args, err);
        {
            std::lock_guard<std::mutex> lk(R.shared.mtx);
            RuntimeData& d = R.shared.data;
            d.busy = false;
            d.progress = 0.0f;
            if (ok) {
                d.state = 4;
                d.title = L"GTA 5 запущена";
                d.sub = L"Игра запускается — окно может появиться через несколько секунд.";
                d.logs.push_back({L"GTA 5 запущена", 1});
            } else {
                d.state = 3;
                d.title = L"Не удалось запустить игру";
                d.sub = err.empty() ? L"Неизвестная ошибка запуска." : err;
                d.logs.push_back({d.sub, 2});
            }
            TrimLogs(d.logs);
        }
        if (R.hwnd) PostMessageW(R.hwnd, WM_APP_RUNTIME, 0, 0);
    });
}

void StartLaunchSource(int idx) {
    if (WorkerBusy() || idx < 0 || idx > 2) return;
    RuntimeData cur;
    R.shared.Snapshot(cur);
    SourceInfo s = cur.detection.sources[idx];
    if (s.state != SourceState::Installed) return;
    std::wstring args = util::Trim(R.app.cfg.args);

    {
        std::lock_guard<std::mutex> lk(R.shared.mtx);
        RuntimeData& d = R.shared.data;
        d.busy = true;
        d.state = 2;
        d.title = L"Запуск GTA 5…";
        d.sub = L"Запускаем игру через " + s.name + L" — окно может появиться через несколько секунд.";
        d.progress = -1.0f;
        d.logs.push_back({L"Запуск GTA 5 через " + s.name + L"…", 0});
        TrimLogs(d.logs);
    }
    RefreshRt();

    BeginWorker([s, args]() {
        std::wstring err;
        bool ok = detect::LaunchSource(s, args, err);
        {
            std::lock_guard<std::mutex> lk(R.shared.mtx);
            RuntimeData& d = R.shared.data;
            d.busy = false;
            d.progress = 0.0f;
            if (ok) {
                d.state = 4;
                d.title = L"GTA 5 запущена";
                d.sub = L"Игра запускается через " + s.name + L" — окно может появиться через несколько секунд.";
                d.logs.push_back({L"GTA 5 запущена через " + s.name, 1});
            } else {
                d.state = 3;
                d.title = L"Не удалось запустить игру";
                d.sub = err.empty() ? L"Неизвестная ошибка запуска." : err;
                d.logs.push_back({d.sub, 2});
            }
            TrimLogs(d.logs);
        }
        if (R.hwnd) PostMessageW(R.hwnd, WM_APP_RUNTIME, 0, 0);
    });
}

void StartInstall(int idx) {
    if (WorkerBusy() || idx < 0 || idx > 2) return;
    RuntimeData cur;
    R.shared.Snapshot(cur);
    SourceInfo s = cur.detection.sources[idx];
    if (!s.launcherFound) return;

    {
        std::lock_guard<std::mutex> lk(R.shared.mtx);
        RuntimeData& d = R.shared.data;
        d.busy = true;
        d.state = 2;
        d.title = L"Подготовка установки…";
        d.sub = L"Открываем " + s.name + L" — подтвердите установку в окне лаунчера.";
        d.progress = -1.0f;
        d.logs.push_back({L"Открываем установку GTA 5 через " + s.name + L"…", 0});
        TrimLogs(d.logs);
    }
    RefreshRt();

    BeginWorker([s]() {
        std::wstring err;
        bool ok = detect::InstallSource(s, err);
        {
            std::lock_guard<std::mutex> lk(R.shared.mtx);
            RuntimeData& d = R.shared.data;
            d.busy = false;
            d.progress = 0.0f;
            if (ok) {
                d.state = 4;
                d.title = L"Установка запущена";
                d.sub = L"Продолжите установку в окне " + s.name + L". После установки нажмите «Обновить» на главной.";
                d.logs.push_back({L"Открыто окно установки " + s.name, 1});
            } else {
                d.state = 3;
                d.title = L"Не удалось запустить установку";
                d.sub = err.empty() ? L"Неизвестная ошибка." : err;
                d.logs.push_back({d.sub, 2});
            }
            TrimLogs(d.logs);
        }
        if (R.hwnd) PostMessageW(R.hwnd, WM_APP_RUNTIME, 0, 0);
    });
}

void OpenLink(const std::wstring& url) {
    std::wstring err;
    if (detect::OpenUrl(url, err)) {
        LocalLog(L"Ссылка открыта в браузере: " + url, 0);
    } else {
        LocalLog(err, 2);
    }
}

void OpenFolderAction(const std::wstring& path) {
    std::wstring err;
    if (!detect::OpenFolder(path, err)) LocalLog(err, 2);
}

void SwitchPage(int page) {
    if (page == R.app.page) return;
    R.app.prevPage = R.app.page;
    R.app.page = page;
    R.app.pageT = 0.0f;
    if (page != PAGE_SETTINGS) ui::ClearFocus(R.app);
}

void DoSave() {
    Config c;
    c.manualPath = util::Trim(R.app.pathInput);
    c.args = util::Trim(R.app.argsInput);
    bool changed = c.manualPath != R.app.cfg.manualPath || c.args != R.app.cfg.args;
    R.app.cfg = c;
    R.app.pathInput = c.manualPath;
    R.app.argsInput = c.args;
    if (R.app.focus == ID_IN_PATH) R.app.caret = (int)c.manualPath.size();
    if (R.app.focus == ID_IN_ARGS) R.app.caret = (int)c.args.size();

    bool ok = cfg::Save(R.app.configPath, c);
    R.app.savedFlash = ok ? 1.2f : 0.0f;
    if (!ok) {
        LocalLog(L"Не удалось сохранить файл настроек: " + R.app.configPath, 2);
        return;
    }
    LocalLog(L"Настройки сохранены", 1);

    if (changed) {
        if (WorkerBusy()) {
            if (R.app.rt.state == 1) {
                StopWorkerNow();
                StartScan();
            } else {
                LocalLog(L"Изменения будут применены при следующем сканировании", 3);
            }
        } else {
            StartScan();
        }
    }
}

void DoReset() {
    Config c;
    bool changed = !R.app.cfg.manualPath.empty() || !R.app.cfg.args.empty() || !R.app.pathInput.empty() || !R.app.argsInput.empty();
    R.app.cfg = c;
    R.app.pathInput.clear();
    R.app.argsInput.clear();
    ui::ClearFocus(R.app);
    bool ok = cfg::Save(R.app.configPath, c);
    R.app.savedFlash = ok ? 1.2f : 0.0f;
    if (!ok) {
        LocalLog(L"Не удалось сохранить файл настроек: " + R.app.configPath, 2);
        return;
    }
    LocalLog(L"Настройки сброшены", 3);
    if (changed) {
        if (WorkerBusy()) {
            if (R.app.rt.state == 1) {
                StopWorkerNow();
                StartScan();
            } else {
                LocalLog(L"Изменения будут применены при следующем сканировании", 3);
            }
        } else {
            StartScan();
        }
    }
}

void BrowseFolder() {
    IFileOpenDialog* dlg = nullptr;
    HRESULT hr = CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_IFileOpenDialog, (void**)&dlg);
    if (FAILED(hr) || !dlg) {
        LocalLog(L"Не удалось открыть диалог выбора папки", 2);
        return;
    }
    DWORD opts = 0;
    if (SUCCEEDED(dlg->GetOptions(&opts))) {
        dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    }
    dlg->SetTitle(L"Выберите папку с GTA 5");
    if (SUCCEEDED(dlg->Show(R.hwnd))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dlg->GetResult(&item)) && item) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                R.app.pathInput = path;
                CoTaskMemFree(path);
                ui::FocusInput(R.app, ID_IN_PATH);
            }
            item->Release();
        }
    }
    dlg->Release();
}

void OnClick(int hit) {
    switch (hit) {
        case ID_BTN_MIN:
            ShowWindow(R.hwnd, SW_MINIMIZE);
            break;
        case ID_BTN_CLOSE:
            PostMessageW(R.hwnd, WM_CLOSE, 0, 0);
            break;
        case ID_NAV_LAUNCH:
            SwitchPage(PAGE_LAUNCH);
            break;
        case ID_NAV_SETTINGS:
            SwitchPage(PAGE_SETTINGS);
            break;
        case ID_NAV_ABOUT:
            SwitchPage(PAGE_ABOUT);
            break;
        case ID_BTN_RESCAN:
            if (!WorkerBusy()) StartScan();
            break;
        case ID_BTN_LAUNCH:
            StartLaunchBest();
            break;
        case ID_BTN_FOLDER: {
            RuntimeData cur;
            R.shared.Snapshot(cur);
            if (cur.detection.best.found) OpenFolderAction(cur.detection.best.installPath);
            break;
        }
        case ID_BTN_INSTALL: {
            RuntimeData cur;
            R.shared.Snapshot(cur);
            int idx = detect::SourceIndexForInstall(cur.detection);
            if (idx >= 0) StartInstall(idx);
            break;
        }
        case ID_BTN_BUY:
        case ID_BTN_ABOUT_BUY:
            OpenLink(kUrlBuy);
            break;
        case ID_BTN_DOWNLOAD:
        case ID_BTN_ABOUT_DOWNLOAD:
            OpenLink(kUrlDownload);
            break;
        case ID_SRC_STEAM:
        case ID_SRC_EPIC:
        case ID_SRC_ROCKSTAR: {
            int idx = hit - ID_SRC_STEAM;
            RuntimeData cur;
            R.shared.Snapshot(cur);
            if (cur.busy) break;
            const SourceInfo& s = cur.detection.sources[idx];
            if (s.state == SourceState::Installed) StartLaunchSource(idx);
            else if (s.state == SourceState::LauncherOnly && s.launcherFound) StartInstall(idx);
            break;
        }
        case ID_BTN_SAVE:
            DoSave();
            break;
        case ID_BTN_RESET:
            DoReset();
            break;
        case ID_BTN_BROWSE:
            BrowseFolder();
            break;
        case ID_BTN_CLEAR_PATH:
            R.app.pathInput.clear();
            ui::FocusInput(R.app, ID_IN_PATH);
            break;
        case ID_BTN_OPEN_CONFIG: {
            if (!util::FileExists(R.app.configPath)) cfg::Save(R.app.configPath, R.app.cfg);
            OpenFolderAction(R.app.configPath);
            break;
        }
        case ID_IN_PATH:
        case ID_IN_ARGS:
            ui::FocusInput(R.app, hit);
            break;
        default:
            break;
    }
}

void PasteClipboard() {
    if (!ui::HasFocus(R.app)) return;
    if (!OpenClipboard(R.hwnd)) return;
    HANDLE h = GetClipboardData(CF_UNICODETEXT);
    if (h) {
        const wchar_t* p = (const wchar_t*)GlobalLock(h);
        if (p) {
            bool pathMode = (ui::FocusedId(R.app) == ID_IN_PATH);
            for (const wchar_t* q = p; *q; ++q) {
                wchar_t ch = *q;
                if (ch == L'\r' || ch == L'\n' || ch == L'\t') {
                    if (pathMode) continue;
                    ch = L' ';
                }
                if (ch >= 32 && ch != 127) ui::OnChar(R.app, ch);
            }
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
}

// ------------------------------------------------------------------ window proc
LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_CREATE: {
            R.hwnd = hwnd;
            SetTimer(hwnd, kTimerId, 16, nullptr);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_TIMER: {
            if (wParam != kTimerId) break;
            LARGE_INTEGER c;
            QueryPerformanceCounter(&c);
            double t = (double)(c.QuadPart - R.startCounter.QuadPart) / (double)R.freq.QuadPart;
            double dt = t - R.app.now;
            if (dt < 0.0) dt = 0.0;
            if (dt > 0.1) dt = 0.1;
            R.app.dt = dt > 0.0005 ? dt : 0.0005;
            R.app.now = t;
            if (R.app.savedFlash > 0.0f) {
                R.app.savedFlash -= (float)dt;
                if (R.app.savedFlash < 0.0f) R.app.savedFlash = 0.0f;
            }
            if (t - R.lastGamePoll >= 1.0) {
                R.lastGamePoll = t;
                bool running = detect::IsGameRunning();
                if (running && !R.app.gameRunning) {
                    R.app.gameRunning = true;
                } else if (!running && R.app.gameRunning) {
                    R.app.gameRunning = false;
                    bool reset = false;
                    {
                        std::lock_guard<std::mutex> lk(R.shared.mtx);
                        RuntimeData& d = R.shared.data;
                        if (!d.busy && d.state == 4 && d.detection.best.found) {
                            d.state = 0;
                            d.title.clear();
                            d.sub.clear();
                            reset = true;
                        }
                    }
                    if (reset) RefreshRt();
                }
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_PAINT: {
            PAINTSTRUCT ps;
            HDC hdc = BeginPaint(hwnd, &ps);
            float scale = R.app.dpiScale > 0.1f ? R.app.dpiScale : 1.0f;
            int cw = (int)std::lround(WIN_W * scale);
            int ch = (int)std::lround(WIN_H * scale);
            if (!R.backBuf || R.backW != cw || R.backH != ch) {
                if (R.backBuf) DeleteObject(R.backBuf);
                HDC screen = GetDC(hwnd);
                R.backBuf = CreateCompatibleBitmap(screen, cw, ch);
                ReleaseDC(hwnd, screen);
                R.backW = cw;
                R.backH = ch;
            }
            HDC mem = CreateCompatibleDC(hdc);
            HGDIOBJ old = SelectObject(mem, R.backBuf);
            {
                Gdiplus::Graphics g(mem);
                g.ScaleTransform(scale, scale);
                ui::Render(g, R.app);
            }
            BitBlt(hdc, 0, 0, cw, ch, mem, 0, 0, SRCCOPY);
            SelectObject(mem, old);
            DeleteDC(mem);
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_LBUTTONDOWN: {
            float scale = R.app.dpiScale > 0.1f ? R.app.dpiScale : 1.0f;
            float lx = (float)GET_X_LPARAM(lParam) / scale;
            float ly = (float)GET_Y_LPARAM(lParam) / scale;
            R.app.mouseX = lx;
            R.app.mouseY = ly;
            R.app.mouseDown = true;
            int hit = ui::HitTest(lx, ly);
            if (hit != ID_NONE) {
                OnClick(hit);
            } else {
                ui::ClearFocus(R.app);
                if (ly < 46.0f) {
                    ReleaseCapture();
                    SendMessageW(hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
                    return 0;
                }
            }
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_LBUTTONUP:
            R.app.mouseDown = false;
            return 0;
        case WM_MOUSEMOVE: {
            float scale = R.app.dpiScale > 0.1f ? R.app.dpiScale : 1.0f;
            R.app.mouseX = (float)GET_X_LPARAM(lParam) / scale;
            R.app.mouseY = (float)GET_Y_LPARAM(lParam) / scale;
            if (!R.trackingMouse) {
                TRACKMOUSEEVENT tme{};
                tme.cbSize = sizeof(tme);
                tme.dwFlags = TME_LEAVE;
                tme.hwndTrack = hwnd;
                TrackMouseEvent(&tme);
                R.trackingMouse = true;
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            R.trackingMouse = false;
            R.app.mouseX = -10000.0f;
            R.app.mouseY = -10000.0f;
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_SETCURSOR: {
            if (LOWORD(lParam) == HTCLIENT) {
                int hit = ui::HitTest(R.app.mouseX, R.app.mouseY);
                HCURSOR cur = R.curArrow;
                if (IsInputId(hit)) cur = R.curIBeam;
                else if (hit != ID_NONE) cur = R.curHand;
                SetCursor(cur);
                return TRUE;
            }
            break;
        }
        case WM_CHAR: {
            if (ui::HasFocus(R.app)) {
                wchar_t ch = (wchar_t)wParam;
                if (ch >= 32 && ch != 127) {
                    ui::OnChar(R.app, ch);
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            }
            return 0;
        }
        case WM_KEYDOWN: {
            if (ui::HasFocus(R.app)) {
                bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                if (wParam == 'V' && ctrl) {
                    PasteClipboard();
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
                if (wParam == VK_TAB) {
                    bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                    ui::FocusNext(R.app, shift);
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
                if (wParam == VK_ESCAPE) {
                    ui::ClearFocus(R.app);
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
                ui::OnKeyDown(R.app, wParam);
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            break;
        }
        case WM_APP_RUNTIME: {
            RefreshRt();
            if (R.app.rt.detection.scanned) R.app.firstScanDone = true;
            if (R.worker.joinable() && R.workerDone.load()) R.worker.join();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_APP_START:
            StartScan();
            return 0;
        case WM_CLOSE: {
            if (R.closing) break;
            R.closing = true;
            R.abortFlag.store(true);
            KillTimer(hwnd, kTimerId);
            if (R.worker.joinable()) R.worker.join();
            DestroyWindow(hwnd);
            return 0;
        }
        case WM_DESTROY:
            KillTimer(hwnd, kTimerId);
            if (R.backBuf) {
                DeleteObject(R.backBuf);
                R.backBuf = nullptr;
                R.backW = R.backH = 0;
            }
            PostQuitMessage(0);
            return 0;
        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void EnableDpiAwareness() {
    HMODULE user32 = GetModuleHandleW(L"user32.dll");
    if (user32) {
        typedef BOOL(WINAPI * SetDpiCtxFn)(HANDLE);
        SetDpiCtxFn fn = (SetDpiCtxFn)GetProcAddress(user32, "SetProcessDpiAwarenessContext");
        if (fn && fn((HANDLE)(INT_PTR)-4)) return;  // PER_MONITOR_AWARE_V2
    }
    SetProcessDPIAware();
}

// ------------------------------------------------------------------ preview / screenshots
int GetEncoderClsid(const WCHAR* format, CLSID* pClsid) {
    UINT num = 0, size = 0;
    Gdiplus::GetImageEncodersSize(&num, &size);
    if (size == 0) return -1;
    std::vector<BYTE> buf(size);
    Gdiplus::ImageCodecInfo* info = (Gdiplus::ImageCodecInfo*)buf.data();
    Gdiplus::GetImageEncoders(num, size, info);
    for (UINT i = 0; i < num; ++i) {
        if (wcscmp(info[i].MimeType, format) == 0) {
            *pClsid = info[i].Clsid;
            return (int)i;
        }
    }
    return -1;
}

SourceInfo MockSteamInstalled() {
    SourceInfo s;
    s.id = L"steam";
    s.name = L"Steam";
    s.state = SourceState::Installed;
    s.launcherFound = true;
    s.launcherPath = L"C:\\Program Files (x86)\\Steam\\steam.exe";
    s.installPath = L"C:\\Program Files (x86)\\Steam\\steamapps\\common\\Grand Theft Auto V";
    s.exePath = s.installPath + L"\\GTA5.exe";
    s.launchUri = L"steam://rungameid/271590";
    s.installUri = L"steam://install/271590";
    s.appId = L"271590";
    return s;
}

SourceInfo MockSteamLauncherOnly() {
    SourceInfo s;
    s.id = L"steam";
    s.name = L"Steam";
    s.state = SourceState::LauncherOnly;
    s.launcherFound = true;
    s.launcherPath = L"C:\\Program Files (x86)\\Steam\\steam.exe";
    s.installUri = L"steam://install/271590";
    s.appId = L"271590";
    return s;
}

SourceInfo MockEpicLauncherOnly() {
    SourceInfo s;
    s.id = L"epic";
    s.name = L"Epic Games";
    s.state = SourceState::LauncherOnly;
    s.launcherFound = true;
    s.launcherPath = L"C:\\Program Files (x86)\\Epic Games\\Launcher\\Portal\\Binaries\\Win32\\EpicGamesLauncher.exe";
    s.installUri = L"com.epicgames.launcher://apps/9d2d0eb64d5c44529cece33fe2a46482?action=install";
    s.appId = L"9d2d0eb64d5c44529cece33fe2a46482";
    return s;
}

SourceInfo MockRockstarLauncherOnly() {
    SourceInfo s;
    s.id = L"rockstar";
    s.name = L"Rockstar Games";
    s.state = SourceState::LauncherOnly;
    s.launcherFound = true;
    s.launcherPath = L"C:\\Program Files\\Rockstar Games\\Launcher\\Launcher.exe";
    return s;
}

SourceInfo MockSourceNone(const wchar_t* id, const wchar_t* name) {
    SourceInfo s;
    s.id = id;
    s.name = name;
    s.state = SourceState::NotFound;
    return s;
}

void MockFoundSources(Detection& det) {
    det.scanned = true;
    det.sources[0] = MockSteamInstalled();
    det.sources[1] = MockEpicLauncherOnly();
    det.sources[2] = MockSourceNone(L"rockstar", L"Rockstar Games");
    det.best.found = true;
    det.best.sourceId = L"steam";
    det.best.sourceName = L"Steam";
    det.best.installPath = det.sources[0].installPath;
    det.best.exePath = det.sources[0].exePath;
    det.best.launchUri = det.sources[0].launchUri;
}

void MockLauncherSources(Detection& det) {
    det.scanned = true;
    det.sources[0] = MockSteamLauncherOnly();
    det.sources[1] = MockSourceNone(L"epic", L"Epic Games");
    det.sources[2] = MockRockstarLauncherOnly();
}

void MockFoundLogs(RuntimeData& d) {
    d.logs = {
        {L"Сканирование компьютера…", 0},
        {L"Steam: GTA 5 установлена — C:\\Program Files (x86)\\Steam\\steamapps\\common\\Grand Theft Auto V", 1},
        {L"Epic Games: лаунчер найден, GTA 5 не установлена", 3},
        {L"Rockstar Games: не обнаружен", 0},
        {L"Выбран источник: Steam", 1},
        {L"GTA 5 найдена: C:\\Program Files (x86)\\Steam\\steamapps\\common\\Grand Theft Auto V", 1},
    };
}

void BuildMock(AppState& app, const std::wstring& scene) {
    app.configPath = cfg::DefaultPath();
    app.exeDir = util::ExeDir();
    app.pageT = 1.0f;
    app.now = 1.35;
    app.dt = 0.016f;
    RuntimeData& d = app.rt;
    d.state = 0;

    if (scene == L"found" || scene == L"running" || scene == L"launching" || scene == L"error") {
        MockFoundSources(d.detection);
        MockFoundLogs(d);
        if (scene == L"running") {
            app.gameRunning = true;
            d.state = 4;
            d.title = L"GTA 5 запущена";
            d.sub = L"Игра запускается — окно может появиться через несколько секунд.";
            d.logs.push_back({L"Запуск GTA 5…", 0});
            d.logs.push_back({L"GTA 5 запущена", 1});
        } else if (scene == L"launching") {
            d.busy = true;
            d.state = 2;
            d.progress = -1.0f;
            d.title = L"Запуск GTA 5…";
            d.sub = L"Передаём эстафету Steam — окно игры может появиться через несколько секунд.";
            d.logs.push_back({L"Запуск GTA 5…", 0});
        } else if (scene == L"error") {
            d.state = 3;
            d.title = L"Не удалось запустить игру";
            d.sub = L"Не удалось открыть «C:\\Program Files (x86)\\Steam\\steamapps\\common\\Grand Theft Auto V\\GTA5.exe»: доступ запрещён.";
            d.logs.push_back({d.sub, 2});
        }
    } else if (scene == L"launcher") {
        MockLauncherSources(d.detection);
        d.logs = {
            {L"Сканирование компьютера…", 0},
            {L"Steam: лаунчер найден, GTA 5 не установлена", 3},
            {L"Epic Games: не обнаружен", 0},
            {L"Rockstar Games: лаунчер найден, GTA 5 не установлена", 3},
            {L"GTA 5 не установлена, но найден лаунчер Steam. Можно установить игру.", 3},
        };
    } else if (scene == L"installing") {
        MockLauncherSources(d.detection);
        d.busy = true;
        d.state = 2;
        d.progress = -1.0f;
        d.title = L"Подготовка установки…";
        d.sub = L"Открываем Steam — подтвердите установку в окне лаунчера.";
        d.logs = {
            {L"Сканирование компьютера…", 0},
            {L"Steam: лаунчер найден, GTA 5 не установлена", 3},
            {L"Rockstar Games: лаунчер найден, GTA 5 не установлена", 3},
            {L"GTA 5 не установлена, но найден лаунчер Steam. Можно установить игру.", 3},
            {L"Открываем установку GTA 5 через Steam…", 0},
        };
    } else if (scene == L"none") {
        d.detection.scanned = true;
        d.detection.sources[0] = MockSourceNone(L"steam", L"Steam");
        d.detection.sources[1] = MockSourceNone(L"epic", L"Epic Games");
        d.detection.sources[2] = MockSourceNone(L"rockstar", L"Rockstar Games");
        d.logs = {
            {L"Сканирование компьютера…", 0},
            {L"Steam: не обнаружен", 0},
            {L"Epic Games: не обнаружен", 0},
            {L"Rockstar Games: не обнаружен", 0},
            {L"Игра не найдена в лаунчерах — сканируем диски…", 0},
            {L"GTA 5 не найдена. Проверьте Настройки или воспользуйтесь ссылками.", 3},
        };
    } else if (scene == L"scan") {
        d.busy = true;
        d.state = 1;
        d.progress = 0.42f;
        d.title = L"Сканируем компьютер…";
        d.sub = L"Проверяем Epic Games…";
        d.detection.sources[0].id = L"steam";
        d.detection.sources[0].name = L"Steam";
        d.detection.sources[1].id = L"epic";
        d.detection.sources[1].name = L"Epic Games";
        d.detection.sources[2].id = L"rockstar";
        d.detection.sources[2].name = L"Rockstar Games";
        d.logs = {
            {L"Сканирование компьютера…", 0},
            {L"Проверяем Steam, Epic Games и Rockstar Games", 0},
            {L"Steam: GTA 5 установлена — C:\\Program Files (x86)\\Steam\\steamapps\\common\\Grand Theft Auto V", 1},
        };
    } else if (scene == L"settings" || scene == L"saved") {
        app.page = PAGE_SETTINGS;
        app.argsInput = L"-fullscreen -noBlockOnFocus";
        app.cfg.args = app.argsInput;
        app.savedFlash = scene == L"saved" ? 0.95f : 0.0f;
        MockFoundSources(d.detection);
        MockFoundLogs(d);
    } else if (scene == L"about") {
        app.page = PAGE_ABOUT;
        MockFoundSources(d.detection);
        MockFoundLogs(d);
    } else if (scene == L"settings_path") {
        app.page = PAGE_SETTINGS;
        app.pathInput = L"C:\\Games\\Grand Theft Auto V";
        app.argsInput = L"-fullscreen -noBlockOnFocus";
        MockFoundSources(d.detection);
    } else {
        // default: found
        MockFoundSources(d.detection);
        MockFoundLogs(d);
    }
}

int RunPreview(const std::wstring& outPng, const std::wstring& scene, float scale) {
    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token = 0;
    if (Gdiplus::GdiplusStartup(&token, &input, nullptr) != Gdiplus::Ok) {
        fwprintf(stderr, L"GDI+ startup failed\n");
        return 2;
    }
    ui::InitFonts();

    static AppState app;
    app.winW = WIN_W;
    app.winH = WIN_H;
    app.dpiScale = scale > 0.25f && scale <= 4.0f ? scale : 1.0f;
    BuildMock(app, scene);

    int pw = (int)std::lround(WIN_W * app.dpiScale);
    int ph = (int)std::lround(WIN_H * app.dpiScale);
    Gdiplus::Bitmap bmp(pw, ph, PixelFormat32bppPARGB);

    LARGE_INTEGER freq, t0, t1;
    QueryPerformanceFrequency(&freq);

    // warm-up render (initialises cached background and fonts)
    {
        Gdiplus::Graphics g(&bmp);
        g.ScaleTransform(app.dpiScale, app.dpiScale);
        ui::Render(g, app);
    }

    QueryPerformanceCounter(&t0);
    {
        Gdiplus::Graphics g(&bmp);
        g.ScaleTransform(app.dpiScale, app.dpiScale);
        ui::Render(g, app);
    }
    QueryPerformanceCounter(&t1);
    double ms = (double)(t1.QuadPart - t0.QuadPart) * 1000.0 / (double)freq.QuadPart;

    CLSID pngClsid{};
    if (GetEncoderClsid(L"image/png", &pngClsid) < 0) {
        fwprintf(stderr, L"PNG encoder not found\n");
        return 3;
    }
    Gdiplus::Status st = bmp.Save(outPng.c_str(), &pngClsid, nullptr);
    if (st != Gdiplus::Ok) {
        fwprintf(stderr, L"Failed to save %ls (status %d)\n", outPng.c_str(), (int)st);
        return 4;
    }

    wchar_t report[1024];
    swprintf(report, 1024, L"scene=%ls\nwidth=1120\nheight=720\nscale=%.3f\nrender_ms=%.3f\n", scene.c_str(), app.dpiScale, ms);
    util::WriteTextFileUtf8(outPng + L".txt", util::WideToUtf8(report));

    // Intentionally no GdiplusShutdown: fonts and the background cache are static
    // GDI+ objects that live until process exit (the OS reclaims everything).
    (void)token;
    return 0;
}

int RunGui(HINSTANCE hInst, int nCmdShow) {
    EnableDpiAwareness();
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);

    Gdiplus::GdiplusStartupInput gdipInput;
    if (Gdiplus::GdiplusStartup(&R.gdiplusToken, &gdipInput, nullptr) != Gdiplus::Ok) return 1;
    ui::InitFonts();

    R.inst = hInst;
    R.app.configPath = cfg::DefaultPath();
    R.app.exeDir = util::ExeDir();
    R.app.cfg = cfg::Load(R.app.configPath);
    R.app.pathInput = R.app.cfg.manualPath;
    R.app.argsInput = R.app.cfg.args;

    R.curArrow = LoadCursorW(nullptr, IDC_ARROW);
    R.curHand = LoadCursorW(nullptr, IDC_HAND);
    R.curIBeam = LoadCursorW(nullptr, IDC_IBEAM);

    // DPI & work area
    int dpi = 96;
    {
        HDC sdc = GetDC(nullptr);
        if (sdc) {
            dpi = GetDeviceCaps(sdc, LOGPIXELSX);
            ReleaseDC(nullptr, sdc);
        }
    }
    RECT wa{0, 0, 1920, 1080};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    float scale = (float)dpi / 96.0f;
    float maxW = (float)(wa.right - wa.left - 32) / WIN_W;
    float maxH = (float)(wa.bottom - wa.top - 48) / WIN_H;
    scale = std::min(scale, std::min(maxW, maxH));
    scale = std::max(0.75f, scale);
    R.app.dpiScale = scale;
    int cw = (int)std::lround(WIN_W * scale);
    int ch = (int)std::lround(WIN_H * scale);

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hIcon = LoadIconW(hInst, MAKEINTRESOURCEW(kIconResId));
    wc.hIconSm = (HICON)LoadImageW(hInst, MAKEINTRESOURCEW(kIconResId), IMAGE_ICON, GetSystemMetrics(SM_CXSMICON),
                                   GetSystemMetrics(SM_CYSMICON), 0);
    if (!wc.hIcon) wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
    if (!wc.hIconSm) wc.hIconSm = LoadIconW(nullptr, IDI_APPLICATION);
    wc.hCursor = R.curArrow;
    wc.hbrBackground = nullptr;
    wc.lpszClassName = kWndClass;
    if (!RegisterClassExW(&wc)) {
        CoUninitialize();
        return 1;
    }

    int x = wa.left + ((wa.right - wa.left) - cw) / 2;
    int y = wa.top + ((wa.bottom - wa.top) - ch) / 2;
    DWORD style = WS_POPUP | WS_MINIMIZEBOX | WS_SYSMENU;
    HWND hwnd = CreateWindowExW(WS_EX_APPWINDOW, kWndClass, kAppTitle, style, x, y, cw, ch, nullptr, nullptr, hInst, nullptr);
    if (!hwnd) {
        CoUninitialize();
        return 1;
    }

    BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd, 20, &dark, sizeof(dark));
    DWORD cornerPref = 2;  // DWMWCP_ROUND
    HRESULT cornerHr = DwmSetWindowAttribute(hwnd, 33, &cornerPref, sizeof(cornerPref));
    if (FAILED(cornerHr)) {
        // Windows 10 fallback: round the window region manually.
        int d = (int)std::lround(28.0f * scale);
        HRGN rgn = CreateRoundRectRgn(0, 0, cw + 1, ch + 1, d, d);
        if (rgn) SetWindowRgn(hwnd, rgn, TRUE);
    }

    QueryPerformanceFrequency(&R.freq);
    QueryPerformanceCounter(&R.startCounter);
    R.lastCounter = R.startCounter;
    R.app.now = 0.0;
    R.lastGamePoll = -100.0;

    ShowWindow(hwnd, nCmdShow == SW_HIDE ? SW_SHOWNORMAL : nCmdShow);
    UpdateWindow(hwnd);
    PostMessageW(hwnd, WM_APP_START, 0, 0);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (R.worker.joinable()) R.worker.join();
    if (R.backBuf) {
        DeleteObject(R.backBuf);
        R.backBuf = nullptr;
    }
    // Static GDI+ fonts/cache stay alive until process exit, so GdiplusShutdown is intentionally skipped.
    CoUninitialize();
    return (int)msg.wParam;
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int nCmdShow) {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::wstring shotPath, scene, scaleArg;
    bool preview = false;
    for (int i = 1; i < argc; ++i) {
        std::wstring a = argv[i];
        if (a == L"--shot" && i + 1 < argc) {
            shotPath = argv[++i];
            preview = true;
        } else if (a == L"--scene" && i + 1 < argc) {
            scene = argv[++i];
        } else if (a == L"--scale" && i + 1 < argc) {
            scaleArg = argv[++i];
        }
    }
    if (argv) LocalFree(argv);

    if (preview) {
        if (scene.empty()) scene = L"found";
        float scale = scaleArg.empty() ? 1.0f : (float)_wtof(scaleArg.c_str());
        if (scale <= 0.25f || scale > 4.0f) scale = 1.0f;
        return RunPreview(shotPath, scene, scale);
    }
    return RunGui(hInst, nCmdShow);
}
