#define NOMINMAX
#include <windows.h>
#include "game.h"
#include "font.h"
#include <sstream>
#include <GL/gl.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <vector>
using namespace std;
namespace {
struct Sprite {
    GLuint id;
    int w, h;
};
map<string, Sprite> art;
Sprite texture(const void *data, int w, int h) {
    GLuint id;
    glGenTextures(1, &id);
    glBindTexture(GL_TEXTURE_2D, id);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, 0x812f);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, 0x812f);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, data);
    return {id, w, h};
}
vector<U> readArt(const string &name, int &width, int &height) {
    bool one = name.compare(0, 2, "1/") == 0;
    const string file = name.substr(one ? 2 : 0) + ".rgba";
    FILE *f = nullptr;
    if (one && name.size() >= 3 && name.compare(name.size() - 3, 3, "_ja") == 0 &&
        GetFileAttributesA("data1/jp-original/enabled") != INVALID_FILE_ATTRIBUTES) {
        f = fopen(("data1/jp-original/" + file).c_str(), "rb");
        // A missing or truncated optional texture never blocks the PC translation.
        if (f) {
            unsigned dims[2];
            if (fread(dims, 4, 2, f) != 2 || !dims[0] || !dims[1] || dims[0] > 2048 || dims[1] > 2048 ||
                fseek(f, 0, SEEK_END) != 0 || ftell(f) != long(8 + dims[0] * dims[1] * 4)) {
                fclose(f);
                f = nullptr;
            } else rewind(f);
        }
    }
    if (!f) f = fopen(((one ? "data1/" : "data/") + file).c_str(), "rb");
    int size[2];
    if (!f || fread(size, 4, 2, f) != 2 || unsigned(size[0]) > 2048 || unsigned(size[1]) > 2048) {
        fprintf(stderr, "missing %s\n", name.c_str());
        fail(0);
    }
    vector<U> data(size[0] * size[1]);
    if (fread(data.data(), 4, data.size(), f) != data.size())
        fail(0);
    fclose(f);
    width = size[0];
    height = size[1];
    return data;
}
Sprite load(const string &name) {
    if (art.count(name))
        return art[name];
    int w, h;
    auto data = readArt(name, w, h);
    return art[name] = texture(data.data(), w, h);
}
// Reuse the game's menu_title trim. Mirror its corner and repeat the straight
// metalwork, keeping the gems square on both the wide and narrow layouts.
Sprite coverFrame(int w, int h, bool active) {
    string key = "@cover-" + to_string(w) + "-" + to_string(h) + (active ? "-on" : "-off");
    if (art.count(key))
        return art[key];
    int sw, sh;
    sw = 122;
    sh = 49;
    vector<U> source;
    if (hasGame(false))
        source = readArt("menu_title", sw, sh);
    else {
        // A stepped silver frame when the second game's trim isn't available.
        source.resize(sw * sh);
        for (int y = 0; y < 10; ++y)
            for (int x = 0; x < 60; ++x) {
                int t = min(y, x);
                if (x + y < 5) continue;
                int g = (x+y == 6 || t == 1) ? 231 : (t < 4 ? 160 : (t == 4 ? 70 : 0));
                if (x < 15 && abs(x-8)+abs(y-6)<5) g=200;
                if (g) source[y*sw+x]=0xff000000u | (g<<8);
            }
    }
    if (sw != 122 || sh != 49)
        fail(0);
    vector<U> pixels(w * h);
    auto edge = [](int t, int span) {
        if (t <= 54)
            return t;
        if (span / 2 - t <= 12)
            return 42 + (span / 2 - t);
        return 24;
    };
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            int u = min(x, w - 1 - x), v = min(y, h - 1 - y);
            int depth = min(u, v);
            U trim = 0;
            if (u < 20 && v < 18)
                trim = source[v * sw + u];
            else if (v < 10)
                trim = source[v * sw + edge(u, w)];
            else if (u < 10)
                trim = source[u * sw + edge(v, h)];
            // The green channel isolates the turquoise ornament from the
            // solid blue button fill. Use cool silver and sapphire for focus.
            int g = (trim >> 8) & 255;
            U color;
            if ((trim >> 24) && g > 0) {
                U c = g < 100                         ? 0x12244a
                      : g < 150                       ? 0x235098
                      : g < 195                       ? 0x488ada
                      : g < 230 && (trim & 255) > 100 ? 0xe7fbff
                      : g < 240                       ? 0x83deff
                                                      : 0xffffff;
                if (!active)
                    c = g < 150 ? 0x162336 : g < 210 ? 0x37455c : g < 240 ? 0x627590 : 0x92a8bd;
                color = 0xff000000 | ((c & 255) << 16) | (c & 0xff00) | (c >> 16);
            } else {
                // Darken the recessed edges of the artwork.
                if (active && depth >= 5)
                    color = (U(max(0, 104 - 6 * (depth - 5))) << 24) | 0xff6611;
                else
                    color = (U(max(0, 174 - depth * 6)) << 24) | 0x180902;
            }
            pixels[y * w + x] = color;
        }
    }
    return art[key] = texture(pixels.data(), w, h);
}
constexpr U gold = 0xffcf62, white = 0xfff9e3;
void quad(float x, float y, float w, float h, U color, int alpha = 255, GLuint id = 0, float crop = 0) {
    if (id) {
        glEnable(GL_TEXTURE_2D);
        glBindTexture(GL_TEXTURE_2D, id);
    } else
        glDisable(GL_TEXTURE_2D);
    glColor4ub(color >> 16, color >> 8, color, alpha);
    glBegin(GL_QUADS);
    glTexCoord2f(crop, 0);
    glVertex2f(x, y);
    glTexCoord2f(1 - crop, 0);
    glVertex2f(x + w, y);
    glTexCoord2f(1 - crop, 1);
    glVertex2f(x + w, y + h);
    glTexCoord2f(crop, 1);
    glVertex2f(x, y + h);
    glEnd();
}
// Four facets, with a bright edge on the top-left.
void jewel(int x, int y, int r) {
    glDisable(GL_TEXTURE_2D);
    glBegin(GL_TRIANGLES);
    const int dx[] = {0, 1, 0, -1, 0}, dy[] = {-1, 0, 1, 0, -1};
    const U facets[] = {0x69daff, 0x1956bb, 0x318eef, 0xe6fcff};
    for (int ring = 0; ring < 3; ++ring) {
        const int radius = r - ring;
        for (int i = 0; i < 4; i++) {
            U c = !ring ? 0x0a2347 : ring == 1 ? 0xb9e8ff : facets[i];
            glColor4ub(c >> 16, c >> 8, c, 255);
            glVertex2i(x, y);
            for (int j = i; j <= i + 1; j++)
                glVertex2i(x + dx[j] * radius, y + dy[j] * radius);
        }
    }
    glEnd();
}
void sprite(string name, float cx, float y, int h = 0, U color = 0xffffff) {
    auto t = load(name);
    if (!h)
        h = t.h;
    int w = t.w * h / t.h;
    quad(cx - w / 2, y, w, h, color, 255, t.id);
}
// The option labels are baked words, not part of interface.bmp. Both games
// carry the same 32-pixel lettering, so use the current game's own sprites.
void optionWord(const string &dir, const string &word, int cx, int top, float height, float limit) {
    const string key = "@options/" + dir + word;
    if (!art.count(key)) {
        struct Cut { const char *sheet; int x, width; };
        static const map<wchar_t, Cut> cuts{
            {L'A', {"rank_time", 102, 26}},   {L'B', {"bgm", 0, 24}},
            {L'C', {"customize", 0, 24}},    {L'D', {"op_mid", 52, 27}},
            {L'E', {"se", 19, 24}},          {L'F', {"op_off", 56, 22}},
            {L'G', {"bgm", 25, 25}},         {L'H', {"characterselect", 24, 30}},
            {L'I', {"vibration", 139, 13}},  {L'K', {"rank_time", 217, 26}},
            {L'L', {"language", 0, 24}},     {L'M', {"bgm", 51, 33}},
            {L'N', {"option", 118, 30}},     {L'O', {"option", 0, 28}},
            {L'P', {"option", 28, 22}},      {L'R', {"vibration", 65, 24}},
            {L'S', {"option", 149, 18}},     {L'T', {"rank_time", 0, 25}},
            {L'U', {"customize", 24, 28}},   {L'V', {"vibration", 0, 26}},
            {L'Z', {"customize", 169, 24}},
        };
        auto letters = decodeText(word);
        auto base = [](wchar_t c) {
            if (c >= L'a' && c <= L'z') return wchar_t(c - 32);
            if (c == L'ú') return L'U';
            if (c == L'ó') return L'O';
            if (c == L'é') return L'E';
            return c;
        };
        auto widthOf = [&](wchar_t c) {
            return c == L'J' ? 18 : cuts.at(c == L'Q' ? L'O' : c).width;
        };
        constexpr int above = 6, h = above + 34;
        int w = 6;
        for (auto c : letters) w += widthOf(base(c)) + 1;
        vector<U> face(w * h), pixels(w * h);
        map<string, vector<U>> sheets;
        int pen = 1;
        auto stamp = [&](wchar_t c, int x0, int y0, int y1) {
            const auto &cut = cuts.at(c);
            auto &sheet = sheets[cut.sheet];
            int sw, sh;
            if (sheet.empty()) {
                sheet = readArt(dir + cut.sheet, sw, sh);
                if (sh != 32) fail(0x32d78);
            }
            sw = int(sheet.size()) / 32;
            if (cut.x + cut.width > sw) fail(0x32d78);
            for (int y = y0; y < y1; ++y)
                for (int x = 0; x < cut.width; ++x) {
                    // The T after A in ATTACK and adjacent serifs extend into
                    // these rectangles. Keep only the selected glyph.
                    if ((c == L'A' && x >= 22 && y < 9) ||
                        (c == L'H' && x == 0 && y >= 18 && y <= 20) ||
                        (c == L'Z' && x == 0 && y == 2)) continue;
                    U color = sheet[y * sw + cut.x + x];
                    if ((color >> 24) && ((color >> 16) & 255) > 42)
                        face[(above + y) * w + x0 + x] = color;
                }
        };
        for (wchar_t letter : letters) {
            wchar_t c = base(letter);
            int width = widthOf(c);
            if (c == L'J') {
                stamp(L'I', pen + 5, 0, 18);
                // Complete the J hook below the original I stem.
                static const char *hook[] = {
                    ".........+#####+", ".+++.....+#####+", "+###+....+#####+",
                    "+###+...+#####+.", "+####+++######+.", ".+###########+..",
                    "..+########++...", "...++++++++....."
                };
                for (int y = 0; y < 8; ++y)
                    for (int x = 0; hook[y][x]; ++x)
                        if (hook[y][x] != '.')
                            face[(above + 18 + y) * w + pen + x] =
                                hook[y][x] == '+' ? 0xffe01000 : 0xffffffff;
            } else {
                stamp(c == L'Q' ? L'O' : c, pen, 0, 26);
            }
            if (c == L'Q' || letter == L'ú' || letter == L'ó' || letter == L'é') {
                bool tail = c == L'Q';
                for (int y = 0; y < (tail ? 9 : 6); ++y) {
                    int x = tail ? pen + 13 + y : pen + width / 2 + 1 - y;
                    for (int i = 0; i < 7; ++i)
                        face[(tail ? above + 21 + y : y) * w + x + i] =
                            i == 0 || i == 6 || y == (tail ? 8 : 0) ? 0xffe01000 : 0xffffffff;
                }
            }
            pen += width + 1;
        }
        // Recreate the continuous black extrusion after spacing the letters.
        // This keeps shadow fragments from adjacent source letters out of the word.
        for (int y = 0; y < h - 6; ++y)
            for (int x = 1; x < w - 4; ++x)
                if (face[y * w + x])
                    for (int dy = 0; dy <= 6; ++dy)
                        for (int dx = -1; dx <= 1; ++dx)
                            pixels[(y + dy) * w + x + dy / 2 + dx] = 0xff000000;
        for (size_t i = 0; i < face.size(); ++i)
            if (face[i]) pixels[i] = face[i];
        art[key] = texture(pixels.data(), w, h);
    }
    const auto &t = art.at(key);
    const float s = min(height / 32.f, limit / t.w);
    quad(cx - t.w * s / 2, top + height / 2 - 22 * s, t.w * s, t.h * s, 0xffffff, 255, t.id);
}
void label(const string &s, int y, int size = 15, U color = white, int cx = 320, int maxWidth = 0) {
    int margin = originalAspect ? 56 : 10;
    int space = 2 * min(cx - margin, 640 - margin - cx);
    if (maxWidth > 0)
        space = min(space, maxWidth);
    drawTextCentered(s, cx, y + size * .64f, size, color == gold || color == white ? 0xffffff : color,
                     color == gold, space);
}
enum class Button { South, East, West, North, Pause, Settings, Shoulder, Horizontal, Vertical, LeftShoulder };
bool isShoulder(Button b) {
    return b == Button::Shoulder || b == Button::LeftShoulder;
}
struct Hint {
    Button button;
    string key, text;
};
Sprite badge(Button b, Controls controls, int width) {
    string key = "@" + to_string(int(b)) + "-" + to_string(int(controls)) + "-" + to_string(width);
    if (art.count(key))
        return art[key];
    const int w = width * 6, h = 132;
    vector<U> data(w * h);
    U colors[] = {0x82df64, 0xff7060, 0x70bfff, 0xffcf43};
    U ps[] = {0x82c4ff, 0xff7163, 0xff96dc, 0x4af2c4};
    const int k = int(b);
    for (int j = 0; j < h; ++j)
        for (int i = 0; i < w; ++i) {
            double x = (i + .5 - w / 2) / 6, y = (j + .5 - h / 2) / 6, ax = abs(x), ay = abs(y);
            double radius = hypot(x, y);
            bool keyboard = controls == Controls::Keyboard;
            if (b == Button::Horizontal || b == Button::Vertical) {
                const bool vertical = b == Button::Vertical;
                U ink = 0;
                if (keyboard) {
                    const double center = x < 0 ? -10. : 10.;
                    const double dx = x - center;
                    const double edge = max(abs(dx), ay);
                    if (edge <= 8.6) {
                        const double along = (vertical ? y : dx) * (center < 0 ? -1 : 1);
                        const double across = vertical ? abs(dx) : ay;
                        bool arrow = (along >= -4.8 && along <= 3 && across < 1) ||
                                     (along >= -.6 && along <= 5 && abs(along + across - 4) < 1.25);
                        ink = arrow ? 0xe4f6ff : edge > 7.5 ? 0x8daec8 : 0x0a1626;
                    }
                } else {
                    const double along = vertical ? ay : ax, across = vertical ? ax : ay;
                    if (max(ax, ay) < 10.9 && min(ax, ay) < 4.4) {
                        ink = (max(ax, ay) > 10 || min(ax, ay) > 3.5) ? 0x94b9d8 : 0x0b1c32;
                        if (along > 3.4)
                            ink = 0xc4edff;
                        if (along > 5 && along + across < 9)
                            ink = 0x102541;
                    }
                }
                if (ink)
                    data[j * w + i] = 0xff000000 | ((ink & 255) << 16) | (ink & 0xff00) | (ink >> 16);
                continue;
            }
            bool shoulder = isShoulder(b);
            double d = keyboard || shoulder ? hypot(max(0., ax - width * .5 + 3), max(0., ay - 5.5)) - 2.8
                                            : radius - 10.4;
            if (d > 0)
                continue;
            U col = d > -.9 ? 0xa9bacd : 0x101824;
            if (!keyboard && !shoulder) {
                if (k < 4 && controls == Controls::Xbox) {
                    if (radius > 9.6)
                        continue;
                    col = colors[k];
                }
                // Keep face-button symbols independent of the game's slanted lettering.
                if (k < 4 && controls != Controls::PlayStation) {
                    const bool xbox = controls == Controls::Xbox;
                    const char symbol = (xbox ? "ABXY" : "BAYX")[k];
                    bool lit = false;
                    switch (symbol) {
                    case 'A':
                        lit = ay < 5.4 && (abs(ax - (y + 5.8) * .39) < 1.1 || (abs(y - 1.6) < .95 && ax < 3));
                        break;
                    case 'B':
                        lit = (x >= -3.7 && x < -1.6 && ay < 5.4) ||
                              (x >= -2 && x < .55 && (ay < .9 || (ay > 3.45 && ay < 5.4))) ||
                              (x >= .5 && abs(hypot(x - .5, ay - 2.65) - 1.8) < .98);
                        break;
                    case 'X':
                        lit = ay < 5.4 && abs(ax - ay * .74) < 1.24;
                        break;
                    case 'Y':
                        lit = (y < .8 && y > -5.4 && abs(ax + y * .72) < 1.18) ||
                              (y >= 0 && y < 5.4 && ax < 1.05);
                        break;
                    }
                    if (lit)
                        col = xbox ? 0x101824 : white;
                }
                if (k < 4 && controls == Controls::PlayStation) {
                    bool lit = k == 0   ? abs(ax - ay) < 1.25 && ax < 5
                               : k == 1 ? abs(radius - 5.4) < .95
                               : k == 2 ? abs(max(ax, ay) - 5) < .85
                                        : (abs(ax - (y + 6) * .58) < 1 && y >= -6 && y < 5) ||
                                              (abs(y - 4) < .9 && ax < 6);
                    if (lit)
                        col = ps[k];
                }
                if (k >= 4) {
                    bool lit = false;
                    if (controls == Controls::Nintendo)
                        lit = (ay < 1 && ax < 6) || (k == 4 && ax < 1 && ay < 6);
                    else if (k == 4)
                        lit = ax < 5.5 && (ay < .8 || abs(ay - 3.6) < .8);
                    else if (controls == Controls::PlayStation)
                        lit = (ay < 1 && ax < 4 && y >= 0) || (ax < .8 && y < -2 && y > -7) ||
                              (abs(ax + y * .8 - 2) < 1 && y < -1 && y > -5);
                    else
                        lit = (abs(max(abs(x - 1.6) - 1, abs(y - 1.6)) - 3.5) < .8) ||
                              ((x < -3 || y < -3) && abs(max(abs(x + 1.6) - 1, abs(y + 1.6)) - 3.5) < .8);
                    if (lit)
                        col = white;
                }
            }
            data[j * w + i] = 0xff000000 | ((col & 255) << 16) | (col & 0xff00) | (col >> 16);
        }
    return art[key] = texture(data.data(), w, h);
}
void hints(Controls controls, initializer_list<Hint> items, int cy = 333, int cx = 320, U color = white,
           int limit = 0, int size = 13) {
    bool kb = controls == Controls::Keyboard;
    auto bw = [&](const Hint &h) {
        return kb ? max(21, textWidth(h.key, 11) + 9) : isShoulder(h.button) ? 29 : 22;
    };
    auto width = [&](const Hint &h, int size) {
        return bw(h) + (h.text.empty() ? 0 : 4 + textWidth(h.text, size));
    };
    int total = 0, gap = 20;
    int available = (originalAspect ? 518 : 610) - 2 * abs(cx - 320);
    if (limit)
        available = min(available, limit);
    do {
        total = -gap;
        for (auto &h : items)
            total += width(h, size) + gap;
        if (total <= available || size <= 9)
            break;
        size--;
        gap = max(6, gap - 6);
    } while (true);
    if (test && total > available) {
        fprintf(stderr, "hint overflow %d / %d lang %d: %s\n", total, available, language,
                items.begin()->text.c_str());
        fail(0x32d78);
    }
    int x = cx - total / 2;
    for (auto &h : items) {
        int w = bw(h), c = x + w / 2;
        // Only actions, not the example buttons illustrated on help pages.
        if (!h.text.empty()) {
            int key = h.key == "Enter" ? VK_RETURN : h.key == "Esc" ? VK_ESCAPE :
                      h.key == "Tab" ? VK_TAB : h.key == "Del" ? VK_DELETE :
                      h.key.size() == 1 ? h.key[0] : 0;
            if (key) hotspot(x - min(3, gap / 2), cy - 15, width(h, size) + min(6, gap), 30, key);
        }
        quad(x, cy - 11, w, 22, 0xffffff, 255, badge(h.button, controls, w).id);
        if (kb)
            label(h.key, cy - 7, 11, white, c);
        else if (isShoulder(h.button)) {
            const string side = h.button == Button::LeftShoulder ? "L" : "R";
            label(side + (controls == Controls::Xbox ? "B" : controls == Controls::PlayStation ? "1" : ""),
                  cy - 8, 12, white, c);
        }
        if (!h.text.empty())
            label(h.text, cy - int(size * .64f), size, color, x + w + 4 + textWidth(h.text, size) / 2);
        x += width(h, size) + gap;
    }
}
void selectionHeading(const string &title, int y) {
    const int gap = textWidth(title, 21) / 2 + 18;
    const int extent = originalAspect ? 206 : 225;
    if (gap < extent - 12)
        for (int side : {-1, 1}) {
            int tip = 320 + side * gap;
            quad(min(tip, 320 + side * extent), y, extent - gap, 1, 0x93badc, 146);
            jewel(tip, y, 5);
        }
    label(title, y - 13, 21, white, 320, 460);
}
void axisCaption(Controls controls, int cx, const string &text, bool vertical, bool enabled, int y = 48) {
    const bool kb = controls == Controls::Keyboard;
    int space = enabled ? (kb ? 46 : 32) : 0;
    label(text, y, 15, 0xbfe2ff, cx + space / 2);
    if (!enabled)
        return;
    const int left = cx - (textWidth(text, 15) + space) / 2;
    const auto button = vertical ? Button::Vertical : Button::Horizontal;
    int width = kb ? 40 : 24;
    quad(left, y - 2, width, 22, 0xffffff, 255, badge(button, controls, width).id);
    if (vertical) {
        hotspot(left, y - 5, width, 14, VK_UP);
        hotspot(left, y + 9, width, 14, VK_DOWN);
    } else {
        hotspot(left, y - 5, width / 2, 28, VK_LEFT);
        hotspot(left + width / 2, y - 5, width / 2, 28, VK_RIGHT);
    }
}
void lockIcon(int x, int y) {
    constexpr U metal = 0x869bb7;
    quad(x - 4, y - 5, 8, 6, metal);
    quad(x - 2, y - 3, 4, 4, 0x060e20);
    quad(x - 6, y, 12, 8, metal);
    quad(x - 1, y + 2, 2, 4, 0x060e20);
}
constexpr U ice = 0xbfe2ff, secondary = 0xc2d5f1;
void rule(int y) {
    quad(84, y, 472, 1, 0x93badc, 146);
    jewel(320, y, 5);
}
void focusBand(int x, int y, int w, int h) {
    quad(x, y, w, h, 0x153f73);
    quad(x, y, w, 1, 0x8ddaff);
    quad(x, y + h - 1, w, 1, 0x578cc7);
}
void choiceRow(int x, int y, int w, int h, bool selected) {
    if (!selected) {
        quad(x, y, w, h, 0x040c1b, 207);
        return;
    }
    focusBand(x, y, w, h);
    jewel(x + 15, y + h / 2, 7);
    jewel(x + w - 15, y + h / 2, 7);
}
void padFrame(int x, int y, int w, int h, bool selected) {
    quad(x, y, w, h, selected ? 0x8ddaff : 0x607080);
    int line = selected ? 2 : 1;
    quad(x + line, y + line, w - 2 * line, h - 2 * line, selected ? 0x153f73 : 0x070d1a);
}
void actionBar() {
    quad(0, 304, 640, 56, 0x030916, 208);
    quad(0, 304, 640, 1, 0x7591b4, 132);
}
// All fourteen upgrade icons have the same ornate trim. Use the blue-white
// silhouette icon as a mask so that warm colors in the illustrations survive.
Sprite upgradeIcon(const string &name, bool selected) {
    const string key = "@upgrade-" + name + (selected ? "-focus" : "-idle");
    if (art.count(key))
        return art[key];
    static const auto trim = [] {
        int w, h;
        auto ref = readArt(hasGame(false) ? "custom_icon_03" : "1/custom_icon_03", w, h);
        if (w != 96 || h != 64)
            fail(0);
        const U silver[] = {0x101b31, 0x364661, 0x566981, 0x7388a7, 0x9aafc9, 0xc0d4e6};
        const U blue[] = {0x0b346a, 0x1165b0, 0x2d99ea, 0x6ccfff, 0xb6edff, 0xffffff};
        vector<array<U, 2>> colors(ref.size());
        for (size_t i = 0; i < ref.size(); ++i) {
            U p = ref[i], r = p & 255, g = (p >> 8) & 255;
            if (!(p >> 24) || r < 76 || r <= g + 8)
                continue;
            int k = g < 40 ? 0 : g < 95 ? 1 : g < 140 ? 2 : g < 180 ? 3 : g < 225 ? 4 : 5;
            colors[i] = {silver[k], blue[k]};
        }
        return colors;
    }();
    int w, h;
    auto pixels = readArt(name, w, h);
    if (w != 96 || h != 64)
        fail(0);
    for (size_t i = 0; i < pixels.size(); ++i) {
        U c = trim[i][selected];
        if (c)
            pixels[i] = 0xff000000 | ((c & 255) << 16) | (c & 0xff00) | (c >> 16);
    }
    return art[key] = texture(pixels.data(), w, h);
}
void enabledMark(int x, int y) {
    // A check identifies applied upgrades even when focus moves elsewhere.
    static const char *check[] = {"........##", ".......###", "......###.", "##...###..",
                                  "###.###...", ".#####....", "..###.....", "...#......"};
    quad(x - 8, y - 7, 16, 14, 0x51d8b3);
    quad(x - 7, y - 6, 14, 12, 0x073133);
    for (int j = 0; j < 8; ++j)
        for (int i = 0; i < 10; ++i)
            if (check[j][i] == '#')
                quad(x - 5 + i, y - 4 + j, 1, 1, 0x84ffcc);
}
// Preview the same five sprites used by the second game's mobile controls.
Sprite padSprite(int index, int hero) {
    const string prefix = firstGame ? "@padI-" : hero ? "@padP-" : "@padII-";
    string key = prefix + to_string(index);
    if (art.count(key))
        return art.at(key);
    auto atlas = readBitmap256(firstGame ? "data1/conpane.bmp" :
                               hero ? "data/conpane_p.bmp" : "data/conpane.bmp");
    for (int i = 0; i < 5; ++i) {
        int n = padSize[i], u = i == 4 ? 136 : 0, v = i == 4 ? 0 : i * 68;
        vector<U> pixels(n * n);
        for (int y = 0; y < n; y++)
            for (int x = 0; x < n; x++) {
                U intensity = atlas[(v + y) * 256 + u + x] & 255;
                pixels[y * n + x] = (min(255u, intensity * 3) << 24) | 0xffffff;
            }
        art[prefix + to_string(i)] = texture(pixels.data(), n, n);
    }
    return art.at(key);
}
string helpText(int i) {
    if (i < 0 || i >= 235)
        return {};
    static map<int, string> cache;
    if (cache.count(i))
        return cache[i];
    FILE *f = fopen("game.dat", "rb");
    if (!f)
        return {};
    U info[4]{};
    fseek(f, 0xc9418 + 16 * i, SEEK_SET);
    if (fread(info, sizeof info, 1, f) != 1 || info[2] >= 0xcfa50 || !info[3] || info[3] > 200) {
        fclose(f);
        return {};
    }
    fseek(f, info[2], SEEK_SET);
    bool wide = info[1] == 0x7d0;
    wchar_t raw[201]{};
    bool ok = fread(raw, wide ? 2 : 1, info[3], f) == info[3];
    fclose(f);
    if (!ok)
        return {};
    char utf8[801]{};
    if (wide)
        WideCharToMultiByte(CP_UTF8, 0, raw, -1, utf8, sizeof utf8, nullptr, nullptr);
    return cache[i] = wide ? utf8 : (char *)raw;
}
// PaintView::initWithFrame (0x63624), CFString indices relative to 0xc9418.
// Ten general messages, then three per stage. Preserve repeated lines and blanks.
bool drawMapTip() {
    static constexpr short lines[28][3][4] = {
        {{  0,   1,   2,   3}, { 25,  26,  27,  28}, { 53,  54,  55,  56}},
        {{  4,   5,  -1,  -1}, { 29,  30,  -1,  -1}, { 57,  58,  -1,  -1}},
        {{  6,   7,   8,  -1}, { 31,  32,  33,  -1}, { 59,  60,  61,  -1}},
        {{  9,  10,  -1,  -1}, { 34,  35,  36,  37}, { 62,  63,  -1,  -1}},
        {{ 11,  12,  13,  -1}, { 38,  39,  40,  41}, { 64,  65,  66,  -1}},
        {{ 14,  15,  -1,  -1}, { 42,  43,  -1,  -1}, { 67,  68,  -1,  -1}},
        {{ 16,  17,  18,  -1}, { 44,  45,  46,  -1}, { 69,  70,  71,  -1}},
        {{ 19,  20,  21,  -1}, { 47,  48,  49,  -1}, { 72,  73,  74,  -1}},
        {{ 22,  -1,  -1,  -1}, { 50,  -1,  -1,  -1}, { 75,  -1,  -1,  -1}},
        {{ 23,  24,  -1,  -1}, { 51,  52,  -1,  -1}, { 76,  77,  78,  -1}},
        {{ 79,  80,  81,  82}, {133, 134, 135, 136}, {186, 187, 188, 189}},
        {{ 83,  84,  85,  -1}, {137, 138,  -1,  -1}, {190, 191,  -1,  -1}},
        {{ 86,  87,  88,  -1}, {139, 140, 141,  -1}, {192, 193, 194,  -1}},
        {{ 89,  90,  -1,  -1}, {142, 143,  -1,  -1}, {195, 196,  -1,  -1}},
        {{ 91,  92,  93,  -1}, {144, 145, 146,  -1}, {197, 198, 199,  -1}},
        {{ 94,  95,  -1,  -1}, {147, 148,  -1,  -1}, {200, 201,  -1,  -1}},
        {{ 96,  97,  -1,  -1}, {149, 150,  -1,  -1}, {202, 203,  -1,  -1}},
        {{ 98,  99, 100, 101}, {151, 152, 153, 154}, {204, 205, 206, 207}},
        {{102,  87, 103,  -1}, {155, 156, 157,  -1}, {208, 193, 209,  -1}},
        {{104, 105, 106, 107}, {158, 159, 160, 161}, {210, 211, 212,  -1}},
        {{108, 109, 110, 111}, {162, 163, 164,  -1}, {213, 214, 215,  -1}},
        {{112, 113, 114, 115}, {165, 166, 167, 168}, {216, 217, 218, 219}},
        {{116, 117,  -1,  -1}, {169, 170,  -1,  -1}, {220, 221,  -1,  -1}},
        {{118, 119, 120,  -1}, {171, 172, 173,  -1}, {222, 223, 224,  -1}},
        {{121, 122, 123, 124}, {174, 175, 176, 177}, {225, 226, 227,  -1}},
        {{125, 126, 127, 128}, {178, 179, 180, 181}, {228, 229, 230,  -1}},
        {{129, 130,  -1,  -1}, {182, 183,  -1,  -1}, {231, 232,  -1,  -1}},
        {{131, 132,  -1,  -1}, {184, 185,  -1,  -1}, {233, 234,  -1,  -1}},
    };
    const int group = views.tipGroup, number = views.tipIndex;
    if (group < 0 || group > 6 || number < 0 || number >= (group ? 3 : 10))
        return false;
    const auto &ids = lines[group ? 10 + (group - 1) * 3 + number : number][gameLanguage()];
    int count = 0;
    while (count < 4 && ids[count] >= 0)
        ++count;
    quad(0, 290, 640, 70, 0x020817, 224);
    quad(50, 290, 540, 70, 0xffffff, 255, load("frame_help").id);
    for (int i = 0; i < count; ++i)
        drawTextCentered(helpText(ids[i]), 320, 325 + (2 * i + 1 - count) * 7.5f, 12, 0xffffff, false, 514);
    return true;
}

// Keep the entire 3:2 ending illustration untouched. Extend only its outermost
// pixels into the widescreen gutters, softening and darkening toward the edge.
void endingEdges(const string &name) {
    constexpr int side = 45;
    const string key = "@left-" + name, other = "@right-" + name;
    if (!art.count(key)) {
        int w, h;
        const auto src = readArt(name, w, h);
        vector<U> edge(side * h);
        for (int right = 0; right < 2; ++right) {
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < side; ++x) {
                    const int radius = x / 2;
                    int r = 0, g = 0, b = 0, count = 0;
                    for (int dy = -radius; dy <= radius; ++dy)
                        for (int dx = 0; dx <= min(radius, 12); ++dx) {
                            U p = src[clamp(y + dy, 0, h - 1) * w + (right ? w - 1 - dx : dx)];
                            r += p & 255;
                            g += (p >> 8) & 255;
                            b += (p >> 16) & 255;
                            ++count;
                        }
                    float scale = (1.f - .72f * x / side) / count;
                    edge[y * side + (right ? x : side - 1 - x)] =
                        0xff000000u | U(r * scale) | U(g * scale) << 8 | U(b * scale) << 16;
                }
            art[right ? other : key] = texture(edge.data(), side, h);
        }
    }
    quad(0, 0, 50, 360, 0xffffff, 255, art.at(key).id);
    quad(590, 0, 50, 360, 0xffffff, 255, art.at(other).id);
}
// Find the narrowest column that keeps the same number of lines.
// This balances centered messages without breaking a UTF-8 word.
vector<string> wrapWords(const string &message, int size, int limit) {
    auto wrap = [&](int width) {
        vector<string> lines;
        istringstream words(message);
        string word;
        while (words >> word) {
            if (lines.empty() || textWidth(lines.back() + " " + word, size) > width)
                lines.push_back(word);
            else
                lines.back() += " " + word;
        }
        return lines;
    };
    auto lines = wrap(limit);
    if (lines.size() < 2)
        return lines;
    int low = 1;
    while (low < limit) {
        int mid = (low + limit) / 2;
        auto candidate = wrap(mid);
        if (candidate.size() > lines.size())
            low = mid + 1;
        else {
            lines = std::move(candidate);
            limit = mid;
        }
    }
    return lines;
}
void messageLines(const string &message, int y, int size, U color) {
    auto lines = wrapWords(message, size, 484);
    const int step = size + 8;
    y -= int(lines.size() - 1) * step / 2;
    for (const auto &line : lines) {
        label(line, y, size, color);
        y += step;
    }
}
struct HelpPage {
    bool boss;
    vector<string> lines;
};
const vector<HelpPage> &helpPages() {
    // The mobile tips have hard line breaks for a different font. Reflow
    // complete sentences, keeping a tip together when turning the page.
    static vector<HelpPage> cache[3];
    int lang = language < 3 ? language : 1;
    auto &pages = cache[lang];
    if (!pages.empty())
        return pages;
    const int tips[] = {53, 0, 25}, tipEnds[] = {79, 25, 53};
    const int bosses[] = {186, 79, 133}, bossEnds[] = {235, 133, 186};
    for (bool boss : {false, true}) {
        int end = boss ? bossEnds[lang] : tipEnds[lang];
        const size_t startPage = pages.size();
        string sentence, original;
        pages.push_back({boss, {}});
        for (int i = boss ? bosses[lang] : tips[lang]; i < end; ++i) {
            string part = helpText(i);
            if (test) {
                if (part.empty())
                    fail(0x32d78);
                original += part + " ";
            }
            if (!sentence.empty())
                sentence += ' ';
            sentence += part;
            sentence.erase(sentence.find_last_not_of(" ") + 1);
            if (i + 1 < end && (sentence.empty() || string(".!?").find(sentence.back()) == string::npos))
                continue;
            auto lines = wrapWords(sentence, 14, 498);
            sentence.clear();
            if (pages.back().lines.size() + lines.size() > 8 && !pages.back().lines.empty())
                pages.push_back({boss, {}});
            for (auto &text : lines) {
                if (pages.back().lines.size() == 8)
                    pages.push_back({boss, {}});
                pages.back().lines.push_back(text);
            }
        }
        if (test) {
            istringstream words(original);
            string word, source;
            for (size_t i = startPage; i < pages.size(); ++i) {
                if (pages[i].lines.empty() || pages[i].lines.size() > 8)
                    fail(0x32d78);
                for (auto &row : pages[i].lines) {
                    if (textWidth(row, 14) > 498)
                        fail(0x32d78);
                    istringstream rendered(row);
                    while (rendered >> word)
                        if (!(words >> source) || source != word)
                            fail(0x32d78);
                }
            }
            if (words >> source)
                fail(0x32d78);
        }
    }
    return pages;
}
string artSuffix() {
    static const char *one[] = {"_3", "", "_0", "_1", "_2"};
    static const char *two[] = {"_1", "", "_0", "", ""};
    return japaneseGameI() ? "_ja" : firstGame ? one[language] : two[language];
}

Sprite storyImage(bool ending) {
    return load(string(firstGame ? "1/" : "") + (ending ? "ed-txt" : "op-txt") + artSuffix());
}
} // namespace

float storyScrollLimit(bool ending) {
    const auto text = storyImage(ending);
    return float(max(0, text.h * 380 / text.w - 220));
}

int helpCount() {
    // Ten general tips and three per stage in I. Controls are the last page in both games.
    return (firstGame ? 10 + 6 * 3 : int(helpPages().size())) + 1;
}
int adjacentHelpSection(int current, int direction) {
    // All sections start at the first page of the group, including controls.
    if (firstGame) {
        const int group = current < 10 ? 0 : 1 + (current - 10) / 3;
        const int target = (group + direction + 8) % 8;
        return target ? 10 + (target - 1) * 3 : 0;
    }
    const auto &pages = helpPages();
    int boss = 0;
    while (boss < int(pages.size()) && !pages[boss].boss) ++boss;
    const int first[] = {0, boss, int(pages.size())};
    const int section = current == first[2] ? 2 : current >= boss ? 1 : 0;
    return first[(section + direction + 3) % 3];
}
int testSpriteEdges() {
    int total = 0;
    for (bool one : {false, true}) {
        if (!hasGame(one)) continue;
        WIN32_FIND_DATAA file;
        auto items = FindFirstFileA(one ? "data1/*.rgba" : "data/*.rgba", &file);
        if (items == INVALID_HANDLE_VALUE)
            fail(0);
        do {
            string s = file.cFileName;
            auto t = load((one ? "1/" : "") + s.substr(0, s.size() - 5));
            glBindTexture(GL_TEXTURE_2D, t.id);
            for (auto axis : {GL_TEXTURE_WRAP_S, GL_TEXTURE_WRAP_T}) {
                int wrap = 0;
                glGetTexParameteriv(GL_TEXTURE_2D, axis, &wrap);
                if (wrap != 0x812f)
                    fail(axis);
            }
            ++total;
        } while (FindNextFileA(items, &file));
        FindClose(items);
    }
    return total;
}
void menu(Screen page, int stage, int hero, bool silent, Controls controls, float alpha) {
    auto between = [alpha](int a, int b) { return a + (b - a) * alpha; };
    glPushAttrib(GL_ALL_ATTRIB_BITS);
    glDisable(GL_SCISSOR_TEST);
    glDisable(GL_DEPTH_TEST);
    glDisable(GL_ALPHA_TEST);
    glDisable(GL_CULL_FACE);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    auto eq = (void(APIENTRY *)(GLenum))wglGetProcAddress("glBlendEquation");
    if (eq)
        eq(0x8006);
    glTexEnvi(GL_TEXTURE_ENV, GL_TEXTURE_ENV_MODE, GL_MODULATE);
    glClearColor(0, 0, 0, 1);
    const bool animated = page == Screen::Opening || ((page == Screen::OriginalTitle || page == Screen::TitleMenu) && titleLoaded());
    if (!animated && page != Screen::Overlay && (page != Screen::Map || !firstGame))
        glClear(GL_COLOR_BUFFER_BIT);
    RECT rc;
    GetClientRect(WindowFromDC(wglGetCurrentDC()), &rc);
    if (outputW) {
        rc.right = outputW;
        rc.bottom = outputH;
    }
    const int canvas = originalAspect ? 540 : 640;
    double scale = min(double(rc.right) / canvas, rc.bottom / 360.);
    int w = int(canvas * scale + .5), h = int(360 * scale + .5);
    glViewport((rc.right - w) / 2, (rc.bottom - h) / 2, w, h);
    glEnable(GL_SCISSOR_TEST);
    glScissor((rc.right - w) / 2, (rc.bottom - h) / 2, w, h);
    glMatrixMode(GL_PROJECTION);
    glPushMatrix();
    glLoadIdentity();
    glOrtho(320 - canvas / 2, 320 + canvas / 2, 360, 0, -1, 1);
    glMatrixMode(GL_MODELVIEW);
    glPushMatrix();
    glLoadIdentity();
    glMatrixMode(GL_TEXTURE);
    glPushMatrix();
    glLoadIdentity();
    if (!animated && page != Screen::Overlay && page != Screen::Map) {
        // Fit the whole 480 x 320 backdrop in 3:2. Crop only vertically in widescreen.
        auto bg = load(firstGame ? "1/bg_01" : "bg_01");
        const float height = float(canvas) * bg.h / bg.w;
        quad(320 - canvas / 2, (360 - height) / 2, canvas, height, 0xffffff, 255, bg.id);
        quad(0, 0, 640, 360, 0x020817, 180);
    }
    const string dir = firstGame ? "1/" : "";
    const string names[] = {"Español", "English", "Français", "Deutsch", "Italiano"};
    // The launcher, shared game selector and PC settings keep their own language.
    const bool ja = japaneseGameI() && page != Screen::Title && page != Screen::Settings && page != Screen::Bindings;
    auto tr = [ja](const char *es, const char *en, const char *fr, const char *de, const char *it,
                   const char *jp) -> string {
        const char *text[] = {es, en, fr, de, it};
        return ja ? jp : text[language];
    };
    const string arthur = ja ? "アーサー" : "ARTHUR";
    const string gameTitle = ja ? "魔界村騎士列伝" : firstGame ? "GOLD KNIGHTS" : "GOLD KNIGHTS II";
    const string start = tr("Jugar", "Play", "Jouer", "Spielen", "Gioca", "ゲーム開始");
    const string back = tr("Volver", "Back", "Retour", "Zurück", "Indietro", "戻る");
    const string stageText = tr("Fase", "Stage", "Niveau", "Level", "Livello", "ステージ");
    const string story = tr("Historia", "Story", "Histoire", "Geschichte", "Storia", "ストーリー");
    const string jump = tr("Saltar", "Jump", "Sauter", "Springen", "Salta", "ジャンプ");
    const string attack = tr("Atacar", "Attack", "Attaquer", "Angriff", "Attacca", "攻撃");
    const string magic = !firstGame && hero == 1
        ? tr("Embestida", "Dash", "Charge", "Ansturm", "Scatto", "突進")
        : tr("Magia", "Magic", "Magie", "Magie", "Magia", "魔法");
    const string retry = tr("Reintentar", "Retry", "Réessayer", "Neustart", "Riprova", "リトライ");
    const string resume = tr("Continuar", "Continue", "Continuer", "Weiter", "Continua", "ゲーム再開");
    const string quit = tr("Salir", "Quit", "Quitter", "Beenden", "Esci", "終了");
    const string hero2 = ja ? "ランスロット" : firstGame ? "LANCELOT" : "PERCIVAL";
    const string number = to_string(stage + 1);
    const string on = tr("Sí", "On", "Oui", "Ein", "Sì", "オン"), off = tr("No", "Off", "Non", "Aus", "No", "オフ");
    const Hint play{Button::South, "Enter", start}, goBack{Button::East, "Esc", back};
    // Keep the clickable area tied to the logical action even for a custom binding.
    auto actionHint = [&](int row, const Hint &hint, int cy, int cx) {
        const bool kb = controls == Controls::Keyboard;
        const int code = kb ? bindings.keyboard[row] : bindings.pad[row];
        if (code == (kb ? Bindings{}.keyboard[row] : Bindings{}.pad[row])) {
            hints(controls, {hint}, cy, cx);
            return;
        }
        int width = min(320, (originalAspect ? 518 : 610) - 2 * abs(cx - 320));
        label(bindingName(code, controls) + "  ·  " + hint.text, cy - 9, 14, white, cx, width);
        hotspot(cx - width / 2, cy - 14, width, 28, row == 0 ? 'Z' : 'X');
    };
    const Hint options{Button::Settings, "Tab",
                       tr("Ajustes de PC", "PC settings", "Options PC", "PC-Einstellungen", "Opzioni PC", "PC設定")};
    const string gameLabel = tr("Opciones del juego", "Game options", "Options du jeu", "Spieloptionen", "Opzioni di gioco", "ゲーム設定");
    const Hint gameMenu{Button::Shoulder, "O", gameLabel};
    auto heading = [&](string s) { selectionHeading(s, 27); };
    const string suffix = artSuffix();
    const string logo = dir + (japaneseGameI() ? "title_ja" : "title");
    const string japanese = tr("Japonés", "Japanese", "Japonais", "Japanisch", "Giapponese", "日本語");
    const string extras = tr("Extras de PC", "PC extras", "Extras PC", "PC-Extras", "Extra PC", "PC追加機能");
    const string ranks = tr("Clasificación", "Ranking", "Classement", "Rangliste", "Classifica", "ランキング");
    const string replay = tr("Repeticiones", "Replays", "Rediffusions", "Wiederholungen", "Replay", "リプレイ");
    const string custom = tr("Mejoras", "Upgrades", "Améliorations", "Verbesserungen", "Potenziamenti", "パワーアップ");
    const string guide = tr("Ayuda", "Help", "Aide", "Hilfe", "Aiuto", "ヘルプ");
    const string services =
        tr("Servicios en línea", "Online services", "Services en ligne", "Online-Dienste", "Servizi online", "オンラインサービス");
    const string local =
        localExtras() ? extras : tr("Original", "Original", "Original", "Original", "Originale", "オリジナル");
    const string bones = tr("Esqueleto", "Skeleton", "Squelette", "Skelett", "Scheletro", "スケルトン");
    const string modeNames1[] = {
        ja ? "ノーマル" : "Normal", tr("Difícil", "Hard", "Difficile", "Schwer", "Difficile", "ハード"),
        tr("Invencible", "Invincible", "Invincible", "Unbesiegbar", "Invincibile", "無敵"),
        tr("En calzoncillos", "Underwear", "En caleçon", "Unterwäsche", "In mutande", "パンツ"), bones};
    const string modeNames2[] = {"Normal", tr("Clásico", "Classic", "Classique", "Klassisch", "Classico", "クラシック"),
                                 tr("En calzoncillos", "Boxers", "En caleçon", "Boxershorts", "In mutande", "パンツ"),
                                 bones};
    const string modeName = firstGame ? modeNames1[mode] : modeNames2[mode];
    const Hint more{Button::West, "X", extras};
    const string save = tr("Guardar", "Save", "Enregistrer", "Speichern", "Salva", "保存");
    switch (page) {
    case Screen::Extras:
    case Screen::Custom:
    case Screen::Records:
    case Screen::Replays:
    case Screen::ConfirmDelete:
    case Screen::Help:
    case Screen::Services:
    case Screen::ConfirmNew:
    case Screen::ConfirmRetry:
    case Screen::ConfirmExit:
    case Screen::Story:
    case Screen::End:
    case Screen::GameOptions:
    case Screen::Settings:
    case Screen::Bindings:
        actionBar();
        break;
    default:
        break;
    }
    auto drawFade = [&]() {
        int fade = views.fade;
        if (views.tint == previousViews.tint && abs(views.fade - previousViews.fade) <= views.speed)
            fade = lround(between(previousViews.fade, views.fade));
        if (fade)
            quad(0, 0, 640, 360, views.tint, fade);
    };
    if (page == Screen::Logo) {
        quad(0, 0, 640, 360, 0);
        sprite(dir + "caplogo240-cbrs", 320, 149, 62);
        sprite(dir + (firstGame ? "capcom2009" : "capcom2010"), 320, 310, 14);
    } else if (page == Screen::Opening) {
        constexpr float unit = 360.f / 320;
        if (views.openingHeight) {
            auto t = load(dir + "op-txt" + suffix);
            float center = between(previousViews.openingY, views.openingY);
            // I moves its TextView down half a screen. II uses the root view's frame.
            float top = center + (firstGame ? 160 : 0) - t.h * .5f;
            quad(320 - t.w * unit * .5f, top * unit, t.w * unit, t.h * unit, 0xffffff, 255, t.id);
        }
        if (showTouch)
            sprite(dir + (keys['Z'] ? "skip_2" : "skip_1"), 50 + 34 * unit, 10 * unit, 36);
        drawFade();
    } else if (page == Screen::OriginalTitle) {
        sprite(logo, 320, 27, 186);
        const string prompt = controls == Controls::Keyboard
            ? tr("Pulsa Intro", "Press Enter", "Appuyez sur Entrée", "Enter drücken", "Premi Invio", "Enter キーを押してください")
            : tr("Pulsa Start", "Press Start", "Appuyez sur Start", "Start drücken", "Premi Start", "スタートボタンを押してください");
        label(prompt, 247, 21, white);
        if (!firstGame || !animated)
            sprite(dir + (firstGame ? "capcom2009" : "capcom2010"), 320, 335, 14);
        if (animated) drawFade();
    } else if (page == Screen::TitleMenu || page == Screen::Paused) {
        const bool pause = page == Screen::Paused;
        const int edge = originalAspect ? 68 : 40;
        const int x = pause ? 286 : 165;
        const int w = pause ? 640 - edge - x : 310;
        const int cx = (edge + x - 18) / 2;
        const int artWidth = x - edge - 18;
        if (pause) {
            heading(tr("Pausa", "Paused", "Pause", "Pause", "Pausa", "ポーズ"));
            actionBar();
            const auto body = load(dir + (hero ? "player2" : "player1"));
            const float size = min(148.f / body.h, float(artWidth - 8) / body.w);
            quad(cx - body.w * size / 2, 201 - body.h * size, body.w * size, body.h * size,
                 0xffffff, 255, body.id);
            label(skeletonMode() ? bones : hero ? hero2 : arthur, 208, 18, white, cx, artWidth);
            quad(edge + 16, 236, artWidth - 32, 1, 0x93badc, 160);
            jewel(cx, 236, 4);
            label(stageText + "  " + number, 245, 16, white, cx, artWidth);
            label(modeName, 269, 14, ice, cx, artWidth);
        } else {
            sprite(logo, 320, 9, 116);
        }
        const auto rows = menuActions(page);
        const int line = pause ? min(38, 240 / rows.count) : 31;
        const int top = (pause ? 173 : 210) - rows.count * line / 2;
        auto shortcut = [&](Action a) -> Hint {
            switch (a) {
            case Action::Play: return play;
            case Action::Story: return {Button::North, "I", story};
            case Action::Extras: return more;
            case Action::Options: return gameMenu;
            case Action::Settings: return options;
            case Action::Resume: return {Button::Pause, "Esc", resume};
            case Action::Retry: return {Button::South, "R", retry};
            case Action::SaveReplay:
                return {Button::West, "X", tr("Guardar repetición", "Save replay", "Enregistrer le replay",
                                             "Replay speichern", "Salva replay", "リプレイ保存")};
            case Action::Upgrades: return {Button::LeftShoulder, "U", custom};
            case Action::Help:
                return {Button::North, "H", tr("Controles y ayuda", "Controls and help", "Commandes et aide",
                                              "Steuerung und Hilfe", "Comandi e aiuto", "操作方法とヘルプ")};
            case Action::Exit:
                return {Button::East, "Q", tr("Volver al título", "Quit to title", "Retour au titre",
                                             "Zum Titel", "Torna al titolo", "タイトルに戻る")};
            }
            return {};
        };
        quad(x, top, w, rows.count * line, 0x020817, pause ? 187 : 184);
        for (int i = 0; i < rows.count; ++i) {
            const Action a = rows.items[i];
            const bool focus = i == (pause ? pauseRow : titleRow);
            const int y = top + i * line;
            region(x, y, w, line, Hit::Row, i, VK_RETURN);
            if (focus) {
                focusBand(x, y, w, line);
                jewel(x + 14, y + line / 2, 6);
            } else if (i && (a == Action::Options || a == Action::Exit || a == Action::SaveReplay))
                quad(x + 15, y, w - 30, 1, 0x93badc, 95);
            auto h = shortcut(a);
            const int width = min(w - 81, textWidth(h.text, 16));
            drawTextCentered(h.text, x + 29 + width / 2.f, y + line / 2, 16, focus ? white : secondary,
                             false, width);
            if (a != Action::Play && a != Action::Resume && (a != Action::Retry || controls == Controls::Keyboard))
                hints(controls, {{h.button, h.key, ""}}, y + line / 2, x + w - 26);
        }
        const Hint confirm{Button::South, "Enter", tr("Confirmar", "Confirm", "Valider", "Bestätigen", "Conferma", "決定")};
        if (pause)
            hints(controls, {confirm, {Button::Pause, "Esc", resume}});
        else {
            hints(controls, {confirm, goBack}, 310);
            if (!firstGame || !animated)
                sprite(dir + (firstGame ? "capcom2009" : "capcom2010"), 320, 335, 14);
            if (animated)
                drawFade();
        }
    } else if (page == Screen::GameOptions) {
        heading(gameLabel);
        label(gameTitle, 59, 13, white, 257, 215);
        sprite(dir + "op_version", 404, 59, 16);
        int digitX = 438;
        for (char c : string(firstGame ? "1.00.08" : "1.00.04")) {
            bool dot = c == '.';
            sprite(dir + "op_num_" + (dot ? string("dot") : string(1, c)), digitX + (dot ? 3 : 5),
                   dot ? 68 : 59, dot ? 7 : 16);
            digitX += dot ? 6 : 11;
        }
        const auto &opts = activeOptions();
        const string labels[] = {"bgm", "se", "vibration", "language"};
        const string translated[] = {tr("Música", "Music", "Musique", "Musik", "Musica", "音楽"),
                                     tr("Efectos", "Effects", "Effets", "Effekte", "Effetti", "効果音"),
                                     tr("Vibración", "Vibration", "Vibration", "Vibration", "Vibrazione", "振動"),
                                     tr("Idioma", "Language", "Langue", "Sprache", "Lingua", "言語")};
        const string volumes[] = {"op_off", "op_min", "op_mid", "op_max"};
        const string langArt[] = {"op_spanish", "op_english", "op_french", "op_german", "op_italian"};
        int lang = firstGame || language < 3 ? language : 1;
        const string values[] = {volumes[opts.music], volumes[opts.effects],
                                 opts.vibration ? "op_on" : "op_off",
                                 firstGame ? langArt[lang] : "op_language" + suffix};
        // Japanese glyphs need the same blue rim and dark drop shadow as the
        // original option art, without borrowing any Latin letter shapes.
        auto jpOption = [](const string &text, int x, int y) {
            drawTextCentered(text, x + 1, y + 2, 20, 0x000000, false, 115);
            for (int i = -1; i <= 1; ++i)
                for (int j = -1; j <= 1; ++j)
                    if (i || j)
                        drawTextCentered(text, x + i * .8f, y + j * .8f, 20, 0x143ebf, false, 115, false);
            drawTextCentered(text, x, y, 20, 0xffffff, false, 115, false);
        };
        const string volume[] = {off, "小", "中", "大"};
        const string jpValues[] = {volume[opts.music], volume[opts.effects], opts.vibration ? on : off, japanese};
        const int top = 78;
        for (int i = 0; i < 4; i++) {
            int y = top + i * 45;
            bool selected = i == optionRow;
            choiceRow(112, y + 1, 416, 40, selected);
            region(112, y + 1, 416, 40, Hit::Row, i, VK_RIGHT);
            region(325, y + 1, 44, 40, Hit::Row, i, VK_LEFT);
            if (ja)
                jpOption(translated[i], 222, y + 20);
            else if (language == 1 || translated[i] == "Vibration")
                sprite(dir + labels[i], 222, y + 10, 22);
            else
                optionWord(dir, translated[i], 222, y + 10, 22, 188);
            if (selected) label("‹", y + 8, 20, white, 347);
            if (ja)
                jpOption(jpValues[i], 418, y + 20);
            else
                sprite(dir + values[i], 418, y + 10, 22);
            if (selected) label("›", y + 8, 20, white, 490);
        }
        {
            int y = top + 180;
            choiceRow(112, y + 1, 416, 40, optionRow == 4);
            region(112, y + 1, 416, 40, Hit::Row, 4, VK_RETURN);
            label(tr("Configurar botones táctiles", "Touch button layout", "Disposition des boutons",
                     "Touch-Tasten anordnen", "Posizione comandi touch", "タッチボタンの配置"),
                  y + 11, 16, optionRow == 4 ? white : secondary, 320, 340);
            if (optionRow == 4)
                hints(controls, {{Button::South, "Enter", ""}}, y + 21, 481);
        }
        hints(controls, {goBack});
    } else if (page == Screen::PadLayout) {
        const string names[] = {attack, jump, magic, tr("Menú", "Menu", "Menu", "Menü", "Menu", "メニュー"),
                                tr("Cruceta", "D-pad", "Croix", "Steuerkreuz", "Croce direzionale", "方向キー")};
        label(names[padIndex], 7, 17, ice, 220, 218);
        // 480 x 320 mobile coordinates, rendered at the same scale on either axis.
        constexpr int x0 = 116, y0 = 37, w = 408, h = 272;
        padFrame(x0 - 2, y0 - 2, w + 4, h + 4, false);
        if (!firstGame)
            quad(x0, y0, w, h, 0xffffff, 255, load("pad-preview").id);
        for (int i = 0; i < 5; ++i) {
            int k = (padIndex + i + 1) % 5;
            auto p = activePad()[k];
            int x = x0 + p.x * w / 480, y = y0 + p.y * h / 320, n = padSize[k] * w / 480;
            bool selected = k == padIndex;
            if (selected)
                padFrame(x - 2, y - 2, n + 4, n + 4, true);
            quad(x, y, n, n, selected && movingPad ? 0x80eaff : white, selected ? 255 : 145,
                 padSprite(k, hero).id);
            if (!movingPad || selected) region(x, y, n, n, Hit::Layout, k);
        }
        if (!movingPad)
            hints(controls,
                  {{Button::West, "X",
                    showTouch ? tr("Ocultar en partida", "Hide in game", "Masquer en jeu",
                                   "Im Spiel ausblenden", "Nascondi in gioco", "ゲーム中は非表示")
                              : tr("Mostrar en partida", "Show in game", "Afficher en jeu",
                                   "Im Spiel einblenden", "Mostra in gioco", "ゲーム中に表示")}},
                  18, 448, white, 242);
        if (movingPad)
            hints(controls,
                  {{Button::South, "Enter", save},
                   {Button::East, "Esc", tr("Cancelar", "Cancel", "Annuler", "Abbrechen", "Annulla", "キャンセル")}});
        else
            hints(controls,
                  {{Button::South, "Enter", tr("Mover", "Move", "Déplacer", "Verschieben", "Sposta", "移動")},
                   {Button::North, "C",
                    tr("Restablecer", "Reset", "Réinitialiser", "Zurücksetzen", "Ripristina", "初期化")},
                   goBack});
    } else if (page == Screen::Extras) {
        heading(extras + "    ·    " + (firstGame ? "I" : "II"));
        const int count = firstGame ? 5 : 6;
        const string rows[] = {tr("Modo", "Mode", "Mode", "Modus", "Modalità", "モード"), custom, ranks,
                               firstGame ? guide : replay, firstGame ? services : guide, services};
        for (int i = 0; i < count; ++i) {
            const bool focus = i == extraRow;
            const int y = (firstGame ? 64 : 51) + i * (firstGame ? 39 : 34) +
                          (i >= 2 ? 7 : 0) + (i >= count - 2 ? 7 : 0);
            const int height = firstGame ? 37 : 32;
            choiceRow(102, y, 436, height, focus);
            region(102, y, 436, height, Hit::Row, i, VK_RETURN);
            if (!i) region(282, y, 44, height, Hit::Row, i, VK_LEFT);
            const int cy = y + height / 2;
            const int width = min(i == count - 1 ? 224 : 325, textWidth(rows[i], 16));
            drawTextCentered(rows[i], 134 + width / 2.f, cy, 16, focus ? white : secondary, false, width);
            if (!i) {
                label(modeName, cy - 10, 15, ice, 403, 162);
                if (focus) {
                    label("‹", cy - 10, 16, white, 304);
                    label("›", cy - 10, 16, white, 500);
                }
            } else if (i == count - 1)
                label(tr("Sin conexión", "Offline", "Hors ligne", "Offline", "Offline", "オフライン"),
                      cy - 8, 12, 0x9bb7cf, 444, 132);
        }
        const auto setup = upgradeMenu();
        if (extraRow == count - 2) {
            label(firstGame ? tr("Consejos por fase", "Stage tips", "Conseils par niveau",
                                 "Tipps je Level", "Consigli per livello", "ステージ別のヒント")
                            : tr("Consejos y jefes", "Tips and bosses", "Conseils et boss",
                                 "Tipps und Bosse", "Consigli e boss", "ヒントとボス"), 280, 14, ice);
        } else if (setup.bothHeroes && !mode && (setup.checked == 2 || setup.checked == 4)) {
            const string owner = setup.checked == 2 ? arthur : hero2;
            label(tr("Guardado aparte para ", "Separate save for ", "Sauvegarde distincte pour ",
                     "Separater Spielstand für ", "Salvataggio separato per ", "") + owner + (ja ? "専用のセーブ" : ""), 280, 14, ice, 320, 480);
        } else {
            label(localExtras() ? tr("Guardado independiente", "Separate save", "Sauvegarde distincte",
                                     "Separater Spielstand", "Salvataggio separato", "個別セーブ")
                                : tr("Guardado de campaña", "Campaign save", "Sauvegarde de campagne",
                                     "Kampagnenstand", "Salvataggio campagna", "本編のセーブ"),
                  280, 14, ice);
        }
        const string action = extraRow == 0 ? tr("Siguiente modo", "Next mode", "Mode suivant",
                                                 "Nächster Modus", "Modalità successiva", "次のモード")
                                            : tr("Abrir", "Open", "Ouvrir", "Öffnen", "Apri", "開く");
        hints(controls, {{Button::South, "Enter", action}, goBack});
    } else if (page == Screen::Custom) {
        const auto setup = upgradeMenu();
        heading(custom + "   ·   " + (setup.bothHeroes ? extras : hero ? hero2 : arthur));
        if (setup.readOnly)
            label(tr("Solo consulta", "View only", "Consultation seule", "Nur Ansicht", "Sola lettura", "閲覧のみ"),
                  289, 11, secondary);
        const int n = firstGame ? 6 : 8;
        const int spacing = firstGame ? 78 : originalAspect ? 62 : 70;
        const int iconH = firstGame ? 44 : originalAspect ? 36 : 40;
        const int iconW = iconH * 3 / 2;
        const int bandWidth = spacing * n + 8;
        quad(320 - bandWidth / 2, 58, bandWidth, 91, 0x040c1b, 205);
        for (int i = 0; i < n; ++i) {
            int x = 320 + (2 * i - n + 1) * spacing / 2;
            region(x - spacing / 2, 58, spacing, 91, Hit::Upgrade, i);
            bool active = (setup.checked >> i) & 1, selected = i == itemRow;
            auto icon = upgradeIcon(dir + "custom_icon_0" + to_string(i), selected);
            if (selected) {
                focusBand(x - spacing / 2 + 1, 58, spacing - 2, 91);
                jewel(x, 68, 8);
            }
            quad(x - iconW / 2, 102 - iconH / 2, iconW, iconH, selected || active ? 0xffffff : 0x9daec2, 255,
                 icon.id);
            if (!setup.allows(i, hero)) {
                quad(x - iconW / 2, 102 - iconH / 2, iconW, iconH, 0x020817, 155);
                lockIcon(x, 101);
            } else if (active)
                enabledMark(x, 136);
        }
        const bool enabled = (setup.checked >> itemRow) & 1;
        const string status = enabled ? tr("Activada", "Enabled", "Activée", "Aktiv", "Attivo", "有効")
                                      : tr("Desactivada", "Disabled", "Désactivée", "Inaktiv", "Disattivato", "無効");
        const string action = enabled ? tr("Desactivar", "Disable", "Désactiver", "Deaktivieren", "Disattiva", "無効にする")
                                      : tr("Activar", "Enable", "Activer", "Aktivieren", "Attiva", "有効にする");
        quad(66, 160, 508, 86, 0x030917, 224);
        sprite(dir + "custom_txt_0" + to_string(itemRow) + suffix, 320, 166, 74);
        const string position = to_string(itemRow + 1) + " / " + to_string(n);
        if (setup.allows(itemRow, hero)) {
            string detail = status;
            if (setup.bothHeroes && (itemRow == 1 || itemRow == 2))
                detail = (itemRow == 1 ? arthur : hero2) + "  ·  " + status;
            axisCaption(controls, 320, position + "    ·    " + detail, false, true, 271);
            if (setup.readOnly)
                hints(controls, {goBack});
            else
                hints(controls, {{Button::South, "Enter", action}, goBack});
        } else {
            const string only = tr("Solo ", "Only ", "Uniquement ", "Nur ", "Solo ", "");
            axisCaption(controls, 320, position + "    ·    " + only + (itemRow == 1 ? arthur : hero2) + (ja ? "専用" : ""),
                        false, true, 271);
            hints(controls, {goBack});
        }
    } else if (page == Screen::Services) {
        heading(services);
        label("StoreKit    /    Twitter    /    yFrog", 121, 18, ice);
        label(tr("Compras y publicación en línea no disponibles en PC",
                 "Purchases and online sharing are unavailable on PC",
                 "Achats et partage en ligne indisponibles sur PC",
                 "Käufe und Online-Freigabe auf dem PC nicht verfügbar",
                 "Acquisti e condivisione online non disponibili su PC", "PCでは購入とオンライン共有は利用できません"),
              180, 15);
        hints(controls, {goBack});
    } else if (page == Screen::Records) {
        heading(ranks);
        const bool time = firstGame && rankByTime;
        const string pointsLabel = tr("Puntos", "Score", "Score", "Punkte", "Punti", "スコア");
        const string timeLabel = tr("Tiempo", "Time", "Temps", "Zeit", "Tempo", "タイム");
        label(firstGame ? local + "    ·    ‹  " + (time ? timeLabel : pointsLabel) + "  ›" : local,
              60, 15, ice);
        for (int i = 0; i < 5; i++) {
            int y = 97 + i * 37;
            U value = scratch((time ? 5 : 0x10a) + i * 4);
            U who = scratch((time ? 0x19 : 0x11e) + i * 4);
            bool recorded = value && (!time || value < 9999);
            string display = recorded ? to_string(value) : "—";
            if (recorded && time) {
                char clock[16];
                snprintf(clock, sizeof clock, "%02u:%02u", value / 100, value % 100);
                display = clock;
            }
            quad(120, y - 5, 400, 31, 0x040c1b, 207);
            label(to_string(i + 1), y, 16, ice, 146);
            const string heroes[] = {arthur,      hero2,
                                     bones,         firstGame ? modeNames1[3] : modeNames2[2],
                                     modeNames1[2], firstGame ? modeNames1[1] : modeNames2[1]};
            label(recorded && who < 6 ? heroes[who] : "—", y, 16, white, 255, 178);
            label(display, y, 16, white, 445);
        }
        if (feedback < 0)
            label(tr("Error al guardar", "Save failed", "Échec de sauvegarde", "Speicherfehler",
                     "Errore salvataggio", "保存に失敗しました"),
                  280, 13, gold);
        if (firstGame)
            hints(controls, {{Button::West, "X", time ? pointsLabel : timeLabel}, goBack});
        else if (returnPage == Screen::Select)
            hints(controls, {{Button::West, "X", replay}, goBack});
        else
            hints(controls, {goBack});
    } else if (page == Screen::Replays) {
        bool writing =
            returnPage == Screen::Paused || returnPage == Screen::Records || returnPage == Screen::Game;
        heading(writing ? tr("Guardar repetición", "Save replay", "Enregistrer le replay",
                             "Replay speichern", "Salva replay", "リプレイ保存")
                        : tr("Ver repetición", "Watch replay", "Voir le replay", "Replay ansehen", "Guarda replay", "リプレイ再生"));
        const string unavailable = tr("No disponible", "Unavailable", "Indisponible",
                                      "Nicht verfügbar", "Non disponibile", "利用できません");
        for (int i = 0; i < replaySlots; i++) {
            const int y = 59 + i * 35;
            const U color = replaySlot == i ? white : secondary;
            choiceRow(60, y, 520, 33, replaySlot == i);
            region(60, y, 520, 33, Hit::Row, i);
            label(to_string(i + 1), y + 9, 15, ice, 101);
            ReplayInfo info{};
            if (replayInfo(i, info)) {
                label(info.mode == 3 ? bones : info.hero ? hero2 : arthur, y + 9, 14, color, 172, 103);
                label(stageText + " " + to_string(info.stage + 1), y + 9, 14, color, 271, 84);
                label(modeNames2[info.mode], y + 9, 14, color, 370, 102);
                label(info.date, y + 9, 12, color, 491, 132);
            } else
                label(replayExists(i) ? unavailable : tr("Vacía", "Empty", "Vide", "Leer", "Vuoto", "空き"),
                      y + 9, 14, replaySlot == i ? white : 0x8397b3);
        }
        if (feedback)
            label(feedback == 2
                      ? tr("¿Sobrescribir?", "Overwrite?", "Écraser ?", "Überschreiben?", "Sovrascrivere?", "上書きしますか？")
                  : feedback == 3 ? tr("Eliminada", "Deleted", "Supprimée", "Gelöscht", "Eliminato", "削除しました")
                  : feedback == 1 ? tr("Guardado", "Saved", "Enregistré", "Gespeichert", "Salvato", "保存しました")
                                  : unavailable,
                  275, 16, ice);
        const Hint action{Button::South, "Enter", writing ? save : start};
        if (replayExists(replaySlot))
            hints(controls, {action, {Button::North, "Del",
                                     tr("Eliminar", "Delete", "Supprimer", "Löschen", "Elimina", "削除")}, goBack});
        else if (writing)
            hints(controls, {action, goBack});
        else
            hints(controls, {goBack});
    } else if (page == Screen::Help) {
        hotspot(65, 84, 255, 215, VK_LEFT);
        hotspot(320, 84, 255, 215, VK_RIGHT);
        heading(guide);
        const int count = helpCount();
        const bool reference = helpPage == count - 1;
        string section;
        if (reference) {
            section = tr("Controles en partida", "In-game controls", "Commandes en jeu",
                         "Steuerung im Spiel", "Comandi di gioco", "ゲーム中の操作");
            const Hint actions[] = {{Button::South, "Z", jump}, {Button::West, "X", attack},
                                    {Button::North, "C", magic},
                                    {Button::Pause, "Esc", tr("Pausa", "Pause", "Pause", "Pause", "Pausa", "ポーズ")}};
            quad(146, 98, 348, 158, 0x030916, 220);
            for (int i = 0; i < 4; ++i) {
                int cy = 118 + i * 39;
                if (i) quad(165, cy - 20, 310, 1, 0x7591b4, 90);
                if (controls == Controls::Keyboard)
                    hints(controls, {{actions[i].button, bindingName(bindings.keyboard[i], controls), ""}}, cy, 208);
                else if (bindings.pad[i] == Bindings{}.pad[i])
                    hints(controls, {{actions[i].button, "", ""}}, cy, 208);
                else
                    label(bindingName(bindings.pad[i], controls), cy - 10, 16, ice, 208, 100);
                label(actions[i].text, cy - 10, 16, white, 355, 222);
            }
        } else if (firstGame) {
            const int group = helpPage < 10 ? 0 : 1 + (helpPage - 10) / 3;
            const int index = group ? (helpPage - 10) % 3 : helpPage;
            section = group ? stageText + "  " + to_string(group)
                            : tr("Consejos", "Tips", "Conseils", "Tipps", "Consigli", "ヒント");
            auto tip = load("1/helpmsg" + to_string(group) + "_" + to_string(index) + suffix);
            const float w = originalAspect ? 500.f : 560.f;
            const float h = w * tip.h / tip.w;
            quad(316 - w / 2, 99, w + 8, 151, japaneseGameI() ? 0 : 0x020817, japaneseGameI() ? 255 : 220);
            quad(320 - w / 2, 174 - h / 2, w, h, 0xffffff, 255, tip.id);
        } else {
            const auto &sheet = helpPages().at(helpPage);
            section = sheet.boss ? tr("Jefes", "Bosses", "Boss", "Bosse", "Boss", "ボス")
                                 : tr("Consejos", "Tips", "Conseils", "Tipps", "Consigli", "ヒント");
            quad(65, 84, 510, 188, 0x020817, 210);
            for (size_t i = 0; i < sheet.lines.size(); ++i)
                label(sheet.lines[i], 88 + i * 23, 14, white, 320, 498);
        }
        label(section, 56, 16, ice, 320, 335);
        hotspot(93, 49, 44, 34, 'Q');
        hotspot(503, 49, 44, 34, 'E');
        hints(controls, {{Button::LeftShoulder, "Q", ""}}, 66, 115);
        hints(controls, {{Button::Shoulder, "E", ""}}, 66, 525);
        axisCaption(controls, 320, to_string(helpPage + 1) + " / " + to_string(count), false, true, 278);
        hints(controls, {{Button::South, "Enter", tr("Siguiente", "Next", "Suite", "Weiter", "Avanti", "次へ")}, goBack});
    } else if (page == Screen::Overlay) {
        auto mobile = [&](const string &name, float x, float y, float scale = 1.f) {
            constexpr float unit = 360.f / 320;
            auto t = load(dir + name);
            quad(50 + x * unit, y * unit, t.w * unit * scale, t.h * unit * scale, 0xffffff, 255, t.id);
        };
        if (showTouch && isIntro())
            mobile(keys['Z'] ? "skip_2" : "skip_1", 0, 0);
        if (views.background >= 0) {
            quad(0, 0, 640, 360, 0);
            const char *bg[] = {"ending_01", "ending_01b", "ending_02", "ending_02b"};
            // All four backgrounds contain the headline. EndingView::drawRect:
            // (0x5be38) adds only the result, player, score and copyright.
            if (!originalAspect)
                endingEdges(bg[views.background]);
            mobile(bg[views.background], 0, 0);
            if (views.endingMode == 1 || views.endingMode == 2)
                mobile(views.endingMode == 1 ? "cl_classic" : "cl_boxers", 74, 243);
            mobile("cl_total", 74, 274);
            mobile(views.endingHero ? "player2_end" : "player1_end", 13, 250);
            U score = views.score;
            const int digits = max(6, int(to_string(score).size()));
            const float size = min(1.f, 9.f / digits);
            for (int i = 0; i < digits; ++i, score /= 10)
                mobile("cl_num_" + to_string(score % 10), 270 + (digits - 1 - i) * 22 * size,
                       269 + 18 * (1 - size), size);
            mobile("capcom2010", 194, 305);
        }
        if (views.credits >= 0) {
            auto t = load(dir + "ed-txt" + suffix);
            float credits = previousViews.credits < 0 ? float(views.credits)
                                                      : between(previousViews.credits, views.credits);
            quad(320 - t.w * 9 / 16, 360 - credits * 1.125f, t.w * 9 / 8, t.h * 9 / 8, 0xffffff, 255, t.id);
        }
        if (views.lancelot >= 0) {
            const int opacity = previousViews.lancelot == views.lancelot
                                    ? lround(between(previousViews.opacity, views.opacity))
                                    : views.opacity;
            quad(50, 208, 540, 121, 0x04040e, opacity * 3 / 4);
            for (int i = 0; i < 5; i++) {
                auto t =
                    load(string(views.lancelot ? "ed_tex_skeleton" : "ed_tex_bad") + to_string(i) + suffix);
                quad(50, 213 + i * 22, 540, 22, 0xffffff, opacity, t.id);
            }
        }
        if (state() == 5 && rawStage() < 6) {
            U seconds = timeLeft();
            char buf[64];
            snprintf(buf, sizeof buf, "%02u:%02u       %08u", seconds / 60, seconds % 60, scoreNow());
            quad(192, 15, 256, 31, 0x051225, 184);
            label(buf, 20, 16, gold);
        }
        if (firstGame && continuePrompt()) {
            // GameOverView 0x10ada: preserve the 480 x 320 image origins.
            quad(142, 215, 356, 126, 0x061124, 210);
            mobile("continue", 155, 205);
            mobile(views.yes ? "continue_yes1" : "continue_yes0", 114, 244);
            mobile(views.yes ? "continue_no0" : "continue_no1", 260, 244);
            jewel(views.yes ? 238 : 402, 330, 7);
            region(158, 266, 162, 73, Hit::Continue, 1, VK_RETURN);
            region(320, 266, 162, 73, Hit::Continue, 0, VK_RETURN);
        } else if (!firstGame && continuePrompt()) {
            quad(145, 211, 350, 112, 0x061124, 210);
            sprite("continue", 320, 225);
            sprite(views.yes ? "continue_yes1" : "continue_yes0", 252, 263);
            sprite(views.yes ? "continue_no0" : "continue_no1", 388, 263);
            jewel(views.yes ? 252 : 388, 308, 7);
            region(180, 254, 140, 66, Hit::Continue, 1, VK_RETURN);
            region(320, 254, 140, 66, Hit::Continue, 0, VK_RETURN);
        }
        if (views.replayButton && !replaying) {
            const Hint saveReplay{Button::West, "X", save + "  ·  " + replay};
            if (state() == 4) hints(controls, {saveReplay}, 332);
            else actionHint(1, saveReplay, 332, 320);
        }
        if (replaying)
            label("▶   " + replay, 12, 13, gold, 455);
        drawFade();
    } else if (page == Screen::Title) {
        const auto title =
            tr("Selección de juego", "Game select", "Choix du jeu", "Spielauswahl", "Scelta del gioco", "ゲーム選択");
        selectionHeading(title, 30);
        label(portVersion, 11, 13, ice, originalAspect ? 550 : 600, 60);
        for (int i = 0; i < 2; ++i) {
            const bool selected = i == !firstGame;
            const int half = originalAspect ? 120 : 134;
            const int x = 320 + (2 * i - 1) * (half + 10);
            const string root = i ? "" : "1/";
            const int top = 53, height = 246;
            if (hasGame(i == 0)) region(x - half, top, 2 * half, height, Hit::Game, i, VK_RETURN);
            // Keep the entire cover inside the frame, including Arthur's blade.
            glScissor((rc.right - w) / 2 + lround(scale * (x - half - 320 + canvas / 2 + 5)),
                      (rc.bottom - h) / 2 + lround(scale * (360 - top - height + 5)),
                      lround(scale * (half * 2 - 10)), lround(scale * (height - 10)));
            if (!hasGame(i == 0)) {
                quad(x - half, top, 2 * half, height, 0x141619);
                label(i ? "Gold Knights II" : "Gold Knights I", 99, 18, 0xb5c2d1, x, 208);
                sprite(dir + "player1_0", x, 145, 98, 0x969696);
                label(tr("Sin instalar","Not installed","Non installé","Nicht installiert","Non installato", "未インストール"),
                      253, 15, 0xcccccc, x, 206);
                label(tr("Añadir IPA en el lanzador","Add IPA in the launcher","Ajouter l’IPA au lanceur","IPA im Launcher hinzufügen","Aggiungi IPA nel launcher", "ランチャーでIPAを追加"),
                      274, 10, 0x9e9e9e, x, 208);
            } else {
                sprite(root + "bg_01", x, 46, 305);
                quad(x - half, top, 2 * half, height, 0x03122c, selected ? 108 : 146);
                sprite(root + (!i && japaneseI ? "title_ja" : "title"), x, 68, 70);
                sprite(root + "player2", x + 53, originalAspect ? 152 : 148, originalAspect ? 129 : 135);
                sprite(root + "player1", x - (originalAspect ? 42 : 53), originalAspect ? 149 : 143,
                       originalAspect ? 136 : 143);
                if (!selected)
                    quad(x - half, top, 2 * half, height, 0x070e1c, 93);
            }
            glScissor((rc.right - w) / 2, (rc.bottom - h) / 2, w, h);
            quad(x - half, top, half * 2, height, 0xffffff, 255, coverFrame(half * 2, height, selected).id);
            if (selected)
                jewel(x, top + height - 5, 11);
        }
        hints(controls, {play, options, {Button::East, "Esc", quit}});
    } else if (page == Screen::Select) {
        const int unlocked = stageLimit();
        const bool canSwitchHero = !skeletonMode();
        const int leftEdge = originalAspect ? 68 : 40;
        const int portraitWidth = originalAspect ? 144 : 160;
        const int heroesCenter = leftEdge + portraitWidth + 5;
        const int listLeft = leftEdge + portraitWidth * 2 + 34;
        const int listWidth = 640 - leftEdge - listLeft;
        const int listCenter = listLeft + listWidth / 2;
        string title = gameTitle;
        if (upgrades)
            title += "    ·    " + custom;
        selectionHeading(title, 21);
        axisCaption(controls, heroesCenter,
                    tr("Personaje", "Character", "Personnage", "Charakter", "Personaggio", "キャラクター"), false,
                    canSwitchHero);
        axisCaption(controls, listCenter, tr("Fases", "Stages", "Niveaux", "Level", "Livelli", "ステージ"), true,
                    unlocked > 1);
        for (int i = 0; i < 2; i++) {
            const bool active = i == hero;
            const int left = leftEdge + i * (portraitWidth + 10);
            const int x = left + portraitWidth / 2;
            const int height = canSwitchHero ? 108 : 165;
            if (canSwitchHero) region(left, 78, portraitWidth, height, Hit::Hero, i);
            const int bottom = 78 + height;
            quad(left + 5, 84, portraitWidth - 10, height - 12, active ? 0x061631 : 0x020818, active ? 150 : 185);
            sprite(dir + (i ? "player2" : "player1"), x, 86, height - 41, active ? 0xffffff : 0x8996ae);
            quad(left + 5, bottom - 33, portraitWidth - 10, 28, active ? 0x0b254a : 0x060b16);
            label(i ? hero2 : arthur, bottom - 30, 15, active ? white : 0xb6bed0, x, portraitWidth - 20);
            quad(left, 78, portraitWidth, height, 0xffffff, 255, coverFrame(portraitWidth, height, active).id);
            if (active)
                jewel(x, bottom - 5, 8);
            else if (!canSwitchHero)
                lockIcon(left + portraitWidth - 21, 100);
        }
        if (canSwitchHero)
            sprite(dir + (hero ? "status2" : "status1"), heroesCenter, 190, originalAspect ? 53 : 59);
        for (int i = 0; i < 6; ++i) {
            const int y = 81 + i * 27;
            const bool active = i == stage, locked = i >= unlocked;
            choiceRow(listLeft, y, listWidth, 25, active);
            if (!locked) region(listLeft, y, listWidth, 25, Hit::Stage, i);
            if (locked)
                lockIcon(listLeft + listWidth - 16, y + 12);
            label(stageText + "  " + to_string(i + 1), y + 3, 15,
                  locked   ? 0x8994a9
                  : active ? white
                           : 0xc2d5f1,
                  listCenter);
        }
        const string newGame =
            tr("Nueva partida", "New game", "Nouvelle partie", "Neues Spiel", "Nuova partita", "最初から");
        const string launch = tr("Jugar fase ", "Play stage ", "Jouer au niveau ", "Level ",
                                 "Gioca al livello ", "ステージ ") + number + (ja ? "を開始" : language == 3 ? " starten" : "");
        actionBar();
        const Hint reset{Button::North, "N", newGame};
        const int modeWidth = portraitWidth * 2 + 10;
        hotspot(leftEdge, 253, modeWidth / 2, 44, 'Q');
        hotspot(leftEdge + modeWidth / 2, 253, modeWidth / 2, 44, 'E');
        quad(leftEdge, 253, modeWidth, 44, 0x040c1b, 222);
        const string modeLabel = tr("Modo", "Mode", "Mode", "Modus", "Modalità", "モード");
        label(modeLabel, 256, 12, ice,
              heroesCenter, modeWidth - 90);
        label(modeName, 272, 16, white, heroesCenter, modeWidth - 90);
        hints(controls, {{Button::LeftShoulder, "Q", ""}}, 275, leftEdge + 24);
        hints(controls, {{Button::Shoulder, "E", ""}}, 275, leftEdge + modeWidth - 24);
        quad(listLeft, 253, listWidth, 44, 0x040c1b, 210);
        if (!firstGame && mode <= 1) {
            const string armor = mode == 0
                ? tr("Armadura inicial · 4 golpes", "Starting armor · 4 hits", "Armure initiale · 4 coups",
                     "Startrüstung · 4 Treffer", "Armatura iniziale · 4 colpi", "初期装備 · 4回まで")
                : tr("Armadura · 1 golpe", "Armor · 1 hit", "Armure · 1 coup",
                     "Rüstung · 1 Treffer", "Armatura · 1 colpo", "鎧 · 1回まで");
            const string route = mode == 0
                ? tr("Una sola vuelta", "One playthrough", "Un seul tour", "Eine Runde", "Un solo giro", "1周")
                : tr("2 vueltas · Arma especial", "Two loops · Special weapon", "2 tours · Arme spéciale",
                     "2 Runden · Spezialwaffe", "2 giri · Arma speciale", "2周 · 特殊武器");
            label(upgrades ? extras : armor, 256, 12, ice, listCenter, listWidth);
            label(route, 276, 12, white, listCenter, listWidth);
        } else {
            const string saveType = localExtras()
                ? tr("Guardado independiente", "Separate save", "Sauvegarde distincte",
                     "Separater Spielstand", "Salvataggio separato", "個別セーブ")
                : tr("Campaña", "Campaign", "Campagne", "Kampagne", "Campagna", "本編");
            label(skeletonMode() ? tr("Solo Arthur", "Arthur only", "Arthur uniquement", "Nur Arthur",
                                      "Solo Arthur", "アーサー専用") : local, 256, 12, ice, listCenter, listWidth);
            label(saveType, 276, 12, white, listCenter, listWidth);
        }
        const Hint playStage{Button::South, "Enter", unlocked > 1 ? launch : start};
        if (unlocked > 1)
            hints(controls, {playStage, more, reset, goBack});
        else
            hints(controls, {playStage, more, goBack});
    } else if (page == Screen::Bindings) {
        heading(tr("Controles en partida", "In-game controls", "Commandes en jeu", "Steuerung im Spiel", "Comandi di gioco", ""));
        const string actions[] = {jump, attack, magic, tr("Pausa", "Pause", "Pause", "Pause", "Pausa", ""),
            tr("Arma anterior (II)", "Previous weapon (II)", "Arme précédente (II)", "Vorige Waffe (II)", "Arma precedente (II)", ""),
            tr("Arma siguiente (II)", "Next weapon (II)", "Arme suivante (II)", "Nächste Waffe (II)", "Arma successiva (II)", ""),
            tr("Izquierda", "Left", "Gauche", "Links", "Sinistra", ""),
            tr("Derecha", "Right", "Droite", "Rechts", "Destra", ""),
            tr("Arriba", "Up", "Haut", "Oben", "Su", ""),
            tr("Abajo", "Down", "Bas", "Unten", "Giù", "")};
        const auto family = controls == Controls::Keyboard ? Controls::Xbox : controls;
        label(tr("Teclado", "Keyboard", "Clavier", "Tastatur", "Tastiera", ""), 40, 14, ice, 354);
        label(tr("Mando", "Gamepad", "Manette", "Gamepad", "Controller", ""), 40, 14, ice, 497);
        for (int i = 0; i < int(bindings.keyboard.size()); ++i) {
            int y = 62 + i * 21;
            quad(70, y, 210, 20, 0x040c1b, 215);
            label(actions[i], y + 1, 14, bindRow == i ? white : secondary, 175, 202);
            auto cell = [&](bool pad, const string &name) {
                int x = pad ? 427 : 284;
                bool selected = bindRow == i && bindPad == pad;
                choiceRow(x, y, 140, 20, selected);
                region(x, y, 140, 20, Hit::Binding, i + (pad ? 16 : 0), VK_RETURN);
                label(selected && capturing ? "..." : name, y + 1, 14, selected ? white : ice, x + 70, 96);
            };
            cell(false, bindingName(bindings.keyboard[i], Controls::Keyboard));
            if (i < int(bindings.pad.size())) cell(true, bindingName(bindings.pad[i], family));
        }
        quad(427, 188, 140, 83, 0x040c1b, 215);
        label("D-pad", 208, 14, secondary, 497);
        label("+ L Stick", 230, 14, secondary, 497);
        const int reset = int(bindings.keyboard.size());
        choiceRow(70, 276, 497, 23, bindRow == reset);
        region(70, 276, 497, 23, Hit::Binding, reset, VK_RETURN);
        label(tr("Restaurar controles", "Restore defaults", "Réinitialiser les commandes", "Zurücksetzen", "Ripristina comandi", ""),
              278, 14, white);
        if (capturing) {
            label(bindPad ? tr("Pulsa un botón", "Press a button", "Appuyez sur un bouton", "Taste am Gamepad drücken", "Premi un pulsante", "")
                          : tr("Pulsa una tecla", "Press a key", "Appuyez sur une touche", "Taste drücken", "Premi un tasto", ""),
                  308, 15, gold);
            label(tr("Cancelar", "Cancel", "Annuler", "Abbrechen", "Annulla", "") + "   Esc / Back / Share / -", 332, 13, ice);
        } else {
            hints(controls, {{Button::South, "Enter", tr("Asignar", "Assign", "Attribuer", "Belegen", "Assegna", "")}, goBack});
        }
    } else if (page == Screen::Settings) {
        heading(options.text);
        const string desc[] = {
            tr("Idioma", "Language", "Langue", "Sprache", "Lingua", "言語"),
            tr("Pantalla completa", "Fullscreen", "Plein écran", "Vollbild", "Schermo intero", "フルスクリーン"),
            "VSync",
            tr("Límite de FPS", "Frame limit", "Limite d’images/s", "FPS-Limit", "Limite FPS", "フレームレート上限"),
            tr("Explosiones reducidas", "Smaller bursts", "Explosions réduites",
               "Kleine Explosionen", "Esplosioni ridotte", "爆発を小さくする"),
            tr("Sonido", "Sound", "Son", "Ton", "Audio", "サウンド"),
            tr("Resolución 3D", "3D resolution", "Résolution 3D", "3D-Auflösung", "Risoluzione 3D", "3D解像度"),
            tr("Bandas negras (3:2)", "Black bars (3:2)", "Bandes noires (3:2)", "Schwarze Balken (3:2)",
               "Bande nere (3:2)", "黒帯 (3:2)"),
            tr("Mostrar controles táctiles", "Show touch controls", "Commandes tactiles", "Touch-Steuerung",
               "Mostra comandi touch", "タッチボタン表示"),
            tr("Idioma del juego I", "Game I language", "Langue du jeu I", "Sprache für Teil I",
               "Lingua del gioco I", "第1作の言語"),
            tr("Banda sonora", "Soundtrack", "Bande-son", "Soundtrack", "Colonna sonora", "サウンドトラック"),
            tr("Reasignar controles", "Remap controls", "Configurer les commandes", "Steuerung anpassen", "Configura comandi", ""),
            tr("Escalado entero", "Integer scaling", "Échelle entière", "Ganzzahlige Skalierung", "Scala intera", "")};
        const string native = originalAspect ? tr("Nativa", "Native", "Native", "Nativ", "Nativa", "") + " 480 × 320" : "569 × 320";
        const string res[] = {integerScale ? "Auto · 320p" : "Auto", "1920 × 1080", "2560 × 1440", "3840 × 2160", native};
        const string fps[] = {"Auto · " + to_string(monitorHz) + " Hz", "60", "120", "144"};
        const char *albums[] = {"ORIGINAL", "REMASTERED", "BIG BAND"};
        const string value[] = {names[language],
                                fullscreen ? on : off,
                                vsync ? (swapSupported ? on : "—") : off,
                                fps[cadence],
                                limitedFX ? on : off,
                                silent ? off : on,
                                res[resolution],
                                originalAspect ? on : off,
                                showTouch ? on : off,
                                japaneseI ? japanese : "Auto",
                                albums[int(soundtrack())], tr("Abrir", "Open", "Ouvrir", "Öffnen", "Apri", ""), integerScale ? on : off};
        const int tab = settingsTab(setting);
        const string tabs[] = {tr("Interfaz", "Interface", "Interface", "Oberfläche", "Interfaccia", "インターフェース"),
                               tr("Pantalla", "Display", "Affichage", "Anzeige", "Schermo", "画面"),
                               tr("Sonido", "Audio", "Audio", "Audio", "Audio", "音声")};
        quad(70, 50, 500, 35, 0x020817, 220);
        hotspot(70, 50, 48, 35, 'Q');
        hotspot(522, 50, 48, 35, 'E');
        hints(controls, {{Button::LeftShoulder, "Q", ""}}, 67, 94);
        hints(controls, {{Button::Shoulder, "E", ""}}, 67, 546);
        for (int i = 0; i < 3; ++i) {
            int cx = 320 + (i - 1) * 134;
            region(cx - 66, 50, 132, 35, Hit::Tab, i);
            if (i == tab)
                quad(cx - 60, 82, 120, 3, 0x8ddaff);
            label(tabs[i], 57, 15, i == tab ? white : 0x92aac9, cx, 126);
        }
        int y = 94;
        for (int i = tabStart[tab]; i < tabStart[tab + 1]; ++i) {
            int id = settingOrder[i];
            if (!visibleSetting(id)) continue;
            bool focus = id == setting;
            const int height = tab == 1 ? 28 : 32;
            choiceRow(70, y, 500, height, focus);
            region(70, y, 500, height, Hit::Row, id, VK_RIGHT);
            region(338, y, 44, height, Hit::Row, id, VK_LEFT);
            int width = min(234, textWidth(desc[id], 15));
            drawTextCentered(desc[id], 102 + width / 2.f, y + height / 2, 15, focus ? white : secondary, false, width);
            label(value[id], y + height / 2 - 10, 15, focus ? white : ice, 446, 148);
            if (focus) {
                label("‹", y + 5, 16, white, 360);
                label("›", y + 5, 16, white, 532);
            }
            y += height + 2;
        }
        hints(controls, {goBack});
    } else if (page == Screen::Story || page == Screen::End) {
        auto text = storyImage(page == Screen::End);
        int th = text.h * 380 / text.w;
        quad(68, 45, 504, 252, 0x030711, 235);
        glScissor((rc.right - w) / 2, (rc.bottom - h) / 2 + int(scale * 63), w, int(scale * 252));
        float scroll = min(scrollText, float(max(0, th - 220)));
        quad(130, 62 - scroll, 380, th, 0xffffff, 255, text.id);
        glScissor((rc.right - w) / 2, (rc.bottom - h) / 2, w, h);
        heading((page == Screen::End ? tr("Fin", "The End", "Fin", "Ende", "Fine", "エンディング") : story) + "   ·   " +
                (japaneseGameI() ? japanese : names[!firstGame && language >= 3 ? 1 : language]));
        hints(controls, {goBack});
    } else if (page == Screen::ConfirmExit || page == Screen::ConfirmNew ||
               page == Screen::ConfirmDelete || page == Screen::ConfirmRetry) {
        sprite(logo, 320, 20, 86);
        rule(120);
        if (page == Screen::ConfirmRetry) {
            label(tr("¿Reiniciar la fase?", "Restart this stage?", "Recommencer ce niveau ?",
                     "Level neu starten?", "Ricominciare il livello?", "このステージをやり直しますか？"), 145, 19, white);
            label(stageText + "  " + number, 175, 15, ice);
        } else if (page == Screen::ConfirmDelete) {
            label(tr("¿Eliminar la repetición?", "Delete replay?", "Supprimer la rediffusion ?",
                     "Wiederholung löschen?", "Eliminare il replay?", "リプレイを削除しますか？"), 133, 19, white);
            label(tr("Ranura", "Slot", "Emplacement", "Speicherplatz", "Slot", "スロット") + "  " +
                      to_string(replaySlot + 1), 173, 15, gold);
        } else if (page == Screen::ConfirmNew) {
            label(tr("¿Empezar una nueva partida?", "Start a new game?", "Commencer une nouvelle partie ?",
                     "Ein neues Spiel beginnen?", "Iniziare una nuova partita?", "最初から始めますか？"),
                  133, 19, white);
            const string gameName = ja ? gameTitle : firstGame ? "Gold Knights I" : "Gold Knights II";
            const string target = gameName + (localExtras() ? " · " + (firstGame && !ja ? string("PC") : extras) : "");
            messageLines(tr("Se borrará el progreso de ", "This will erase your progress in ",
                            "La progression sera effacée dans ", "Der Spielstand wird gelöscht für ",
                            "Perderai i progressi di ", "") + target +
                             (ja ? "の進行状況が消去されます。" : "."),
                         173, 15, gold);
            if (localExtras() && !resetFailed)
                label(tr("Todos los modos de Extras comparten estas fases.",
                         "All Extras modes share these stages.",
                         "Ces niveaux sont communs à tous les modes Extras.",
                         "Alle Extras-Modi teilen sich diese Level.",
                         "Tutte le modalità Extra condividono questi livelli.", "追加モード間でステージの進行状況は共通です。"), 272, 14, white, 320, 510);
            if (resetFailed)
                label(tr("No se pudo guardar. Se conserva tu progreso.",
                         "Could not save. Your progress is unchanged.",
                         "Échec de la sauvegarde. Progression conservée.",
                         "Speichern fehlgeschlagen. Spielstand unverändert.",
                         "Salvataggio non riuscito. Progressi invariati.", "保存に失敗しました。進行状況は変わりません。"),
                      272, 14, white);
        } else if (japaneseGameI()) {
            sprite("1/msg_box_ja", 320, 125, 172);
        } else
            messageLines(
                tr("¿Salir de la partida y volver al título?", "Quit and return to the title screen?",
                   "Quitter la partie et revenir au titre ?", "Spiel beenden und zum Titel zurückkehren?",
                   "Uscire e tornare al titolo?", "ゲームを終了してタイトルに戻りますか？"),
                151, 19, white);
        choiceRow(146, 210, 160, 44, confirmYes);
        choiceRow(334, 210, 160, 44, !confirmYes);
        region(146, 210, 160, 44, Hit::Confirm, 1, VK_RETURN);
        region(334, 210, 160, 44, Hit::Confirm, 0, VK_RETURN);
        for (bool yes : {true, false}) {
            const string choice =
                yes ? tr("Sí", "Yes", "Oui", "Ja", "Sì", "はい") : tr("No", "No", "Non", "Nein", "No", "いいえ");
            const int cx = yes ? 226 : 414;
            if (yes == confirmYes)
                hints(controls, {{Button::South, "Enter", choice}}, 232, cx, white, 108);
            else
                label(choice, 232 - 8, 13, secondary, cx);
        }
        hints(controls, {goBack});
    } else if (page == Screen::Map) {
        if (!firstGame) {
            // The marker and map share a subpixel origin, including diagonal pans.
            constexpr float unit = 360.f / 320;
            const float x = 50 + between(previousMap.dx, mapView.dx) * unit;
            const float y = between(previousMap.dy, mapView.dy) * unit;
            auto map = load("worldmap");
            quad(x + 30 * unit, y - 70 * unit, map.w * unit, map.h * unit, 0xffffff, 255, map.id);
            const int pose = (mapView.animation / 4) % 2;
            sprite("character_" + to_string(mapView.player) + "_" + to_string(pose), x + mapView.x * unit,
                   y + mapView.y * unit - 9, 18);
        }
        bool hasTip = firstGame ? views.tipIndex >= 0 : drawMapTip();
        if (firstGame && hasTip) {
            // Keep the original bottom edge. Japanese tips have a shorter,
            // opaque black canvas, so match its edges on wider displays.
            auto tip = load("1/helpmsg" + to_string(views.tipGroup) + "_" + to_string(views.tipIndex) + suffix);
            const float height = tip.h * 1.125f;
            quad(0, 360 - height, 640, height, japaneseGameI() ? 0 : 0x020817, japaneseGameI() ? 255 : 225);
            quad(50, 360 - height, 540, height, 0xffffff, 255, tip.id);
        }
        if (hasTip)
            quad(0, 0, 640, 32, 0x020817, 174);
        const int barY = hasTip ? 16 : 333;
        label(stageText + " " + number + "    ·    " + tr("Vidas", "Lives", "Vies", "Leben", "Vite", "残機") + " " +
                  to_string(lives()),
              barY - 9, 13, white, originalAspect ? 172 : 124, 220);
        actionHint(0, {Button::South, "Z", resume}, barY, originalAspect ? 490 : 537);
    } else {
        sprite(logo, 320, 8, 102);
        rule(122);
        string head = page == Screen::Clear ? tr("FASE SUPERADA", "STAGE CLEAR", "NIVEAU TERMINÉ",
                                                 "LEVEL GESCHAFFT", "LIVELLO COMPLETATO", "ステージクリア")
                                            : tr("FIN DE PARTIDA", "GAME OVER", "PARTIE TERMINÉE",
                                                 "SPIEL VORBEI", "PARTITA FINITA", "ゲームオーバー");
        label(head, 133, 22, gold);
        label((hero ? hero2 : arthur) + "     /     " + stageText + " " + number, 168, 15);
        hints(controls, {{Button::South, "Enter", page == Screen::Over ? retry : resume}, goBack});
    }
    if (pcOptionsOn(page)) {
        const int x = originalAspect ? 56 : 10;
        hotspot(x, 7, 48, 26, VK_TAB);
        quad(x, 7, 48, 26, 0x85abcd, 205);
        quad(x + 1, 8, 46, 24, 0x071325);
        // Pixel gear drawn in the same palette as the menu icons.
        constexpr int gear[] = {0x070, 0x272, 0x3fe, 0x18c, 0x707, 0x707};
        for (int row = 0; row < 11; ++row)
            for (int col = 0; col < 11; ++col)
                if (gear[min(row, 10 - row)] & (1 << col))
                    quad(x + 5 + col * 1.4f, 12 + row * 1.4f, 1.4f, 1.4f, ice);
        label("PC", 12, 12, white, x + 33, 22);
    }
    glPopMatrix();
    glMatrixMode(GL_MODELVIEW);
    glPopMatrix();
    glMatrixMode(GL_PROJECTION);
    glPopMatrix();
    glPopAttrib();
}
