#pragma once
#include "graphics_settings.h"

// Include after the platform's OpenGL declarations. The standalone launcher and
// the game must test the same attachment formats and reject rounded sample counts.
struct MultisampleTargets {
    PFNGLGENFRAMEBUFFERSPROC gen_fb;
    PFNGLBINDFRAMEBUFFERPROC bind_fb;
    PFNGLDELETEFRAMEBUFFERSPROC delete_fb;
    PFNGLGENRENDERBUFFERSPROC gen_rb;
    PFNGLBINDRENDERBUFFERPROC bind_rb;
    PFNGLDELETERENDERBUFFERSPROC delete_rb;
    PFNGLRENDERBUFFERSTORAGEMULTISAMPLEPROC storage;
    PFNGLGETRENDERBUFFERPARAMETERIVPROC parameter;
    PFNGLFRAMEBUFFERRENDERBUFFERPROC attach;
    PFNGLCHECKFRAMEBUFFERSTATUSPROC status;

    template<class Lookup> explicit MultisampleTargets(Lookup get)
        : gen_fb(reinterpret_cast<decltype(gen_fb)>(get("glGenFramebuffers"))),
          bind_fb(reinterpret_cast<decltype(bind_fb)>(get("glBindFramebuffer"))),
          delete_fb(reinterpret_cast<decltype(delete_fb)>(get("glDeleteFramebuffers"))),
          gen_rb(reinterpret_cast<decltype(gen_rb)>(get("glGenRenderbuffers"))),
          bind_rb(reinterpret_cast<decltype(bind_rb)>(get("glBindRenderbuffer"))),
          delete_rb(reinterpret_cast<decltype(delete_rb)>(get("glDeleteRenderbuffers"))),
          storage(reinterpret_cast<decltype(storage)>(get("glRenderbufferStorageMultisample"))),
          parameter(reinterpret_cast<decltype(parameter)>(get("glGetRenderbufferParameteriv"))),
          attach(reinterpret_cast<decltype(attach)>(get("glFramebufferRenderbuffer"))),
          status(reinterpret_cast<decltype(status)>(get("glCheckFramebufferStatus"))) {}

    bool allocate(int w, int h, int samples, GLuint& target, GLuint (&attachments)[2], bool stencil = false) const {
        gen_fb(1, &target);
        bind_fb(GL_FRAMEBUFFER, target);
        gen_rb(2, attachments);
        for (int i = 0; i < 2; ++i) {
            bind_rb(GL_RENDERBUFFER, attachments[i]);
            const GLenum depth = stencil ? GL_DEPTH32F_STENCIL8 : GL_DEPTH_COMPONENT32F;
            storage(GL_RENDERBUFFER, samples, i ? depth : GL_RGBA8, w, h);
            GLint actual = 0;
            parameter(GL_RENDERBUFFER, GL_RENDERBUFFER_SAMPLES, &actual);
            if (actual != samples) return false;
            const GLenum depth_attachment = stencil ? GL_DEPTH_STENCIL_ATTACHMENT : GL_DEPTH_ATTACHMENT;
            attach(GL_FRAMEBUFFER, i ? depth_attachment : GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, attachments[i]);
        }
        return status(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    }

    unsigned probe(int w, int h, int max_samples) const {
        if (!gen_fb || !bind_fb || !delete_fb || !gen_rb || !bind_rb || !delete_rb ||
            !storage || !parameter || !attach || !status) return 1;
        GLint limit = 0, read = 0, draw = 0, rb = 0;
        glGetIntegerv(GL_MAX_RENDERBUFFER_SIZE, &limit);
        if (w <= 0 || h <= 0 || w > limit || h > limit) return 1;
        glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
        glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
        glGetIntegerv(GL_RENDERBUFFER_BINDING, &rb);
        unsigned mask = 1;
        for (int n : msaa_levels) {
            if (!n || n > max_samples) continue;
            GLuint fb = 0, attachments[2]{};
            if (allocate(w, h, n, fb, attachments)) mask |= 1u << n;
            delete_fb(1, &fb);
            delete_rb(2, attachments);
        }
        bind_fb(GL_READ_FRAMEBUFFER, read);
        bind_fb(GL_DRAW_FRAMEBUFFER, draw);
        bind_rb(GL_RENDERBUFFER, rb);
        return mask;
    }
};
