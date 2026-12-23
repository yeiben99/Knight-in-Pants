// Optional fixed internal resolution. The automatic path draws directly
// into the double-buffered WGL window and requires no framebuffer extension.
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <GL/gl.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include "game.h"

int outputW = 0, outputH = 0;

namespace {
constexpr GLenum framebuffer = 0x8d40, renderbuffer = 0x8d41;
constexpr GLenum readTarget = 0x8ca8, drawTarget = 0x8ca9;
constexpr GLenum colorAttachment = 0x8ce0, depthAttachment = 0x8d00;
constexpr GLenum depth24 = 0x81a6, complete = 0x8cd5;

template <class T> bool load(T &fn, const char *core, const char *ext) {
    auto invalid = [](PROC p) { return uintptr_t(p) <= 3 || uintptr_t(p) == ~uintptr_t(0); };
    auto p = wglGetProcAddress(core);
    if (invalid(p))
        p = wglGetProcAddress(ext);
    if (invalid(p))
        return false;
    static_assert(sizeof(fn) == sizeof(p));
    std::memcpy(&fn, &p, sizeof(fn));
    return true;
}

struct FramebufferAPI {
    void(APIENTRY *create)(GLsizei, GLuint *);
    void(APIENTRY *destroy)(GLsizei, const GLuint *);
    void(APIENTRY *bind)(GLenum, GLuint);
    void(APIENTRY *createBuffer)(GLsizei, GLuint *);
    void(APIENTRY *destroyBuffer)(GLsizei, const GLuint *);
    void(APIENTRY *bindBuffer)(GLenum, GLuint);
    void(APIENTRY *storage)(GLenum, GLenum, GLsizei, GLsizei);
    void(APIENTRY *attach)(GLenum, GLenum, GLenum, GLuint);
    GLenum(APIENTRY *status)(GLenum);
    void(APIENTRY *blit)(GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum);

    bool initialize() {
        return load(create, "glGenFramebuffers", "glGenFramebuffersEXT") &&
               load(destroy, "glDeleteFramebuffers", "glDeleteFramebuffersEXT") &&
               load(bind, "glBindFramebuffer", "glBindFramebufferEXT") &&
               load(createBuffer, "glGenRenderbuffers", "glGenRenderbuffersEXT") &&
               load(destroyBuffer, "glDeleteRenderbuffers", "glDeleteRenderbuffersEXT") &&
               load(bindBuffer, "glBindRenderbuffer", "glBindRenderbufferEXT") &&
               load(storage, "glRenderbufferStorage", "glRenderbufferStorageEXT") &&
               load(attach, "glFramebufferRenderbuffer", "glFramebufferRenderbufferEXT") &&
               load(status, "glCheckFramebufferStatus", "glCheckFramebufferStatusEXT") &&
               load(blit, "glBlitFramebuffer", "glBlitFramebufferEXT");
    }
} api;
GLuint target = 0, buffers[2]{};
bool active = false;
} // namespace

void closeOutput() {
    if (target) {
        api.bind(framebuffer, 0);
        api.destroyBuffer(2, buffers);
        api.destroy(1, &target);
    }
    active = false;
    target = buffers[0] = buffers[1] = 0;
    outputW = outputH = 0;
}

bool beginOutput(int width, int height) {
    if (width != outputW || height != outputH)
        closeOutput();
    if (!width && !height)
        return true;
    if (width <= 0 || height <= 0 || !wglGetCurrentContext())
        return false;
    if (!target) {
        if (!api.initialize())
            return false;
        GLint maximum = 0;
        glGetIntegerv(0x84e8, &maximum); // GL_MAX_RENDERBUFFER_SIZE
        if (width > maximum || height > maximum)
            return false;
        api.create(1, &target);
        if (!target)
            return false;
        api.bind(framebuffer, target);
        api.createBuffer(2, buffers);
        for (int i = 0; i < 2; ++i) {
            api.bindBuffer(renderbuffer, buffers[i]);
            api.storage(renderbuffer, i ? depth24 : GL_RGBA8, width, height);
            api.attach(framebuffer, i ? depthAttachment : colorAttachment, renderbuffer, buffers[i]);
        }
        api.bindBuffer(renderbuffer, 0);
        if (api.status(framebuffer) != complete) {
            closeOutput();
            return false;
        }
        outputW = width;
        outputH = height;
    } else {
        api.bind(framebuffer, target);
    }
    active = true;
    return true;
}

// Destination in OpenGL coordinates, also used to invert the mouse transform.
OutputRect outputRect(int width, int height) {
    if (!outputW || !outputH)
        return {0, 0, width, height};
    double scale = std::min(double(width) / outputW, double(height) / outputH);
    if (integerScale && scale >= 1)
        scale = std::floor(scale);
    int w = std::lround(outputW * scale), h = std::lround(outputH * scale);
    return {(width - w) / 2, (height - h) / 2, w, h};
}

void endOutput() {
    if (!active)
        return;
    active = false;
    RECT rect{};
    GetClientRect(WindowFromDC(wglGetCurrentDC()), &rect);
    api.bind(drawTarget, 0);
    if (rect.right > 0 && rect.bottom > 0) {
        const auto [x, y, w, h] = outputRect(rect.right, rect.bottom);
        const bool sharp = (w == outputW && h == outputH) || (integerScale && w >= outputW && h >= outputH);
        glPushAttrib(GL_SCISSOR_BIT | GL_COLOR_BUFFER_BIT);
        glDisable(GL_SCISSOR_TEST);
        glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
        if (w != rect.right || h != rect.bottom) {
            glClearColor(0, 0, 0, 1);
            glClear(GL_COLOR_BUFFER_BIT);
        }
        api.blit(0, 0, outputW, outputH, x, y, x + w, y + h, GL_COLOR_BUFFER_BIT,
                 sharp ? GL_NEAREST : GL_LINEAR);
        glPopAttrib();
    }
    api.bind(readTarget, 0);
}
