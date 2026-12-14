// Minimal EGL/GLES probe for the Mi 6 mainline chapter-1 PoC.
// Creates a surfaceless EGL display and pbuffer context (ES2 then ES3),
// renders a clear, and prints vendor/renderer/version strings.
#define _GNU_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES2/gl2.h>

#ifndef EGL_PLATFORM_SURFACELESS_MESA
#define EGL_PLATFORM_SURFACELESS_MESA 0x31DD
#endif
#ifndef EGL_OPENGL_ES3_BIT_KHR
#define EGL_OPENGL_ES3_BIT_KHR 0x00000040
#endif

static const char *safe_str(const char *s)
{
    return s ? s : "(null)";
}

int main(void)
{
    EGLDisplay dpy = EGL_NO_DISPLAY;
    PFNEGLGETPLATFORMDISPLAYEXTPROC get_platform_display =
        (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    if (get_platform_display)
        dpy = get_platform_display(EGL_PLATFORM_SURFACELESS_MESA,
                                   EGL_DEFAULT_DISPLAY, NULL);
    if (dpy == EGL_NO_DISPLAY)
        dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    if (dpy == EGL_NO_DISPLAY) {
        printf("eglGetDisplay failed: 0x%x\n", eglGetError());
        return 1;
    }

    EGLint major = 0, minor = 0;
    if (!eglInitialize(dpy, &major, &minor)) {
        printf("eglInitialize failed: 0x%x\n", eglGetError());
        return 1;
    }
    printf("EGL_VERSION=%s\n", safe_str(eglQueryString(dpy, EGL_VERSION)));
    printf("EGL_VENDOR=%s\n", safe_str(eglQueryString(dpy, EGL_VENDOR)));
    printf("EGL_CLIENT_APIS=%s\n", safe_str(eglQueryString(dpy, EGL_CLIENT_APIS)));
    printf("EGL_EXTENSIONS=%s\n", safe_str(eglQueryString(dpy, EGL_EXTENSIONS)));

    EGLint cfg_attr[] = {
        EGL_SURFACE_TYPE, EGL_PBUFFER_BIT,
        EGL_RENDERABLE_TYPE, EGL_OPENGL_ES2_BIT,
        EGL_RED_SIZE, 8, EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_ALPHA_SIZE, 8,
        EGL_NONE
    };
    EGLConfig cfg;
    EGLint n = 0;
    if (!eglChooseConfig(dpy, cfg_attr, &cfg, 1, &n) || n < 1) {
        printf("eglChooseConfig(ES2) failed: 0x%x; trying ES3 bit\n", eglGetError());
        cfg_attr[3] = EGL_OPENGL_ES3_BIT_KHR;
        if (!eglChooseConfig(dpy, cfg_attr, &cfg, 1, &n) || n < 1) {
            printf("eglChooseConfig(ES3) failed: 0x%x\n", eglGetError());
            return 2;
        }
    }
    printf("eglChooseConfig ok: configs=%d\n", n);

    EGLint pb_attr[] = { EGL_WIDTH, 64, EGL_HEIGHT, 64, EGL_NONE };
    EGLSurface surf = eglCreatePbufferSurface(dpy, cfg, pb_attr);
    EGLint ctx_attr[] = { EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE };
    EGLContext ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctx_attr);
    if (ctx == EGL_NO_CONTEXT) {
        printf("eglCreateContext failed: 0x%x\n", eglGetError());
        return 3;
    }
    if (!eglMakeCurrent(dpy, surf, surf, ctx)) {
        printf("eglMakeCurrent(pbuffer) failed: 0x%x; trying surfaceless\n",
               eglGetError());
        if (!eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, ctx)) {
            printf("eglMakeCurrent(surfaceless) failed: 0x%x\n", eglGetError());
            return 4;
        }
    }

    printf("==== GLES2 context ====\n");
    printf("GL_VENDOR=%s\n", safe_str((const char *)glGetString(GL_VENDOR)));
    printf("GL_RENDERER=%s\n", safe_str((const char *)glGetString(GL_RENDERER)));
    printf("GL_VERSION=%s\n", safe_str((const char *)glGetString(GL_VERSION)));
    printf("GL_SHADING_LANGUAGE_VERSION=%s\n",
           safe_str((const char *)glGetString(GL_SHADING_LANGUAGE_VERSION)));
    GLint v = 0;
    glGetIntegerv(GL_MAX_TEXTURE_SIZE, &v);
    printf("GL_MAX_TEXTURE_SIZE=%d\n", v);
    glGetIntegerv(GL_MAX_RENDERBUFFER_SIZE, &v);
    printf("GL_MAX_RENDERBUFFER_SIZE=%d\n", v);
    glClearColor(0.1f, 0.6f, 0.2f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    glFinish();
    printf("glClear+glFinish: 0x%x\n", glGetError());

    EGLint ctx3_attr[] = { EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE };
    EGLContext ctx3 = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctx3_attr);
    if (ctx3 != EGL_NO_CONTEXT && eglMakeCurrent(dpy, surf, surf, ctx3)) {
        printf("==== GLES3 context ====\n");
        printf("GL_VENDOR=%s\n", safe_str((const char *)glGetString(GL_VENDOR)));
        printf("GL_RENDERER=%s\n", safe_str((const char *)glGetString(GL_RENDERER)));
        printf("GL_VERSION=%s\n", safe_str((const char *)glGetString(GL_VERSION)));
        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &v);
        printf("GL_MAX_TEXTURE_SIZE=%d\n", v);
        glClearColor(0.2f, 0.2f, 0.7f, 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        glFinish();
        printf("GLES3 glClear+glFinish: 0x%x\n", glGetError());
    } else {
        printf("GLES3 context not available (ok if ES2 works)\n");
    }
    return 0;
}
