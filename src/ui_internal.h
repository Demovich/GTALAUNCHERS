#pragma once
#include "app.h"
#include "brand.h"
#include <gdiplus.h>
#include <string>
#include <vector>
#include <unordered_map>

namespace ui {

// ------------------------------------------------------------------ palette
constexpr uint32_t COL_BG1 = 0x0B0E12;
constexpr uint32_t COL_BG2 = 0x151B23;
constexpr uint32_t COL_TEXT = 0xF3F6FA;
constexpr uint32_t COL_TEXT2 = 0x9AA6B5;
constexpr uint32_t COL_TEXT3 = 0x6C7888;
constexpr uint32_t COL_TEXT4 = 0x4B5563;
constexpr uint32_t COL_ACCENT = 0x4ADE80;
constexpr uint32_t COL_ACCENT2 = 0x1FC8B0;
constexpr uint32_t COL_ACCENT_SOFT = 0x8CF0B0;
constexpr uint32_t COL_GOLD = 0xF5B942;
constexpr uint32_t COL_GOLD_SOFT = 0xFFD98A;
constexpr uint32_t COL_RED = 0xFF6B6B;
constexpr uint32_t COL_BLUE = 0x5AA7FF;

// ------------------------------------------------------------------ fonts
struct FontSet {
    Gdiplus::Font* h1 = nullptr;
    Gdiplus::Font* h2 = nullptr;
    Gdiplus::Font* h3 = nullptr;
    Gdiplus::Font* body = nullptr;
    Gdiplus::Font* bodyB = nullptr;
    Gdiplus::Font* small = nullptr;
    Gdiplus::Font* smallB = nullptr;
    Gdiplus::Font* tiny = nullptr;
    Gdiplus::Font* label = nullptr;
    Gdiplus::Font* button = nullptr;
    Gdiplus::Font* buttonLg = nullptr;
    Gdiplus::Font* input = nullptr;
    Gdiplus::Font* mono = nullptr;
    Gdiplus::Font* icon = nullptr;
    Gdiplus::Font* iconSm = nullptr;
    Gdiplus::Font* iconLg = nullptr;
    Gdiplus::Font* iconBtn = nullptr;
    Gdiplus::Font* iconHuge = nullptr;
    Gdiplus::Font* brand = nullptr;
    Gdiplus::Font* watermark = nullptr;
};

extern FontSet F;

// ------------------------------------------------------------------ primitives
Gdiplus::Color C(uint32_t hex, float alpha = 1.0f);
uint32_t Mix(uint32_t a, uint32_t b, float t);
uint32_t Lighten(uint32_t a, float t);

void RoundPath(Gdiplus::GraphicsPath& out, const Gdiplus::RectF& r, float rad);
void FillRR(Gdiplus::Graphics& g, const Gdiplus::RectF& r, float rad, const Gdiplus::Color& c);
void StrokeRR(Gdiplus::Graphics& g, const Gdiplus::RectF& r, float rad, const Gdiplus::Color& c, float width = 1.0f);
void FillRRGrad(Gdiplus::Graphics& g, const Gdiplus::RectF& r, float rad, uint32_t topHex, uint32_t bottomHex, float alpha = 1.0f);
void FillCircle(Gdiplus::Graphics& g, float cx, float cy, float r, const Gdiplus::Color& c);
void FillGlow(Gdiplus::Graphics& g, float cx, float cy, float rx, float ry, uint32_t hex, float alpha);

float LH(Gdiplus::Graphics& g, Gdiplus::Font* f);
float TW(Gdiplus::Graphics& g, const std::wstring& s, Gdiplus::Font* f);
void DT(Gdiplus::Graphics& g, const std::wstring& s, Gdiplus::Font* f, float x, float y, const Gdiplus::Color& c);
void LM(Gdiplus::Graphics& g, const std::wstring& s, Gdiplus::Font* f, float x, float cy, const Gdiplus::Color& c);
void RM(Gdiplus::Graphics& g, const std::wstring& s, Gdiplus::Font* f, float right, float cy, const Gdiplus::Color& c);
void DTR(Gdiplus::Graphics& g, const std::wstring& s, Gdiplus::Font* f, float right, float y, const Gdiplus::Color& c);
void DTC(Gdiplus::Graphics& g, const std::wstring& s, Gdiplus::Font* f, float cx, float cy, const Gdiplus::Color& c);
void DTBlock(Gdiplus::Graphics& g, const std::wstring& s, Gdiplus::Font* f, float x, float y, float lineH,
             const Gdiplus::Color& c);
void DTSpaced(Gdiplus::Graphics& g, const std::wstring& s, Gdiplus::Font* f, float x, float y, const Gdiplus::Color& c,
              float spacing, float* outW = nullptr);
float TWSpaced(Gdiplus::Graphics& g, const std::wstring& s, Gdiplus::Font* f, float spacing);
std::wstring Ellipsis(Gdiplus::Graphics& g, const std::wstring& s, Gdiplus::Font* f, float maxW);
std::vector<std::wstring> WrapText(Gdiplus::Graphics& g, const std::wstring& s, Gdiplus::Font* f, float maxW, int maxLines);
void Glyph(Gdiplus::Graphics& g, wchar_t code, Gdiplus::Font* f, const Gdiplus::RectF& box, const Gdiplus::Color& c);

void DrawGlow(Gdiplus::Graphics& g, float cx, float cy, float rx, float ry, uint32_t hex, float alpha);
void DrawSpinner(Gdiplus::Graphics& g, float cx, float cy, float radius, double now, const Gdiplus::Color& track,
                 const Gdiplus::Color& arc, float thickness = 2.6f);
void DrawCard(Gdiplus::Graphics& g, const Gdiplus::RectF& r, float rad = 18.0f, float hover = 0.0f, uint32_t hoverHex = COL_ACCENT);
void DrawStatusChip(Gdiplus::Graphics& g, const Gdiplus::RectF& r, const std::wstring& text, uint32_t dotHex, uint32_t textHex);
void DrawBrandSmall(Gdiplus::Graphics& g, float x, float y, float size);

// ------------------------------------------------------------------ widgets & state
struct Hit {
    int id;
    Gdiplus::RectF rect;
};
extern std::vector<Hit> g_hits;
extern std::unordered_map<int, float> g_hover;
void AddHit(int id, const Gdiplus::RectF& r);
float Ease(AppState& app, int id, bool hovered);
bool MouseIn(const AppState& app, const Gdiplus::RectF& r);

void DrawButton(Gdiplus::Graphics& g, AppState& app, int id, const Gdiplus::RectF& r, const std::wstring& label,
                int style, wchar_t glyph = 0, bool clickable = true, Gdiplus::Font* font = nullptr);
void DrawIconButton(Gdiplus::Graphics& g, AppState& app, int id, const Gdiplus::RectF& r, wchar_t glyph,
                    bool clickable = true, bool danger = false);
void DrawInput(Gdiplus::Graphics& g, AppState& app, int id, const Gdiplus::RectF& r, std::wstring& text,
               const std::wstring& placeholder, size_t maxLen, wchar_t leadingGlyph = 0);
void DrawNavItem(Gdiplus::Graphics& g, AppState& app, int id, const Gdiplus::RectF& r, wchar_t glyph,
                 const std::wstring& label, bool active, bool badgeDot = false);

// ------------------------------------------------------------------ pages
void DrawBackground(Gdiplus::Graphics& g, AppState& app);
void DrawSidebar(Gdiplus::Graphics& g, AppState& app);
void DrawTitlebar(Gdiplus::Graphics& g, AppState& app);
void DrawPageLaunch(Gdiplus::Graphics& g, AppState& app);
void DrawPageSettings(Gdiplus::Graphics& g, AppState& app);
void DrawPageAbout(Gdiplus::Graphics& g, AppState& app);

// ------------------------------------------------------------------ misc
void StatusVisual(const AppState& app, std::wstring& title, std::wstring& sub, uint32_t& dotHex);
std::wstring SourceStateLabel(const AppState& app, int index);
std::wstring HeroChipText(const AppState& app, uint32_t& dotHex);

} // namespace ui
