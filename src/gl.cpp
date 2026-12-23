// Desktop OpenGL replay of the fixed-function Mascot Capsule draw calls.
// Resource uploads run at simulation rate. The render loop replays only the
// state and geometry that produced the last frame, without stepping gameplay.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "game.h"
#include <GL/gl.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <set>
#include <vector>

extern int outputW, outputH;
extern U engine;
extern bool originalAspect;

namespace {
float fixed16(U x) {
    return I(x) / 65536.f;
}
float asFloat(U x) {
    float result;
    std::memcpy(&result, &x, sizeof(result));
    return result;
}
U stackArg(U index) {
    return M(r[13] + index * 4);
}

struct View {
    double width = 320.0 * 16 / 9;
    double scale = 1;
    int left = 0, bottom = 0;
    bool bars = false;
    int coord(double x) const { return std::lround(x * scale); }
    void update() {
        width = originalAspect ? 480. : 320.0 * 16 / 9;
        RECT area{};
        if (outputW > 0 && outputH > 0) {
            area.right = outputW;
            area.bottom = outputH;
        } else {
            HWND window = WindowFromDC(wglGetCurrentDC());
            if (!window || !GetClientRect(window, &area))
                return;
        }
        scale = std::min(area.right / width, area.bottom / 320.0);
        bars = area.right != coord(width) || area.bottom != coord(320);
        left = (area.right - coord(width)) / 2;
        bottom = (area.bottom - coord(320)) / 2;
    }
    void set(bool viewport, int x, int y, int w, int h) const {
        // Leave internal scissor edges alone, widen the two screen borders.
        const double margin = (width - 480) / 2;
        int x0 = coord(x <= 0 ? 0 : margin + x);
        int x1 = coord(x + w >= 480 ? width : margin + x + w);
        int y0 = coord(y), y1 = coord(y + h);
        if (viewport)
            glViewport(left + x0, bottom + y0, x1 - x0, y1 - y0);
        else
            glScissor(left + x0, bottom + y0, x1 - x0, y1 - y0);
    }
} view;

struct Input {
    U size = 0, type = 0, stride = 0, address = 0;
    float get(U index, U channel, bool normalize = false) const {
        if (channel >= size || !address)
            return 0;
        U bytes = (type == GL_UNSIGNED_BYTE || type == GL_BYTE) ? 1 : type == GL_SHORT ? 2 : 4;
        U p = address + index * (stride ? stride : size * bytes) + channel * bytes;
        if (type == GL_FLOAT)
            return asFloat(M(p));
        if (type == GL_BYTE)
            return int8_t(B(p));
        if (type == GL_SHORT)
            return int16_t(H(p));
        if (type == GL_UNSIGNED_BYTE)
            return B(p) / (normalize ? 255.f : 1.f);
        return fixed16(M(p));
    }
};
struct Point {
    float x, y, z;
};
struct Vertex {
    Point p;
    float uv[2];
    GLubyte color[4];
};
struct Command {
    U op, a, b, c, d, e, f;
    bool fp;
};
// The camera projection is also tracked on the CPU for correspondence tests.
// Convert deltas to pixels at the original 320-line resolution.
struct Projection {
    float sx = 1, sy = 1, sz = 1;
    bool perspective = false;
    Point project(Point p) const {
        float w = perspective ? std::max(1e-8f, std::abs(p.z * sz)) : 1.f;
        return {p.x * sx / w, p.y * sy / w, w};
    }
};
struct Face {
    U index, texture;
    bool perspective;
    Point center;
    U hash;
};
struct Model {
    U figure, first, count;
    Point center;
    bool used = false;
};
// The games submit a sprite as two triangles with a shared diagonal.
// Treat all six vertices as one object, even when the animation changes
// cells in its texture atlas. Never blend texture coordinates across cells.
struct Billboard {
    U index, texture;
    bool perspective;
    Point center;
    float width, height;
    bool matched = false;
    U span = 1;
};
bool isBillboard(const Vertex *v) {
    auto same = [](const Vertex &a, const Vertex &b) {
        return a.p.x == b.p.x && a.p.y == b.p.y && a.p.z == b.p.z && a.uv[0] == b.uv[0] && a.uv[1] == b.uv[1];
    };
    return same(v[1], v[4]) && same(v[2], v[3]) && v[0].p.z == v[1].p.z && v[0].p.z == v[2].p.z &&
           v[0].p.z == v[5].p.z && v[0].uv[0] == v[1].uv[0] && v[0].uv[1] == v[2].uv[1] &&
           v[5].uv[0] == v[2].uv[0] && v[5].uv[1] == v[1].uv[1] && v[0].uv[0] != v[5].uv[0] &&
           v[0].uv[1] != v[5].uv[1];
}
// Mascot supplies atlas coordinates in texels, with GL_NEAREST sampling.
// At fractional display scales a pixel centre can coincide with a quad edge.
// Keep both triangles just inside their cell without trimming a row or column.
void guardSpriteEdges(Vertex *v, float guard = 1.f / 64) {
    for (int axis = 0; axis < 2; ++axis) {
        const float start = v[0].uv[axis], end = v[5].uv[axis];
        if (std::abs(end - start) < 1.f)
            continue;
        const float inset = std::copysign(guard, end - start);
        for (int j = 0; j < 6; ++j)
            v[j].uv[axis] += v[j].uv[axis] == start ? inset : -inset;
    }
}
struct Frame {
    unsigned pad = 0;
    float clear[3]{};
    std::vector<Billboard> sprites;
    std::vector<Command> commands;
    std::vector<Vertex> vertices;
    std::vector<Face> faces;
    std::vector<Point> pose;
    std::vector<Model> models;
    void reset() {
        pad = 0;
        clear[0] = clear[1] = clear[2] = 0;
        commands.clear();
        vertices.clear();
        sprites.clear();
        faces.clear();
        pose.clear();
        models.clear();
    }
};
Frame current, previous;
bool recording = false;
std::vector<Point> from, mixed;
std::set<U> textures;
struct Stream {
    Input pos, uv, color;
    U texture = 0, matrix = GL_MODELVIEW;
    bool textured = false, hasUV = false, hasColor = false, newPass = false;
    Projection projection;
} stream;

// Each glVertexPointer starts a Mascot pass. Capture the transformed model
// vertices before face sorting and culling lose the original vertex indices.
// The figure and index stay stable when a pose hides or reveals a triangle.
void captureModels() {
    if (!engine)
        return;
    const U g = engine + 16;
    const U figures = M(g + 4), figureCount = M(g + 8);
    const U commands = M(g + 0x20), commandCount = M(g + 0x28);
    const U vertices = M(g + 0x30), vertexCount = M(g + 0x38);
    // I 1.00.08 (0x4fe1a, 0x4fe64) and II both use 20-byte entries
    // and submit the XYZ words as signed 16.16 values to glVertexPointer.
    constexpr U stride = 20;
    if (commandCount > 65536 || vertexCount > 65536 || figureCount > 4096 ||
        commands > sizeof(mem) - commandCount * 8 || figures > sizeof(mem) - figureCount * stride ||
        vertices > sizeof(mem) - vertexCount * stride)
        return;
    for (U i = 0; i < commandCount;) {
        U tag = M(commands + i * 8), index = tag >> 20, start = tag & 0xfffff;
        // Several materials may refer to a single figure and vertex range.
        while (++i < commandCount && (M(commands + i * 8) & 0xfffff) == start) {
        }
        const U end = i < commandCount ? M(commands + i * 8) & 0xfffff : vertexCount;
        if (index >= figureCount || end > vertexCount || end <= start + 2)
            continue;
        U figure = M(figures + index * stride + 0xc);
        if (!figure)
            continue;
        U first = U(current.pose.size());
        Point center{};
        for (U j = start; j < end; ++j) {
            U a = vertices + j * stride;
            Point p = {fixed16(M(a)), fixed16(M(a + 4)), fixed16(M(a + 8))};
            current.pose.push_back(p);
            center.x += p.x;
            center.y += p.y;
            center.z += p.z;
        }
        float n = float(end - start);
        current.models.push_back({figure, first, end - start,
                                  stream.projection.project({center.x / n, center.y / n, center.z / n})});
    }
}

float distanceSquared(Point a, Point b) {
    float dx = a.x - b.x, dy = a.y - b.y, dz = (a.z - b.z) / b.z;
    return dx * dx + dy * dy + dz * dz * 40000.f;
}

// Match repeated instances by proximity in screen space. A single lookup
// supplies the same start point to every copy of a shared model vertex.
void linkModels() {
    if (current.pose.empty() || previous.pose.empty())
        return;
    static std::vector<int> head, next;
    static std::vector<U> source;
    head.assign(current.pose.size() * 2 + 1, -1);
    next.resize(current.pose.size());
    source.resize(current.pose.size());
    auto hash = [](Point p) {
        U x, y, z;
        std::memcpy(&x, &p.x, 4);
        std::memcpy(&y, &p.y, 4);
        std::memcpy(&z, &p.z, 4);
        return (x * 73856093u ^ y * 19349663u ^ z * 83492791u) % head.size();
    };
    for (const Model &m : current.models) {
        Model *match = nullptr;
        float best = 52.f * 52.f;
        for (auto &old : previous.models) {
            if (old.used || old.figure != m.figure || old.count != m.count)
                continue;
            float cost = distanceSquared(m.center, old.center);
            if (cost < best) {
                best = cost;
                match = &old;
            }
        }
        if (!match)
            continue;
        match->used = true;
        for (U j = 0; j < m.count; ++j) {
            U k = m.first + j;
            auto &slot = head[hash(current.pose[k])];
            source[k] = match->first + j;
            next[k] = slot;
            slot = k;
        }
    }
    for (size_t i = 0; i < from.size(); ++i) {
        Point p = current.vertices[i].p;
        for (int j = head[hash(p)]; j >= 0; j = next[j]) {
            auto q = current.pose[j];
            if (p.x == q.x && p.y == q.y && p.z == q.z) {
                from[i] = previous.pose[source[j]];
                break;
            }
        }
    }
}

U faceKey(const Vertex *v, U texture) {
    U h = texture + 17;
    for (int j = 0; j < 3; j++)
        for (auto uv : v[j].uv) {
            U bits;
            std::memcpy(&bits, &uv, 4);
            h = (h ^ bits) * 16777619u;
        }
    return h ^ (h >> 16);
}
void captureDraw(Command &cmd) {
    if (stream.newPass) {
        stream.newPass = false;
        captureModels();
    }
    const U first = cmd.b, count = cmd.c;
    if (!stream.pos.address || first > 65536 || count > 65536 - first) {
        cmd.c = 0;
        return;
    }
    cmd.b = U(current.vertices.size());
    const auto &p = stream.pos;
    const auto &t = stream.uv;
    const auto &color = stream.color;
    current.vertices.resize(cmd.b + count);
    for (U j = 0; j < count; ++j) {
        U i = first + j;
        Vertex &v = current.vertices[cmd.b + j];
        v.p = {p.get(i, 0), p.get(i, 1), p.get(i, 2)};
        if (stream.hasUV && stream.textured) {
            v.uv[0] = t.get(i, 0);
            v.uv[1] = t.get(i, 1);
        } else
            v.uv[0] = v.uv[1] = 0;
        if (stream.hasColor && color.type == GL_UNSIGNED_BYTE && color.size == 4)
            std::memcpy(v.color, &M(color.address + i * (color.stride ? color.stride : 4)), 4);
        else
            for (U k = 0; k < 4; ++k)
                v.color[k] = stream.hasColor && k < color.size
                                 ? GLubyte(std::clamp(color.get(i, k, true), 0.f, 1.f) * 255.f + .5f)
                                 : 255;
    }
    if (cmd.a != GL_TRIANGLES)
        return;
    const U texture = stream.textured ? stream.texture : 0;
    const auto &projection = stream.projection;
    for (U i = 0; i + 2 < count; i += 3) {
        Vertex *v = current.vertices.data() + cmd.b + i;
        if (texture && stream.hasUV && i + 5 < count && isBillboard(v)) {
            // The ring, thumb and direction arrows share conpane's tightly packed
            // atlas. Clamp their UVs to the centres of the outermost texels.
            const float u = v[0].uv[0], t = v[0].uv[1];
            const float dw = v[5].uv[0] - u, dh = v[5].uv[1] - t;
            bool stick = false;
            if (showTouch && !projection.perspective && dw == dh) {
                if (u == 136 && (t == 0 || t == 76) && dw == 76) {
                    current.pad |= 16;
                    stick = true;
                } else if (u == 216 && (dw == 34 || dw == 36))
                    stick = true;
                else if (u >= 212 && dw == 16 && t >= 36)
                    stick = true;
                else if ((u == 0 || u == 68) && dw == 68 && (t == 0 || t == 68 || t == 136))
                    current.pad |= 1u << int(t / 68);
                else if ((u == 0 || u == 48) && dw == 48 && t == 204)
                    current.pad |= 8;
            }
            guardSpriteEdges(v, stick ? .5f : 1.f / 64);
            Point a = projection.project(v[0].p), b = projection.project(v[5].p);
            auto length = [&](Point p) {
                auto q = projection.project(p);
                return std::hypot(q.x - a.x, q.y - a.y);
            };
            current.sprites.push_back({cmd.b + i,
                                       texture,
                                       projection.perspective,
                                       {(a.x + b.x) * .5f, (a.y + b.y) * .5f, a.z},
                                       length(v[2].p),
                                       length(v[1].p)});
            i += 3;
            continue;
        }
        Point center{};
        for (int j = 0; j < 3; ++j) {
            center.x += v[j].p.x / 3;
            center.y += v[j].p.y / 3;
            center.z += v[j].p.z / 3;
        }
        current.faces.push_back(
            {cmd.b + i, texture, projection.perspective, projection.project(center), faceKey(v, texture)});
    }
}

// A row of glyphs moves as a single unit. At six pixels of scroll two
// adjacent 12px zeros are equally close to the same previous zero. Matching
// them separately can swap them and collapse the score between ticks.
void groupRows(std::vector<Billboard> &sprites) {
    for (size_t i = 0; i < sprites.size(); i += sprites[i].span) {
        auto &head = sprites[i];
        if (head.perspective || head.width < 1 || head.height < 1) continue;
        float step = 0;
        while (i + head.span < sprites.size()) {
            const auto &next = sprites[i + head.span];
            if (next.perspective || next.texture != head.texture ||
                std::abs(next.width - head.width) > .01f || std::abs(next.height - head.height) > .01f ||
                std::abs(next.center.y - head.center.y) > .01f)
                break;
            float dx = next.center.x - head.center.x;
            if (head.span == 1) step = std::copysign(head.width, dx);
            if (std::abs(dx - step * head.span) > .01f) break;
            ++head.span;
        }
    }
}

void linkBillboards() {
    struct Pair {
        float cost;
        U now, old;
    };
    static std::vector<Pair> candidates;
    candidates.clear();
    for (auto &old : previous.sprites)
        old.matched = false;
    for (U i = 0; i < current.sprites.size(); i += current.sprites[i].span) {
        auto &cur = current.sprites[i];
        const Vertex *v = current.vertices.data() + cur.index;
        for (U j = 0; j < previous.sprites.size(); j += previous.sprites[j].span) {
            const auto &old = previous.sprites[j];
            if (old.texture != cur.texture || old.perspective != cur.perspective || old.span != cur.span)
                continue;
            if (cur.span > 1) {
                float step = current.sprites[i + 1].center.x - cur.center.x;
                float prior = previous.sprites[j + 1].center.x - old.center.x;
                if (std::abs(step - prior) > .01f) continue;
            }
            const Vertex *p = previous.vertices.data() + old.index;
            // Keep the same tile dimensions and orientation. For example, the
            // map cursor can walk to the next cell, but cannot become a map tile.
            if (v[5].uv[0] - v[0].uv[0] != p[5].uv[0] - p[0].uv[0] ||
                v[5].uv[1] - v[0].uv[1] != p[5].uv[1] - p[0].uv[1])
                continue;
            const bool animated = v[0].uv[0] != p[0].uv[0] || v[0].uv[1] != p[0].uv[1];
            float cost = distanceSquared(cur.center, old.center);
            if (!(cost < 52.f * 52.f))
                continue;
            float dw = cur.width - old.width, dh = cur.height - old.height;
            if (animated && (std::abs(dw) > cur.width * .35f + 1 || std::abs(dh) > cur.height * .35f + 1))
                continue;
            // Prefer a nearby other pose to a distant copy of the same pose.
            candidates.push_back({cost + dw * dw + dh * dh + (animated ? 64.f : 0.f), i, j});
        }
    }
    // Reserve the closest pairs first, so a newly spawned shot cannot
    // displace one already in flight just because it was submitted first.
    std::sort(candidates.begin(), candidates.end(),
              [](const Pair &a, const Pair &b) { return a.cost < b.cost; });
    for (auto &pair : candidates) {
        auto &cur = current.sprites[pair.now];
        auto &old = previous.sprites[pair.old];
        if (cur.matched || old.matched)
            continue;
        cur.matched = old.matched = true;
        for (U k = 0; k < cur.span; ++k) {
            const U dst = current.sprites[pair.now + k].index;
            const U src = previous.sprites[pair.old + k].index;
            for (U j = 0; j < 6; ++j)
                from[dst + j] = previous.vertices[src + j].p;
        }
    }
}

// Batches can split or reorder as enemies spawn. Pair triangles by their
// ordered UV triplet and texture, choosing the closest unused instance. An
// unmatched triangle starts at its current position, never at the origin.
void linkGeometry() {
    from.resize(current.vertices.size());
    for (size_t i = 0; i < from.size(); ++i)
        from[i] = current.vertices[i].p;
    if (previous.vertices.empty())
        return;
    static std::vector<int> heads, links;
    heads.assign(previous.faces.size() * 2 + 1, -1);
    links.resize(previous.faces.size());
    for (int i = int(previous.faces.size()) - 1; i >= 0; --i) {
        int &head = heads[previous.faces[i].hash % heads.size()];
        links[i] = head;
        head = i;
    }
    for (const auto &cur : current.faces) {
        int *slot = nullptr;
        float best = 52.f * 52.f;
        const Vertex *now = current.vertices.data() + cur.index;
        for (int *p = &heads[cur.hash % heads.size()]; *p >= 0; p = &links[*p]) {
            const auto &old = previous.faces[*p];
            if (old.hash != cur.hash || old.texture != cur.texture || old.perspective != cur.perspective)
                continue;
            float cost = distanceSquared(cur.center, old.center);
            if (!(cost < best))
                continue;
            const Vertex *was = previous.vertices.data() + old.index;
            if (std::memcmp(now[0].uv, was[0].uv, 8) || std::memcmp(now[1].uv, was[1].uv, 8) ||
                std::memcmp(now[2].uv, was[2].uv, 8))
                continue;
            best = cost;
            slot = p;
            if (cost == 0)
                break;
        }
        if (!slot)
            continue;
        const auto &old = previous.faces[*slot];
        for (int j = 0; j < 3; ++j)
            from[cur.index + j] = previous.vertices[old.index + j].p;
        *slot = links[*slot];
    }
    linkModels();
    linkBillboards();
}
void draw(U mode, U first, U count, float alpha) {
    if (!count)
        return;
    const Vertex *v = current.vertices.data() + first;
    mixed.resize(count);
    for (U i = 0; i < count; ++i) {
        const auto &a = from[first + i], &b = v[i].p;
        mixed[i] = {a.x + (b.x - a.x) * alpha, a.y + (b.y - a.y) * alpha, a.z + (b.z - a.z) * alpha};
    }
    glVertexPointer(3, GL_FLOAT, sizeof(Point), mixed.data());
    glTexCoordPointer(2, GL_FLOAT, sizeof(Vertex), v->uv);
    glColorPointer(4, GL_UNSIGNED_BYTE, sizeof(Vertex), v->color);
    glDrawArrays(mode, 0, count);
}
// 0x7c4e4 uses GL_PALETTE8_RGBA8_OES, unsupported on desktop GL.
void paletteTexture(GLenum target, GLint level, unsigned format, unsigned width) {
    const unsigned height = stackArg(0), size = stackArg(2), src = stackArg(3);
    if (format != 0x8b96 || width > 4096 || height > 4096 || size != 1024 + width * height ||
        src > sizeof(mem) - size)
        return;
    std::vector<unsigned> rgba(width * height);
    for (unsigned i = 0; i < rgba.size(); ++i)
        rgba[i] = M(src + 4 * mem[src + 1024 + i]);
    glTexImage2D(target, level, GL_RGBA, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, rgba.data());
}

using BlendEquation = void(APIENTRY *)(GLenum);
BlendEquation blendEquation() {
    auto proc = wglGetProcAddress("glBlendEquation");
    if (!proc)
        proc = wglGetProcAddress("glBlendEquationEXT");
    BlendEquation fn;
    static_assert(sizeof(fn) == sizeof(proc));
    std::memcpy(&fn, &proc, sizeof(fn));
    return fn;
}

bool execute(const Command &cmd, float alpha) {
    auto [op, a, b, c, d, e, f, fp] = cmd;
    auto val = fp ? asFloat : fixed16;
    switch (op) {
    case 0xb2cf0:
        glAlphaFunc(a, val(b));
        break;
    case 0xb2cfc:
        glBindTexture(a, b);
        break;
    case 0xb2d00: {
        static auto equation = blendEquation();
        if (equation)
            equation(a);
        break;
    }
    case 0xb2d04:
        glBlendFunc(a, b);
        break;
    case 0xb2d0c:
        glClear(a);
        break;
    case 0xb2d10:
        glClearColor(asFloat(a), asFloat(b), asFloat(c), asFloat(d));
        break;
    case 0xb2d14:
        glClearDepth(val(a));
        break;
    case 0xb2d20:
        glCullFace(a);
        break;
    case 0xb2d30:
        glDepthFunc(a);
        break;
    case 0xb2d34:
        glDepthMask(a != 0);
        break;
    case 0xb2d38:
        glDisable(a);
        break;
    case 0xb2d3c:
        glDisableClientState(a);
        break;
    case 0xb2d40:
        draw(a, b, c, alpha);
        break;
    case 0xb2d44:
        glEnable(a);
        break;
    case 0xb2d48:
        glEnableClientState(a);
        break;
    case 0xb2d54:
    case 0xb2d78:
        // Grow the frustum equally on the left and right, retaining the
        // original vertical FOV. The HUD uses the same scale on both axes.
        glScaled(480 / view.width, 1, 1);
        if (op == 0xb2d54)
            glFrustum(val(a), val(b), val(c), val(d), val(e), val(f));
        else
            glOrtho(val(a), val(b), val(c), val(d), val(e), val(f));
        break;
    case 0xb2d70:
        glLoadIdentity();
        break;
    case 0xb2d74:
        glMatrixMode(a);
        break;
    case 0xb2d80:
        glScaled(val(a), val(b), val(c));
        break;
    case 0xb2d84:
        view.set(false, a, b, c, d);
        break;
    case 0xb2d88:
        glShadeModel(a);
        break;
    case 0xb2d90:
        if (fp)
            glTexEnvf(a, b, val(c));
        else
            glTexEnvi(a, b, c);
        break;
    case 0xb2d98:
        if (fp)
            glTexParameterf(a, b, val(c));
        else
            glTexParameteri(a, b, c);
        break;
    case 0xb2d9c:
        glTranslated(val(a), val(b), val(c));
        break;
    case 0xb2da4:
        view.set(true, a, b, c, d);
        break;
    default:
        return false;
    }
    return true;
}
} // namespace

void clearGameTextures() {
    for (auto id : textures)
        glDeleteTextures(1, &id);
    textures.clear();
    current.reset();
    previous.reset();
    from.clear();
    mixed.clear();
    stream = {};
    recording = false;
}

unsigned touchMask() { return current.pad; }

void beginFrame() {
    std::swap(previous, current);
    current.reset();
    // EAGLView::drawView clears before updating the state. I reads the
    // current Canvas RGB at half intensity (0xeff4..0xf024). II explicitly
    // clears to black (0x59e3e..0x59e52), then draws the scenery over it.
    if (firstGame) {
        const U canvas = M(game + 0x14);
        // Lancelot's opening (scene 7) stores RGB as byte values (6, 6, 13)
        // in float slots. Normalize before GL clamps the entire sky to white.
        const float intensity = play && rawStage() == 7 ? .5f / 255.f : .5f;
        for (int i = 0; i < 3; ++i)
            current.clear[i] = intensity * asFloat(M(canvas + 0x38 + 4 * i));
    }
    recording = true;
}
void endFrame() {
    recording = false;
    groupRows(current.sprites);
    linkGeometry();
}
void presentFrame(float alpha) {
    alpha = std::clamp(alpha, 0.f, 1.f);
    view.update();
    glDisable(GL_SCISSOR_TEST);
    glDepthMask(GL_TRUE);
    // Keep the area outside the game black in letterboxed windows.
    if (view.bars) {
        glClearColor(0, 0, 0, 1);
        glClear(GL_COLOR_BUFFER_BIT);
    }
    view.set(false, 0, 0, 480, 320);
    glEnable(GL_SCISSOR_TEST);
    glClearColor(current.clear[0], current.clear[1], current.clear[2], 1);
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    for (const auto &cmd : current.commands)
        execute(cmd, alpha);
}

bool graphics(U addr) {
    // Float variants of the GLES 1 calls use the corresponding fixed-point
    // slot plus 0x10000. Keep the bit patterns intact up to GL replay.
    bool fp = addr >= 0xc2cf0;
    if (fp)
        addr -= 0x10000;
    if (addr < 0xb2cf0 || addr > 0xb2da4)
        return false;
    U a = r[0], b = r[1], c = r[2], d = r[3];
    Command cmd{addr, a, b, c, d, 0, 0, fp};
    auto val = fp ? asFloat : fixed16;
    switch (addr) {
    case 0xb2d18:
        stream.color = {a, b, c, d};
        return true;
    case 0xb2d8c:
        stream.uv = {a, b, c, d};
        return true;
    case 0xb2da0:
        stream.pos = {a, b, c, d};
        stream.newPass = true;
        return true;
    case 0xb2d1c:
        paletteTexture(a, b, c, d);
        return true;
    case 0xb2d2c:
        glDeleteTextures(a, &M(b));
        for (U i = 0; i < a; ++i)
            textures.erase(M(b + i * 4));
        return true;
    case 0xb2d60:
        glGenTextures(a, &M(b));
        for (U i = 0; i < a; ++i)
            textures.insert(M(b + i * 4));
        return true;
    case 0xb2d64:
        r[0] = glGetError();
        return true;
    case 0xb2d6c:
        r[0] = 0x1005;
        return true; // empty GLES extension string
    case 0xb2d94:
        glTexImage2D(a, b, c, d, stackArg(0), stackArg(1), stackArg(2), stackArg(3), mem + stackArg(4));
        return true;
    case 0xb2d4c:
        return true; // The WGL swap owns synchronization.
    case 0xb2cfc:
        stream.texture = b;
        // The uploader also binds a texture before glTexImage2D.
        if (recording)
            glBindTexture(a, b);
        break;
    case 0xb2d98:
        if (recording)
            execute(cmd, 1);
        break;
    case 0xb2d38:
    case 0xb2d44:
        if (a == GL_TEXTURE_2D)
            stream.textured = addr == 0xb2d44;
        break;
    case 0xb2d3c:
    case 0xb2d48:
        if (a == GL_COLOR_ARRAY)
            stream.hasColor = addr == 0xb2d48;
        if (a == GL_TEXTURE_COORD_ARRAY)
            stream.hasUV = addr == 0xb2d48;
        break;
    case 0xb2d54:
    case 0xb2d78: {
        cmd.e = stackArg(0);
        cmd.f = stackArg(1);
        bool world = addr == 0xb2d54;
        float nearPlane = world ? val(cmd.e) : 1;
        stream.projection = {480 * nearPlane / (val(b) - val(a)), 320 * nearPlane / (val(d) - val(c)), 1,
                             world};
        break;
    }
    case 0xb2d74:
        stream.matrix = a;
        break;
    case 0xb2d80:
        if (stream.matrix == GL_PROJECTION) {
            stream.projection.sx *= val(a);
            stream.projection.sy *= val(b);
            stream.projection.sz *= val(c);
        }
        break;
    case 0xb2d40:
        if (!recording)
            return true;
        captureDraw(cmd);
        break;
    }
    if (!recording)
        return execute(cmd, 1);
    current.commands.push_back(cmd);
    return true;
}
