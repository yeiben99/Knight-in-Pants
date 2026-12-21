#define NOMINMAX
#include <windows.h>
#include <GL/gl.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include "game.h"
#include "font.h"
#include "ja_glyphs.h"

using namespace std;

vector<U> readBitmap256(const char *path) {
    auto bmp = (HBITMAP)LoadImageA(nullptr, path, IMAGE_BITMAP, 0, 0, LR_LOADFROMFILE | LR_CREATEDIBSECTION);
    if (!bmp)
        fail(0x32d78);
    BITMAPINFO info{};
    auto &b = info.bmiHeader;
    b.biSize = sizeof b;
    b.biWidth = 256;
    b.biHeight = -256;
    b.biPlanes = 1;
    b.biBitCount = 32;
    vector<U> atlas(256 * 256);
    HDC dc = CreateCompatibleDC(nullptr);
    int rows = GetDIBits(dc, bmp, 0, 256, atlas.data(), &info, DIB_RGB_COLORS);
    DeleteDC(dc);
    DeleteObject(bmp);
    if (rows != 256)
        fail(0x32d78);
    return atlas;
}

wstring decodeText(const string &s) {
    int n = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), int(s.size()), nullptr, 0);
    wstring text(n, 0);
    if (n)
        MultiByteToWideChar(CP_UTF8, 0, s.data(), int(s.size()), text.data(), n);
    return text;
}

namespace {
// Each 12px character gets a transparent margin and room for diacritics.
// The two halves of the texture contain the silver and orange palettes.
constexpr int width = 512, height = 2048, bankHeight = height / 2;
struct Glyph {
    int x, y, advance;
    bool japanese = false;
};
struct Alphabet {
    GLuint texture = 0;
    map<wchar_t, Glyph> glyphs;
    void load(const char *path);
    const Glyph &lookup(wchar_t c) const;
};
Alphabet fonts[2];
Alphabet &alphabet() {
    auto &font = fonts[firstGame ? 0 : 1];
    if (!font.texture)
        font.load(firstGame ? "data1/interface.bmp" : "data/interface.bmp");
    return font;
}
const Glyph &Alphabet::lookup(wchar_t c) const {
    if (c >= L'a' && c <= L'z')
        c -= 32;
    if (c == L'’')
        c = L'\'';
    auto it = glyphs.find(c);
    if (it != glyphs.end())
        return it->second;
    if (test) {
        fprintf(stderr, "unmapped character U+%04x\n", unsigned(c));
        fail(0x32d78);
    }
    return glyphs.at(L'?');
}

void Alphabet::load(const char *path) {
    const auto src = readBitmap256(path);
    vector<U> pixels(width * height);
    auto slot = [&](wchar_t c, int advance = 13) {
        int i = int(glyphs.size());
        if (i >= (width / 32) * (bankHeight / 32))
            fail(0x32d78);
        return glyphs[c] = Glyph{2 + i % 16 * 32, 5 + i / 16 * 32, advance};
    };
    auto put = [&](Glyph g, int x, int y, int bank, U rgba) {
        pixels[(g.y + y + bank * bankHeight) * width + g.x + x] = rgba;
    };
    auto pixel = [&](int x, int y) {
        U c = src[y * 256 + x] & 0xffffff;
        return c ? 0xff000000 | (c >> 16) | (c & 0xff00) | ((c & 255) << 16) : 0;
    };
    // Use the brightest ink on each scanline of the original numerals
    // for the extra punctuation and accents.
    U ink[2][12]{};
    for (int bank = 0; bank < 2; bank++)
        for (int y = 0; y < 12; y++)
            for (int x = 0; x < 120; x++) {
                U c = pixel(x, y + (bank ? 0 : 24));
                if ((c & 255) > (ink[bank][y] & 255))
                    ink[bank][y] = c;
            }
    auto dot = [&](Glyph g, int x, int y) {
        for (int b = 0; b < 2; b++)
            put(g, x, y, b, ink[b][clamp(y, 1, 9)]);
    };
    slot(' ', 6);
    const wstring letters = L"0123456789:ABCDEFGHIJKLMNOPQRSTUVWXYZ!";
    for (int i = 0; i < int(letters.size()); i++) {
        wchar_t c = letters[i];
        int trim = c == L'I' ? 3 : c == L':' ? 3 : c == L'!' ? 2 : 0;
        Glyph g = slot(c, 13 - trim * 2);
        for (int y = 0; y < 12; y++)
            for (int x = 0; x < 12; x++) {
                int u = (i % 21) * 12 + x, v = (i / 21) * 12 + y;
                U orange = pixel(u, v);
                // At the silver exclamation mark's coordinates the sheet has
                // a multiplication sign instead. Reuse the orange silhouette.
                U silver = c == L'!' ? (orange ? ink[0][y] : 0) : pixel(u, v + 24);
                if (orange)
                    put(g, x - trim, y, 1, orange);
                if (silver)
                    put(g, x - trim, y, 0, silver);
            }
    }
    auto mark = [&](wchar_t c, int advance, int top, initializer_list<const char *> rows) {
        Glyph g = slot(c, advance);
        for (auto row : rows) {
            for (int x = 0; row[x]; ++x)
                if (row[x] == '#')
                    dot(g, x, top);
            ++top;
        }
    };
    mark(L'?', 11, 0,
         {"..######.", ".########", "###....###", "##.....###", ".....####", "...####", "...###", "...##", "",
          "..###", "..###"});
    mark(L'¿', 11, 0,
         {"....###", "....###", "", "....##", "...###", "..####", ".###", "###....##", "###...###",
          ".#######", "..#####"});
    mark(L'¡', 7, 0,
         {"..###", "..###", "...#", "", "..##", ".###", ".###", ".###", "####.", "#####", ".###"});
    mark(L'.', 5, 8, {"###", "###", "##"});
    mark(L',', 5, 8, {".###", ".###", ".##", "##", "#"});
    mark(L'·', 5, 4, {"###", "###", "###"});
    mark(L'\'', 5, 0, {".###", ".###", ".##", "##"});
    mark(L'-', 9, 5, {"#######", "#######"});
    mark(L'—', 13, 5, {"###########", "###########"});
    mark(L'/', 9, 0,
         {"......##", ".....###", ".....##", "....###", "....##", "...###", "...##", "..###", "..##", ".###",
          "###", "##"});
    mark(L'(', 7, 0,
         {"...##", "..##", ".###", ".##", "###", "###", "###", "###", ".##", ".###", "..##", "...##"});
    mark(L')', 7, 0,
         {"##", ".##", ".###", "..##", "..###", "..###", "..###", "..###", "..##", ".###", ".##", "##"});
    mark(L'×', 12, 1,
         {"##......##", "###....###", ".###..###", "..######", "...####", "..######", ".###..###",
          "###....###", "##......##"});
    mark(L'+', 12, 1,
         {"....##", "....##", "....##", "##########", "##########", "....##", "....##", "....##", "....##"});
    mark(L'‹', 9, 1, {"....##", "...###", "..###", ".###", "###", ".###", "..###", "...###", "....##"});
    mark(L'›', 9, 1, {"##", "###", ".###", "..###", "...###", "..###", ".###", "###", "##"});
    mark(L'▲', 13, 3, {".....#", "....###", "...#####", "..#######", ".#########", "###########"});
    mark(L'▼', 13, 3, {"###########", ".#########", "..#######", "...#####", "....###", ".....#"});
    mark(L'▶', 11, 1, {"#", "###", "#####", "#######", "#########", "#######", "#####", "###", "#"});
    // Compose missing Latin letters without changing any source pixels.
    auto accent = [&](const wstring &variants, const wstring &bases, initializer_list<const char *> rows,
                      int y) {
        for (size_t i = 0; i < bases.size(); ++i) {
            Glyph srcGlyph = glyphs.at(bases[i]);
            Glyph dst = slot(variants[i], srcGlyph.advance);
            for (int b = 0; b < 2; b++)
                for (int line = 0; line < 12; line++)
                    for (int x = 0; x < 12; x++)
                        put(dst, x, line, b, pixels[(srcGlyph.y + line + b * bankHeight) * width + srcGlyph.x + x]);
            int line = y;
            for (auto row : rows) {
                for (int x = 0; row[x]; ++x)
                    if (row[x] == '#')
                        dot(dst, x + (dst.advance - int(strlen(row))) / 2, line);
                ++line;
            }
        }
    };
    accent(L"áéíóúÁÉÍÓÚ", L"AEIOUAEIOU", {"...###", "..###.", ".###.."}, -4);
    accent(L"àèìòùÀÈÌÒÙ", L"AEIOUAEIOU", {"###...", ".###..", "..###."}, -4);
    accent(L"âêîôûÂÊÎÔÛ", L"AEIOUAEIOU", {"..##..", ".####.", "##..##"}, -4);
    accent(L"äëïöüÄËÏÖÜ", L"AEIOUAEIOU", {"##..##", "##..##"}, -3);
    accent(L"ñÑ", L"NN", {".###..##", "########", "##..###."}, -4);
    accent(L"çÇ", L"CC", {"..##", ".###", "###."}, 12);
    // The mobile alphabet has no kana or kanji. Store 24px masks at two
    // bits per pixel and downsample on draw, keeping the same baseline.
    if (firstGame) {
        for (const auto &jp : japaneseGlyphs) {
            slot(jp.code, 15);
            auto &g = glyphs.at(jp.code);
            g.japanese = true;
            for (int y = 0; y < 24; ++y)
                for (int x = 0; x < 24; ++x) {
                    U alpha = ((jp.rows[y] >> (2 * x)) & 3) * 85;
                    U shade = 255 - max(0, y - 11) * 3;
                    put(g, x, y - 4, 0, (alpha << 24) | (shade * 0x010101));
                    put(g, x, y - 4, 1, (alpha << 24) | (ink[1][1 + y / 3] & 0xffffff));
                }
        }
    }
    glGenTextures(1, &texture);
    glBindTexture(GL_TEXTURE_2D, texture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, 0x812f);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, 0x812f);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels.data());
}
int units(const Alphabet &font, const wstring &line) {
    int w = 0;
    for (wchar_t c : line)
        w += font.lookup(c).advance;
    return w;
}
constexpr float glyphScale = 1.f / 15.f;
} // namespace

int textWidth(const string &text, int size) {
    if (text.empty())
        return 0;
    return int(ceil(units(alphabet(), decodeText(text)) * size * glyphScale));
}

void drawTextCentered(const string &text, float cx, float cy, int size, U tint, bool orange, int maxWidth, bool dropShadow) {
    if (text.empty())
        return;
    auto &font = alphabet();
    auto line = decodeText(text);
    int length = units(font, line);
    if (!length)
        return;
    const float scale = min(size * glyphScale, float(maxWidth) / length);
    glEnable(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, font.texture);
    for (int shadow = dropShadow; shadow >= 0; --shadow) {
        float x = cx - length * scale * .5f + shadow;
        float y = cy - 10 * scale + shadow;
        if (shadow)
            glColor4ub(0, 0, 0, 245);
        else
            glColor4ub(tint >> 16, tint >> 8, tint, 255);
        glBegin(GL_QUADS);
        for (wchar_t c : line) {
            Glyph g = font.lookup(c);
            if (c != ' ') {
                float u = float(g.x) / width, v = float(g.y - 4 + (orange ? bankHeight : 0)) / height;
                float r = u + (g.japanese ? 24.f : 12.f) / width;
                float b = v + (g.japanese ? 24.f : 19.f) / height;
                float top = g.japanese ? cy - 7 * scale + shadow : y;
                float bottom = top + (g.japanese ? 14 : 19) * scale;
                float right = x + (g.japanese ? 14 : 12) * scale;
                glTexCoord2f(u, v);
                glVertex2f(x, top);
                glTexCoord2f(r, v);
                glVertex2f(right, top);
                glTexCoord2f(r, b);
                glVertex2f(right, bottom);
                glTexCoord2f(u, b);
                glVertex2f(x, bottom);
            }
            x += g.advance * scale;
        }
        glEnd();
    }
}
