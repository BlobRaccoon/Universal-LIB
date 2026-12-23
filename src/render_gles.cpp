#include "render_gles.h"

#include <algorithm>
#include <cstdio>

bool GlesRenderer::init(XrSession session, const XrGraphicsBindingOpenGLESAndroidKHR& binding,
                        const GlesXrFunctions& functions, char* error, size_t errorSize) {
    session_ = session;
    xr_ = functions;
    display_ = binding.display;
    config_ = binding.config;
    gameContext_ = binding.context;
    if (!xr_.formats || !xr_.create || !xr_.destroy || !xr_.images ||
        !xr_.acquire || !xr_.wait || !xr_.release ||
        display_ == EGL_NO_DISPLAY || gameContext_ == EGL_NO_CONTEXT || !config_) {
        std::snprintf(error, errorSize, "GLES binding or OpenXR functions missing");
        return false;
    }
    uint32_t count = 0;
    XrResult result = xr_.formats(session_, 0, &count, nullptr);
    if (XR_FAILED(result) || count == 0 || count > 128) {
        std::snprintf(error, errorSize, "GLES formats unavailable XrResult=%d count=%u", result, count);
        return false;
    }
    std::array<int64_t, 128> formats{};
    result = xr_.formats(session_, count, &count, formats.data());
    if (XR_FAILED(result) || count > formats.size()) {
        std::snprintf(error, errorSize, "GLES enumerate formats XrResult=%d", result);
        return false;
    }
    for (const int64_t preferred : {static_cast<int64_t>(GL_RGBA8),
                                    static_cast<int64_t>(GL_SRGB8_ALPHA8)}) {
        for (uint32_t i = 0; i < count; ++i) {
            if (formats[i] == preferred) {
                format_ = preferred;
                return true;
            }
        }
    }
    std::snprintf(error, errorSize, "GLES RGBA8 swapchain format unavailable");
    return false;
}

bool GlesRenderer::create_surface(GlesSurface& surface, uint32_t width, uint32_t height,
                                  char* error, size_t errorSize) {
    XrSwapchainCreateInfo info{};
    info.type = XR_TYPE_SWAPCHAIN_CREATE_INFO;
    info.usageFlags = XR_SWAPCHAIN_USAGE_SAMPLED_BIT | XR_SWAPCHAIN_USAGE_TRANSFER_DST_BIT;
    info.format = format_;
    info.sampleCount = 1;
    info.width = width;
    info.height = height;
    info.faceCount = 1;
    info.arraySize = 1;
    info.mipCount = 1;
    XrResult result = xr_.create(session_, &info, &surface.swapchain);
    if (XR_FAILED(result)) {
        info.usageFlags |= XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT;
        result = xr_.create(session_, &info, &surface.swapchain);
    }
    if (XR_FAILED(result)) {
        std::snprintf(error, errorSize, "GLES create swapchain XrResult=%d", result);
        return false;
    }
    result = xr_.images(surface.swapchain, 0, &surface.imageCount, nullptr);
    if (XR_FAILED(result) || surface.imageCount == 0 || surface.imageCount > surface.images.size()) {
        std::snprintf(error, errorSize, "GLES image count XrResult=%d count=%u", result, surface.imageCount);
        destroy_surface(surface);
        return false;
    }
    for (auto& image : surface.images) image.type = XR_TYPE_SWAPCHAIN_IMAGE_OPENGL_ES_KHR;
    result = xr_.images(surface.swapchain, surface.imageCount, &surface.imageCount,
                        reinterpret_cast<XrSwapchainImageBaseHeader*>(surface.images.data()));
    if (XR_FAILED(result) || surface.imageCount > surface.images.size()) {
        std::snprintf(error, errorSize, "GLES enumerate images XrResult=%d", result);
        destroy_surface(surface);
        return false;
    }
    surface.width = width;
    surface.height = height;
    return true;
}

bool GlesRenderer::make_context_current(char* error, size_t errorSize) {
    if (context_ == EGL_NO_CONTEXT) {
        const EGLint es3[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
        const EGLint es2[] = {EGL_CONTEXT_CLIENT_VERSION, 2, EGL_NONE};
        context_ = eglCreateContext(display_, config_, gameContext_, es3);
        if (context_ == EGL_NO_CONTEXT) context_ = eglCreateContext(display_, config_, gameContext_, es2);
        if (context_ == EGL_NO_CONTEXT) {
            std::snprintf(error, errorSize, "GLES shared context creation EGL error=%x", eglGetError());
            return false;
        }
    }
    if (eglMakeCurrent(display_, EGL_NO_SURFACE, EGL_NO_SURFACE, context_)) return true;
    if (pbuffer_ == EGL_NO_SURFACE) {
        const EGLint attrs[] = {EGL_WIDTH, 1, EGL_HEIGHT, 1, EGL_NONE};
        pbuffer_ = eglCreatePbufferSurface(display_, config_, attrs);
    }
    if (pbuffer_ != EGL_NO_SURFACE && eglMakeCurrent(display_, pbuffer_, pbuffer_, context_)) return true;
    std::snprintf(error, errorSize, "GLES make current EGL error=%x", eglGetError());
    return false;
}

GlesDrawResult GlesRenderer::upload(GlesSurface& surface, uint32_t* pixels,
                                    char* error, size_t errorSize) {
    if (!surface.acquired) {
        XrSwapchainImageAcquireInfo acquireInfo{};
        acquireInfo.type = XR_TYPE_SWAPCHAIN_IMAGE_ACQUIRE_INFO;
        const XrResult result = xr_.acquire(surface.swapchain, &acquireInfo, &surface.acquiredIndex);
        if (XR_FAILED(result)) {
            std::snprintf(error, errorSize, "GLES acquire XrResult=%d", result);
            return GlesDrawResult::Failed;
        }
        surface.acquired = true;
    }
    XrSwapchainImageWaitInfo waitInfo{};
    waitInfo.type = XR_TYPE_SWAPCHAIN_IMAGE_WAIT_INFO;
    waitInfo.timeout = 100000000;
    XrResult result = xr_.wait(surface.swapchain, &waitInfo);
    if (result == XR_TIMEOUT_EXPIRED) return GlesDrawResult::Retry;
    if (XR_FAILED(result) || surface.acquiredIndex >= surface.imageCount) {
        std::snprintf(error, errorSize, "GLES wait XrResult=%d index=%u", result, surface.acquiredIndex);
        return GlesDrawResult::Failed;
    }
    const EGLDisplay previousDisplay = eglGetCurrentDisplay();
    const EGLContext previousContext = eglGetCurrentContext();
    const EGLSurface previousDraw = eglGetCurrentSurface(EGL_DRAW);
    const EGLSurface previousRead = eglGetCurrentSurface(EGL_READ);
    bool ok = make_context_current(error, errorSize);
    if (ok) {
        // OpenXR GLES swapchain images use a lower-left origin.
        for (uint32_t y = 0; y < surface.height / 2; ++y) {
            for (uint32_t x = 0; x < surface.width; ++x)
                std::swap(pixels[y * surface.width + x],
                          pixels[(surface.height - 1 - y) * surface.width + x]);
        }
        for (int i = 0; i < 16 && glGetError() != GL_NO_ERROR; ++i) {}
        GLint oldTexture = 0;
        GLint oldAlignment = 0;
        glGetIntegerv(GL_TEXTURE_BINDING_2D, &oldTexture);
        glGetIntegerv(GL_UNPACK_ALIGNMENT, &oldAlignment);
        glBindTexture(GL_TEXTURE_2D, surface.images[surface.acquiredIndex].image);
        glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, static_cast<GLsizei>(surface.width),
                        static_cast<GLsizei>(surface.height), GL_RGBA, GL_UNSIGNED_BYTE, pixels);
        glFinish();
        const GLenum glError = glGetError();
        glPixelStorei(GL_UNPACK_ALIGNMENT, oldAlignment);
        glBindTexture(GL_TEXTURE_2D, static_cast<GLuint>(oldTexture));
        if (glError != GL_NO_ERROR) {
            std::snprintf(error, errorSize, "GLES upload GL error=%x", glError);
            ok = false;
        }
        for (int i = 0; i < 16 && glGetError() != GL_NO_ERROR; ++i) {}
    }
    if (previousContext != EGL_NO_CONTEXT) {
        if (!eglMakeCurrent(previousDisplay, previousDraw, previousRead, previousContext)) {
            std::snprintf(error, errorSize, "GLES restore context EGL error=%x", eglGetError());
            ok = false;
        }
    } else if (eglGetCurrentContext() == context_ &&
               !eglMakeCurrent(display_, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT)) {
        std::snprintf(error, errorSize, "GLES unbind context EGL error=%x", eglGetError());
        ok = false;
    }
    XrSwapchainImageReleaseInfo releaseInfo{};
    releaseInfo.type = XR_TYPE_SWAPCHAIN_IMAGE_RELEASE_INFO;
    result = xr_.release(surface.swapchain, &releaseInfo);
    surface.acquired = false;
    if (XR_FAILED(result)) {
        std::snprintf(error, errorSize, "GLES release XrResult=%d", result);
        ok = false;
    }
    return ok ? GlesDrawResult::Drawn : GlesDrawResult::Failed;
}

void GlesRenderer::destroy_surface(GlesSurface& surface) {
    if (surface.swapchain != XR_NULL_HANDLE && xr_.destroy) xr_.destroy(surface.swapchain);
    surface = {};
}

void GlesRenderer::destroy() {
    if (pbuffer_ != EGL_NO_SURFACE) eglDestroySurface(display_, pbuffer_);
    if (context_ != EGL_NO_CONTEXT) eglDestroyContext(display_, context_);
    pbuffer_ = EGL_NO_SURFACE;
    context_ = EGL_NO_CONTEXT;
    session_ = XR_NULL_HANDLE;
}
