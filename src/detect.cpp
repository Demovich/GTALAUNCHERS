#include "detect.h"
#include "util.h"
#include <tlhelp32.h>
#include <shellapi.h>
#include <algorithm>
#include <initializer_list>
#include <vector>

namespace detect {
namespace {

const HKEY kHKCU = HKEY_CURRENT_USER;
const HKEY kHKLM = HKEY_LOCAL_MACHINE;

// ------------------------------------------------------------------ small helpers
std::wstring Env(const wchar_t* name) {
    wchar_t buf[2048];
    DWORD n = GetEnvironmentVariableW(name, buf, 2048);
    return n > 0 && n < 2048 ? std::wstring(buf, n) : L"";
}

std::wstring Expand(const std::wstring& s) {
    if (s.empty()) return s;
    DWORD n = ExpandEnvironmentStringsW(s.c_str(), nullptr, 0);
    if (n == 0) return s;
    std::wstring out(n, L'\0');
    DWORD w = ExpandEnvironmentStringsW(s.c_str(), out.data(), n);
    if (w == 0 || w > n) return s;
    out.resize(w - 1);
    return out;
}

std::wstring CleanPath(const std::wstring& in) {
    std::wstring p = util::Trim(in);
    if (p.size() >= 2 && p.front() == L'"' && p.back() == L'"') p = p.substr(1, p.size() - 2);
    p = Expand(p);
    return util::NormalizeSlashes(p);
}

bool RegStr(HKEY root, const wchar_t* sub, const wchar_t* name, std::wstring& out) {
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, sub, 0, KEY_READ, &key) != ERROR_SUCCESS) return false;
    wchar_t buf[4096];
    DWORD size = sizeof(buf);
    DWORD type = 0;
    LONG r = RegQueryValueExW(key, name, nullptr, &type, (LPBYTE)buf, &size);
    RegCloseKey(key);
    if (r != ERROR_SUCCESS || (type != REG_SZ && type != REG_EXPAND_SZ) || size < 2) return false;
    buf[(size / sizeof(wchar_t)) - 1 < 4095 ? (size / sizeof(wchar_t)) - 1 : 4095] = 0;
    out = CleanPath(buf);
    return !out.empty();
}

std::wstring RegFirst(HKEY root, const wchar_t* sub, std::initializer_list<const wchar_t*> names) {
    for (const wchar_t* n : names) {
        std::wstring v;
        if (RegStr(root, sub, n, v)) return v;
    }
    return L"";
}

std::vector<std::wstring> RegSubKeys(HKEY root, const wchar_t* sub) {
    std::vector<std::wstring> keys;
    HKEY key = nullptr;
    if (RegOpenKeyExW(root, sub, 0, KEY_READ, &key) != ERROR_SUCCESS) return keys;
    for (DWORD i = 0;; ++i) {
        wchar_t name[512];
        DWORD len = 512;
        LONG r = RegEnumKeyExW(key, i, name, &len, nullptr, nullptr, nullptr, nullptr);
        if (r == ERROR_NO_MORE_ITEMS) break;
        if (r == ERROR_SUCCESS) keys.emplace_back(name, len);
    }
    RegCloseKey(key);
    return keys;
}

bool ReadTextAuto(const std::wstring& path, std::wstring& out) {
    std::string bytes;
    if (!util::ReadTextFileUtf8(path, bytes)) return false;
    if (bytes.empty()) { out.clear(); return true; }
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, bytes.data(), (int)bytes.size(), nullptr, 0);
    UINT cp = n > 0 ? CP_UTF8 : CP_ACP;
    if (n <= 0) n = MultiByteToWideChar(cp, 0, bytes.data(), (int)bytes.size(), nullptr, 0);
    if (n <= 0) return false;
    out.resize((size_t)n);
    MultiByteToWideChar(cp, 0, bytes.data(), (int)bytes.size(), out.data(), n);
    return true;
}

std::vector<std::wstring> ListDirs(const std::wstring& dir) {
    std::vector<std::wstring> res;
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(util::JoinPath(dir, L"*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return res;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) continue;
        if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
        res.emplace_back(fd.cFileName);
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return res;
}

std::vector<std::wstring> FixedDriveRoots() {
    std::vector<std::wstring> roots;
    wchar_t buf[512];
    DWORD n = GetLogicalDriveStringsW(511, buf);
    for (wchar_t* p = buf; n > 0 && *p; p += wcslen(p) + 1) {
        if (GetDriveTypeW(p) == DRIVE_FIXED) roots.emplace_back(p);
    }
    return roots;
}

std::wstring FindCaseFile(const std::wstring& dir, const std::wstring& name) {
    std::wstring direct = util::JoinPath(dir, name);
    if (util::FileExists(direct)) return direct;
    // Windows is case-insensitive, but keep a fallback for unusual filesystems.
    std::wstring want = util::Lower(name);
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(util::JoinPath(dir, L"*").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return L"";
    std::wstring found;
    do {
        if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && util::Lower(fd.cFileName) == want) {
            found = util::JoinPath(dir, fd.cFileName);
            break;
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return found;
}

// ------------------------------------------------------------------ exe lookup
const wchar_t* kGameExes[] = {L"GTA5.exe", L"GTA5_Enhanced.exe", L"GTA5_BE.exe", L"PlayGTAV.exe", L"GTAV.exe"};
const wchar_t* kRockstarExes[] = {L"PlayGTAV.exe", L"GTA5.exe", L"GTA5_Enhanced.exe", L"GTAV.exe"};

bool IsGameExeName(const std::wstring& name) {
    std::wstring low = util::Lower(name);
    for (const wchar_t* n : kGameExes)
        if (low == util::Lower(n)) return true;
    return false;
}

std::wstring FindExeWithOrder(const std::wstring& input, const wchar_t* const* names, size_t count) {
    std::wstring p = CleanPath(input);
    if (p.empty()) return L"";
    if (util::FileExists(p)) {
        return util::ExtLower(p) == L".exe" && IsGameExeName(util::BaseName(p)) ? p : L"";
    }
    if (!util::DirExists(p)) return L"";
    for (size_t i = 0; i < count; ++i) {
        std::wstring f = FindCaseFile(p, names[i]);
        if (!f.empty()) return f;
    }
    return L"";
}

// ------------------------------------------------------------------ JSON helpers (Epic manifests)
std::vector<std::wstring> QuotedTokens(const std::wstring& line) {
    std::vector<std::wstring> tokens;
    size_t i = 0;
    while (i < line.size()) {
        if (line[i] != L'"') { ++i; continue; }
        ++i;
        std::wstring t;
        bool esc = false;
        for (; i < line.size(); ++i) {
            wchar_t c = line[i];
            if (esc) { t.push_back(c); esc = false; }
            else if (c == L'\\') esc = true;
            else if (c == L'"') { ++i; break; }
            else t.push_back(c);
        }
        tokens.push_back(t);
    }
    return tokens;
}

bool JsonString(const std::wstring& text, const wchar_t* key, std::wstring& out) {
    std::wstring pat = std::wstring(L"\"") + key + L"\"";
    size_t p = text.find(pat);
    if (p == std::wstring::npos) return false;
    p = text.find(L':', p + pat.size());
    if (p == std::wstring::npos) return false;
    p = text.find(L'"', p + 1);
    if (p == std::wstring::npos) return false;
    ++p;
    std::wstring val;
    bool esc = false;
    for (; p < text.size(); ++p) {
        wchar_t c = text[p];
        if (esc) {
            if (c == L'n') val.push_back(L'\n');
            else if (c == L'r') val.push_back(L'\r');
            else if (c == L't') val.push_back(L'\t');
            else val.push_back(c);
            esc = false;
        } else if (c == L'\\') {
            esc = true;
        } else if (c == L'"') {
            out = val;
            return true;
        } else {
            val.push_back(c);
        }
    }
    return false;
}

// ------------------------------------------------------------------ Steam
std::wstring FindSteamRoot() {
    std::vector<std::wstring> cands;
    std::wstring v;
    if (RegStr(kHKCU, L"Software\\Valve\\Steam", L"SteamPath", v)) cands.push_back(v);
    if (RegStr(kHKLM, L"SOFTWARE\\WOW6432Node\\Valve\\Steam", L"InstallPath", v)) cands.push_back(v);
    if (RegStr(kHKLM, L"SOFTWARE\\Valve\\Steam", L"InstallPath", v)) cands.push_back(v);
    cands.push_back(util::JoinPath(Env(L"ProgramFiles(x86)"), L"Steam"));
    cands.push_back(util::JoinPath(Env(L"ProgramFiles"), L"Steam"));
    cands.push_back(L"C:\\Steam");
    std::wstring fallback;
    for (auto& c : cands) {
        std::wstring root = util::NormalizeSlashes(Expand(c));
        if (root.empty()) continue;
        if (util::FileExists(util::JoinPath(root, L"steam.exe"))) return root;
        if (fallback.empty() && util::DirExists(util::JoinPath(root, L"steamapps"))) fallback = root;
    }
    return fallback;
}

void ParseVdfLibraries(const std::wstring& text, std::vector<std::wstring>& libs) {
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t nl = text.find(L'\n', pos);
        std::wstring line = text.substr(pos, nl == std::wstring::npos ? std::wstring::npos : nl - pos);
        pos = nl == std::wstring::npos ? text.size() + 1 : nl + 1;
        auto tokens = QuotedTokens(line);
        if (tokens.size() >= 2 && util::Lower(util::Trim(tokens[0])) == L"path") {
            std::wstring lib = util::NormalizeSlashes(util::UnescapeBackslashes(tokens[1]));
            if (util::DirExists(lib)) libs.push_back(lib);
        }
    }
}

SourceInfo CheckSteam(const LogFn& log) {
    SourceInfo s;
    s.id = L"steam";
    s.name = L"Steam";

    std::wstring root = FindSteamRoot();
    if (!root.empty()) {
        std::wstring exe = FindCaseFile(root, L"steam.exe");
        if (!exe.empty()) {
            s.launcherFound = true;
            s.launcherPath = exe;
        }
    }

    std::vector<std::wstring> libs;
    if (!root.empty()) {
        libs.push_back(root);
        for (const auto& vdf : {util::JoinPath(root, L"steamapps\\libraryfolders.vdf"),
                                util::JoinPath(root, L"config\\libraryfolders.vdf")}) {
            std::wstring text;
            if (ReadTextAuto(vdf, text)) ParseVdfLibraries(text, libs);
        }
    }
    for (const auto& r : FixedDriveRoots()) {
        for (const wchar_t* nm : {L"SteamLibrary", L"Steam"}) {
            std::wstring d = util::JoinPath(r, nm);
            if (util::DirExists(util::JoinPath(d, L"steamapps"))) libs.push_back(d);
        }
    }
    // de-duplicate libraries
    std::vector<std::wstring> uniq;
    for (auto& l : libs) {
        std::wstring low = util::Lower(l);
        bool dup = false;
        for (auto& u : uniq) if (util::Lower(u) == low) { dup = true; break; }
        if (!dup) uniq.push_back(l);
    }

    const wchar_t* folders[] = {L"Grand Theft Auto V", L"Grand Theft Auto V Legacy", L"Grand Theft Auto V Enhanced",
                                L"GTAV", L"GTA V"};
    for (const auto& lib : uniq) {
        for (const wchar_t* folder : folders) {
            std::wstring dir = util::JoinPath(lib, std::wstring(L"steamapps\\common\\") + folder);
            std::wstring exe = FindExeInDir(dir);
            if (!exe.empty()) {
                s.state = SourceState::Installed;
                s.installPath = util::ParentDir(exe);
                s.exePath = exe;
                break;
            }
        }
        if (s.state == SourceState::Installed) break;
    }

    if (s.state == SourceState::Installed) {
        s.appId = util::ContainsI(s.exePath, L"enhanced") ? L"3240220" : L"271590";
        s.launchUri = L"steam://rungameid/" + s.appId;
        s.installUri = L"steam://install/271590";
        log(L"Steam: GTA 5 установлена — " + s.installPath, 1);
    } else if (s.launcherFound) {
        s.state = SourceState::LauncherOnly;
        s.installUri = L"steam://install/271590";
        log(L"Steam: лаунчер найден, GTA 5 не установлена", 3);
    } else {
        log(L"Steam: не обнаружен", 0);
    }
    return s;
}

// ------------------------------------------------------------------ Epic Games
std::wstring FindEpicLauncher() {
    std::vector<std::wstring> cands;
    for (const wchar_t* env : {L"ProgramFiles(x86)", L"ProgramFiles"}) {
        std::wstring base = util::JoinPath(Env(env), L"Epic Games\\Launcher\\Portal\\Binaries");
        cands.push_back(base + L"\\Win32\\EpicGamesLauncher.exe");
        cands.push_back(base + L"\\Win64\\EpicGamesLauncher.exe");
    }
    cands.push_back(L"C:\\Program Files (x86)\\Epic Games\\Launcher\\Portal\\Binaries\\Win32\\EpicGamesLauncher.exe");
    cands.push_back(L"C:\\Program Files\\Epic Games\\Launcher\\Portal\\Binaries\\Win32\\EpicGamesLauncher.exe");
    for (auto& c : cands)
        if (util::FileExists(c)) return util::NormalizeSlashes(c);
    return L"";
}

struct EpicManifest {
    bool found = false;
    std::wstring appName;
    std::wstring displayName;
    std::wstring installLocation;
};

EpicManifest FindEpicGtaManifest() {
    EpicManifest mi;
    std::wstring dir = util::JoinPath(Env(L"ProgramData"), L"Epic\\EpicGamesLauncher\\Data\\Manifests");
    if (!util::DirExists(dir)) return mi;
    WIN32_FIND_DATAW fd{};
    HANDLE h = FindFirstFileW(util::JoinPath(dir, L"*.item").c_str(), &fd);
    if (h == INVALID_HANDLE_VALUE) return mi;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        std::wstring text;
        if (!ReadTextAuto(util::JoinPath(dir, fd.cFileName), text)) continue;
        std::wstring dn, app, loc;
        JsonString(text, L"DisplayName", dn);
        JsonString(text, L"AppName", app);
        JsonString(text, L"InstallLocation", loc);
        std::wstring lowDn = util::Lower(util::Trim(dn));
        bool isGta = lowDn.find(L"grand theft auto v") != std::wstring::npos || lowDn == L"gta v" || lowDn == L"gtav" ||
                     lowDn == L"gta 5" || lowDn == L"gta5";
        bool knownApp = util::Lower(app) == L"9d2d0eb64d5c44529cece33fe2a46482";
        if (isGta || knownApp) {
            mi.found = true;
            mi.appName = app;
            mi.displayName = dn;
            mi.installLocation = util::NormalizeSlashes(loc);
            break;
        }
    } while (FindNextFileW(h, &fd));
    FindClose(h);
    return mi;
}

SourceInfo CheckEpic(const LogFn& log) {
    SourceInfo s;
    s.id = L"epic";
    s.name = L"Epic Games";
    const std::wstring kDefaultAppId = L"9d2d0eb64d5c44529cece33fe2a46482";

    std::wstring launcher = FindEpicLauncher();
    if (!launcher.empty()) {
        s.launcherFound = true;
        s.launcherPath = launcher;
    }

    EpicManifest mi = FindEpicGtaManifest();
    if (mi.found) {
        s.appId = mi.appName.empty() ? kDefaultAppId : mi.appName;
        s.installPath = mi.installLocation;
    }

    std::wstring exe;
    if (mi.found) {
        exe = FindExeInDir(mi.installLocation);
        if (exe.empty()) log(L"Epic Games: манифест GTA 5 найден, но файлы игры отсутствуют", 3);
    }
    if (exe.empty()) {
        std::vector<std::wstring> dirs;
        for (const wchar_t* env : {L"ProgramFiles(x86)", L"ProgramFiles"}) {
            std::wstring base = util::JoinPath(Env(env), L"Epic Games");
            dirs.push_back(util::JoinPath(base, L"GTAV"));
            dirs.push_back(util::JoinPath(base, L"Grand Theft Auto V"));
            dirs.push_back(util::JoinPath(base, L"Grand Theft Auto V Enhanced"));
        }
        for (const auto& r : FixedDriveRoots()) {
            std::wstring base = util::JoinPath(r, L"Epic Games");
            dirs.push_back(util::JoinPath(base, L"GTAV"));
            dirs.push_back(util::JoinPath(base, L"Grand Theft Auto V"));
        }
        for (auto& d : dirs) {
            std::wstring e = FindExeInDir(d);
            if (!e.empty()) {
                exe = e;
                s.installPath = util::ParentDir(e);
                if (s.appId.empty()) s.appId = kDefaultAppId;
                break;
            }
        }
    }

    if (!exe.empty()) {
        s.state = SourceState::Installed;
        s.exePath = exe;
        if (s.installPath.empty()) s.installPath = util::ParentDir(exe);
        if (s.appId.empty()) s.appId = kDefaultAppId;
        if (s.launcherFound)
            s.launchUri = L"com.epicgames.launcher://apps/" + s.appId + L"?action=launch&silent=true";
        s.installUri = L"com.epicgames.launcher://apps/" + s.appId + L"?action=install";
        log(L"Epic Games: GTA 5 установлена — " + s.installPath, 1);
    } else if (s.launcherFound) {
        s.state = SourceState::LauncherOnly;
        if (s.appId.empty()) s.appId = kDefaultAppId;
        s.installUri = L"com.epicgames.launcher://apps/" + s.appId + L"?action=install";
        log(L"Epic Games: лаунчер найден, GTA 5 не установлена", 3);
    } else {
        s.state = SourceState::NotFound;
        log(L"Epic Games: не обнаружен", 0);
    }
    return s;
}

// ------------------------------------------------------------------ Rockstar Games
std::wstring FindRockstarLauncher() {
    std::vector<std::wstring> cands;
    for (const wchar_t* key : {L"SOFTWARE\\WOW6432Node\\Rockstar Games\\Launcher", L"SOFTWARE\\Rockstar Games\\Launcher"}) {
        for (const wchar_t* val : {L"InstallFolder", L"InstallLocation", L"InstallPath"}) {
            std::wstring v;
            if (RegStr(kHKLM, key, val, v)) cands.push_back(v);
        }
    }
    for (const wchar_t* val : {L"InstallFolder", L"InstallLocation"}) {
        std::wstring v;
        if (RegStr(kHKCU, L"Software\\Rockstar Games\\Launcher", val, v)) cands.push_back(v);
    }
    cands.push_back(util::JoinPath(Env(L"ProgramFiles"), L"Rockstar Games\\Launcher"));
    cands.push_back(util::JoinPath(Env(L"ProgramFiles(x86)"), L"Rockstar Games\\Launcher"));
    cands.push_back(L"C:\\Program Files\\Rockstar Games\\Launcher");
    cands.push_back(L"C:\\Program Files (x86)\\Rockstar Games\\Launcher");

    for (auto& raw : cands) {
        std::wstring p = CleanPath(raw);
        if (p.empty()) continue;
        if (util::FileExists(p) && util::ExtLower(p) == L".exe" &&
            (util::ContainsI(util::BaseName(p), L"launcher") || util::ContainsI(util::BaseName(p), L"rockstar")))
            return p;
        for (const wchar_t* exeName : {L"Launcher.exe", L"LauncherPatcher.exe", L"RockstarGamesLauncher.exe"}) {
            std::wstring f = FindCaseFile(p, exeName);
            if (!f.empty()) return f;
        }
    }
    return L"";
}

std::wstring FindRockstarGame() {
    std::vector<std::wstring> dirs;
    const wchar_t* keys[] = {
        L"SOFTWARE\\WOW6432Node\\Rockstar Games\\Grand Theft Auto V",
        L"SOFTWARE\\Rockstar Games\\Grand Theft Auto V",
        L"SOFTWARE\\WOW6432Node\\Rockstar Games\\Grand Theft Auto V Enhanced",
        L"SOFTWARE\\Rockstar Games\\Grand Theft Auto V Enhanced",
        L"SOFTWARE\\WOW6432Node\\Rockstar Games\\GTAV",
        L"SOFTWARE\\Rockstar Games\\GTAV",
    };
    for (const wchar_t* key : keys) {
        for (HKEY root : {kHKLM, kHKCU}) {
            for (const wchar_t* val : {L"InstallFolder", L"InstallLocation", L"InstallPath"}) {
                std::wstring v;
                if (RegStr(root, key, val, v)) dirs.push_back(v);
            }
        }
    }
    for (const wchar_t* env : {L"ProgramFiles", L"ProgramFiles(x86)"}) {
        std::wstring base = util::JoinPath(Env(env), L"Rockstar Games");
        dirs.push_back(util::JoinPath(base, L"Grand Theft Auto V"));
        dirs.push_back(util::JoinPath(base, L"Grand Theft Auto V Enhanced"));
        dirs.push_back(util::JoinPath(base, L"GTAV"));
    }
    for (auto& d : dirs) {
        std::wstring exe = FindExeWithOrder(d, kRockstarExes, sizeof(kRockstarExes) / sizeof(kRockstarExes[0]));
        if (!exe.empty()) return exe;
    }
    return L"";
}

SourceInfo CheckRockstar(const LogFn& log) {
    SourceInfo s;
    s.id = L"rockstar";
    s.name = L"Rockstar Games";

    std::wstring launcher = FindRockstarLauncher();
    if (!launcher.empty()) {
        s.launcherFound = true;
        s.launcherPath = launcher;
    }
    std::wstring exe = FindRockstarGame();
    if (!exe.empty()) {
        s.state = SourceState::Installed;
        s.exePath = exe;
        s.installPath = util::ParentDir(exe);
        s.launchUri.clear(); // PlayGTAV.exe / GTA5.exe via Rockstar launcher works directly
        log(L"Rockstar Games: GTA 5 установлена — " + s.installPath, 1);
    } else if (s.launcherFound) {
        s.state = SourceState::LauncherOnly;
        log(L"Rockstar Games: лаунчер найден, GTA 5 не установлена", 3);
    } else {
        s.state = SourceState::NotFound;
        log(L"Rockstar Games: не обнаружен", 0);
    }
    return s;
}

// ------------------------------------------------------------------ local / repack scan
bool IsSkippedDir(const std::wstring& name) {
    static const wchar_t* skip[] = {
        L"windows", L"$recycle.bin", L"system volume information", L"programdata", L"users",
        L"recovery", L"perflogs", L"msocache", L"config.msi", L"documents and settings",
        L"onedrivetemp", L"program files", L"program files (x86)", L"program files (arm)",
        L"steamapps", L"windowsapps", L"node_modules", L"appdata", L"intel", L"amd",
        L"nvidia", L"drivers", L"temp", L"tmp", L"$windows.~bt", L"$windows.~ws"
    };
    if (name.empty() || name[0] == L'.') return true;
    std::wstring low = util::Lower(name);
    for (const wchar_t* s : skip)
        if (low == s) return true;
    return false;
}

std::wstring ExeFromDisplayIcon(std::wstring icon) {
    icon = util::Trim(icon);
    if (!icon.empty() && icon.front() == L'"') {
        size_t e = icon.find(L'"', 1);
        if (e != std::wstring::npos) icon = icon.substr(1, e - 1);
    } else {
        size_t comma = icon.rfind(L',');
        if (comma != std::wstring::npos) icon = icon.substr(0, comma);
    }
    icon = CleanPath(icon);
    if (!util::FileExists(icon) || util::ExtLower(icon) != L".exe") return L"";
    std::wstring low = util::Lower(util::BaseName(icon));
    if (IsGameExeName(low) || util::ContainsI(low, L"gta")) return icon;
    return L"";
}

bool LooksLikeGtaName(const std::wstring& name) {
    std::wstring low = util::Lower(name);
    if (low.find(L"grand theft auto") != std::wstring::npos) return true;
    if (low.find(L"gta v") != std::wstring::npos || low.find(L"gta 5") != std::wstring::npos ||
        low.find(L"gtav") != std::wstring::npos || low.find(L"gta5") != std::wstring::npos) return true;
    return false;
}

std::wstring ScanUninstallEntry(HKEY root, const wchar_t* base, const std::wstring& sub) {
    std::wstring full = std::wstring(base) + L"\\" + sub;
    std::wstring name;
    if (!RegStr(root, full.c_str(), L"DisplayName", name)) return L"";
    if (!LooksLikeGtaName(name)) return L"";
    if (util::ContainsI(name, L"launcher") || util::ContainsI(name, L"mod manager")) return L"";
    std::wstring loc;
    if (RegStr(root, full.c_str(), L"InstallLocation", loc)) {
        std::wstring exe = FindExeInDir(loc);
        if (!exe.empty()) return exe;
    }
    std::wstring icon;
    if (RegStr(root, full.c_str(), L"DisplayIcon", icon)) {
        std::wstring exe = ExeFromDisplayIcon(icon);
        if (!exe.empty()) return exe;
    }
    return L"";
}

std::wstring ScanUninstallRegistry() {
    const wchar_t* bases[] = {
        L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall",
        L"SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall"
    };
    for (const wchar_t* base : bases) {
        for (const auto& sub : RegSubKeys(kHKLM, base)) {
            std::wstring exe = ScanUninstallEntry(kHKLM, base, sub);
            if (!exe.empty()) return exe;
        }
    }
    const wchar_t* userBase = L"Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall";
    for (const auto& sub : RegSubKeys(kHKCU, userBase)) {
        std::wstring exe = ScanUninstallEntry(kHKCU, userBase, sub);
        if (!exe.empty()) return exe;
    }
    return L"";
}

bool DriveScan(const std::wstring& dir, int depth, const CancelFn& cancelled, std::wstring& outExe, int& visited) {
    if (cancelled && cancelled()) return false;
    ++visited;
    std::wstring exe = FindExeInDir(dir);
    if (!exe.empty()) {
        outExe = exe;
        return true;
    }
    if (depth <= 0) return false;
    for (const auto& name : ListDirs(dir)) {
        if (IsSkippedDir(name)) continue;
        if (DriveScan(util::JoinPath(dir, name), depth - 1, cancelled, outExe, visited)) return true;
        if (cancelled && cancelled()) return false;
    }
    return false;
}

bool ScanLocal(const LogFn& log, const ProgressFn& progress, const CancelFn& cancelled, std::wstring& outExe) {
    progress(L"Проверяем реестр и папки с играми…", 0.55f);
    std::wstring exe = ScanUninstallRegistry();
    if (!exe.empty()) {
        outExe = exe;
        return true;
    }
    const auto roots = FixedDriveRoots();
    const wchar_t* rel[] = {
        L"Games\\Grand Theft Auto V", L"Games\\GTA V", L"Games\\GTA 5", L"Games\\GTA5",
        L"Game\\Grand Theft Auto V", L"Grand Theft Auto V", L"GTA V", L"GTA 5", L"GTAV",
        L"Rockstar Games\\Grand Theft Auto V", L"Program Files\\Rockstar Games\\Grand Theft Auto V",
        L"Program Files (x86)\\Rockstar Games\\Grand Theft Auto V"
    };
    for (const auto& r : roots) {
        for (const wchar_t* relPath : rel) {
            if (cancelled && cancelled()) return false;
            exe = FindExeInDir(util::JoinPath(r, relPath));
            if (!exe.empty()) {
                outExe = exe;
                return true;
            }
        }
    }
    for (size_t i = 0; i < roots.size(); ++i) {
        if (cancelled && cancelled()) return false;
        progress(L"Сканируем диск " + roots[i].substr(0, 2) + L"…", 0.6f + 0.3f * (float)i / (float)roots.size());
        int visited = 0;
        std::wstring found;
        if (DriveScan(roots[i], 3, cancelled, found, visited)) {
            outExe = found;
            return true;
        }
    }
    return false;
}

// ------------------------------------------------------------------ shell helpers
bool ShellOpen(const std::wstring& target, const std::wstring& args, std::wstring& err) {
    HINSTANCE h = ShellExecuteW(nullptr, L"open", target.c_str(), args.empty() ? nullptr : args.c_str(),
                                nullptr, SW_SHOWNORMAL);
    INT_PTR code = (INT_PTR)h;
    if (code > 32) return true;
    DWORD last = GetLastError();
    err = L"Не удалось открыть «" + target + L"»";
    if (code == SE_ERR_FNF) err += L": файл не найден";
    else if (code == SE_ERR_PNF) err += L": путь не найден";
    else if (code == SE_ERR_ACCESSDENIED) err += L": доступ запрещён";
    else if (code == SE_ERR_NOASSOC) err += L": нет программы для открытия";
    else if (code == SE_ERR_ASSOCINCOMPLETE) err += L": некорректная ассоциация файлов";
    else if (code == SE_ERR_OOM) err += L": недостаточно памяти";
    else {
        err += L" (код " + std::to_wstring((long long)code);
        if (last) err += L", " + std::to_wstring((unsigned long)last);
        err += L")";
    }
    return false;
}

} // namespace

// ------------------------------------------------------------------ public API
std::wstring FindExeInDir(const std::wstring& dir) {
    return FindExeWithOrder(dir, kGameExes, sizeof(kGameExes) / sizeof(kGameExes[0]));
}

bool ValidateManual(const std::wstring& input, std::wstring& outDir, std::wstring& outExe) {
    std::wstring p = CleanPath(input);
    if (p.empty()) return false;
    auto accept = [&](const std::wstring& exe) {
        outExe = exe;
        outDir = util::ParentDir(exe);
        return true;
    };
    if (util::FileExists(p)) {
        std::wstring name = util::BaseName(p);
        if (util::ExtLower(p) == L".exe" && (IsGameExeName(name) || util::ContainsI(name, L"gta"))) return accept(p);
        return false;
    }
    if (util::DirExists(p)) {
        std::wstring exe = FindExeInDir(p);
        if (!exe.empty()) return accept(exe);
        for (const wchar_t* child : {L"Grand Theft Auto V", L"Grand Theft Auto V Enhanced", L"GTAV", L"GTA V", L"GTA 5"}) {
            exe = FindExeInDir(util::JoinPath(p, child));
            if (!exe.empty()) return accept(exe);
        }
    }
    return false;
}

Detection ScanAll(const Config& cfg, const LogFn& log, const ProgressFn& progress, const CancelFn& cancelled) {
    Detection d;
    auto aborted = [&]() { return cancelled && cancelled(); };
    auto safeLog = [&](const std::wstring& s, int lvl) { if (log) log(s, lvl); };
    auto safeProgress = [&](const std::wstring& s, float p) { if (progress) progress(s, p); };

    safeLog(L"Сканирование компьютера…", 0);
    safeProgress(L"Проверяем Steam, Epic Games и Rockstar Games", 0.08f);

    bool manualOk = false;
    std::wstring manualDir, manualExe;
    if (!util::Trim(cfg.manualPath).empty()) {
        if (ValidateManual(cfg.manualPath, manualDir, manualExe)) {
            manualOk = true;
            safeLog(L"Ручной путь: " + manualExe, 0);
        } else {
            safeLog(L"Ручной путь не найден: " + cfg.manualPath, 3);
        }
    }
    if (aborted()) return d;

    safeProgress(L"Проверяем Steam…", 0.12f);
    d.sources[0] = CheckSteam(safeLog);
    if (aborted()) return d;

    safeProgress(L"Проверяем Epic Games…", 0.26f);
    d.sources[1] = CheckEpic(safeLog);
    if (aborted()) return d;

    safeProgress(L"Проверяем Rockstar Games…", 0.4f);
    d.sources[2] = CheckRockstar(safeLog);
    if (aborted()) return d;

    auto fillFromSource = [&](const SourceInfo& s) {
        d.best.found = true;
        d.best.sourceId = s.id;
        d.best.sourceName = s.name;
        d.best.installPath = s.installPath;
        d.best.exePath = s.exePath;
        d.best.launchUri = s.launchUri;
    };

    if (manualOk) {
        d.best.found = true;
        d.best.sourceId = L"manual";
        d.best.sourceName = L"Указанный путь";
        d.best.installPath = manualDir;
        d.best.exePath = manualExe;
    } else {
        for (const auto& s : d.sources) {
            if (s.state == SourceState::Installed) {
                fillFromSource(s);
                safeLog(L"Выбран источник: " + s.name, 1);
                break;
            }
        }
        if (!d.best.found) {
            safeLog(L"Игра не найдена в лаунчерах — сканируем диски…", 0);
            std::wstring localExe;
            if (ScanLocal(safeLog, safeProgress, cancelled, localExe)) {
                d.best.found = true;
                d.best.sourceId = L"local";
                d.best.sourceName = L"Локальная установка";
                d.best.installPath = util::ParentDir(localExe);
                d.best.exePath = localExe;
                safeLog(L"GTA 5 найдена локально — " + d.best.installPath, 1);
            }
        }
    }

    if (aborted()) return d;
    safeProgress(L"Сканирование завершено", 1.0f);
    d.scanned = true;
    return d;
}

bool IsGameRunning() {
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W pe{};
    pe.dwSize = sizeof(pe);
    bool running = false;
    if (Process32FirstW(snap, &pe)) {
        do {
            std::wstring low = util::Lower(pe.szExeFile);
            if (low == L"gta5.exe" || low == L"gta5_enhanced.exe" || low == L"gta5_be.exe" || low == L"playgtav.exe") {
                running = true;
                break;
            }
        } while (Process32NextW(snap, &pe));
    }
    CloseHandle(snap);
    return running;
}

bool LaunchInstall(const GameInstall& g, const std::wstring& args, std::wstring& err) {
    if (!g.found) {
        err = L"GTA 5 не найдена";
        return false;
    }
    if (!g.launchUri.empty()) return ShellOpen(g.launchUri, L"", err);
    if (g.exePath.empty() || !util::FileExists(g.exePath)) {
        err = L"Файл игры не найден: " + g.exePath;
        return false;
    }
    return ShellOpen(g.exePath, args, err);
}

bool LaunchSource(const SourceInfo& s, const std::wstring& args, std::wstring& err) {
    if (s.state != SourceState::Installed) {
        err = L"Игра не установлена через " + s.name;
        return false;
    }
    if (!s.launchUri.empty()) return ShellOpen(s.launchUri, L"", err);
    if (s.exePath.empty() || !util::FileExists(s.exePath)) {
        err = L"Файл игры не найден: " + s.exePath;
        return false;
    }
    return ShellOpen(s.exePath, args, err);
}

bool InstallSource(const SourceInfo& s, std::wstring& err) {
    if (!s.launcherFound) {
        err = L"Лаунчер " + s.name + L" не обнаружен на компьютере";
        return false;
    }
    if (!s.installUri.empty()) return ShellOpen(s.installUri, L"", err);
    if (!s.launcherPath.empty() && util::FileExists(s.launcherPath)) return ShellOpen(s.launcherPath, L"", err);
    err = L"Не удалось найти лаунчер " + s.name;
    return false;
}

bool OpenUrl(const std::wstring& url, std::wstring& err) {
    if (url.empty()) {
        err = L"Пустая ссылка";
        return false;
    }
    return ShellOpen(url, L"", err);
}

bool OpenFolder(const std::wstring& path, std::wstring& err) {
    if (util::DirExists(path)) return ShellOpen(path, L"", err);
    if (util::FileExists(path)) return ShellOpen(L"explorer.exe", L"/select,\"" + path + L"\"", err);
    err = L"Папка не найдена: " + path;
    return false;
}

int FirstInstallableSource(const Detection& d) {
    for (int i = 0; i < 3; ++i)
        if (d.sources[i].state == SourceState::LauncherOnly) return i;
    return -1;
}

int SourceIndexForInstall(const Detection& d) {
    int i = FirstInstallableSource(d);
    if (i >= 0) return i;
    for (int j = 0; j < 3; ++j)
        if (d.sources[j].launcherFound) return j;
    return -1;
}

} // namespace detect
