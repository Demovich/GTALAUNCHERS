// Generates gta5/assets/icon.ico using the same brand mark the UI draws.
// Build: g++ -std=c++17 -O2 tools/make_icon.cpp -o build/make_icon.exe -lgdiplus -lgdi32 -luser32
// Usage: build/make_icon.exe assets/icon.ico

#include "../src/brand.h"
#include <gdiplus.h>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

#pragma pack(push, 1)
struct IconDir {
    WORD idReserved;
    WORD idType;
    WORD idCount;
};
struct IconDirEntry {
    BYTE bWidth;
    BYTE bHeight;
    BYTE bColorCount;
    BYTE bReserved;
    WORD wPlanes;
    WORD wBitCount;
    DWORD dwBytesInRes;
    DWORD dwImageOffset;
};
#pragma pack(pop)

static std::vector<BYTE> RenderDib(int s) {
    using namespace Gdiplus;
    std::vector<BYTE> out;

    Bitmap bmp(s, s, PixelFormat32bppARGB);
    {
        Graphics g(&bmp);
        g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
        g.SetSmoothingMode(SmoothingModeAntiAlias);
        g.SetPixelOffsetMode(PixelOffsetModeHighQuality);
        g.Clear(Color(0, 0, 0, 0));
        brand::DrawMark(g, RectF(0.0f, 0.0f, (float)s, (float)s), s * 0.235f, true);
        g.Flush();
    }

    // Read back straight ARGB pixels (BGRA byte order).
    std::vector<BYTE> pixels((size_t)s * s * 4, 0);
    {
        Rect rect(0, 0, s, s);
        BitmapData bd{};
        if (bmp.LockBits(&rect, ImageLockModeRead, PixelFormat32bppARGB, &bd) != Ok) {
            std::fwprintf(stderr, L"LockBits failed for %d px\n", s);
            return out;
        }
        for (int y = 0; y < s; ++y) {
            int srcRow = bd.Stride >= 0 ? y : (s - 1 - y);
            const BYTE* src = (const BYTE*)bd.Scan0 + (ptrdiff_t)srcRow * bd.Stride;
            std::memcpy(&pixels[(size_t)y * s * 4], src, (size_t)s * 4);
        }
        bmp.UnlockBits(&bd);
    }

    // The DIB stores XOR rows bottom-up.
    std::vector<BYTE> xorData;
    xorData.reserve((size_t)s * s * 4);
    for (int y = s - 1; y >= 0; --y) {
        const BYTE* row = &pixels[(size_t)y * s * 4];
        xorData.insert(xorData.end(), row, row + (size_t)s * 4);
    }

    // AND mask: 1 bit per pixel, rows padded to 4 bytes, bottom-up. 1 = transparent.
    const int maskStride = ((s + 31) / 32) * 4;
    std::vector<BYTE> andData((size_t)maskStride * s, 0);
    for (int yOut = 0; yOut < s; ++yOut) {
        int y = s - 1 - yOut;
        BYTE* mrow = &andData[(size_t)yOut * maskStride];
        for (int x = 0; x < s; ++x) {
            BYTE alpha = pixels[((size_t)y * s + x) * 4 + 3];
            if (alpha == 0) mrow[x / 8] |= (BYTE)(0x80 >> (x % 8));
        }
    }

    BITMAPINFOHEADER bi{};
    bi.biSize = sizeof(BITMAPINFOHEADER);
    bi.biWidth = s;
    bi.biHeight = s * 2;  // XOR + AND
    bi.biPlanes = 1;
    bi.biBitCount = 32;
    bi.biCompression = BI_RGB;
    bi.biSizeImage = (DWORD)(xorData.size() + andData.size());

    out.reserve(sizeof(bi) + xorData.size() + andData.size());
    const BYTE* hdr = (const BYTE*)&bi;
    out.insert(out.end(), hdr, hdr + sizeof(bi));
    out.insert(out.end(), xorData.begin(), xorData.end());
    out.insert(out.end(), andData.begin(), andData.end());
    return out;
}

int main(int argc, char** argv) {
    const char* outPath = argc > 1 ? argv[1] : "assets/icon.ico";
    Gdiplus::GdiplusStartupInput input;
    ULONG_PTR token = 0;
    if (Gdiplus::GdiplusStartup(&token, &input, nullptr) != Gdiplus::Ok) {
        std::fprintf(stderr, "GDI+ startup failed\n");
        return 2;
    }

    const int sizes[] = {256, 128, 64, 48, 32, 24, 16};
    const int count = (int)(sizeof(sizes) / sizeof(sizes[0]));
    std::vector<std::vector<BYTE>> images(count);
    for (int i = 0; i < count; ++i) {
        images[i] = RenderDib(sizes[i]);
        if (images[i].empty()) {
            Gdiplus::GdiplusShutdown(token);
            return 3;
        }
    }

    IconDir dir{};
    dir.idReserved = 0;
    dir.idType = 1;
    dir.idCount = (WORD)count;

    DWORD offset = (DWORD)(sizeof(IconDir) + sizeof(IconDirEntry) * count);
    std::vector<IconDirEntry> entries(count);
    for (int i = 0; i < count; ++i) {
        IconDirEntry& e = entries[i];
        e.bWidth = sizes[i] >= 256 ? 0 : (BYTE)sizes[i];
        e.bHeight = sizes[i] >= 256 ? 0 : (BYTE)sizes[i];
        e.bColorCount = 0;
        e.bReserved = 0;
        e.wPlanes = 1;
        e.wBitCount = 32;
        e.dwBytesInRes = (DWORD)images[i].size();
        e.dwImageOffset = offset;
        offset += e.dwBytesInRes;
    }

    std::ofstream f(outPath, std::ios::binary | std::ios::trunc);
    if (!f) {
        std::fprintf(stderr, "Cannot open %s for writing\n", outPath);
        Gdiplus::GdiplusShutdown(token);
        return 4;
    }
    f.write((const char*)&dir, sizeof(dir));
    f.write((const char*)entries.data(), (std::streamsize)(sizeof(IconDirEntry) * count));
    for (int i = 0; i < count; ++i) {
        f.write((const char*)images[i].data(), (std::streamsize)images[i].size());
    }
    f.close();
    if (!f) {
        std::fprintf(stderr, "Write failed\n");
        Gdiplus::GdiplusShutdown(token);
        return 5;
    }

    std::printf("Wrote %s (%u bytes):", outPath, (unsigned)offset);
    for (int i = 0; i < count; ++i) std::printf(" %d", sizes[i]);
    std::printf("\n");
    Gdiplus::GdiplusShutdown(token);
    return 0;
}
