#pragma once
#include "app.h"

namespace cfg {

std::wstring DefaultPath();
Config Load(const std::wstring& path);
bool Save(const std::wstring& path, const Config& c);

} // namespace cfg
