#pragma once

#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <jni.h>
#include <vulkan/vulkan.h>
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

#include <array>
#include <cstddef>
#include <cstdint>

struct GlesXrFunctions {
    PFN_xrEnumerateSwapchainFormats formats = nullptr;
    PFN_xrCreateSwapchain create = nullptr;
    PFN_xrDestroySwapchain destroy = nullptr;
    PFN_xrEnumerateSwapchainImages images = nullptr;
    PFN_xrAcquireSwapchainImage acquire = nullptr;
    PFN_xrWaitSwapchainImage wait = nullptr;
    PFN_xrReleaseSwapchainImage release = nullptr;
};

struct GlesSurface {
    XrSwapchain swapchain = XR_NULL_HANDLE;
    std::array<XrSwapchainImageOpenGLESKHR, 64> images{};
    uint32_t imageCount = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t acquiredIndex = 0;
    bool acquired = false;
};

enum class GlesDrawResult { Drawn, Retry, Failed };

class GlesRenderer {
public:
    bool init(XrSession session, const XrGraphicsBindingOpenGLESAndroidKHR& binding,
              const GlesXrFunctions& functions, char* error, size_t errorSize);
    bool create_surface(GlesSurface& surface, uint32_t width, uint32_t height,
                        char* error, size_t errorSize);
    GlesDrawResult upload(GlesSurface& surface, uint32_t* pixels, char* error, size_t errorSize);
    void destroy_surface(GlesSurface& surface);
    void destroy();

private:
    bool make_context_current(char* error, size_t errorSize);
    XrSession session_ = XR_NULL_HANDLE;
    GlesXrFunctions xr_{};
    EGLDisplay display_ = EGL_NO_DISPLAY;
    EGLConfig config_ = nullptr;
    EGLContext gameContext_ = EGL_NO_CONTEXT;
    EGLContext context_ = EGL_NO_CONTEXT;
    EGLSurface pbuffer_ = EGL_NO_SURFACE;
    int64_t format_ = 0;
};
