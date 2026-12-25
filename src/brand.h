#pragma once
#include <windows.h>
#include <objidl.h>
#include <gdiplus.h>
#include <algorithm>
#include <cstdint>
#include <string>

// Shared vector artwork: the GTA-style "V / FIVE" badge and the small source logos.
// Used by the UI and by tools/make_icon.cpp, so the exe icon matches the in-app brand.
namespace brand {

inline Gdiplus::Color BColor(uint32_t hex, int a = 255) {
    return Gdiplus::Color(a, (hex >> 16) & 0xFF, (hex >> 8) & 0xFF, hex & 0xFF);
}

inline void AddRound(Gdiplus::GraphicsPath& p, const Gdiplus::RectF& r, float rad) {
    using namespace Gdiplus;
    float d = rad * 2.0f;
    if (d > r.Width) d = r.Width;
    if (d > r.Height) d = r.Height;
    if (d <= 0.01f) {
        p.AddRectangle(r);
        p.CloseFigure();
        return;
    }
    float x = r.X, y = r.Y, w = r.Width, h = r.Height;
    p.AddArc(x, y, d, d, 180, 90);
    p.AddArc(x + w - d, y, d, d, 270, 90);
    p.AddArc(x + w - d, y + h - d, d, d, 0, 90);
    p.AddArc(x, y + h - d, d, d, 90, 90);
    p.CloseFigure();
}

inline Gdiplus::StringFormat* CenterFmt() {
    using namespace Gdiplus;
    static StringFormat* fmt = nullptr;
    if (!fmt) {
        fmt = StringFormat::GenericTypographic()->Clone();
        fmt->SetAlignment(StringAlignmentCenter);
        fmt->SetLineAlignment(StringAlignmentCenter);
        fmt->SetFormatFlags(StringFormatFlagsNoWrap | StringFormatFlagsNoClip | StringFormatFlagsMeasureTrailingSpaces);
    }
    return fmt;
}

inline void CenterText(Gdiplus::Graphics& g, const wchar_t* text, Gdiplus::Font* font, float cx, float cy,
                       Gdiplus::Brush* brush) {
    using namespace Gdiplus;
    g.DrawString(text, -1, font, PointF(cx, cy), CenterFmt(), brush);
}

// The rounded badge: dark glass tile, green glow, serif green "V" and a gold FIVE ribbon.
inline void DrawMark(Gdiplus::Graphics& g, const Gdiplus::RectF& box, float radius, bool withRibbon = true) {
    using namespace Gdiplus;
    GraphicsState state = g.Save();
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetPixelOffsetMode(PixelOffsetModeHighQuality);

    const float x = box.X, y = box.Y, w = box.Width, h = box.Height;

    GraphicsPath clip;
    AddRound(clip, box, radius);
    g.SetClip(&clip, CombineModeIntersect);

    // dark glass base
    LinearGradientBrush base(PointF(x, y), PointF(x + w, y + h), BColor(0x1E2A36), BColor(0x07090C));
    g.FillRectangle(&base, box);

    // soft green light behind the V (concentric translucent ellipses)
    for (int i = 0; i < 10; ++i) {
        float t = (float)i / 9.0f;
        float inset = 0.42f * (1.0f - t);
        RectF e(x + w * (0.10f + inset * 0.5f), y + h * (0.12f + inset * 0.5f), w * (0.80f - inset), h * (0.82f - inset));
        int alpha = (int)(10.0f + 9.0f * t);
        SolidBrush b(Color(alpha, 74, 222, 128));
        g.FillEllipse(&b, e);
    }

    // thin diagonal sheen
    {
        SolidBrush sheen(Color(14, 255, 255, 255));
        PointF pts[3] = {PointF(x + w * 0.55f, y - h * 0.1f), PointF(x + w * 0.82f, y - h * 0.1f),
                         PointF(x + w * 0.42f, y + h * 1.05f)};
        PointF pts2[3] = {pts[0], pts[1], PointF(x + w * 0.28f, y + h * 1.05f)};
        g.FillPolygon(&sheen, pts2, 3);
        (void)pts;
    }

    // green V (serif, similar mood to the classic logo)
    {
        float em = h * 0.74f;
        Font vFont(L"Georgia", em, FontStyleBold, UnitPixel);
        LinearGradientBrush vb(PointF(x, y + h * 0.14f), PointF(x, y + h * 0.82f), BColor(0xA5F3B8), BColor(0x2DBE6C));
        CenterText(g, L"V", &vFont, x + w * 0.5f, y + h * 0.425f, &vb);
    }

    if (withRibbon) {
        GraphicsState ribState = g.Save();
        float cy = y + h * 0.70f;
        g.TranslateTransform(x + w * 0.5f, cy);
        g.RotateTransform(-5.0f);
        float rw = w * 0.74f, rh = h * 0.185f;
        RectF rib(-rw * 0.5f, -rh * 0.5f, rw, rh);
        GraphicsPath rp;
        AddRound(rp, rib, rh * 0.26f);

        // subtle drop shadow under ribbon
        SolidBrush shadow(Color(90, 0, 0, 0));
        g.FillPath(&shadow, &rp); // offset via tiny transform below is overkill; kept as a dark edge
        LinearGradientBrush gold(PointF(0, -rh * 0.5f), PointF(0, rh * 0.5f), BColor(0xFFE38E), BColor(0xD99822));
        g.FillPath(&gold, &rp);
        Pen edge(BColor(0x3A2606, 160), std::max(1.0f, h * 0.012f));
        g.DrawPath(&edge, &rp);

        // top highlight line
        Pen hi(Color(110, 255, 255, 255), std::max(0.8f, h * 0.008f));
        g.DrawLine(&hi, -rw * 0.36f, -rh * 0.30f, rw * 0.36f, -rh * 0.30f);

        if (h >= 40.0f) {
            float fs = std::max(h * 0.125f, rh * 0.68f);
            Font fiveFont(L"Bahnschrift", fs, FontStyleBold, UnitPixel);
            SolidBrush ink(BColor(0x17110A));
            CenterText(g, L"FIVE", &fiveFont, 0.0f, rh * 0.02f, &ink);
        }
        g.Restore(ribState);
    }

    g.Restore(state);

    // outer border / inner highlight
    GraphicsPath border;
    AddRound(border, box, radius);
    Pen outer(Color(120, 255, 255, 255), std::max(1.0f, w * 0.012f));
    g.DrawPath(&outer, &border);
    return;
}

// Small rounded source logo. id: steam / epic / rockstar / anything else -> brand badge.
inline void DrawSourceLogo(Gdiplus::Graphics& g, const std::wstring& id, const Gdiplus::RectF& r) {
    using namespace Gdiplus;
    float s = r.Width;
    if (id == L"steam") {
        GraphicsState st = g.Save();
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        GraphicsPath clip;
        AddRound(clip, r, s * 0.27f);
        g.SetClip(&clip, CombineModeIntersect);
        LinearGradientBrush bg(PointF(r.X, r.Y), PointF(r.X + s, r.Y + s), BColor(0x2E72BD), BColor(0x0C2440));
        g.FillRectangle(&bg, r);
        auto P = [&](float px, float py) { return PointF(r.X + s * px, r.Y + s * py); };
        Pen ring(Color(220, 255, 255, 255), s * 0.055f);
        g.DrawEllipse(&ring, r.X + s * 0.16f, r.Y + s * 0.16f, s * 0.68f, s * 0.68f);
        Pen arm(Color(245, 255, 255, 255), s * 0.105f);
        arm.SetLineCap(LineCapRound, LineCapRound, DashCapRound);
        g.DrawLine(&arm, P(0.37f, 0.66f), P(0.63f, 0.38f));
        SolidBrush wb(Color(250, 255, 255, 255));
        g.FillEllipse(&wb, r.X + s * 0.48f, r.Y + s * 0.22f, s * 0.30f, s * 0.30f);
        g.FillEllipse(&wb, r.X + s * 0.25f, r.Y + s * 0.54f, s * 0.24f, s * 0.24f);
        SolidBrush db(BColor(0x14395F));
        g.FillEllipse(&db, r.X + s * 0.555f, r.Y + s * 0.295f, s * 0.15f, s * 0.15f);
        g.FillEllipse(&db, r.X + s * 0.31f, r.Y + s * 0.60f, s * 0.12f, s * 0.12f);
        g.Restore(st);
        Pen edge(Color(60, 255, 255, 255), 1.0f);
        g.DrawPath(&edge, &clip);
        return;
    }
    if (id == L"epic") {
        GraphicsState st = g.Save();
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        GraphicsPath clip;
        AddRound(clip, r, s * 0.25f);
        LinearGradientBrush bg(PointF(r.X, r.Y), PointF(r.X + s, r.Y + s), BColor(0xFFFFFF), BColor(0xD3D9E2));
        g.FillPath(&bg, &clip);
        g.SetClip(&clip, CombineModeIntersect);
        // small black slanted mark + wordmark
        SolidBrush ink(BColor(0x0E1014));
        PointF p1[4] = {PointF(r.X + s * 0.16f, r.Y + s * 0.21f), PointF(r.X + s * 0.28f, r.Y + s * 0.21f),
                        PointF(r.X + s * 0.24f, r.Y + s * 0.37f), PointF(r.X + s * 0.12f, r.Y + s * 0.37f)};
        g.FillPolygon(&ink, p1, 4);
        float fs = s * 0.25f;
        Font f(L"Bahnschrift", fs, FontStyleBold, UnitPixel);
        Font f2(L"Bahnschrift", s * 0.105f, FontStyleBold, UnitPixel);
        if (s >= 54.0f) {
            CenterText(g, L"EPIC", &f, r.X + s * 0.52f, r.Y + s * 0.40f, &ink);
            CenterText(g, L"GAMES", &f2, r.X + s * 0.52f, r.Y + s * 0.62f, &ink);
        } else {
            CenterText(g, L"EPIC", &f, r.X + s * 0.5f, r.Y + s * 0.43f, &ink);
            CenterText(g, L"GAMES", &f2, r.X + s * 0.5f, r.Y + s * 0.67f, &ink);
        }
        g.Restore(st);
        Pen edge(Color(50, 0, 0, 0), 1.0f);
        g.DrawPath(&edge, &clip);
        return;
    }
    if (id == L"rockstar") {
        GraphicsState st = g.Save();
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        GraphicsPath clip;
        AddRound(clip, r, s * 0.25f);
        LinearGradientBrush bg(PointF(r.X, r.Y), PointF(r.X + s, r.Y + s), BColor(0x20242B), BColor(0x0A0C10));
        g.FillPath(&bg, &clip);
        LinearGradientBrush gold(PointF(r.X, r.Y), PointF(r.X, r.Y + s), BColor(0xFFD36A), BColor(0xE29A22));
        Font f(L"Bahnschrift", s * 0.48f, FontStyleBold, UnitPixel);
        CenterText(g, L"R*", &f, r.X + s * 0.5f, r.Y + s * 0.48f, &gold);
        g.Restore(st);
        Pen edge(Color(70, 255, 210, 120), 1.0f);
        g.DrawPath(&edge, &clip);
        return;
    }
    DrawMark(g, r, s * 0.27f);
}

} // namespace brand
