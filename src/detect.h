#pragma once
#include "app.h"
#include <functional>

namespace detect {

using LogFn = std::function<void(const std::wstring&, int)>;
using ProgressFn = std::function<void(const std::wstring&, float)>;
using CancelFn = std::function<bool()>;

// Full scan: manual path -> Steam / Epic / Rockstar -> shallow local disk scan.
Detection ScanAll(const Config& cfg, const LogFn& log, const ProgressFn& progress, const CancelFn& cancelled);

// True when a GTA V process is currently running.
bool IsGameRunning();

// Launch a found game (URI when available, otherwise the exe with optional args).
bool LaunchInstall(const GameInstall& g, const std::wstring& args, std::wstring& err);

// Launch through a particular source card.
bool LaunchSource(const SourceInfo& s, const std::wstring& args, std::wstring& err);

// Start installation through a launcher that is present on the PC.
bool InstallSource(const SourceInfo& s, std::wstring& err);

// Opens a URL in the default browser.
bool OpenUrl(const std::wstring& url, std::wstring& err);

// Opens Explorer at a folder (or selects a file).
bool OpenFolder(const std::wstring& path, std::wstring& err);

// Validates manual path (folder with GTA5.exe / PlayGTAV.exe or direct exe path).
bool ValidateManual(const std::wstring& input, std::wstring& outDir, std::wstring& outExe);

// "C:\dir" or "C:\dir\GTA5.exe" -> full exe path (empty if not found).
std::wstring FindExeInDir(const std::wstring& dir);

// Best launcher-only source (for the primary "Установить" action), or -1.
int FirstInstallableSource(const Detection& d);

// First launcher source (installed or not), or -1.
int SourceIndexForInstall(const Detection& d);

} // namespace detect
