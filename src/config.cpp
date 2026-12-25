#include "config.h"
#include "util.h"

namespace cfg {

std::wstring DefaultPath() {
    return util::JoinPath(util::ExeDir(), L"gta5_loader.ini");
}

Config Load(const std::wstring& path) {
    Config c;
    std::string raw;
    if (!util::ReadTextFileUtf8(path, raw)) return c;
    std::wstring text = util::Utf8ToWide(raw);
    size_t pos = 0;
    while (pos <= text.size()) {
        size_t nl = text.find(L'\n', pos);
        std::wstring line = text.substr(pos, nl == std::wstring::npos ? std::wstring::npos : nl - pos);
        pos = (nl == std::wstring::npos) ? text.size() + 1 : nl + 1;
        line = util::Trim(line);
        if (line.empty() || line[0] == L'#' || line[0] == L';') continue;
        size_t eq = line.find(L'=');
        if (eq == std::wstring::npos) continue;
        std::wstring k = util::Lower(util::Trim(line.substr(0, eq)));
        std::wstring v = util::Trim(line.substr(eq + 1));
        if (k == L"manual_path" || k == L"game") c.manualPath = v;
        else if (k == L"args" || k == L"arguments") c.args = v;
    }
    return c;
}

bool Save(const std::wstring& path, const Config& c) {
    std::wstring text;
    text += L"# GTA 5 Launcher configuration\r\n";
    text += L"# manual_path: папка с игрой или путь к GTA5.exe (пусто = автопоиск)\r\n";
    text += L"manual_path=" + c.manualPath + L"\r\n";
    text += L"# args: дополнительные аргументы запуска (для GTA5.exe / PlayGTAV.exe)\r\n";
    text += L"args=" + c.args + L"\r\n";
    return util::WriteTextFileUtf8(path, util::WideToUtf8(text));
}

} // namespace cfg
