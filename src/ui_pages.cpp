#include "ui_internal.h"
#include "detect.h"
#include "util.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

using namespace Gdiplus;

namespace ui {

namespace {

// ------------------------------------------------------------------ background cache
Bitmap* g_bgCache = nullptr;
float g_bgScale = 0.0f;

void BuildBackgroundCache(float scale) {
    int pw = (int)std::lround(WIN_W * scale);
    int ph = (int)std::lround(WIN_H * scale);
    if (pw < 8) pw = 8;
    if (ph < 8) ph = 8;
    Bitmap* bmp = new Bitmap(pw, ph, PixelFormat32bppPARGB);
    Graphics g(bmp);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.ScaleTransform(scale, scale);

    LinearGradientBrush base(PointF(0.0f, 0.0f), PointF(WIN_W * 0.35f, WIN_H), C(0x0B0E13), C(0x111820));
    g.FillRectangle(&base, 0.0f, 0.0f, WIN_W, WIN_H);

    // large soft colour fields
    FillGlow(g, 60.0f, -40.0f, 600.0f, 420.0f, 0x37C98F, 0.17f);
    FillGlow(g, 1090.0f, 40.0f, 380.0f, 260.0f, 0x3D6EA8, 0.10f);
    FillGlow(g, 1040.0f, 760.0f, 560.0f, 400.0f, 0x1FC8B0, 0.10f);
    FillGlow(g, 420.0f, 260.0f, 420.0f, 300.0f, 0x4ADE80, 0.035f);

    // decorative thin rings in the lower-right corner
    for (int i = 0; i < 2; ++i) {
        float rad = 230.0f + i * 78.0f;
        Pen ring(Color((BYTE)(i == 0 ? 9 : 6), 255, 255, 255), 1.0f);
        g.DrawEllipse(&ring, WIN_W - rad * 0.55f - rad, WIN_H - rad * 0.4f - rad, rad * 2.0f, rad * 2.0f);
    }

    // very subtle grain dots so large gradients don't band
    for (int y = 0; y < 90; ++y) {
        for (int x = 0; x < 140; ++x) {
            unsigned int h = (unsigned int)(x * 73856093u) ^ (unsigned int)(y * 19349663u);
            h ^= h >> 13;
            if ((h & 0x7u) != 0) continue;
            float px = (x + 0.5f) * (WIN_W / 140.0f);
            float py = (y + 0.5f) * (WIN_H / 90.0f);
            SolidBrush d(Color(7, 255, 255, 255));
            g.FillRectangle(&d, px, py, 1.1f, 1.1f);
        }
    }

    delete g_bgCache;
    g_bgCache = bmp;
    g_bgScale = scale;
}

void Eyebrow(Graphics& g, const std::wstring& s, float x, float y, uint32_t hex) {
    DTSpaced(g, s, F.label, x, y, C(hex), 1.6f);
}

std::wstring ShortSourceName(const SourceInfo& s) {
    if (s.id == L"rockstar") return L"Rockstar";
    if (s.name.empty()) return L"лаунчер";
    return s.name;
}

// ------------------------------------------------------------------ adaptive button row
struct BtnPlan {
    std::wstring label;
    int id;
    int style;
    wchar_t glyph;
    float w = 0.0f;
};

float PlanWidth(Graphics& g, const BtnPlan& b, float pad, bool glyph) {
    return TW(g, b.label, F.button) + (glyph ? 24.0f : 0.0f) + pad * 2.0f;
}

void LayoutButtons(Graphics& g, std::vector<BtnPlan>& btns, float avail) {
    const float gap = 8.0f;
    size_t n = btns.size();
    if (n == 0) return;
    bool canDrop = btns.back().glyph != 0;
    auto totalWith = [&](float padMain, float padOther, bool dropLastGlyph) {
        float total = 0.0f;
        for (size_t i = 0; i < n; ++i) {
            bool useGlyph = btns[i].glyph != 0 && !(dropLastGlyph && i + 1 == n);
            total += PlanWidth(g, btns[i], i == 0 ? padMain : padOther, useGlyph);
        }
        return total + gap * (float)(n - 1);
    };

    float pm = 22.0f, po = 16.0f;
    bool drop = false;
    float total = totalWith(pm, po, drop);
    while (total > avail && (pm > 12.0f || po > 10.0f)) {
        if (pm > 12.0f) pm -= 1.0f;
        if (po > 10.0f) po -= 1.0f;
        total = totalWith(pm, po, drop);
    }
    if (total > avail && canDrop) {
        drop = true;
        total = totalWith(pm, po, drop);
    }
    for (size_t i = 0; i < n; ++i) {
        bool useGlyph = btns[i].glyph != 0 && !(drop && i + 1 == n);
        btns[i].w = PlanWidth(g, btns[i], i == 0 ? pm : po, useGlyph);
        if (!useGlyph) btns[i].glyph = 0;
    }
    if (total > avail && total > 0.0f) {
        float k = avail / total;
        for (auto& b : btns) b.w *= k;
    }
}

void DrawButtonRow(Graphics& g, AppState& app, const std::vector<BtnPlan>& btns, float x, float y, float h,
                   float gap = 8.0f) {
    float bx = x;
    for (const auto& b : btns) {
        DrawButton(g, app, b.id, RectF(bx, y, b.w, h), b.label, b.style, b.glyph);
        bx += b.w + gap;
    }
}

void ProgressBar(Graphics& g, const RectF& r, float progress, double now, bool running) {
    FillRR(g, r, r.Height * 0.5f, C(0xFFFFFF, 0.07f));
    GraphicsState st = g.Save();
    GraphicsPath clip;
    RoundPath(clip, r, r.Height * 0.5f);
    g.SetClip(&clip, CombineModeIntersect);

    if (progress <= 0.004f) {
        float seg = r.Width * 0.30f;
        float t = (float)std::fmod(now * 0.55, 1.0);
        float sx = r.X + t * (r.Width + seg) - seg;
        RectF fill(sx, r.Y, seg, r.Height);
        LinearGradientBrush bg(PointF(fill.X, 0.0f), PointF(fill.X + fill.Width, 0.0f), C(COL_ACCENT, 0.0f), C(COL_ACCENT2, 0.95f));
        g.FillRectangle(&bg, fill);
    } else {
        float p = std::max(0.0f, std::min(1.0f, progress));
        float w = std::max(r.Height, r.Width * p);
        LinearGradientBrush bg(PointF(r.X, 0.0f), PointF(r.X + w, 0.0f), C(COL_ACCENT), C(COL_ACCENT2));
        g.FillRectangle(&bg, r.X, r.Y, w, r.Height);
        if (running) {
            float sh = (float)std::fmod(now * 0.7, 1.0);
            float sx = r.X + sh * (w + 70.0f) - 70.0f;
            LinearGradientBrush shine(PointF(sx, 0.0f), PointF(sx + 70.0f, 0.0f), C(0xFFFFFF, 0.0f), C(0xFFFFFF, 0.0f));
            Color cols[3] = {C(0xFFFFFF, 0.0f), C(0xFFFFFF, 0.30f), C(0xFFFFFF, 0.0f)};
            REAL pos[3] = {0.0f, 0.5f, 1.0f};
            shine.SetInterpolationColors(cols, pos, 3);
            g.FillRectangle(&shine, sx, r.Y, 70.0f, r.Height);
        }
    }
    g.Restore(st);
}

} // namespace

// ------------------------------------------------------------------ status helpers
void StatusVisual(const AppState& app, std::wstring& title, std::wstring& sub, uint32_t& dotHex) {
    const RuntimeData& rt = app.rt;
    dotHex = COL_ACCENT;
    if (rt.busy && rt.state == 1) {
        title = L"Сканирование…";
        sub = rt.sub.empty() ? L"Проверяем лаунчеры, реестр и диски" : rt.sub;
        dotHex = COL_ACCENT;
        return;
    }
    if (rt.busy && rt.state == 2) {
        title = rt.title.empty() ? L"Выполняется…" : rt.title;
        sub = rt.sub.empty() ? L"Подождите немного" : rt.sub;
        dotHex = COL_ACCENT;
        return;
    }
    if (rt.state == 3) {
        title = L"Что-то пошло не так";
        sub = rt.sub.empty() ? L"Не удалось выполнить действие" : rt.sub;
        dotHex = COL_RED;
        return;
    }
    if (rt.detection.best.found) {
        dotHex = COL_ACCENT;
        if (app.gameRunning) {
            title = L"GTA 5 запущена";
            sub = L"Игра уже работает — приятной игры!";
        } else if (rt.state == 4) {
            title = L"GTA 5 запущена";
            sub = rt.sub.empty() ? L"Окно игры появится через несколько секунд." : rt.sub;
        } else {
            title = L"GTA 5 найдена";
            sub = L"Источник: " + rt.detection.best.sourceName + L". Игра готова к запуску.";
        }
        return;
    }
    int instIdx = detect::SourceIndexForInstall(rt.detection);
    if (instIdx >= 0) {
        dotHex = COL_GOLD;
        title = L"Нужна установка";
        std::wstring nm = rt.detection.sources[instIdx].name;
        if (nm.empty()) nm = L"лаунчер";
        sub = L"Лаунчер " + nm + L" найден. Установите игру через него или выберите другой способ.";
        return;
    }
    if (rt.state == 4) {
        dotHex = COL_ACCENT;
        title = L"Установка запущена";
        sub = rt.sub.empty() ? L"Продолжите установку в окне лаунчера." : rt.sub;
        return;
    }
    if (!rt.detection.scanned) {
        dotHex = COL_TEXT3;
        title = L"Ожидание";
        sub = L"Запустите сканирование, чтобы найти игру.";
        return;
    }
    dotHex = COL_GOLD;
    title = L"GTA 5 не найдена";
    sub = L"Проверьте Настройки или воспользуйтесь ссылками на главной.";
}

std::wstring HeroChipText(const AppState& app, uint32_t& dotHex) {
    const RuntimeData& rt = app.rt;
    if (rt.busy && rt.state == 1) { dotHex = COL_ACCENT; return L"Сканирование…"; }
    if (rt.busy && rt.state == 2) { dotHex = COL_ACCENT; return L"Выполняется…"; }
    if (rt.state == 3) { dotHex = COL_RED; return L"Ошибка"; }
    if (rt.detection.best.found) {
        dotHex = COL_ACCENT;
        if (app.gameRunning || rt.state == 4) return L"Игра запущена";
        return L"GTA 5 найдена";
    }
    if (rt.state == 4) { dotHex = COL_ACCENT; return L"Установка запущена"; }
    if (detect::SourceIndexForInstall(rt.detection) >= 0) { dotHex = COL_GOLD; return L"Нужна установка"; }
    if (!rt.detection.scanned) { dotHex = COL_TEXT3; return L"Ожидание"; }
    dotHex = COL_GOLD;
    return L"GTA 5 не найдена";
}

std::wstring SourceStateLabel(const AppState& app, int index) {
    if (index < 0 || index > 2) return L"";
    if (app.rt.busy && app.rt.state == 1) return L"Проверяется…";
    const SourceInfo& s = app.rt.detection.sources[index];
    switch (s.state) {
        case SourceState::Installed: return L"Установлена";
        case SourceState::LauncherOnly: return L"Лаунчер найден";
        default: break;
    }
    return app.rt.detection.scanned ? L"Не найдена" : L"Не проверялась";
}

// ------------------------------------------------------------------ background
void DrawBackground(Graphics& g, AppState& app) {
    float scale = app.dpiScale > 0.1f ? app.dpiScale : 1.0f;
    if (!g_bgCache || std::fabs(g_bgScale - scale) > 0.001f) BuildBackgroundCache(scale);
    g.SetCompositingMode(CompositingModeSourceCopy);
    g.DrawImage(g_bgCache, RectF(0.0f, 0.0f, WIN_W, WIN_H));
    g.SetCompositingMode(CompositingModeSourceOver);
}

// ------------------------------------------------------------------ sidebar
void DrawSidebar(Graphics& g, AppState& app) {
    // panel
    LinearGradientBrush panel(PointF(0.0f, 0.0f), PointF(0.0f, WIN_H), C(0x0D1219, 0.90f), C(0x080B0F, 0.96f));
    g.FillRectangle(&panel, 0.0f, 0.0f, SIDEBAR_W, WIN_H);
    {
        GraphicsState st = g.Save();
        g.SetClip(RectF(0.0f, 0.0f, SIDEBAR_W, WIN_H));
        FillGlow(g, 22.0f, 10.0f, 250.0f, 200.0f, COL_ACCENT, 0.11f);
        FillGlow(g, 230.0f, 740.0f, 260.0f, 220.0f, COL_ACCENT2, 0.07f);
        g.Restore(st);
    }

    // right border with a soft vertical fade
    {
        Color cols[3] = {Color(0, 255, 255, 255), Color(40, 255, 255, 255), Color(0, 255, 255, 255)};
        REAL pos[3] = {0.0f, 0.42f, 1.0f};
        LinearGradientBrush br(PointF(0.0f, 0.0f), PointF(0.0f, WIN_H), cols[0], cols[0]);
        br.SetInterpolationColors(cols, pos, 3);
        Pen pen(&br, 1.0f);
        g.DrawLine(&pen, SIDEBAR_W - 0.5f, 0.0f, SIDEBAR_W - 0.5f, WIN_H);
    }

    // brand
    brand::DrawMark(g, RectF(24.0f, 24.0f, 54.0f, 54.0f), 15.0f, true);
    {
        float tx = 92.0f;
        DT(g, L"GTA ", F.brand, tx, 29.0f, C(COL_TEXT));
        float w1 = TW(g, L"GTA ", F.brand);
        DT(g, L"V", F.brand, tx + w1, 29.0f, C(COL_ACCENT));
        DTSpaced(g, L"ЛАУНЧЕР", F.label, tx + 1.0f, 56.0f, C(COL_TEXT3), 2.0f);
    }

    // nav section
    DTSpaced(g, L"МЕНЮ", F.label, 32.0f, 102.0f, C(COL_TEXT3, 0.9f), 1.8f);
    DrawNavItem(g, app, ID_NAV_LAUNCH, RectF(18.0f, 122.0f, 200.0f, 44.0f), 0xE80F, L"Главная", app.page == PAGE_LAUNCH);
    DrawNavItem(g, app, ID_NAV_SETTINGS, RectF(18.0f, 172.0f, 200.0f, 44.0f), 0xE713, L"Настройки", app.page == PAGE_SETTINGS);
    DrawNavItem(g, app, ID_NAV_ABOUT, RectF(18.0f, 222.0f, 200.0f, 44.0f), 0xE946, L"О программе", app.page == PAGE_ABOUT);

    // divider
    {
        LinearGradientBrush dl(PointF(30.0f, 0.0f), PointF(206.0f, 0.0f), C(0xFFFFFF, 0.0f), C(0xFFFFFF, 0.0f));
        Color cols[3] = {C(0xFFFFFF, 0.0f), C(0xFFFFFF, 0.10f), C(0xFFFFFF, 0.0f)};
        REAL pos[3] = {0.0f, 0.5f, 1.0f};
        dl.SetInterpolationColors(cols, pos, 3);
        Pen p(&dl, 1.0f);
        g.DrawLine(&p, 30.0f, 287.0f, 206.0f, 287.0f);
    }

    // how it works
    DTSpaced(g, L"КАК ЭТО РАБОТАЕТ", F.label, 32.0f, 304.0f, C(COL_TEXT3, 0.9f), 1.6f);
    struct Step { const wchar_t* title; const wchar_t* desc; };
    static const Step steps[3] = {
        {L"Сканируем ПК", L"Steam, Epic Games, Rockstar и диски"},
        {L"Находим игру", L"Проверяем реестр и папки"},
        {L"Запускаем в один клик", L"Напрямую или через лаунчер"},
    };
    for (int i = 0; i < 3; ++i) {
        float baseY = 330.0f + i * 60.0f;
        float cx = 42.0f, cy = baseY + 11.0f;
        FillCircle(g, cx, cy, 11.0f, C(COL_ACCENT, 0.10f));
        Pen ring(C(COL_ACCENT, 0.24f), 1.0f);
        g.DrawEllipse(&ring, cx - 11.0f, cy - 11.0f, 22.0f, 22.0f);
        std::wstring num = std::to_wstring(i + 1);
        DTC(g, num, F.smallB, cx, cy, C(COL_ACCENT_SOFT));
        LM(g, steps[i].title, F.bodyB, 62.0f, cy, C(0xE8EDF3));
        auto lines = WrapText(g, steps[i].desc, F.tiny, 146.0f, 2);
        float ly = baseY + 25.0f;
        for (size_t k = 0; k < lines.size(); ++k) {
            DT(g, lines[k], F.tiny, 62.0f, ly + k * 13.5f, C(COL_TEXT3));
        }
    }

    // status card
    RectF sc(18.0f, 556.0f, 200.0f, 140.0f);
    DrawCard(g, sc, 16.0f, 0.0f);
    DTSpaced(g, L"СОСТОЯНИЕ", F.label, sc.X + 16.0f, sc.Y + 15.0f, C(COL_TEXT3, 0.9f), 1.6f);
    std::wstring title, sub;
    uint32_t dotHex = COL_ACCENT;
    StatusVisual(app, title, sub, dotHex);
    bool pulse = app.rt.busy;
    float pa = pulse ? (0.72f + 0.28f * std::sin((float)app.now * 5.2f)) : 1.0f;
    FillGlow(g, sc.X + 21.0f, sc.Y + 43.0f, 10.0f, 10.0f, dotHex, 0.38f * pa);
    FillCircle(g, sc.X + 21.0f, sc.Y + 43.0f, 3.6f, C(dotHex, pa));
    LM(g, Ellipsis(g, title, F.smallB, sc.Width - 50.0f), F.smallB, sc.X + 33.0f, sc.Y + 43.0f, C(COL_TEXT));
    {
        auto lines = WrapText(g, sub, F.tiny, sc.Width - 32.0f, 3);
        float ly = sc.Y + 59.0f;
        for (size_t k = 0; k < lines.size(); ++k) {
            DT(g, lines[k], F.tiny, sc.X + 16.0f, ly + k * 14.0f, C(COL_TEXT2, 0.92f));
        }
    }
    if (app.rt.busy) {
        RectF bar(sc.X + 16.0f, sc.Y + sc.Height - 19.0f, sc.Width - 32.0f, 4.0f);
        float p = app.rt.state == 1 ? app.rt.progress : app.rt.progress > 0 ? app.rt.progress : 0.0f;
        ProgressBar(g, bar, p, app.now, true);
    }
}

// ------------------------------------------------------------------ titlebar
void DrawTitlebar(Graphics& g, AppState& app) {
    RectF closeR(WIN_W - 16.0f - 38.0f, 14.0f, 38.0f, 30.0f);
    RectF minR(closeR.X - 8.0f - 38.0f, 14.0f, 38.0f, 30.0f);
    DrawIconButton(g, app, ID_BTN_MIN, minR, 0xE921, true, false);
    DrawIconButton(g, app, ID_BTN_CLOSE, closeR, 0xE8BB, true, true);
}

// ------------------------------------------------------------------ launch page
void DrawPageLaunch(Graphics& g, AppState& app) {
    const RuntimeData& rt = app.rt;
    const bool scanning = rt.busy && rt.state == 1;
    const bool working = rt.busy && rt.state == 2;
    const bool error = !rt.busy && rt.state == 3;
    const bool hasGame = rt.detection.best.found;
    const int instIdx = detect::SourceIndexForInstall(rt.detection);
    const bool hasLauncher = instIdx >= 0;

    // header
    DT(g, L"Главная", F.h1, CONTENT_X, 24.0f, C(COL_TEXT));
    DT(g, L"Быстрый запуск GTA 5 и автопоиск установленной игры", F.small, CONTENT_X + 1.0f, 68.0f, C(COL_TEXT2));
    {
        uint32_t chipDot = COL_ACCENT;
        std::wstring chipText = HeroChipText(app, chipDot);
        float chipW = std::max(172.0f, TW(g, chipText, F.smallB) + 54.0f);
        DrawStatusChip(g, RectF(CONTENT_X + CONTENT_W - chipW, 38.0f, chipW, 34.0f), chipText, chipDot,
                       chipDot == COL_RED ? 0xFFD5D5 : chipDot == COL_GOLD ? COL_GOLD_SOFT : COL_ACCENT_SOFT);
    }

    // hero card
    RectF hero(CONTENT_X, 122.0f, CONTENT_W, 244.0f);
    DrawCard(g, hero, 22.0f, 0.0f);

    const float tileX = hero.X + 28.0f;   // 300
    const float tileY = hero.Y + 38.0f;   // 160
    const float tileS = 126.0f;
    const float tx = tileX + tileS + 20.0f;  // 446
    const float tr = hero.X + hero.Width - 28.0f;  // 1056
    const float tw = tr - tx;  // 610

    // inner glows (clipped to the card)
    {
        GraphicsState st = g.Save();
        GraphicsPath cp;
        RoundPath(cp, RectF(hero.X + 1.5f, hero.Y + 1.5f, hero.Width - 3.0f, hero.Height - 3.0f), 21.0f);
        g.SetClip(&cp, CombineModeIntersect);
        if (!scanning && !working && !error) {
            if (hasGame) {
                FillGlow(g, tileX + tileS * 0.5f, tileY + tileS * 0.5f, 150.0f, 150.0f, COL_ACCENT, 0.15f);
                FillGlow(g, hero.X + hero.Width - 20.0f, hero.Y + 10.0f, 220.0f, 150.0f, COL_ACCENT, 0.045f);
            } else {
                FillGlow(g, tileX + tileS * 0.5f, tileY + tileS * 0.5f, 150.0f, 150.0f, COL_GOLD, 0.10f);
                FillGlow(g, hero.X + hero.Width - 20.0f, hero.Y + 10.0f, 220.0f, 150.0f, COL_GOLD, 0.035f);
            }
        } else if (scanning || working) {
            FillGlow(g, tileX + tileS * 0.5f, tileY + tileS * 0.5f, 150.0f, 150.0f, COL_ACCENT, 0.11f);
            FillGlow(g, hero.X + hero.Width - 20.0f, hero.Y + 10.0f, 220.0f, 150.0f, COL_ACCENT, 0.04f);
        } else {
            FillGlow(g, tileX + tileS * 0.5f, tileY + tileS * 0.5f, 150.0f, 150.0f, COL_RED, 0.10f);
        }
        g.Restore(st);
    }

    // rescan button (top-right of hero)
    DrawIconButton(g, app, ID_BTN_RESCAN, RectF(hero.X + hero.Width - 16.0f - 38.0f, hero.Y + 14.0f, 38.0f, 38.0f),
                   0xE72C, !rt.busy, false);

    if (scanning || working) {
        // spinner tile
        float scx = tileX + tileS * 0.5f;
        float scy = tileY + tileS * 0.5f;
        FillCircle(g, scx, scy, 42.0f, C(0xFFFFFF, 0.025f));
        Pen track(C(0xFFFFFF, 0.08f), 3.4f);
        g.DrawEllipse(&track, scx - 27.0f, scy - 27.0f, 54.0f, 54.0f);
        DrawSpinner(g, scx, scy, 27.0f, app.now, C(0xFFFFFF, 0.0f), C(COL_ACCENT), 3.6f);
        FillGlow(g, scx, scy, 52.0f, 52.0f, COL_ACCENT, 0.10f + 0.05f * std::sin((float)app.now * 3.0f));

        Eyebrow(g, scanning ? L"ПОИСК ИГРЫ" : L"ВЫПОЛНЯЕТСЯ", tx, hero.Y + 32.0f, COL_ACCENT);
        std::wstring title = rt.title;
        if (title.empty()) title = scanning ? L"Сканируем компьютер…" : L"Выполняется…";
        DT(g, Ellipsis(g, title, F.h1, tw), F.h1, tx, hero.Y + 52.0f, C(COL_TEXT));
        std::wstring sub = rt.sub;
        if (sub.empty()) sub = scanning ? L"Проверяем установленные лаунчеры и игру" : L"Подождите немного…";
        {
            auto lines = WrapText(g, sub, F.small, tw, 2);
            float ly = hero.Y + 98.0f;
            for (size_t k = 0; k < lines.size(); ++k) DT(g, lines[k], F.small, tx, ly + k * 18.0f, C(COL_TEXT2));
        }
        float barY = hero.Y + 146.0f;
        float barW = tw - 74.0f;
        RectF bar(tx, barY, barW, 8.0f);
        float prog = scanning ? rt.progress : -1.0f;
        ProgressBar(g, bar, prog, app.now, true);
        if (scanning && prog > 0.004f) {
            int pct = (int)std::lround(std::max(0.0f, std::min(1.0f, prog)) * 100.0f);
            LM(g, std::to_wstring(pct) + L"%", F.smallB, tx + barW + 14.0f, barY + 4.0f, C(COL_ACCENT_SOFT));
        }
        DT(g, scanning ? L"Проверяем лаунчеры, реестр и папки на дисках — это может занять до минуты."
                       : L"Если ничего не происходит, проверьте журнал событий ниже.",
           F.tiny, tx, hero.Y + 170.0f, C(COL_TEXT3));
    } else if (error) {
        float scx = tileX + tileS * 0.5f;
        float scy = tileY + tileS * 0.5f;
        FillRR(g, RectF(tileX, tileY, tileS, tileS), 30.0f, C(COL_RED, 0.10f));
        StrokeRR(g, RectF(tileX, tileY, tileS, tileS), 30.0f, C(COL_RED, 0.32f), 1.2f);
        FillCircle(g, scx, scy, 34.0f, C(COL_RED, 0.14f));
        Glyph(g, 0xE783, F.iconHuge, RectF(scx - 24.0f, scy - 24.0f, 48.0f, 48.0f), C(0xFFB0B0));

        Eyebrow(g, L"ОШИБКА", tx, hero.Y + 32.0f, COL_RED);
        std::wstring title = rt.title.empty() ? L"Не удалось выполнить действие" : rt.title;
        DT(g, Ellipsis(g, title, F.h1, tw), F.h1, tx, hero.Y + 52.0f, C(COL_TEXT));
        std::wstring sub = rt.sub.empty() ? L"Попробуйте повторить действие или проверьте настройки." : rt.sub;
        {
            auto lines = WrapText(g, sub, F.small, tw, 3);
            float ly = hero.Y + 98.0f;
            for (size_t k = 0; k < lines.size(); ++k) DT(g, lines[k], F.small, tx, ly + k * 18.0f, C(COL_TEXT2));
        }
        std::vector<BtnPlan> btns = {
            {L"Повторить сканирование", ID_BTN_RESCAN, 0, 0xE72C, 0},
            {L"Открыть настройки", ID_NAV_SETTINGS, 1, 0xE713, 0},
        };
        LayoutButtons(g, btns, tw);
        DrawButtonRow(g, app, btns, tx, hero.Y + 164.0f, 46.0f);
    } else if (hasGame) {
        // installed
        const GameInstall& best = rt.detection.best;
        brand::DrawMark(g, RectF(tileX, tileY, tileS, tileS), 30.0f, true);

        Eyebrow(g, util::Upper(best.sourceName) + L" · ИГРА НАЙДЕНА", tx, hero.Y + 30.0f, COL_ACCENT);
        if (app.gameRunning) {
            std::wstring on = L"ЗАПУЩЕНА";
            float ow = TWSpaced(g, on, F.label, 1.5f);
            float onRight = hero.X + hero.Width - 16.0f - 38.0f - 14.0f;  // left of the rescan button
            RM(g, on, F.label, onRight, hero.Y + 37.0f, C(COL_ACCENT_SOFT));
            FillGlow(g, onRight - ow - 10.0f, hero.Y + 37.0f, 8.0f, 8.0f, COL_ACCENT, 0.4f);
            FillCircle(g, onRight - ow - 10.0f, hero.Y + 37.0f, 3.2f, C(COL_ACCENT));
        }
        DT(g, L"Grand Theft Auto V", F.h1, tx, hero.Y + 46.0f, C(COL_TEXT));

        // path pill
        {
            RectF pill(tx, hero.Y + 94.0f, tw, 34.0f);
            FillRR(g, pill, 11.0f, C(0x080B0F, 0.62f));
            StrokeRR(g, pill, 11.0f, C(0xFFFFFF, 0.07f), 1.0f);
            Glyph(g, 0xE838, F.iconSm, RectF(pill.X + 8.0f, pill.Y, 22.0f, pill.Height), C(COL_TEXT3));
            LM(g, Ellipsis(g, best.installPath, F.mono, pill.Width - 48.0f), F.mono, pill.X + 36.0f,
               pill.Y + pill.Height * 0.5f, C(COL_TEXT2));
        }

        // primary actions
        float by = hero.Y + 156.0f;
        DrawButton(g, app, ID_BTN_LAUNCH, RectF(tx, by, 212.0f, 48.0f), L"Запустить GTA 5", 0, 0xE768, true, F.buttonLg);
        DrawButton(g, app, ID_BTN_FOLDER, RectF(tx + 212.0f + 12.0f, by, 170.0f, 48.0f), L"Открыть папку", 1, 0xE838);

        // right-hand hint
        {
            std::wstring hint = app.gameRunning ? L"Игра уже запущена" : L"Запуск через " + best.sourceName;
            uint32_t hc = app.gameRunning ? COL_ACCENT : COL_TEXT3;
            float hw = TW(g, hint, F.small);
            float hy = by + 24.0f;
            if (app.gameRunning) FillCircle(g, tr - hw - 10.0f, hy, 3.0f, C(COL_ACCENT));
            RM(g, Ellipsis(g, hint, F.small, 190.0f), F.small, tr, hy, C(hc));
            if (!app.cfg.args.empty()) {
                RM(g, Ellipsis(g, L"Аргументы: " + app.cfg.args, F.tiny, 200.0f), F.tiny, tr, hy + 17.0f, C(COL_TEXT4));
            }
        }
    } else if (hasLauncher) {
        // launcher present, game not installed
        const SourceInfo& ls = rt.detection.sources[instIdx];
        brand::DrawMark(g, RectF(tileX, tileY, tileS, tileS), 30.0f, true);

        Eyebrow(g, L"ЛАУНЧЕР НАЙДЕН · ТРЕБУЕТСЯ УСТАНОВКА", tx, hero.Y + 30.0f, COL_GOLD);
        DT(g, L"GTA 5 не установлена", F.h1, tx, hero.Y + 48.0f, C(COL_TEXT));
        {
            std::wstring sub = L"Лаунчер " + ls.name +
                               L" уже установлен на компьютере. Запустите установку игры через него — или выберите другой способ.";
            auto lines = WrapText(g, sub, F.small, tw, 2);
            float ly = hero.Y + 94.0f;
            for (size_t k = 0; k < lines.size(); ++k) DT(g, lines[k], F.small, tx, ly + k * 18.0f, C(COL_TEXT2));
        }
        std::vector<BtnPlan> btns = {
            {L"Установить через " + ShortSourceName(ls), ID_BTN_INSTALL, 0, 0xE896, 0},
            {L"Купить на SteamBalance", ID_BTN_BUY, 3, 0xE7BF, 0},
            {L"Скачать с GoFrag", ID_BTN_DOWNLOAD, 1, 0xE896, 0},
        };
        LayoutButtons(g, btns, tw);
        DrawButtonRow(g, app, btns, tx, hero.Y + 164.0f, 48.0f);
    } else {
        // nothing found
        brand::DrawMark(g, RectF(tileX, tileY, tileS, tileS), 30.0f, true);

        Eyebrow(g, L"ИГРА НЕ НАЙДЕНА", tx, hero.Y + 30.0f, COL_GOLD);
        DT(g, L"GTA 5 не найдена на компьютере", F.h1, tx, hero.Y + 48.0f, C(COL_TEXT));
        {
            std::wstring sub = L"Проверили Steam, Epic Games, Rockstar Games, реестр и папки на дисках. "
                               L"Купите лицензию на SteamBalance или скачайте сборку с GoFrag — ссылки откроются в браузере.";
            auto lines = WrapText(g, sub, F.small, tw, 3);
            float ly = hero.Y + 94.0f;
            for (size_t k = 0; k < lines.size(); ++k) DT(g, lines[k], F.small, tx, ly + k * 18.0f, C(COL_TEXT2));
        }
        std::vector<BtnPlan> btns = {
            {L"Купить на SteamBalance", ID_BTN_BUY, 3, 0xE7BF, 0},
            {L"Скачать с GoFrag", ID_BTN_DOWNLOAD, 1, 0xE896, 0},
            {L"Указать путь", ID_NAV_SETTINGS, 1, 0xE838, 0},
        };
        LayoutButtons(g, btns, tw);
        DrawButtonRow(g, app, btns, tx, hero.Y + 170.0f, 46.0f);
    }

    // ------------------------------------------------------------------ source cards
    static const wchar_t* kIds[3] = {L"steam", L"epic", L"rockstar"};
    static const wchar_t* kNames[3] = {L"Steam", L"Epic Games", L"Rockstar Games"};
    const float cardY = 382.0f;
    const float cardH = 88.0f;
    const float cardW = (CONTENT_W - 28.0f) / 3.0f;
    for (int i = 0; i < 3; ++i) {
        const SourceInfo& s = rt.detection.sources[i];
        float cx = CONTENT_X + i * (cardW + 14.0f);
        RectF r(cx, cardY, cardW, cardH);
        bool clickable = !rt.busy && (s.state == SourceState::Installed || (s.state == SourceState::LauncherOnly && s.launcherFound));
        uint32_t hovHex = s.state == SourceState::Installed ? COL_ACCENT : COL_GOLD;
        float hv = clickable ? Ease(app, ID_SRC_STEAM + i, MouseIn(app, r)) : 0.0f;
        if (clickable) AddHit(ID_SRC_STEAM + i, r);
        DrawCard(g, r, 18.0f, hv, hovHex);

        // subtle tinted corner glow for the source state
        {
            GraphicsState st = g.Save();
            GraphicsPath cp;
            RoundPath(cp, RectF(r.X + 1.5f, r.Y + 1.5f, r.Width - 3.0f, r.Height - 3.0f), 16.5f);
            g.SetClip(&cp, CombineModeIntersect);
            if (s.state == SourceState::Installed) FillGlow(g, r.X + 35.0f, r.Y + 34.0f, 82.0f, 74.0f, COL_ACCENT, 0.10f);
            else if (s.state == SourceState::LauncherOnly) FillGlow(g, r.X + 35.0f, r.Y + 34.0f, 82.0f, 74.0f, COL_GOLD, 0.08f);
            if (hv > 0.01f) FillGlow(g, r.X + r.Width - 10.0f, r.Y + 8.0f, 110.0f, 80.0f, hovHex, 0.06f * hv);
            g.Restore(st);
        }

        brand::DrawSourceLogo(g, kIds[i], RectF(r.X + 16.0f, r.Y + 14.0f, 38.0f, 38.0f));
        std::wstring nm = s.name.empty() ? std::wstring(kNames[i]) : s.name;
        LM(g, Ellipsis(g, nm, F.bodyB, r.Width - 64.0f - 92.0f), F.bodyB, r.X + 64.0f, r.Y + 25.0f, C(COL_TEXT));

        // state label with dot
        std::wstring label = SourceStateLabel(app, i);
        uint32_t dotHex = 0x5B6675;
        uint32_t txtHex = COL_TEXT3;
        if (scanning) {
            dotHex = COL_ACCENT;
            txtHex = COL_TEXT2;
        } else if (s.state == SourceState::Installed) {
            dotHex = COL_ACCENT;
            txtHex = 0x9BE7B4;
        } else if (s.state == SourceState::LauncherOnly) {
            dotHex = COL_GOLD;
            txtHex = COL_GOLD_SOFT;
        }
        float dotA = scanning ? (0.55f + 0.45f * std::sin((float)app.now * 5.0f + i)) : 1.0f;
        FillGlow(g, r.X + 69.0f, r.Y + 45.5f, 7.0f, 7.0f, dotHex, 0.30f * dotA);
        FillCircle(g, r.X + 69.0f, r.Y + 45.5f, 3.0f, C(dotHex, dotA));
        LM(g, Ellipsis(g, label, F.small, r.Width - 78.0f - 78.0f), F.small, r.X + 78.0f, r.Y + 45.5f, C(txtHex));

        // right action hint
        if (!scanning) {
            std::wstring action;
            uint32_t aHex = COL_TEXT2;
            if (s.state == SourceState::Installed) { action = L"Запустить"; aHex = COL_ACCENT; }
            else if (s.state == SourceState::LauncherOnly) { action = L"Установить"; aHex = COL_GOLD; }
            if (!action.empty()) {
                uint32_t c = rt.busy ? Mix(aHex, COL_TEXT3, 0.65f) : aHex;
                RM(g, action, F.smallB, r.X + r.Width - 32.0f, r.Y + 26.0f, C(c));
                Glyph(g, 0xE76C, F.iconSm, RectF(r.X + r.Width - 37.0f, r.Y + 19.5f, 18.0f, 14.0f), C(c));
            }
        }

        // divider + bottom info line
        Pen sep(C(0xFFFFFF, 0.055f), 1.0f);
        g.DrawLine(&sep, r.X + 16.0f, r.Y + 59.5f, r.X + r.Width - 16.0f, r.Y + 59.5f);
        std::wstring info;
        if (scanning) info = L"Ожидание результата…";
        else if (s.state == SourceState::Installed) info = s.installPath.empty() ? L"Папка не указана" : s.installPath;
        else if (s.state == SourceState::LauncherOnly) info = s.launcherPath.empty() ? L"Лаунчер обнаружен" : s.launcherPath;
        else info = L"Не обнаружено на компьютере";
        LM(g, Ellipsis(g, info, F.tiny, r.Width - 32.0f), F.tiny, r.X + 16.0f, r.Y + 71.0f,
           C(s.state == SourceState::NotFound && !scanning ? COL_TEXT4 : COL_TEXT3));
    }

    // ------------------------------------------------------------------ log card
    RectF lr(CONTENT_X, 484.0f, CONTENT_W, 198.0f);
    DrawCard(g, lr, 20.0f, 0.0f);
    Glyph(g, 0xE756, F.icon, RectF(lr.X + 18.0f, lr.Y + 10.0f, 26.0f, 26.0f), C(COL_ACCENT, 0.92f));
    LM(g, L"Журнал событий", F.bodyB, lr.X + 48.0f, lr.Y + 23.0f, C(COL_TEXT));
    RM(g, L"Последние события", F.tiny, lr.X + lr.Width - 22.0f, lr.Y + 23.0f, C(COL_TEXT3));
    {
        Pen sep(C(0xFFFFFF, 0.055f), 1.0f);
        g.DrawLine(&sep, lr.X + 22.0f, lr.Y + 44.5f, lr.X + lr.Width - 22.0f, lr.Y + 44.5f);
    }
    {
        const auto& logs = rt.logs;
        size_t total = logs.size();
        size_t show = std::min<size_t>(total, 6);
        size_t start = total - show;
        if (show == 0) {
            LM(g, L"Событий пока нет — запустите сканирование или выполните действие.", F.small, lr.X + 38.0f, lr.Y + 59.0f, C(COL_TEXT3));
        }
        for (size_t k = 0; k < show; ++k) {
            const LogEntry& e = logs[start + k];
            float cy = lr.Y + 59.5f + (float)k * 21.8f;
            uint32_t dotHex = 0x7FA7DD;
            uint32_t textHex = 0xAEB9C7;
            if (e.level == 1) { dotHex = COL_ACCENT; textHex = 0xC5EFD4; }
            else if (e.level == 2) { dotHex = COL_RED; textHex = 0xFFC0C0; }
            else if (e.level == 3) { dotHex = COL_GOLD; textHex = 0xF2D8A2; }
            FillGlow(g, lr.X + 28.0f, cy, 7.0f, 7.0f, dotHex, 0.28f);
            FillCircle(g, lr.X + 28.0f, cy, 2.7f, C(dotHex));
            bool newest = (k + 1 == show);
            LM(g, Ellipsis(g, e.text, F.small, lr.Width - 38.0f - 24.0f), F.small, lr.X + 38.0f, cy,
               C(textHex, newest ? 1.0f : 0.86f));
        }
    }
}

// ------------------------------------------------------------------ settings page
void DrawPageSettings(Graphics& g, AppState& app) {
    DT(g, L"Настройки", F.h1, CONTENT_X, 24.0f, C(COL_TEXT));
    DT(g, L"Путь к игре и дополнительные параметры запуска", F.small, CONTENT_X + 1.0f, 68.0f, C(COL_TEXT2));

    // ---------------- card 1: game folder
    RectF c1(CONTENT_X, 118.0f, CONTENT_W, 190.0f);
    DrawCard(g, c1, 20.0f, 0.0f);
    DT(g, L"Папка с игрой", F.h3, c1.X + 26.0f, c1.Y + 20.0f, C(COL_TEXT));
    DT(g, L"Укажите папку с GTA 5 или файл GTA5.exe / PlayGTAV.exe, если игра установлена в нестандартном месте.",
       F.small, c1.X + 26.0f, c1.Y + 47.0f, C(COL_TEXT2));

    const float inX = c1.X + 26.0f;
    const float inY = c1.Y + 82.0f;
    const float inH = 48.0f;
    DrawInput(g, app, ID_IN_PATH, RectF(inX, inY, 554.0f, inH), app.pathInput,
              L"Например: C:\\Games\\Grand Theft Auto V", 320, 0xE838);
    DrawButton(g, app, ID_BTN_BROWSE, RectF(inX + 554.0f + 10.0f, inY, 140.0f, inH), L"Обзор", 1, 0xE838);
    DrawIconButton(g, app, ID_BTN_CLEAR_PATH, RectF(inX + 554.0f + 10.0f + 140.0f + 10.0f, inY, 46.0f, inH),
                   0xE894, !app.pathInput.empty(), true);

    // live validation hint
    {
        float hx = c1.X + 26.0f;
        float hy = c1.Y + 143.0f;
        std::wstring trimmed = util::Trim(app.pathInput);
        if (trimmed.empty()) {
            LM(g, L"Путь не указан — поиск игры выполняется автоматически.", F.small, hx, hy, C(COL_TEXT3));
        } else {
            std::wstring dir, exe;
            if (detect::ValidateManual(trimmed, dir, exe)) {
                Glyph(g, 0xE73E, F.iconSm, RectF(hx - 2.0f, hy - 8.0f, 16.0f, 16.0f), C(COL_ACCENT));
                LM(g, Ellipsis(g, L"Игра найдена: " + exe, F.small, c1.Width - 26.0f - 22.0f - 22.0f - 20.0f), F.small,
                   hx + 20.0f, hy, C(COL_ACCENT_SOFT));
            } else {
                Glyph(g, 0xE7BA, F.iconSm, RectF(hx - 2.0f, hy - 8.0f, 16.0f, 16.0f), C(COL_GOLD));
                LM(g, L"Путь не найден. Проверьте папку или укажите файл GTA5.exe.", F.small, hx + 20.0f, hy, C(COL_GOLD_SOFT));
            }
        }
    }

    // ---------------- card 2: launch arguments
    RectF c2(CONTENT_X, 322.0f, CONTENT_W, 178.0f);
    DrawCard(g, c2, 20.0f, 0.0f);
    DT(g, L"Аргументы запуска", F.h3, c2.X + 26.0f, c2.Y + 20.0f, C(COL_TEXT));
    DT(g, L"Дополнительные параметры командной строки. Используются при прямом запуске исполняемого файла игры.",
       F.small, c2.X + 26.0f, c2.Y + 47.0f, C(COL_TEXT2));
    DrawInput(g, app, ID_IN_ARGS, RectF(c2.X + 26.0f, c2.Y + 80.0f, 760.0f, 48.0f), app.argsInput,
              L"Например: -fullscreen -noBlockOnFocus", 260, 0xE756);
    LM(g, L"Аргументы передаются только при прямом запуске EXE; Steam и Epic запускают игру без них.", F.small,
       c2.X + 26.0f, c2.Y + 149.0f, C(COL_TEXT3));

    // ---------------- actions
    const float ay = 514.0f;
    DrawButton(g, app, ID_BTN_SAVE, RectF(CONTENT_X, ay, 196.0f, 48.0f), L"Сохранить", 0, 0xE74E, true, F.button);
    DrawButton(g, app, ID_BTN_RESET, RectF(CONTENT_X + 196.0f + 12.0f, ay, 206.0f, 48.0f), L"Сбросить настройки", 1, 0xE7A7);

    if (app.savedFlash > 0.0f) {
        float a = std::min(1.0f, app.savedFlash / 0.35f);
        std::wstring msg = L"Настройки сохранены";
        float mw = TW(g, msg, F.smallB);
        float rightEdge = CONTENT_X + CONTENT_W;
        float cy = ay + 24.0f;
        float cx = rightEdge - mw - 24.0f;
        FillCircle(g, cx, cy, 10.0f, C(COL_ACCENT, 0.16f * a));
        Glyph(g, 0xE73E, F.iconSm, RectF(cx - 9.0f, cy - 9.0f, 18.0f, 18.0f), C(COL_ACCENT, a));
        RM(g, msg, F.smallB, rightEdge, cy, C(COL_ACCENT_SOFT, a));
    }

    // ---------------- config file footer
    DTSpaced(g, L"ФАЙЛ НАСТРОЕК", F.label, CONTENT_X + 2.0f, 592.0f, C(COL_TEXT3, 0.9f), 1.6f);
    RectF pill(CONTENT_X, 612.0f, 650.0f, 40.0f);
    FillRR(g, pill, 11.0f, C(0x080B0F, 0.58f));
    StrokeRR(g, pill, 11.0f, C(0xFFFFFF, 0.06f), 1.0f);
    Glyph(g, 0xE7C3, F.iconSm, RectF(pill.X + 10.0f, pill.Y, 22.0f, pill.Height), C(COL_TEXT3));
    LM(g, Ellipsis(g, app.configPath, F.mono, pill.Width - 48.0f), F.mono, pill.X + 38.0f, pill.Y + pill.Height * 0.5f,
       C(COL_TEXT2));
    DrawButton(g, app, ID_BTN_OPEN_CONFIG, RectF(CONTENT_X + 650.0f + 12.0f, 612.0f, 150.0f, 40.0f), L"Показать файл", 1,
               0xE838, true, F.smallB);
    DT(g, L"Изменения вступают в силу после нажатия «Сохранить». После сохранения лаунчер заново проверит компьютер.",
       F.tiny, CONTENT_X + 1.0f, 668.0f, C(COL_TEXT3));
}

// ------------------------------------------------------------------ about page
void DrawPageAbout(Graphics& g, AppState& app) {
    DT(g, L"О программе", F.h1, CONTENT_X, 24.0f, C(COL_TEXT));
    DT(g, L"GTA V Launcher — удобный запуск GTA 5 на Windows", F.small, CONTENT_X + 1.0f, 68.0f, C(COL_TEXT2));

    // ---------------- hero card
    RectF card(CONTENT_X, 118.0f, CONTENT_W, 224.0f);
    DrawCard(g, card, 22.0f, 0.0f);
    {
        GraphicsState st = g.Save();
        GraphicsPath cp;
        RoundPath(cp, RectF(card.X + 1.5f, card.Y + 1.5f, card.Width - 3.0f, card.Height - 3.0f), 21.0f);
        g.SetClip(&cp, CombineModeIntersect);
        FillGlow(g, card.X + 96.0f, card.Y + 108.0f, 160.0f, 150.0f, COL_ACCENT, 0.14f);
        FillGlow(g, card.X + card.Width - 30.0f, card.Y + 10.0f, 240.0f, 150.0f, COL_ACCENT2, 0.05f);
        g.Restore(st);
    }

    brand::DrawMark(g, RectF(card.X + 30.0f, card.Y + 42.0f, 132.0f, 132.0f), 31.0f, true);

    const float hx = card.X + 190.0f;
    const float hr = card.X + card.Width - 28.0f;
    const float hw = hr - hx;
    Eyebrow(g, L"GTA V LAUNCHER", hx, card.Y + 30.0f, COL_ACCENT);

    // version pill
    {
        RectF vp(hr - 72.0f, card.Y + 28.0f, 72.0f, 24.0f);
        FillRR(g, vp, 12.0f, C(COL_ACCENT, 0.12f));
        StrokeRR(g, vp, 12.0f, C(COL_ACCENT, 0.34f), 1.0f);
        DTC(g, L"v1.0.0", F.smallB, vp.X + vp.Width * 0.5f, vp.Y + vp.Height * 0.5f, C(COL_ACCENT_SOFT));
    }

    DT(g, L"Всё для запуска GTA 5 в одном окне", F.h2, hx, card.Y + 52.0f, C(COL_TEXT));
    {
        std::wstring desc = L"Лаунчер находит установленную GTA 5 в Steam, Epic Games, Rockstar Games и на дисках компьютера, "
                            L"помогает установить игру через доступный лаунчер и запускает её в один клик.";
        auto lines = WrapText(g, desc, F.body, hw, 2);
        float ly = card.Y + 88.0f;
        for (size_t k = 0; k < lines.size(); ++k) DT(g, lines[k], F.body, hx, ly + k * 20.0f, C(COL_TEXT2));
    }

    // feature pills
    {
        static const wchar_t* feats[] = {L"Автопоиск игры", L"Steam · Epic · Rockstar", L"Ручной путь", L"Аргументы запуска"};
        float px = hx;
        float py = card.Y + 156.0f;
        for (const wchar_t* f : feats) {
            float fw = TW(g, f, F.small) + 40.0f;
            RectF pr(px, py, fw, 30.0f);
            FillRR(g, pr, 15.0f, C(0xFFFFFF, 0.045f));
            StrokeRR(g, pr, 15.0f, C(0xFFFFFF, 0.085f), 1.0f);
            FillCircle(g, px + 15.0f, py + 15.0f, 2.6f, C(COL_ACCENT, 0.9f));
            LM(g, f, F.small, px + 25.0f, py + 15.0f, C(0xD5DDE7));
            px += fw + 8.0f;
        }
        (void)hw;
    }

    // ---------------- steps
    struct StepCard { const wchar_t* title; const wchar_t* desc; };
    static const StepCard sc[3] = {
        {L"Сканирует компьютер", L"Проверяет Steam, Epic Games, Rockstar Games, реестр и папки на дисках."},
        {L"Находит и запускает", L"Запускает GTA 5 напрямую или через установленный лаунчер — в один клик."},
        {L"Помогает с установкой", L"Откроет установку в доступном лаунчере или предложит купить и скачать игру."},
    };
    const float sY = 356.0f;
    const float sH = 124.0f;
    const float sW = (CONTENT_W - 28.0f) / 3.0f;
    for (int i = 0; i < 3; ++i) {
        float sx = CONTENT_X + i * (sW + 14.0f);
        RectF r(sx, sY, sW, sH);
        DrawCard(g, r, 18.0f, 0.0f);
        float cx = r.X + 34.0f, cy = r.Y + 32.0f;
        FillCircle(g, cx, cy, 14.0f, C(COL_ACCENT, 0.10f));
        Pen ring(C(COL_ACCENT, 0.26f), 1.0f);
        g.DrawEllipse(&ring, cx - 14.0f, cy - 14.0f, 28.0f, 28.0f);
        DTC(g, std::to_wstring(i + 1), F.smallB, cx, cy, C(COL_ACCENT_SOFT));
        LM(g, sc[i].title, F.bodyB, r.X + 58.0f, cy, C(COL_TEXT));
        auto lines = WrapText(g, sc[i].desc, F.small, r.Width - 36.0f, 3);
        float ly = r.Y + 58.0f;
        for (size_t k = 0; k < lines.size(); ++k) DT(g, lines[k], F.small, r.X + 20.0f, ly + k * 17.0f, C(COL_TEXT2));
    }

    // ---------------- links
    RectF lc(CONTENT_X, 496.0f, CONTENT_W, 108.0f);
    DrawCard(g, lc, 20.0f, 0.0f);
    DTSpaced(g, L"ПОЛЕЗНЫЕ ССЫЛКИ", F.label, lc.X + 24.0f, lc.Y + 17.0f, C(COL_TEXT3, 0.9f), 1.6f);
    DrawButton(g, app, ID_BTN_ABOUT_BUY, RectF(lc.X + 24.0f, lc.Y + 42.0f, 236.0f, 46.0f), L"Купить на SteamBalance", 3, 0xE7BF);
    DrawButton(g, app, ID_BTN_ABOUT_DOWNLOAD, RectF(lc.X + 24.0f + 236.0f + 12.0f, lc.Y + 42.0f, 212.0f, 46.0f),
               L"Скачать с GoFrag", 1, 0xE896);
    {
        std::wstring note = L"Ссылки открываются в браузере";
        float nw = TW(g, note, F.small);
        Glyph(g, 0xE946, F.iconSm, RectF(lc.X + lc.Width - 24.0f - nw - 24.0f, lc.Y + 48.0f, 18.0f, 18.0f), C(COL_TEXT3));
        RM(g, note, F.small, lc.X + lc.Width - 24.0f, lc.Y + 57.0f, C(COL_TEXT3));
    }

    // ---------------- footer
    {
        std::wstring disc = L"GTA V Launcher не связан с Rockstar Games, Take-Two Interactive, Valve или Epic Games. "
                            L"Все товарные знаки принадлежат их владельцам.";
        auto lines = WrapText(g, disc, F.tiny, CONTENT_W, 2);
        float ly = 624.0f;
        for (size_t k = 0; k < lines.size(); ++k) DT(g, lines[k], F.tiny, CONTENT_X + 1.0f, ly + k * 15.0f, C(COL_TEXT3));
        RM(g, L"© 2026 GTA V Launcher · Версия 1.0.0", F.tiny, CONTENT_X + CONTENT_W, ly + 30.0f, C(COL_TEXT4));
    }
}

// ------------------------------------------------------------------ interaction state
void FocusInput(AppState& app, int id) {
    if (!IsInputId(id)) return;
    app.focus = id;
    const std::wstring& txt = (id == ID_IN_PATH) ? app.pathInput : app.argsInput;
    app.caret = (int)txt.size();
}

void ClearFocus(AppState& app) {
    app.focus = 0;
    app.caret = 0;
}

bool HasFocus(const AppState& app) { return IsInputId(app.focus); }

int FocusedId(const AppState& app) { return app.focus; }

void FocusNext(AppState& app, bool shift) {
    if (!HasFocus(app)) {
        FocusInput(app, ID_IN_PATH);
        return;
    }
    if (app.focus == ID_IN_PATH) FocusInput(app, shift ? ID_IN_ARGS : ID_IN_ARGS);
    else FocusInput(app, ID_IN_PATH);
}

static std::wstring* FocusedText(AppState& app) {
    if (app.focus == ID_IN_PATH) return &app.pathInput;
    if (app.focus == ID_IN_ARGS) return &app.argsInput;
    return nullptr;
}

void OnChar(AppState& app, wchar_t ch) {
    std::wstring* text = FocusedText(app);
    if (!text) return;
    if (ch < 32 || ch == 127) return;
    size_t maxLen = (app.focus == ID_IN_PATH) ? 320u : 260u;
    if (text->size() >= maxLen) return;
    if (ch == L'\t') return;
    if (app.caret < 0) app.caret = 0;
    if (app.caret > (int)text->size()) app.caret = (int)text->size();
    text->insert(text->begin() + app.caret, ch);
    ++app.caret;
}

void OnKeyDown(AppState& app, WPARAM key) {
    std::wstring* text = FocusedText(app);
    if (!text) return;
    if (app.caret < 0) app.caret = 0;
    if (app.caret > (int)text->size()) app.caret = (int)text->size();
    switch (key) {
        case VK_LEFT:
            if (app.caret > 0) --app.caret;
            break;
        case VK_RIGHT:
            if (app.caret < (int)text->size()) ++app.caret;
            break;
        case VK_HOME:
            app.caret = 0;
            break;
        case VK_END:
            app.caret = (int)text->size();
            break;
        case VK_BACK:
            if (app.caret > 0) {
                text->erase(text->begin() + (app.caret - 1));
                --app.caret;
            }
            break;
        case VK_DELETE:
            if (app.caret < (int)text->size()) text->erase(text->begin() + app.caret);
            break;
        default:
            break;
    }
}

int HitTest(float x, float y) {
    for (auto it = g_hits.rbegin(); it != g_hits.rend(); ++it) {
        const RectF& r = it->rect;
        if (x >= r.X && x <= r.X + r.Width && y >= r.Y && y <= r.Y + r.Height) return it->id;
    }
    return ID_NONE;
}

// ------------------------------------------------------------------ root render
void Render(Graphics& g, AppState& app) {
    g_hits.clear();
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(PixelOffsetModeHighQuality);
    g.SetTextRenderingHint(TextRenderingHintClearTypeGridFit);
    g.SetInterpolationMode(InterpolationModeHighQualityBicubic);

    DrawBackground(g, app);
    DrawSidebar(g, app);
    DrawTitlebar(g, app);

    if (app.pageT < 1.0f) {
        app.pageT = std::min(1.0f, app.pageT + (float)app.dt * 6.5f);
    }
    float ease = 1.0f;
    {
        float t = std::max(0.0f, std::min(1.0f, app.pageT));
        float inv = 1.0f - t;
        ease = 1.0f - inv * inv * inv;
    }

    GraphicsState st = g.Save();
    g.SetClip(RectF(SIDEBAR_W, 0.0f, WIN_W - SIDEBAR_W, WIN_H));
    if (ease < 0.999f) g.TranslateTransform((1.0f - ease) * 18.0f, 0.0f);
    switch (app.page) {
        case PAGE_SETTINGS: DrawPageSettings(g, app); break;
        case PAGE_ABOUT: DrawPageAbout(g, app); break;
        default: DrawPageLaunch(g, app); break;
    }
    g.Restore(st);
}

} // namespace ui
