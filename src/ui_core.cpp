#include "ui_internal.h"
#include <algorithm>
#include <cmath>
#include <cstdio>

using namespace Gdiplus;

namespace ui {

FontSet F;
std::vector<Hit> g_hits;
std::unordered_map<int, float> g_hover;

// ------------------------------------------------------------------ static formats (never destroyed; GDI+ shuts down at exit)
static StringFormat* TypoFmt() {
    static StringFormat* fmt = nullptr;
    if (!fmt) {
        fmt = StringFormat::GenericTypographic()->Clone();
        fmt->SetFormatFlags(StringFormatFlagsNoWrap | StringFormatFlagsNoClip | StringFormatFlagsMeasureTrailingSpaces);
    }
    return fmt;
}

static StringFormat* LeftMidFmt() {
    static StringFormat* fmt = nullptr;
    if (!fmt) {
        fmt = StringFormat::GenericTypographic()->Clone();
        fmt->SetAlignment(StringAlignmentNear);
        fmt->SetLineAlignment(StringAlignmentCenter);
        fmt->SetFormatFlags(StringFormatFlagsNoWrap | StringFormatFlagsNoClip | StringFormatFlagsMeasureTrailingSpaces);
    }
    return fmt;
}

static StringFormat* RightMidFmt() {
    static StringFormat* fmt = nullptr;
    if (!fmt) {
        fmt = StringFormat::GenericTypographic()->Clone();
        fmt->SetAlignment(StringAlignmentFar);
        fmt->SetLineAlignment(StringAlignmentCenter);
        fmt->SetFormatFlags(StringFormatFlagsNoWrap | StringFormatFlagsNoClip | StringFormatFlagsMeasureTrailingSpaces);
    }
    return fmt;
}

static void LeftMid(Graphics& g, const std::wstring& s, Font* f, float x, float cy, const Color& c) {
    if (s.empty() || c.GetA() == 0) return;
    SolidBrush b(c);
    g.DrawString(s.c_str(), (INT)s.size(), f, PointF(x, cy), LeftMidFmt(), &b);
}

void InitFonts() {
    if (F.h1) return;
    F.h1 = new Font(L"Segoe UI Semibold", 27.0f, FontStyleRegular, UnitPixel);
    F.h2 = new Font(L"Segoe UI Semibold", 21.0f, FontStyleRegular, UnitPixel);
    F.h3 = new Font(L"Segoe UI Semibold", 15.5f, FontStyleRegular, UnitPixel);
    F.body = new Font(L"Segoe UI", 12.5f, FontStyleRegular, UnitPixel);
    F.bodyB = new Font(L"Segoe UI Semibold", 12.5f, FontStyleRegular, UnitPixel);
    F.small = new Font(L"Segoe UI", 11.0f, FontStyleRegular, UnitPixel);
    F.smallB = new Font(L"Segoe UI Semibold", 11.0f, FontStyleRegular, UnitPixel);
    F.tiny = new Font(L"Segoe UI", 9.5f, FontStyleRegular, UnitPixel);
    F.label = new Font(L"Segoe UI Semibold", 9.0f, FontStyleRegular, UnitPixel);
    F.button = new Font(L"Segoe UI Semibold", 12.5f, FontStyleRegular, UnitPixel);
    F.buttonLg = new Font(L"Segoe UI Semibold", 13.0f, FontStyleRegular, UnitPixel);
    F.input = new Font(L"Segoe UI", 12.5f, FontStyleRegular, UnitPixel);
    F.mono = new Font(L"Consolas", 10.5f, FontStyleRegular, UnitPixel);
    F.icon = new Font(L"Segoe MDL2 Assets", 12.0f, FontStyleRegular, UnitPixel);
    F.iconSm = new Font(L"Segoe MDL2 Assets", 9.5f, FontStyleRegular, UnitPixel);
    F.iconLg = new Font(L"Segoe MDL2 Assets", 17.0f, FontStyleRegular, UnitPixel);
    F.iconBtn = new Font(L"Segoe MDL2 Assets", 13.5f, FontStyleRegular, UnitPixel);
    F.iconHuge = new Font(L"Segoe MDL2 Assets", 25.0f, FontStyleRegular, UnitPixel);
    F.brand = new Font(L"Bahnschrift", 20.0f, FontStyleBold, UnitPixel);
    F.watermark = new Font(L"Georgia", 430.0f, FontStyleBold, UnitPixel);
}

// ------------------------------------------------------------------ colors
Color C(uint32_t hex, float alpha) {
    float a = std::max(0.0f, std::min(1.0f, alpha));
    return Color((BYTE)(a * 255.0f + 0.5f), (BYTE)((hex >> 16) & 0xFF), (BYTE)((hex >> 8) & 0xFF), (BYTE)(hex & 0xFF));
}

uint32_t Mix(uint32_t a, uint32_t b, float t) {
    t = std::max(0.0f, std::min(1.0f, t));
    auto ch = [&](int shift) {
        float x = (float)((a >> shift) & 0xFF), y = (float)((b >> shift) & 0xFF);
        return ((uint32_t)lroundf(x + (y - x) * t)) & 0xFF;
    };
    return (ch(16) << 16) | (ch(8) << 8) | ch(0);
}

uint32_t Lighten(uint32_t a, float t) { return Mix(a, 0xFFFFFF, t); }

// ------------------------------------------------------------------ shapes
void RoundPath(GraphicsPath& out, const RectF& r, float rad) {
    float d = rad * 2.0f;
    if (d > r.Width) d = r.Width;
    if (d > r.Height) d = r.Height;
    if (d <= 0.01f) {
        out.AddRectangle(r);
        out.CloseFigure();
        return;
    }
    float x = r.X, y = r.Y, w = r.Width, h = r.Height;
    out.AddArc(x, y, d, d, 180, 90);
    out.AddArc(x + w - d, y, d, d, 270, 90);
    out.AddArc(x + w - d, y + h - d, d, d, 0, 90);
    out.AddArc(x, y + h - d, d, d, 90, 90);
    out.CloseFigure();
}

void FillRR(Graphics& g, const RectF& r, float rad, const Color& c) {
    if (c.GetA() == 0 || r.Width <= 0 || r.Height <= 0) return;
    GraphicsPath p;
    RoundPath(p, r, rad);
    SolidBrush b(c);
    g.FillPath(&b, &p);
}

void StrokeRR(Graphics& g, const RectF& r, float rad, const Color& c, float width) {
    if (c.GetA() == 0 || r.Width <= 0 || r.Height <= 0) return;
    GraphicsPath p;
    RoundPath(p, r, rad);
    Pen pen(c, width);
    g.DrawPath(&pen, &p);
}

void FillRRGrad(Graphics& g, const RectF& r, float rad, uint32_t topHex, uint32_t bottomHex, float alpha) {
    if (r.Width <= 0 || r.Height <= 0) return;
    GraphicsPath p;
    RoundPath(p, r, rad);
    LinearGradientBrush b(PointF(r.X, r.Y), PointF(r.X, r.Y + r.Height), C(topHex, alpha), C(bottomHex, alpha));
    g.FillPath(&b, &p);
}

void FillCircle(Graphics& g, float cx, float cy, float r, const Color& c) {
    if (c.GetA() == 0) return;
    SolidBrush b(c);
    g.FillEllipse(&b, cx - r, cy - r, r * 2.0f, r * 2.0f);
}

void FillGlow(Graphics& g, float cx, float cy, float rx, float ry, uint32_t hex, float alpha) {
    if (alpha <= 0.002f || rx <= 0 || ry <= 0) return;
    GraphicsPath p;
    p.AddEllipse(cx - rx, cy - ry, rx * 2.0f, ry * 2.0f);
    PathGradientBrush pb(&p);
    pb.SetCenterPoint(PointF(cx, cy));
    pb.SetCenterColor(C(hex, alpha));
    INT count = p.GetPointCount();
    std::vector<Color> surround((size_t)std::max(0, count), C(hex, 0.0f));
    if (count > 0) pb.SetSurroundColors(surround.data(), &count);
    g.FillPath(&pb, &p);
}

void DrawGlow(Graphics& g, float cx, float cy, float rx, float ry, uint32_t hex, float alpha) {
    FillGlow(g, cx, cy, rx, ry, hex, alpha);
}

// ------------------------------------------------------------------ text
float LH(Graphics& g, Font* f) {
    return f->GetHeight(&g);
}

float TW(Graphics& g, const std::wstring& s, Font* f) {
    if (s.empty()) return 0.0f;
    RectF b(0, 0, 0, 0);
    g.MeasureString(s.c_str(), (INT)s.size(), f, PointF(0, 0), TypoFmt(), &b);
    return b.Width;
}

void DT(Graphics& g, const std::wstring& s, Font* f, float x, float y, const Color& c) {
    if (s.empty() || c.GetA() == 0) return;
    SolidBrush b(c);
    g.DrawString(s.c_str(), (INT)s.size(), f, PointF(x, y), TypoFmt(), &b);
}

void LM(Graphics& g, const std::wstring& s, Font* f, float x, float cy, const Color& c) {
    LeftMid(g, s, f, x, cy, c);
}

void RM(Graphics& g, const std::wstring& s, Font* f, float right, float cy, const Color& c) {
    if (s.empty() || c.GetA() == 0) return;
    SolidBrush b(c);
    g.DrawString(s.c_str(), (INT)s.size(), f, PointF(right, cy), RightMidFmt(), &b);
}

void DTR(Graphics& g, const std::wstring& s, Font* f, float right, float y, const Color& c) {
    if (s.empty() || c.GetA() == 0) return;
    SolidBrush b(c);
    g.DrawString(s.c_str(), (INT)s.size(), f, PointF(right, y + f->GetHeight(&g) * 0.5f), RightMidFmt(), &b);
}

void DTC(Graphics& g, const std::wstring& s, Font* f, float cx, float cy, const Color& c) {
    if (s.empty() || c.GetA() == 0) return;
    SolidBrush b(c);
    g.DrawString(s.c_str(), (INT)s.size(), f, PointF(cx, cy), brand::CenterFmt(), &b);
}

void DTBlock(Graphics& g, const std::wstring& s, Font* f, float x, float y, float lineH, const Color& c) {
    if (s.empty() || c.GetA() == 0) return;
    size_t pos = 0;
    int line = 0;
    while (pos <= s.size()) {
        size_t nl = s.find(L'\n', pos);
        std::wstring part = s.substr(pos, nl == std::wstring::npos ? std::wstring::npos : nl - pos);
        DT(g, part, f, x, y + line * lineH, c);
        ++line;
        if (nl == std::wstring::npos) break;
        pos = nl + 1;
    }
}

float TWSpaced(Graphics& g, const std::wstring& s, Font* f, float spacing) {
    float w = 0.0f;
    float spaceW = f->GetSize() * 0.34f;
    for (wchar_t ch : s) {
        if (ch == L' ') w += spaceW + spacing;
        else w += TW(g, std::wstring(1, ch), f) + spacing;
    }
    return s.empty() ? 0.0f : w - spacing;
}

void DTSpaced(Graphics& g, const std::wstring& s, Font* f, float x, float y, const Color& c, float spacing, float* outW) {
    if (c.GetA() == 0) { if (outW) *outW = 0; return; }
    float startX = x;
    float spaceW = f->GetSize() * 0.34f;
    for (wchar_t ch : s) {
        if (ch == L' ') {
            x += spaceW + spacing;
        } else {
            std::wstring one(1, ch);
            DT(g, one, f, x, y, c);
            x += TW(g, one, f) + spacing;
        }
    }
    if (outW) *outW = x - spacing - startX;
}

std::wstring Ellipsis(Graphics& g, const std::wstring& s, Font* f, float maxW) {
    if (s.empty()) return s;
    if (TW(g, s, f) <= maxW) return s;
    const std::wstring dots = L"…";
    float dw = TW(g, dots, f);
    if (dw > maxW) return L"";
    size_t lo = 0, hi = s.size();
    while (lo < hi) {
        size_t mid = (lo + hi + 1) / 2;
        if (TW(g, s.substr(0, mid), f) + dw <= maxW) lo = mid;
        else hi = mid - 1;
    }
    return s.substr(0, lo) + dots;
}

std::vector<std::wstring> WrapText(Graphics& g, const std::wstring& s, Font* f, float maxW, int maxLines) {
    std::vector<std::wstring> lines;
    if (s.empty() || maxLines <= 0) return lines;

    // split into paragraphs by '\n', then into words
    std::vector<std::wstring> words;
    size_t p = 0;
    bool hardBreakBefore = false;
    std::vector<bool> breaks;
    while (p <= s.size()) {
        size_t nl = s.find(L'\n', p);
        std::wstring para = s.substr(p, nl == std::wstring::npos ? std::wstring::npos : nl - p);
        size_t i = 0;
        bool first = true;
        while (i < para.size()) {
            while (i < para.size() && para[i] == L' ') ++i;
            if (i >= para.size()) break;
            size_t j = i;
            while (j < para.size() && para[j] != L' ') ++j;
            words.push_back(para.substr(i, j - i));
            breaks.push_back(first && !lines.empty() && !words.empty() && words.size() > 1 && hardBreakBefore);
            first = false;
            i = j;
        }
        if (nl == std::wstring::npos) break;
        hardBreakBefore = true;
        p = nl + 1;
    }
    if (words.empty()) return lines;
    (void)hardBreakBefore;

    std::wstring line;
    size_t used = 0;
    for (size_t i = 0; i < words.size(); ++i) {
        std::wstring cand = line.empty() ? words[i] : line + L" " + words[i];
        if (TW(g, cand, f) <= maxW) {
            line = cand;
            used = i + 1;
            continue;
        }
        if (!line.empty()) {
            lines.push_back(line);
            line.clear();
            if ((int)lines.size() == maxLines) break;
        }
        if (TW(g, words[i], f) > maxW) {
            line = Ellipsis(g, words[i], f, maxW);
            used = i + 1;
        } else {
            line = words[i];
            used = i + 1;
        }
    }
    if ((int)lines.size() < maxLines && !line.empty()) {
        lines.push_back(line);
        used = words.size();
    }
    if ((int)lines.size() == maxLines && used < words.size()) {
        std::wstring rest = lines.back() + L" " + words[used];
        lines.back() = Ellipsis(g, rest, f, maxW);
    }
    return lines;
}

void Glyph(Graphics& g, wchar_t code, Font* f, const RectF& box, const Color& c) {
    if (!code || c.GetA() == 0) return;
    wchar_t buf[2] = {code, 0};
    SolidBrush b(c);
    g.DrawString(buf, 1, f, PointF(box.X + box.Width * 0.5f, box.Y + box.Height * 0.5f), brand::CenterFmt(), &b);
}

// ------------------------------------------------------------------ composite widgets
void DrawSpinner(Graphics& g, float cx, float cy, float radius, double now, const Color& track, const Color& arc,
                 float thickness) {
    Pen tr(track, thickness);
    g.DrawEllipse(&tr, cx - radius, cy - radius, radius * 2.0f, radius * 2.0f);
    float start = std::fmod((float)(now * 320.0), 360.0f);
    float sweep = 105.0f + 30.0f * std::sin((float)now * 4.2f);
    Pen pen(arc, thickness);
    pen.SetLineCap(LineCapRound, LineCapRound, DashCapRound);
    g.DrawArc(&pen, cx - radius, cy - radius, radius * 2.0f, radius * 2.0f, start, sweep);
}

void DrawCard(Graphics& g, const RectF& r, float rad, float hover, uint32_t hoverHex) {
    if (r.Width <= 0 || r.Height <= 0) return;
    uint32_t top = Mix(0x1A222D, 0x202A36, hover);
    uint32_t bot = Mix(0x12171F, 0x171E27, hover);
    uint32_t topC = Mix(top, hoverHex, hover * 0.045f);
    GraphicsPath p;
    RoundPath(p, r, rad);
    LinearGradientBrush bg(PointF(r.X, r.Y), PointF(r.X, r.Y + r.Height), C(topC), C(bot));
    g.FillPath(&bg, &p);

    // soft inner top highlight
    Pen hl(Color((BYTE)(16 + (int)(10 * hover)), 255, 255, 255), 1.0f);
    g.DrawLine(&hl, r.X + rad, r.Y + 1.0f, r.X + r.Width - rad, r.Y + 1.0f);

    Pen border(Color((BYTE)(17 + (int)(10 * hover)), 255, 255, 255), 1.0f);
    g.DrawPath(&border, &p);
    if (hover > 0.01f) {
        Pen acc(C(hoverHex, 0.34f * hover), 1.0f);
        g.DrawPath(&acc, &p);
    }
}

void DrawStatusChip(Graphics& g, const RectF& r, const std::wstring& text, uint32_t dotHex, uint32_t textHex) {
    FillRR(g, r, r.Height * 0.5f, C(0x0B0F14, 0.72f));
    StrokeRR(g, r, r.Height * 0.5f, C(dotHex, 0.28f), 1.0f);
    float cy = r.Y + r.Height * 0.5f;
    FillGlow(g, r.X + 17.0f, cy, 10.0f, 10.0f, dotHex, 0.35f);
    FillCircle(g, r.X + 17.0f, cy, 3.4f, C(dotHex));
    LeftMid(g, text, F.smallB, r.X + 28.0f, cy, C(textHex));
}

void DrawBrandSmall(Graphics& g, float x, float y, float size) {
    brand::DrawMark(g, RectF(x, y, size, size), size * 0.26f, true);
}

// ------------------------------------------------------------------ interaction state
void AddHit(int id, const RectF& r) {
    if (id != ID_NONE) g_hits.push_back({id, r});
}

float Ease(AppState& app, int id, bool hovered) {
    float& h = g_hover[id];
    float target = hovered ? 1.0f : 0.0f;
    float speed = hovered ? 15.0f : 10.0f;
    float k = std::min(1.0f, std::max(0.0f, (float)app.dt) * speed);
    h += (target - h) * k;
    if (std::fabs(h - target) < 0.001f) h = target;
    return h;
}

bool MouseIn(const AppState& app, const RectF& r) {
    return app.mouseX >= r.X && app.mouseX <= r.X + r.Width && app.mouseY >= r.Y && app.mouseY <= r.Y + r.Height;
}

// ------------------------------------------------------------------ buttons
void DrawButton(Graphics& g, AppState& app, int id, const RectF& r, const std::wstring& label, int style,
                wchar_t glyph, bool clickable, Font* font) {
    if (!font) font = F.button;
    bool hovNow = clickable && MouseIn(app, r);
    float h = Ease(app, id, hovNow);
    if (clickable) AddHit(id, r);

    float cy = r.Y + r.Height * 0.5f;
    GraphicsPath path;
    RoundPath(path, r, 13.0f);

    Color textCol = C(COL_TEXT);
    Color glyphCol = C(COL_TEXT);
    Font* gfont = F.iconBtn;

    if (style == 4) { // disabled / completed primary
        FillRR(g, r, 13.0f, C(COL_ACCENT, 0.10f));
        StrokeRR(g, r, 13.0f, C(COL_ACCENT, 0.28f), 1.0f);
        textCol = C(COL_ACCENT_SOFT, 0.82f);
        glyphCol = textCol;
    } else if (style == 0) { // primary green gradient
        if (h > 0.01f) DrawGlow(g, r.X + r.Width * 0.5f, cy + 2.0f, r.Width * 0.58f, r.Height * 0.95f, COL_ACCENT, 0.16f * h);
        uint32_t c1 = Lighten(0x55E394, 0.10f * h);
        uint32_t c2 = Lighten(0x1AB9A6, 0.10f * h);
        LinearGradientBrush bg(PointF(r.X, r.Y), PointF(r.X + r.Width, r.Y + r.Height), C(c1), C(c2));
        g.FillPath(&bg, &path);
        Pen hi(Color((BYTE)(54 + (int)(30 * h)), 255, 255, 255), 1.0f);
        g.DrawLine(&hi, r.X + 14.0f, r.Y + 1.0f, r.X + r.Width - 14.0f, r.Y + 1.0f);
        textCol = C(0x052016);
        glyphCol = textCol;
    } else if (style == 1) { // ghost
        FillRR(g, r, 13.0f, C(0xFFFFFF, 0.045f + 0.055f * h));
        StrokeRR(g, r, 13.0f, C(0xFFFFFF, 0.09f + 0.09f * h), 1.0f);
        textCol = C(Mix(0xD7DEE7, 0xFFFFFF, h));
        glyphCol = C(Mix(COL_TEXT2, COL_ACCENT_SOFT, h));
    } else if (style == 2) { // danger
        FillRR(g, r, 13.0f, C(COL_RED, 0.12f + 0.08f * h));
        StrokeRR(g, r, 13.0f, C(COL_RED, 0.40f + 0.22f * h), 1.0f);
        textCol = C(0xFFE1E1);
        glyphCol = textCol;
    } else { // 3 = gold outline
        if (h > 0.01f) DrawGlow(g, r.X + r.Width * 0.5f, cy + 2.0f, r.Width * 0.56f, r.Height * 0.9f, COL_GOLD, 0.11f * h);
        FillRR(g, r, 13.0f, C(COL_GOLD, 0.09f + 0.07f * h));
        StrokeRR(g, r, 13.0f, C(COL_GOLD, 0.38f + 0.30f * h), 1.0f);
        textCol = C(Lighten(COL_GOLD_SOFT, 0.12f * h));
        glyphCol = textCol;
    }

    // centered icon + label group
    float tw = TW(g, label, font);
    float iconW = glyph ? 16.0f : 0.0f;
    float gap = glyph ? 8.0f : 0.0f;
    float total = iconW + (glyph ? gap : 0.0f) + tw;
    float startX = r.X + (r.Width - total) * 0.5f;
    if (glyph) {
        Glyph(g, glyph, gfont, RectF(startX, cy - 9.0f, iconW, 18.0f), glyphCol);
        DTC(g, label, font, startX + iconW + gap + tw * 0.5f, cy, textCol);
    } else {
        DTC(g, label, font, r.X + r.Width * 0.5f, cy, textCol);
    }
}

void DrawIconButton(Graphics& g, AppState& app, int id, const RectF& r, wchar_t glyph, bool clickable, bool danger) {
    bool hovNow = clickable && MouseIn(app, r);
    float h = Ease(app, id, hovNow ? 1.0f : 0.0f);
    if (clickable) AddHit(id, r);
    uint32_t hovHex = danger ? COL_RED : COL_ACCENT;
    FillRR(g, r, 11.0f, hovNow && danger ? C(COL_RED, 0.14f + 0.08f * h) : C(0xFFFFFF, 0.035f + 0.055f * h));
    StrokeRR(g, r, 11.0f, danger && h > 0.01f ? C(COL_RED, 0.35f * h) : C(0xFFFFFF, 0.07f + 0.06f * h), 1.0f);
    Glyph(g, glyph, F.iconBtn, r, C(Mix(COL_TEXT2, hovHex == COL_RED ? 0xFFE1E1u : 0xFFFFFFu, h)));
}

void DrawInput(Graphics& g, AppState& app, int id, const RectF& r, std::wstring& text, const std::wstring& placeholder,
               size_t maxLen, wchar_t leadingGlyph) {
    (void)maxLen;
    bool focused = app.focus == id;
    float h = Ease(app, id, focused || MouseIn(app, r));
    AddHit(id, r);

    FillRR(g, r, 12.0f, C(0x0A0E13));
    if (focused) {
        StrokeRR(g, RectF(r.X - 2.0f, r.Y - 2.0f, r.Width + 4.0f, r.Height + 4.0f), 14.0f, C(COL_ACCENT, 0.14f), 2.0f);
    }
    StrokeRR(g, r, 12.0f, focused ? C(COL_ACCENT, 0.82f) : C(0xFFFFFF, 0.085f + 0.055f * h), focused ? 1.5f : 1.0f);

    float cy = r.Y + r.Height * 0.5f;
    float tx = r.X + 16.0f;
    if (leadingGlyph) {
        Glyph(g, leadingGlyph, F.icon, RectF(r.X + 11.0f, r.Y, 24.0f, r.Height),
              C(focused ? COL_ACCENT : COL_TEXT3, 0.95f));
        tx = r.X + 41.0f;
    }
    float avail = r.X + r.Width - 14.0f - tx;
    if (avail <= 4.0f) return;

    GraphicsState st = g.Save();
    g.SetClip(RectF(tx - 2.0f, r.Y + 2.0f, avail + 4.0f, r.Height - 4.0f), CombineModeIntersect);

    if (text.empty()) {
        LeftMid(g, placeholder, F.input, tx, cy, C(COL_TEXT3, 0.72f));
        if (focused && std::fmod(app.now, 1.06) < 0.56) {
            Pen pen(C(COL_ACCENT), 1.8f);
            g.DrawLine(&pen, tx + 1.0f, cy - 10.0f, tx + 1.0f, cy + 10.0f);
        }
    } else if (!focused) {
        float tw = TW(g, text, F.input);
        std::wstring shown = tw > avail ? Ellipsis(g, text, F.input, avail) : text;
        LeftMid(g, shown, F.input, tx, cy, C(COL_TEXT));
    } else {
        int caret = std::max(0, std::min((int)text.size(), app.caret));
        float prefixW = TW(g, text.substr(0, caret), F.input);
        float totalW = TW(g, text, F.input);
        float offset = 0.0f;
        if (prefixW > avail - 4.0f) offset = prefixW - avail + 4.0f;
        if (offset < 0.0f) offset = 0.0f;
        if (totalW - offset < avail) offset = std::max(0.0f, totalW - avail);
        float baseX = tx - offset;
        LeftMid(g, text, F.input, baseX, cy, C(COL_TEXT));
        if (std::fmod(app.now, 1.06) < 0.56) {
            Pen pen(C(COL_ACCENT), 1.8f);
            float cx = baseX + prefixW + 1.0f;
            g.DrawLine(&pen, cx, cy - 10.0f, cx, cy + 10.0f);
        }
    }
    g.Restore(st);
}

void DrawNavItem(Graphics& g, AppState& app, int id, const RectF& r, wchar_t glyph, const std::wstring& label,
                 bool active, bool badgeDot) {
    bool hovNow = MouseIn(app, r);
    float h = Ease(app, id, hovNow);
    AddHit(id, r);
    if (active) {
        LinearGradientBrush bg(PointF(r.X, r.Y), PointF(r.X + r.Width, r.Y), C(COL_ACCENT, 0.17f), C(COL_ACCENT2, 0.055f));
        GraphicsPath p;
        RoundPath(p, r, 12.0f);
        g.FillPath(&bg, &p);
        Pen border(C(COL_ACCENT, 0.24f), 1.0f);
        g.DrawPath(&border, &p);
        FillRR(g, RectF(r.X, r.Y + 12.0f, 3.0f, r.Height - 24.0f), 1.5f, C(COL_ACCENT));
        DrawGlow(g, r.X + 26.0f, r.Y + r.Height * 0.5f, 24.0f, 24.0f, COL_ACCENT, 0.16f);
    } else if (h > 0.01f) {
        FillRR(g, r, 12.0f, C(0xFFFFFF, 0.042f * h));
    }
    float cy = r.Y + r.Height * 0.5f;
    Color icoCol = active ? C(COL_ACCENT) : C(Mix(COL_TEXT2, COL_TEXT, h));
    Color txtCol = active ? C(COL_TEXT) : C(Mix(COL_TEXT2, COL_TEXT, h));
    Glyph(g, glyph, F.icon, RectF(r.X + 14.0f, r.Y, 24.0f, r.Height), icoCol);
    LeftMid(g, label, active ? F.bodyB : F.body, r.X + 47.0f, cy, txtCol);
    if (badgeDot) {
        FillGlow(g, r.X + r.Width - 20.0f, cy, 8.0f, 8.0f, COL_GOLD, 0.30f);
        FillCircle(g, r.X + r.Width - 20.0f, cy, 3.0f, C(COL_GOLD));
    } else if (active) {
        FillCircle(g, r.X + r.Width - 20.0f, cy, 2.6f, C(COL_ACCENT, 0.9f));
    }
}

} // namespace ui
