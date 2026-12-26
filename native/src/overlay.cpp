#include <android/log.h>
#include <android/native_window.h>
#include <android/native_window_jni.h>
#include <dobby.h>
#include <dlfcn.h>
#include <jni.h>
#include <EGL/egl.h>
#include <vulkan/vulkan.h>
#include <openxr/openxr.h>
#include <openxr/openxr_platform.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <pthread.h>
#include <vector>
#include <unistd.h>

#include "config.h"
#include "core.h"
#include "render_gles.h"
#include "stats.h"

namespace {

constexpr char kLogTag[] = "UniversalLIB";
constexpr char kSurfaceExtension[] = "XR_KHR_android_surface_swapchain";
constexpr size_t kMaxLayers = 64;

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, kLogTag, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, kLogTag, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, kLogTag, __VA_ARGS__)

void log_xr(const char* operation, XrResult result) {
    LOGE("%s failed: XrResult=%d", operation, static_cast<int>(result));
    report("ERROR: %s failed: XrResult=%d", operation, static_cast<int>(result));
}

enum class Button : uint8_t { None, Grip, Trigger };
enum class GraphicsApi : uint8_t { Unknown, OpenGLES, Vulkan };
struct ActionSlot {
    XrAction action = XR_NULL_HANDLE;
    Button button = Button::None;
    float value = 0.0F;
};

Config gConfig;
std::atomic<bool> gVisible{true};
std::atomic<bool> gSurfaceExtensionEnabled{false};
std::atomic<bool> gOpenXrEnabled{false};
std::atomic<bool> gGipaHooked{false};
std::atomic<bool> gCoreExportsHooked{false};
std::mutex gGipaHookMutex;
std::mutex gActionMutex;
std::array<ActionSlot, 128> gActions{};
bool gComboLatched = false;
JavaVM* gJavaVm = nullptr;
std::atomic<bool> gInstanceSeen{false};
std::atomic<XrSessionState> gSessionState{XR_SESSION_STATE_UNKNOWN};
std::atomic<uint64_t> gFrameCount{0};
std::atomic<uint32_t> gFrameReports{0};
bool gCounterHasImage = false;
bool gPanelHasImage = false;
std::atomic<GraphicsApi> gGraphicsApi{GraphicsApi::Unknown};
XrInstance gInstance = XR_NULL_HANDLE;
std::atomic<XrSession> gSession{XR_NULL_HANDLE};
XrSwapchain gCounterSwapchain = XR_NULL_HANDLE;
XrSwapchain gPanelSwapchain = XR_NULL_HANDLE;
XrSpace gViewSpace = XR_NULL_HANDLE;
ANativeWindow* gCounterWindow = nullptr;
ANativeWindow* gPanelWindow = nullptr;
constexpr uint32_t kCounterWidth = 384;
constexpr uint32_t kCounterHeight = 96;
constexpr uint32_t kPanelWidth = 768;
constexpr uint32_t kPanelHeight = 384;
GlesRenderer gGlesRenderer;
GlesSurface gGlesCounter;
GlesSurface gGlesPanel;
bool gUseGles = false;
XrGraphicsBindingOpenGLESAndroidKHR gGlesBinding{};
GlesXrFunctions gGlesXr;
std::array<uint32_t, kPanelWidth * kPanelHeight> gPixels{};
float gRefreshRate = 90.0F;
XrTime gPreviousDisplayTime = 0;
FrameStats gFrameStats;
uint64_t gLastDrawNs = 0;
uint64_t gPanelLastDrawNs = 0;
bool gCounterReady = false;
bool gPanelReady = false;
bool gLayerLimitReported = false;
bool gFirstFrameReported = false;
bool gDrawFailureReported = false;

enum FrameReport : uint32_t {
    FirstCall = 1U << 0, InvalidArguments = 1U << 1, OtherSession = 1U << 2,
    HiddenSession = 1U << 3, DrawFailed = 1U << 4, NoLayers = 1U << 5,
    LayerLimit = 1U << 6, RuntimeLimit = 1U << 7, FirstDraw = 1U << 8,
    EndFrameFailed = 1U << 9, PollFailed = 1U << 10, EndFrameStatus = 1U << 11
};

bool first_frame_report(FrameReport reason) {
    return (gFrameReports.fetch_or(reason, std::memory_order_relaxed) & reason) == 0;
}

constexpr bool can_draw_session(XrSessionState state) {
    return state == XR_SESSION_STATE_UNKNOWN || state == XR_SESSION_STATE_VISIBLE ||
           state == XR_SESSION_STATE_FOCUSED;
}

static_assert(can_draw_session(XR_SESSION_STATE_UNKNOWN) &&
              can_draw_session(XR_SESSION_STATE_VISIBLE) &&
              can_draw_session(XR_SESSION_STATE_FOCUSED) &&
              !can_draw_session(XR_SESSION_STATE_IDLE) &&
              !can_draw_session(XR_SESSION_STATE_READY) &&
              !can_draw_session(XR_SESSION_STATE_SYNCHRONIZED) &&
              !can_draw_session(XR_SESSION_STATE_STOPPING) &&
              !can_draw_session(XR_SESSION_STATE_LOSS_PENDING) &&
              !can_draw_session(XR_SESSION_STATE_EXITING), "Unexpected session-state filter");

const char* session_state_name(XrSessionState state) {
    switch (state) {
        case XR_SESSION_STATE_IDLE: return "IDLE";
        case XR_SESSION_STATE_READY: return "READY";
        case XR_SESSION_STATE_SYNCHRONIZED: return "SYNCHRONIZED";
        case XR_SESSION_STATE_VISIBLE: return "VISIBLE";
        case XR_SESSION_STATE_FOCUSED: return "FOCUSED";
        case XR_SESSION_STATE_STOPPING: return "STOPPING";
        case XR_SESSION_STATE_LOSS_PENDING: return "LOSS PENDING";
        case XR_SESSION_STATE_EXITING: return "EXITING";
        default: return "UNKNOWN";
    }
}

PFN_xrGetInstanceProcAddr gOriginalGipa = nullptr;
PFN_xrCreateInstance gOriginalCreateInstance = nullptr;
PFN_xrDestroyInstance gOriginalDestroyInstance = nullptr;
PFN_xrCreateSession gOriginalCreateSession = nullptr;
PFN_xrDestroySession gOriginalDestroySession = nullptr;
PFN_xrEndFrame gOriginalEndFrame = nullptr;
PFN_xrPollEvent gOriginalPollEvent = nullptr;
PFN_xrCreateAction gOriginalCreateAction = nullptr;
PFN_xrDestroyAction gOriginalDestroyAction = nullptr;
PFN_xrSuggestInteractionProfileBindings gOriginalSuggestBindings = nullptr;
PFN_xrGetActionStateBoolean gOriginalGetActionStateBoolean = nullptr;
PFN_xrGetActionStateFloat gOriginalGetActionStateFloat = nullptr;
PFN_xrPathToString gPathToString = nullptr;
PFN_xrCreateReferenceSpace gCreateReferenceSpace = nullptr;
PFN_xrDestroySpace gDestroySpace = nullptr;
PFN_xrDestroySwapchain gDestroySwapchain = nullptr;
PFN_xrCreateSwapchainAndroidSurfaceKHR gCreateAndroidSurfaceSwapchain = nullptr;
using GetRefreshRateFn = XrResult(XRAPI_PTR*)(XrSession, float*);
GetRefreshRateFn gGetRefreshRate = nullptr;

XrResult XRAPI_CALL hook_gipa(XrInstance, const char*, PFN_xrVoidFunction*);
XrResult XRAPI_CALL hook_create_instance(const XrInstanceCreateInfo*, XrInstance*);
XrResult XRAPI_CALL hook_destroy_instance(XrInstance);
XrResult XRAPI_CALL hook_create_session(XrInstance, const XrSessionCreateInfo*, XrSession*);
XrResult XRAPI_CALL hook_destroy_session(XrSession);
XrResult XRAPI_CALL hook_end_frame(XrSession, const XrFrameEndInfo*);
XrResult XRAPI_CALL hook_poll_event(XrInstance, XrEventDataBuffer*);
XrResult XRAPI_CALL hook_create_action(XrActionSet, const XrActionCreateInfo*, XrAction*);
XrResult XRAPI_CALL hook_destroy_action(XrAction);
XrResult XRAPI_CALL hook_suggest_bindings(XrInstance, const XrInteractionProfileSuggestedBinding*);
XrResult XRAPI_CALL hook_get_action_boolean(XrSession, const XrActionStateGetInfo*,
                                             XrActionStateBoolean*);
XrResult XRAPI_CALL hook_get_action_float(XrSession, const XrActionStateGetInfo*,
                                           XrActionStateFloat*);

bool has_extension(const XrInstanceCreateInfo* info, const char* extension) {
    if (!info) return false;
    for (uint32_t i = 0; i < info->enabledExtensionCount; ++i) {
        if (std::strcmp(info->enabledExtensionNames[i], extension) == 0) return true;
    }
    return false;
}

void save_vm(const XrInstanceCreateInfo* info) {
    auto* node = info ? static_cast<const XrBaseInStructure*>(info->next) : nullptr;
    for (; node; node = node->next) {
        if (node->type == XR_TYPE_INSTANCE_CREATE_INFO_ANDROID_KHR) {
            gJavaVm = static_cast<JavaVM*>(
                reinterpret_cast<const XrInstanceCreateInfoAndroidKHR*>(node)->applicationVM);
        }
    }
    if (!gJavaVm) {
        using GetCreatedVms = jint (*)(JavaVM**, jsize, jsize*);
        auto getCreatedVms = reinterpret_cast<GetCreatedVms>(
            dlsym(RTLD_DEFAULT, "JNI_GetCreatedJavaVMs"));
        if (getCreatedVms) {
            JavaVM* vm = nullptr;
            jsize count = 0;
            if (getCreatedVms(&vm, 1, &count) == JNI_OK && count > 0) gJavaVm = vm;
        }
    }
}

struct Color {
    uint8_t r;
    uint8_t g;
    uint8_t b;
};
constexpr Color kGreen{60, 230, 90};
constexpr Color kYellow{255, 210, 45};
constexpr Color kRed{255, 65, 65};

Color rate_color(float rate) {
    if (rate >= gRefreshRate * 0.90F) return kGreen;
    if (rate >= gRefreshRate * 0.75F) return kYellow;
    return kRed;
}

Color frame_color(double milliseconds) {
    const double greenLimit = 1000.0 / (static_cast<double>(gRefreshRate) * 0.90);
    const double yellowLimit = 1000.0 / (static_cast<double>(gRefreshRate) * 0.75);
    if (milliseconds <= greenLimit) return kGreen;
    if (milliseconds <= yellowLimit) return kYellow;
    return kRed;
}

uint8_t glyph_row(char c, uint8_t row) {
    static constexpr uint8_t blank[7] = {};
    static constexpr uint8_t digits[10][7] = {
        {14, 17, 19, 21, 25, 17, 14}, {4, 12, 4, 4, 4, 4, 14},
        {14, 17, 1, 2, 4, 8, 31}, {30, 1, 1, 14, 1, 1, 30},
        {2, 6, 10, 18, 31, 2, 2}, {31, 16, 16, 30, 1, 1, 30},
        {14, 16, 16, 30, 17, 17, 14}, {31, 1, 2, 4, 8, 8, 8},
        {14, 17, 17, 14, 17, 17, 14}, {14, 17, 17, 15, 1, 1, 14},
    };
    if (c >= '0' && c <= '9') return digits[c - '0'][row];
    switch (c) {
        case 'F': { static constexpr uint8_t v[7] = {31,16,16,30,16,16,16}; return v[row]; }
        case 'P': { static constexpr uint8_t v[7] = {30,17,17,30,16,16,16}; return v[row]; }
        case 'S': { static constexpr uint8_t v[7] = {15,16,16,14,1,1,30}; return v[row]; }
        case 'R': { static constexpr uint8_t v[7] = {30,17,17,30,20,18,17}; return v[row]; }
        case 'A': { static constexpr uint8_t v[7] = {14,17,17,31,17,17,17}; return v[row]; }
        case 'M': { static constexpr uint8_t v[7] = {17,27,21,21,17,17,17}; return v[row]; }
        case 'E': { static constexpr uint8_t v[7] = {31,16,16,30,16,16,31}; return v[row]; }
        case 'L': { static constexpr uint8_t v[7] = {16,16,16,16,16,16,31}; return v[row]; }
        case 'O': { static constexpr uint8_t v[7] = {14,17,17,17,17,17,14}; return v[row]; }
        case 'W': { static constexpr uint8_t v[7] = {17,17,17,21,21,21,10}; return v[row]; }
        case 'B': { static constexpr uint8_t v[7] = {30,17,17,30,17,17,30}; return v[row]; }
        case 'C': { static constexpr uint8_t v[7] = {14,17,16,16,16,17,14}; return v[row]; }
        case 'D': { static constexpr uint8_t v[7] = {28,18,17,17,17,18,28}; return v[row]; }
        case 'G': { static constexpr uint8_t v[7] = {14,17,16,23,17,17,15}; return v[row]; }
        case 'H': { static constexpr uint8_t v[7] = {17,17,17,31,17,17,17}; return v[row]; }
        case 'I': { static constexpr uint8_t v[7] = {14,4,4,4,4,4,14}; return v[row]; }
        case 'K': { static constexpr uint8_t v[7] = {17,18,20,24,20,18,17}; return v[row]; }
        case 'N': { static constexpr uint8_t v[7] = {17,25,25,21,19,19,17}; return v[row]; }
        case 'U': { static constexpr uint8_t v[7] = {17,17,17,17,17,17,14}; return v[row]; }
        case 'V': { static constexpr uint8_t v[7] = {17,17,17,17,17,10,4}; return v[row]; }
        case ':': { static constexpr uint8_t v[7] = {0,12,12,0,12,12,0}; return v[row]; }
        case 'J': { static constexpr uint8_t v[7] = {7,2,2,2,2,18,12}; return v[row]; }
        case 'Q': { static constexpr uint8_t v[7] = {14,17,17,17,21,18,13}; return v[row]; }
        case 'T': { static constexpr uint8_t v[7] = {31,4,4,4,4,4,4}; return v[row]; }
        case 'X': { static constexpr uint8_t v[7] = {17,17,10,4,10,17,17}; return v[row]; }
        case 'Y': { static constexpr uint8_t v[7] = {17,17,10,4,4,4,4}; return v[row]; }
        case 'Z': { static constexpr uint8_t v[7] = {31,1,2,4,8,16,31}; return v[row]; }
        case '%': { static constexpr uint8_t v[7] = {17,2,4,8,17,0,0}; return v[row]; }
        case '.': { static constexpr uint8_t v[7] = {0,0,0,0,0,12,12}; return v[row]; }
        case '-': { static constexpr uint8_t v[7] = {0,0,0,31,0,0,0}; return v[row]; }
        case '=': { static constexpr uint8_t v[7] = {0,0,31,0,31,0,0}; return v[row]; }
        case '_': { static constexpr uint8_t v[7] = {0,0,0,0,0,0,31}; return v[row]; }
        case ' ': return blank[row];
        default: return blank[row];
    }
}

void put_pixel(ANativeWindow_Buffer* buffer, int x, int y, Color color, uint8_t alpha) {
    if (x < 0 || y < 0 || x >= buffer->width || y >= buffer->height) return;
    auto* row = static_cast<uint32_t*>(buffer->bits) + y * buffer->stride;
    row[x] = (static_cast<uint32_t>(alpha) << 24) |
             (static_cast<uint32_t>(color.b) << 16) |
             (static_cast<uint32_t>(color.g) << 8) | color.r;
}

void draw_text(ANativeWindow_Buffer* buffer, int x, int y, const char* text, int scale, Color color) {
    for (const char* c = text; *c; ++c) {
        for (uint8_t row = 0; row < 7; ++row) {
            const uint8_t bits = glyph_row(*c, row);
            for (int col = 0; col < 5; ++col) {
                if ((bits & (1U << (4 - col))) == 0) continue;
                for (int dy = 0; dy < scale; ++dy)
                    for (int dx = 0; dx < scale; ++dx)
                        put_pixel(buffer, x + col * scale + dx, y + row * scale + dy, color, 255);
            }
        }
        x += 6 * scale;
    }
}

void toggle_from_actions() {
    bool grip = false;
    bool trigger = false;
    std::lock_guard<std::mutex> lock(gActionMutex);
    for (const auto& action : gActions) {
        grip |= action.button == Button::Grip && action.value >= 0.75F;
        trigger |= action.button == Button::Trigger && action.value >= 0.75F;
    }
    const bool combo = grip && trigger;
    if (combo && !gComboLatched) {
        gVisible.store(!gVisible.load(std::memory_order_relaxed), std::memory_order_relaxed);
        gPanelLastDrawNs = 0;
    }
    gComboLatched = combo;
}

void render_text_to_buffer(ANativeWindow_Buffer& buffer, bool detailed) {
    for (int y = 0; y < buffer.height; ++y) {
        auto* row = static_cast<uint32_t*>(buffer.bits) + y * buffer.stride;
        for (int x = 0; x < buffer.width; ++x) row[x] = 0xB9000000U;
    }
    const double averageMs = gFrameStats.average_ms();
    const double currentMs = gFrameStats.latest_ms();
    const double low = gFrameStats.one_percent_low();
    const float fps = averageMs > 0.0 ? static_cast<float>(1000.0 / averageMs) : 0.0F;
    char text[192];
    if (!detailed) {
        std::snprintf(text, sizeof(text), "FPS %.1F", fps);
        draw_text(&buffer, 30, 27, text, 6, rate_color(fps));
    } else {
        const char* graphics = "UNKNOWN";
        switch (gGraphicsApi.load(std::memory_order_relaxed)) {
            case GraphicsApi::OpenGLES: graphics = "OPENGL ES"; break;
            case GraphicsApi::Vulkan: graphics = "VULKAN"; break;
            case GraphicsApi::Unknown: break;
        }
        char error[160];
        copy_overlay_error(error, sizeof(error));
        for (char* c = error; *c; ++c) {
            if (*c >= 'a' && *c <= 'z') *c = static_cast<char>(*c - 'a' + 'A');
        }
        const int scale = 3;
        constexpr int left = 24;
        constexpr int rowGap = 35;
        draw_text(&buffer, left, 16, "UNIVERSAL LIB", scale, {255, 255, 255});
        std::snprintf(text, sizeof(text), "FPS %.1F", fps);
        draw_text(&buffer, left, 16 + rowGap, text, scale, rate_color(fps));
        std::snprintf(text, sizeof(text), "FRAME %.1FMS", currentMs);
        draw_text(&buffer, left, 16 + rowGap * 2, text, scale, frame_color(currentMs));
        std::snprintf(text, sizeof(text), "1%% LOW %.1F", low);
        draw_text(&buffer, left, 16 + rowGap * 3, text, scale,
                  rate_color(static_cast<float>(low)));
        std::snprintf(text, sizeof(text), "GRAPHICS: %s", graphics);
        draw_text(&buffer, left, 16 + rowGap * 4, text, scale, {220, 230, 255});
        std::snprintf(text, sizeof(text), "RENDERER: %s", gUseGles ? "GLES" : "SURFACE");
        draw_text(&buffer, left, 16 + rowGap * 5, text, scale, {220, 230, 255});
        std::snprintf(text, sizeof(text), "SESSION: %s",
                      session_state_name(gSessionState.load(std::memory_order_relaxed)));
        draw_text(&buffer, left, 16 + rowGap * 6, text, scale, {220, 230, 255});
        std::snprintf(text, sizeof(text), "FRAMES: %llu",
                      static_cast<unsigned long long>(gFrameCount.load(std::memory_order_relaxed)));
        draw_text(&buffer, left, 16 + rowGap * 7, text, scale, {220, 230, 255});
        std::snprintf(text, sizeof(text), "ERROR: %.24s", error);
        draw_text(&buffer, left, 16 + rowGap * 8, text, scale,
                  std::strcmp(error, "NONE") == 0 ? Color{180, 190, 200} : Color{255, 65, 65});
        if (std::strlen(error) > 24) {
            std::snprintf(text, sizeof(text), "%.31s", error + 24);
            draw_text(&buffer, left, 16 + rowGap * 9, text, scale, {255, 65, 65});
        }
    }
}

bool draw_surface(ANativeWindow* window, bool detailed, char* failure, size_t failureSize) {
    if (!window) {
        std::snprintf(failure, failureSize, "surface unavailable");
        return false;
    }
    ANativeWindow_Buffer buffer{};
    const int lockResult = ANativeWindow_lock(window, &buffer, nullptr);
    if (lockResult != 0) {
        std::snprintf(failure, failureSize, "surface lock failed (%d)", lockResult);
        return false;
    }
    if (buffer.format != WINDOW_FORMAT_RGBA_8888 && buffer.format != WINDOW_FORMAT_RGBX_8888) {
        const int postResult = ANativeWindow_unlockAndPost(window);
        std::snprintf(failure, failureSize, "unsupported pixel format (%d), surface post=%d",
                      buffer.format, postResult);
        return false;
    }
    render_text_to_buffer(buffer, detailed);
    const int postResult = ANativeWindow_unlockAndPost(window);
    if (postResult != 0) {
        std::snprintf(failure, failureSize, "surface post failed (%d)", postResult);
        return false;
    }
    return true;
}

GlesDrawResult draw_gles(GlesSurface& surface, bool detailed, char* failure, size_t failureSize) {
    ANativeWindow_Buffer buffer{};
    buffer.width = static_cast<int32_t>(surface.width);
    buffer.height = static_cast<int32_t>(surface.height);
    buffer.stride = buffer.width;
    buffer.format = WINDOW_FORMAT_RGBA_8888;
    buffer.bits = gPixels.data();
    render_text_to_buffer(buffer, detailed);
    return gGlesRenderer.upload(surface, gPixels.data(), failure, failureSize);
}

bool draw_overlay_if_due(char* failure, size_t failureSize) {
    if (!gCounterReady) return true;
    const uint64_t now = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
    const uint64_t updateInterval = static_cast<uint64_t>(gConfig.updateMs) * 1000000ULL;
    if (!gLastDrawNs || now - gLastDrawNs >= updateInterval) {
        float rate = 0.0F;
        if (gGetRefreshRate && XR_SUCCEEDED(gGetRefreshRate(gSession, &rate)) && rate > 0.0F)
            gRefreshRate = rate;
        GlesDrawResult result = GlesDrawResult::Drawn;
        if (gUseGles) result = draw_gles(gGlesCounter, false, failure, failureSize);
        else if (!draw_surface(gCounterWindow, false, failure, failureSize)) result = GlesDrawResult::Failed;
        if (result == GlesDrawResult::Failed) {
            gLastDrawNs = now;
            gCounterHasImage = false;
            char counterFailure[128];
            std::snprintf(counterFailure, sizeof(counterFailure), "%s", failure);
            std::snprintf(failure, failureSize, "FPS counter: %.120s", counterFailure);
            return false;
        }
        if (result == GlesDrawResult::Drawn) {
            gCounterHasImage = true;
            gLastDrawNs = now;
            if (first_frame_report(FirstDraw)) report("First overlay draw succeeded");
        }
    }
    if (gVisible.load(std::memory_order_relaxed) && gPanelReady &&
        (!gPanelLastDrawNs || now - gPanelLastDrawNs >= updateInterval)) {
        GlesDrawResult result = GlesDrawResult::Drawn;
        if (gUseGles) result = draw_gles(gGlesPanel, true, failure, failureSize);
        else if (!draw_surface(gPanelWindow, true, failure, failureSize)) result = GlesDrawResult::Failed;
        if (result == GlesDrawResult::Failed) {
            char panelFailure[160];
            std::snprintf(panelFailure, sizeof(panelFailure), "Status window: %.120s", failure);
            gPanelReady = false;
            gPanelHasImage = false;
            report("STOPPED: could not draw status window: %s", panelFailure);
            return true;
        }
        if (result == GlesDrawResult::Drawn) {
            gPanelHasImage = true;
            gPanelLastDrawNs = now;
        }
    }
    return true;
}

void load_instance_functions(XrInstance instance) {
    auto lookup = [instance](const char* name, PFN_xrVoidFunction* function) {
        const XrResult result = gOriginalGipa(instance, name, function);
        if (XR_FAILED(result)) LOGW("%s unavailable: %d", name, result);
        return XR_SUCCEEDED(result);
    };
    PFN_xrVoidFunction function = nullptr;
    gCreateAndroidSurfaceSwapchain = nullptr;
    gGetRefreshRate = nullptr;
    if (lookup("xrPathToString", &function)) gPathToString = reinterpret_cast<PFN_xrPathToString>(function);
    if (lookup("xrCreateReferenceSpace", &function))
        gCreateReferenceSpace = reinterpret_cast<PFN_xrCreateReferenceSpace>(function);
    if (lookup("xrDestroySpace", &function)) gDestroySpace = reinterpret_cast<PFN_xrDestroySpace>(function);
    if (lookup("xrDestroySwapchain", &function))
        gDestroySwapchain = reinterpret_cast<PFN_xrDestroySwapchain>(function);
    if (lookup("xrCreateSwapchainAndroidSurfaceKHR", &function))
        gCreateAndroidSurfaceSwapchain =
            reinterpret_cast<PFN_xrCreateSwapchainAndroidSurfaceKHR>(function);
    if (lookup("xrGetDisplayRefreshRateFB", &function))
        gGetRefreshRate = reinterpret_cast<GetRefreshRateFn>(function);
#define LOAD_GLES(field, name) \
    gGlesXr.field = nullptr; \
    if (lookup(#name, &function)) gGlesXr.field = reinterpret_cast<PFN_##name>(function)
    LOAD_GLES(formats, xrEnumerateSwapchainFormats);
    LOAD_GLES(create, xrCreateSwapchain);
    LOAD_GLES(destroy, xrDestroySwapchain);
    LOAD_GLES(images, xrEnumerateSwapchainImages);
    LOAD_GLES(acquire, xrAcquireSwapchainImage);
    LOAD_GLES(wait, xrWaitSwapchainImage);
    LOAD_GLES(release, xrReleaseSwapchainImage);
#undef LOAD_GLES
}

void destroy_overlay_resources() {
    gCounterReady = false;
    gPanelReady = false;
    gCounterHasImage = false;
    gPanelHasImage = false;
    if (gUseGles) {
        gGlesRenderer.destroy_surface(gGlesCounter);
        gGlesRenderer.destroy_surface(gGlesPanel);
        gGlesRenderer.destroy();
        gCounterSwapchain = XR_NULL_HANDLE;
        gPanelSwapchain = XR_NULL_HANDLE;
        gUseGles = false;
    }
    if (gCounterWindow) ANativeWindow_release(gCounterWindow);
    if (gPanelWindow) ANativeWindow_release(gPanelWindow);
    gCounterWindow = nullptr;
    gPanelWindow = nullptr;
    if (gCounterSwapchain != XR_NULL_HANDLE && gDestroySwapchain) {
        const XrResult result = gDestroySwapchain(gCounterSwapchain);
        if (XR_FAILED(result)) log_xr("xrDestroySwapchain(counter)", result);
    }
    if (gPanelSwapchain != XR_NULL_HANDLE && gDestroySwapchain) {
        const XrResult result = gDestroySwapchain(gPanelSwapchain);
        if (XR_FAILED(result)) log_xr("xrDestroySwapchain(status)", result);
    }
    gCounterSwapchain = XR_NULL_HANDLE;
    gPanelSwapchain = XR_NULL_HANDLE;
    if (gViewSpace != XR_NULL_HANDLE && gDestroySpace) {
        const XrResult result = gDestroySpace(gViewSpace);
        if (XR_FAILED(result)) log_xr("xrDestroySpace", result);
    }
    gViewSpace = XR_NULL_HANDLE;
}

bool create_surface_swapchain(XrSession session, uint32_t width, uint32_t height,
                              XrSwapchain* swapchain, ANativeWindow** window,
                              const char* label) {
    JNIEnv* env = nullptr;
    const jint envResult = gJavaVm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6);
    bool attached = false;
    if (envResult == JNI_EDETACHED) {
        attached = gJavaVm->AttachCurrentThread(&env, nullptr) == JNI_OK;
    }
    if (!env) {
        report("CANNOT RUN: could not attach to Java VM for %s surface", label);
        return false;
    }
    XrSwapchainCreateInfo swapchainInfo{};
    swapchainInfo.type = XR_TYPE_SWAPCHAIN_CREATE_INFO;
    swapchainInfo.usageFlags = XR_SWAPCHAIN_USAGE_SAMPLED_BIT;
    swapchainInfo.width = width;
    swapchainInfo.height = height;
    jobject surface = nullptr;
    XrResult result = gCreateAndroidSurfaceSwapchain(session, &swapchainInfo,
                                                     swapchain, &surface);
    if (XR_FAILED(result) || !surface) {
        if (XR_SUCCEEDED(result)) result = XR_ERROR_RUNTIME_FAILURE;
        report("CANNOT RUN: %s surface creation failed, XrResult=%d", label, result);
        if (*swapchain != XR_NULL_HANDLE && gDestroySwapchain) {
            const XrResult destroyResult = gDestroySwapchain(*swapchain);
            if (XR_FAILED(destroyResult)) log_xr("xrDestroySwapchain(surface setup)", destroyResult);
            *swapchain = XR_NULL_HANDLE;
        }
        if (attached) gJavaVm->DetachCurrentThread();
        return false;
    }
    // The runtime owns the returned reference, so it is not deleted here.
    *window = ANativeWindow_fromSurface(env, surface);
    if (attached) gJavaVm->DetachCurrentThread();
    const int geometry = *window
        ? ANativeWindow_setBuffersGeometry(*window, static_cast<int32_t>(width),
                                           static_cast<int32_t>(height), WINDOW_FORMAT_RGBA_8888)
        : 0;
    if (!*window || geometry != 0) {
        report("CANNOT RUN: could not configure %s Android surface (window=%s, result=%d)",
               label, *window ? "present" : "null", geometry);
        if (*window) {
            ANativeWindow_release(*window);
            *window = nullptr;
        }
        if (*swapchain != XR_NULL_HANDLE && gDestroySwapchain) {
            const XrResult destroyResult = gDestroySwapchain(*swapchain);
            if (XR_FAILED(destroyResult)) log_xr("xrDestroySwapchain(surface setup)", destroyResult);
        }
        *swapchain = XR_NULL_HANDLE;
        return false;
    }
    return true;
}

void create_overlay_resources(XrSession session) {
    load_config(data_dir(), gConfig);
    gVisible.store(gConfig.visible, std::memory_order_relaxed);
    if (!gCreateReferenceSpace) {
        report("CANNOT RUN: xrCreateReferenceSpace is missing");
        return;
    }
    const GraphicsApi api = gGraphicsApi.load(std::memory_order_relaxed);
    if (api == GraphicsApi::Vulkan)
        report("Vulkan sessions require the Android surface renderer; no Vulkan renderer is implemented");
    if (gConfig.renderer == Renderer::Vulkan) {
        report("CANNOT RUN: Vulkan binding renderer is not implemented");
        return;
    }
    if (gConfig.renderer == Renderer::Gles && api != GraphicsApi::OpenGLES) {
        report("CANNOT RUN: renderer=gles requires an OpenGL ES session");
        return;
    }
    char fallback[160] = {};
    const bool surfaceAvailable = gSurfaceExtensionEnabled.load() &&
                                  gCreateAndroidSurfaceSwapchain && gJavaVm;
    if (gConfig.renderer != Renderer::Gles && surfaceAvailable) {
        if (create_surface_swapchain(session, kCounterWidth, kCounterHeight,
                                     &gCounterSwapchain, &gCounterWindow, "counter")) {
            gCounterReady = true;
            gPanelReady = create_surface_swapchain(session, kPanelWidth, kPanelHeight,
                                                   &gPanelSwapchain, &gPanelWindow, "status");
            report("Renderer: Android surface");
        } else {
            std::snprintf(fallback, sizeof(fallback), "Android surface setup failed");
        }
    } else if (gConfig.renderer != Renderer::Gles) {
        std::snprintf(fallback, sizeof(fallback), "Android surface extension or Java VM unavailable");
    }
    if (!gCounterReady && api == GraphicsApi::OpenGLES &&
        gConfig.renderer != Renderer::Surface) {
        const bool ok = gGlesRenderer.init(session, gGlesBinding, gGlesXr, fallback, sizeof(fallback)) &&
            gGlesRenderer.create_surface(gGlesCounter, kCounterWidth, kCounterHeight,
                                         fallback, sizeof(fallback)) &&
            gGlesRenderer.create_surface(gGlesPanel, kPanelWidth, kPanelHeight,
                                         fallback, sizeof(fallback));
        if (ok) {
            gUseGles = true;
            gCounterSwapchain = gGlesCounter.swapchain;
            gPanelSwapchain = gGlesPanel.swapchain;
            gCounterReady = true;
            gPanelReady = true;
            report("Renderer: gles (shared context)");
        } else {
            gGlesRenderer.destroy_surface(gGlesCounter);
            gGlesRenderer.destroy_surface(gGlesPanel);
            gGlesRenderer.destroy();
            if (gConfig.renderer == Renderer::Gles) {
                report("CANNOT RUN: %s", fallback);
                return;
            }
        }
    }
    if (!gCounterReady) {
        report("CANNOT RUN: overlay renderer unavailable%s%s", fallback[0] ? "; " : "", fallback);
        return;
    }
    XrReferenceSpaceCreateInfo spaceInfo{};
    spaceInfo.type = XR_TYPE_REFERENCE_SPACE_CREATE_INFO;
    spaceInfo.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
    spaceInfo.poseInReferenceSpace.orientation.w = 1.0F;
    const XrResult result = gCreateReferenceSpace(session, &spaceInfo, &gViewSpace);
    if (XR_FAILED(result)) {
        report("CANNOT RUN: view space creation failed, XrResult=%d", result);
        destroy_overlay_resources();
        return;
    }
    report("Overlay swapchains and view space ready");
}

void capture_action_state(XrAction action, float value) {
    std::lock_guard<std::mutex> lock(gActionMutex);
    for (auto& slot : gActions) {
        if (slot.action == action) {
            slot.value = value;
            return;
        }
    }
}

void classify_binding(const XrActionSuggestedBinding& binding) {
    if (!gPathToString) return;
    char path[XR_MAX_PATH_LENGTH] = {};
    uint32_t length = 0;
    const XrResult result = gPathToString(gInstance, binding.binding, sizeof(path), &length, path);
    if (XR_FAILED(result)) {
        log_xr("xrPathToString(controller binding)", result);
        return;
    }
    const bool squeeze = std::strstr(path, "/user/hand/left/input/squeeze") == path;
    const bool trigger = std::strstr(path, "/user/hand/left/input/trigger") == path;
    if ((!squeeze && !trigger) || std::strstr(path, "/touch")) return;
    const Button button = squeeze ? Button::Grip : Button::Trigger;
    std::lock_guard<std::mutex> lock(gActionMutex);
    for (auto& slot : gActions) {
        if (slot.action == binding.action) {
            slot.button = button;
            return;
        }
    }
}

XrResult XRAPI_CALL hook_create_action(XrActionSet actionSet,
                                        const XrActionCreateInfo* createInfo,
                                        XrAction* action) {
    const XrResult result = gOriginalCreateAction(actionSet, createInfo, action);
    if (XR_FAILED(result)) log_xr("xrCreateAction", result);
    if (XR_SUCCEEDED(result) && action && *action != XR_NULL_HANDLE) {
        std::lock_guard<std::mutex> lock(gActionMutex);
        for (auto& slot : gActions) {
            if (slot.action == XR_NULL_HANDLE) {
                slot = {*action, Button::None, 0.0F};
                break;
            }
        }
    }
    return result;
}

XrResult XRAPI_CALL hook_destroy_action(XrAction action) {
    const XrResult result = gOriginalDestroyAction(action);
    if (XR_FAILED(result)) {
        log_xr("xrDestroyAction", result);
        return result;
    }
    std::lock_guard<std::mutex> lock(gActionMutex);
    for (auto& slot : gActions) {
        if (slot.action == action) {
            slot = {};
            break;
        }
    }
    return result;
}

XrResult XRAPI_CALL hook_suggest_bindings(
    XrInstance instance, const XrInteractionProfileSuggestedBinding* suggested) {
    const XrResult result = gOriginalSuggestBindings(instance, suggested);
    if (XR_FAILED(result)) log_xr("xrSuggestInteractionProfileBindings", result);
    if (XR_SUCCEEDED(result) && suggested && suggested->suggestedBindings) {
        for (uint32_t i = 0; i < suggested->countSuggestedBindings; ++i)
            classify_binding(suggested->suggestedBindings[i]);
    }
    return result;
}

bool is_left_or_any(XrPath subaction) {
    if (subaction == XR_NULL_PATH) return true;
    char path[XR_MAX_PATH_LENGTH] = {};
    uint32_t length = 0;
    return gPathToString &&
           XR_SUCCEEDED(gPathToString(gInstance, subaction, sizeof(path), &length, path)) &&
           std::strcmp(path, "/user/hand/left") == 0;
}

XrResult XRAPI_CALL hook_get_action_boolean(XrSession session,
                                             const XrActionStateGetInfo* getInfo,
                                             XrActionStateBoolean* state) {
    const XrResult result = gOriginalGetActionStateBoolean(session, getInfo, state);
    if (XR_SUCCEEDED(result) && getInfo && state && is_left_or_any(getInfo->subactionPath))
        capture_action_state(getInfo->action, state->isActive && state->currentState ? 1.0F : 0.0F);
    return result;
}

XrResult XRAPI_CALL hook_get_action_float(XrSession session,
                                           const XrActionStateGetInfo* getInfo,
                                           XrActionStateFloat* state) {
    const XrResult result = gOriginalGetActionStateFloat(session, getInfo, state);
    if (XR_SUCCEEDED(result) && getInfo && state && is_left_or_any(getInfo->subactionPath))
        capture_action_state(getInfo->action, state->isActive ? state->currentState : 0.0F);
    return result;
}

XrResult XRAPI_CALL hook_create_instance(const XrInstanceCreateInfo* createInfo,
                                          XrInstance* instance) {
    gInstanceSeen.store(true);
    if (!createInfo) return gOriginalCreateInstance(createInfo, instance);
    // Games rarely ask for our extensions, so add them; fall back if rejected.
    auto attempt = [&](bool withRefreshRate) {
        std::vector<const char*> names;
        if (createInfo->enabledExtensionCount > 0 && createInfo->enabledExtensionNames) {
            names.assign(createInfo->enabledExtensionNames,
                         createInfo->enabledExtensionNames + createInfo->enabledExtensionCount);
        }
        if (!has_extension(createInfo, kSurfaceExtension)) names.push_back(kSurfaceExtension);
        if (withRefreshRate && !has_extension(createInfo, "XR_FB_display_refresh_rate"))
            names.push_back("XR_FB_display_refresh_rate");
        XrInstanceCreateInfo copy = *createInfo;
        copy.enabledExtensionCount = static_cast<uint32_t>(names.size());
        copy.enabledExtensionNames = names.data();
        return gOriginalCreateInstance(&copy, instance);
    };
    XrResult result;
    bool surfaceEnabled = has_extension(createInfo, kSurfaceExtension);
    if (gConfig.renderer == Renderer::Gles || gConfig.renderer == Renderer::Vulkan) {
        result = gOriginalCreateInstance(createInfo, instance);
    } else {
        result = attempt(true);
        if (XR_FAILED(result)) result = attempt(false);
        surfaceEnabled = XR_SUCCEEDED(result) || surfaceEnabled;
        if (XR_FAILED(result)) result = gOriginalCreateInstance(createInfo, instance);
    }
    if (XR_FAILED(result)) {
        report("ERROR: game's xrCreateInstance failed, XrResult=%d", result);
        return result;
    }
    save_vm(createInfo);
    gInstance = *instance;
    gSurfaceExtensionEnabled.store(surfaceEnabled);
    load_instance_functions(*instance);
    report("OpenXR instance created");
    return result;
}

XrResult XRAPI_CALL hook_destroy_instance(XrInstance instance) {
    const XrResult result = gOriginalDestroyInstance(instance);
    if (XR_FAILED(result)) log_xr("xrDestroyInstance", result);
    // Destroying the instance also destroys its sessions, spaces and swapchains.
    if (XR_SUCCEEDED(result)) {
        if (gUseGles) {
            gGlesCounter = {};
            gGlesPanel = {};
            gGlesRenderer.destroy();
            gUseGles = false;
        }
        gCounterSwapchain = XR_NULL_HANDLE;
        gPanelSwapchain = XR_NULL_HANDLE;
        gViewSpace = XR_NULL_HANDLE;
        destroy_overlay_resources();
        gSession = XR_NULL_HANDLE;
        gInstance = XR_NULL_HANDLE;
    }
    {
        std::lock_guard<std::mutex> lock(gActionMutex);
        gActions.fill({});
        gComboLatched = false;
    }
    return result;
}

void set_graphics_api(const XrSessionCreateInfo* createInfo) {
    GraphicsApi api = GraphicsApi::Unknown;
    auto* node = createInfo ? reinterpret_cast<const XrBaseInStructure*>(createInfo->next) : nullptr;
    for (; node; node = node->next) {
        if (node->type == XR_TYPE_GRAPHICS_BINDING_OPENGL_ES_ANDROID_KHR) {
            api = GraphicsApi::OpenGLES;
            gGlesBinding = *reinterpret_cast<const XrGraphicsBindingOpenGLESAndroidKHR*>(node);
            gGlesBinding.next = nullptr;
        } else if (node->type == XR_TYPE_GRAPHICS_BINDING_VULKAN_KHR)
            api = GraphicsApi::Vulkan;
    }
    gGraphicsApi.store(api, std::memory_order_relaxed);
}

XrResult XRAPI_CALL hook_create_session(XrInstance instance,
                                         const XrSessionCreateInfo* createInfo,
                                         XrSession* session) {
    const XrResult result = gOriginalCreateSession(instance, createInfo, session);
    if (XR_FAILED(result)) {
        log_xr("xrCreateSession", result);
        return result;
    }
    gSessionState.store(XR_SESSION_STATE_UNKNOWN, std::memory_order_relaxed);
    report("OpenXR session created; initial state UNKNOWN");
    gSession.store(*session, std::memory_order_relaxed);
    gFrameStats.reset();
    gPreviousDisplayTime = 0;
    gLastDrawNs = 0;
    gPanelLastDrawNs = 0;
    gLayerLimitReported = false;
    gFirstFrameReported = false;
    gDrawFailureReported = false;
    set_graphics_api(createInfo);
    destroy_overlay_resources();
    create_overlay_resources(*session);
    if (gGetRefreshRate) {
        float rate = 0.0F;
        const XrResult rateResult = gGetRefreshRate(*session, &rate);
        if (XR_SUCCEEDED(rateResult) && std::isfinite(rate) && rate > 0.0F) gRefreshRate = rate;
        else if (XR_FAILED(rateResult)) log_xr("xrGetDisplayRefreshRateFB", rateResult);
    }
    return result;
}

XrResult XRAPI_CALL hook_destroy_session(XrSession session) {
    if (session == gSession) {
        destroy_overlay_resources();
        gSession = XR_NULL_HANDLE;
    }
    const XrResult result = gOriginalDestroySession(session);
    if (XR_FAILED(result)) log_xr("xrDestroySession", result);
    return result;
}

XrResult XRAPI_CALL hook_poll_event(XrInstance instance, XrEventDataBuffer* event) {
    const XrResult result = gOriginalPollEvent(instance, event);
    if (XR_FAILED(result) && first_frame_report(PollFailed)) log_xr("xrPollEvent", result);
    if (result == XR_SUCCESS && event && event->type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
        const auto* change = reinterpret_cast<const XrEventDataSessionStateChanged*>(event);
        if (change->session == gSession) {
            const XrSessionState previous = gSessionState.exchange(change->state);
            if (previous != change->state)
                report("OpenXR session state: %s (%d)", session_state_name(change->state),
                       static_cast<int>(change->state));
        }
    }
    return result;
}

XrResult XRAPI_CALL hook_end_frame(XrSession session, const XrFrameEndInfo* endInfo) {
    gFrameCount.fetch_add(1, std::memory_order_relaxed);
    if (first_frame_report(FirstCall)) report("First xrEndFrame call reached hook");
    if (!endInfo || !gOriginalEndFrame) {
        if (first_frame_report(InvalidArguments))
            report("ERROR: xrEndFrame hook has missing frame info or original function");
        return XR_ERROR_VALIDATION_FAILURE;
    }
    if (session != gSession) {
        if (first_frame_report(OtherSession)) report("xrEndFrame skipped: different session");
        return gOriginalEndFrame(session, endInfo);
    }
    const XrSessionState state = gSessionState.load(std::memory_order_relaxed);
    if (!can_draw_session(state)) {
        if (first_frame_report(HiddenSession))
            report("xrEndFrame skipped: session not visible (%s)", session_state_name(state));
        return gOriginalEndFrame(session, endInfo);
    }
    toggle_from_actions();
    if (endInfo->displayTime > 0 && gPreviousDisplayTime > 0 &&
        endInfo->displayTime > gPreviousDisplayTime) {
        const double milliseconds =
            static_cast<double>(endInfo->displayTime - gPreviousDisplayTime) / 1000000.0;
        gFrameStats.add(milliseconds);
    }
    gPreviousDisplayTime = endInfo->displayTime;
    char drawFailure[160] = {};
    if (!draw_overlay_if_due(drawFailure, sizeof(drawFailure))) {
        if (!gDrawFailureReported) {
            if (first_frame_report(DrawFailed))
                report("ERROR: overlay draw failed; retrying: %s", drawFailure);
            gDrawFailureReported = true;
        }
        return gOriginalEndFrame(session, endInfo);
    }
    if (gDrawFailureReported && gCounterHasImage) {
        LOGI("Overlay drawing recovered");
        gDrawFailureReported = false;
    }
    const bool panelVisible = gVisible.load(std::memory_order_relaxed) &&
                              gPanelReady && gPanelHasImage;
    const uint32_t addedLayers = (gCounterReady && gCounterHasImage ? 1U : 0U) +
                                 (panelVisible ? 1U : 0U);
    if (addedLayers == 0) {
        if (first_frame_report(NoLayers))
            report("xrEndFrame skipped: no overlay image ready");
        return gOriginalEndFrame(session, endInfo);
    }
    if (endInfo->layerCount > kMaxLayers - addedLayers) {
        if (!gLayerLimitReported && first_frame_report(LayerLimit)) {
            report("CANNOT RUN: frame has no room for overlay quad layers");
            gLayerLimitReported = true;
        }
        return gOriginalEndFrame(session, endInfo);
    }
    std::array<const XrCompositionLayerBaseHeader*, kMaxLayers> layers{};
    for (uint32_t i = 0; i < endInfo->layerCount; ++i) layers[i] = endInfo->layers[i];
    std::array<XrCompositionLayerQuad, 2> quads{};
    uint32_t layerIndex = endInfo->layerCount;
    auto prepareQuad = [&](XrCompositionLayerQuad& quad, XrSwapchain swapchain,
                           uint32_t width, uint32_t height, float x, float y,
                           float z, float quadWidth) {
        quad.type = XR_TYPE_COMPOSITION_LAYER_QUAD;
        quad.layerFlags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;
        quad.space = gViewSpace;
        quad.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
        quad.subImage.swapchain = swapchain;
        quad.subImage.imageRect.offset = {0, 0};
        quad.subImage.imageRect.extent = {static_cast<int32_t>(width),
                                          static_cast<int32_t>(height)};
        quad.pose.orientation.w = 1.0F;
        quad.pose.position = {x, y, z};
        quad.size.width = quadWidth;
        quad.size.height = quadWidth * static_cast<float>(height) / static_cast<float>(width);
    };
    if (gCounterReady && gCounterHasImage) {
        prepareQuad(quads[0], gCounterSwapchain, kCounterWidth, kCounterHeight,
                    0.40F, 0.32F, -1.2F, 0.20F);
        layers[layerIndex++] =
            reinterpret_cast<const XrCompositionLayerBaseHeader*>(&quads[0]);
    }
    if (panelVisible) {
        const uint32_t quadIndex = layerIndex - endInfo->layerCount;
        prepareQuad(quads[quadIndex], gPanelSwapchain, kPanelWidth, kPanelHeight,
                    (gConfig.x - 0.5F) * 0.9F, (gConfig.y - 0.5F) * 0.6F,
                    -1.35F, gConfig.widthMeters);
        layers[layerIndex++] =
            reinterpret_cast<const XrCompositionLayerBaseHeader*>(&quads[quadIndex]);
    }
    XrFrameEndInfo modified = *endInfo;
    modified.layerCount = layerIndex;
    modified.layers = layers.data();
    const XrResult result = gOriginalEndFrame(session, &modified);
    if (result == XR_ERROR_LAYER_LIMIT_EXCEEDED) {
        if (first_frame_report(RuntimeLimit))
            report("ERROR: runtime layer limit exceeded, XrResult=%d", result);
        // Too many layers in this frame only: drop ours and try again next frame.
        return gOriginalEndFrame(session, endInfo);
    }
    if (result == XR_ERROR_LAYER_INVALID || result == XR_ERROR_SWAPCHAIN_RECT_INVALID ||
        result == XR_ERROR_VALIDATION_FAILURE) {
        gCounterReady = false;
        gPanelReady = false;
        report("STOPPED: runtime rejected overlay layers, XrResult=%d", result);
        return gOriginalEndFrame(session, endInfo);
    }
    if (XR_FAILED(result)) {
        if (first_frame_report(EndFrameFailed)) log_xr("xrEndFrame", result);
    } else if (result != XR_SUCCESS) {
        if (first_frame_report(EndFrameStatus))
            report("xrEndFrame returned XrResult=%d; overlay submission is unconfirmed", result);
    } else if (!gFirstFrameReported) {
        LOGI("Overlay quad layers submitted successfully");
        report("Overlay quad layers submitted successfully; headset visibility is unverified");
        gFirstFrameReported = true;
    }
    return result;
}

XrResult XRAPI_CALL hook_gipa(XrInstance instance, const char* name,
                               PFN_xrVoidFunction* function) {
    if (!gOriginalGipa || !name || !function) return XR_ERROR_VALIDATION_FAILURE;
    const XrResult result = gOriginalGipa(instance, name, function);
    if (XR_FAILED(result) || !*function) return result;
#define WRAP_XR(symbol, hook, original) \
    if (std::strcmp(name, #symbol) == 0) { \
        if (*function != reinterpret_cast<PFN_xrVoidFunction>(hook) && !original) original = reinterpret_cast<PFN_##symbol>(*function); \
        *function = reinterpret_cast<PFN_xrVoidFunction>(hook); \
    }
    WRAP_XR(xrCreateInstance, hook_create_instance, gOriginalCreateInstance)
    WRAP_XR(xrDestroyInstance, hook_destroy_instance, gOriginalDestroyInstance)
    WRAP_XR(xrCreateSession, hook_create_session, gOriginalCreateSession)
    WRAP_XR(xrDestroySession, hook_destroy_session, gOriginalDestroySession)
    WRAP_XR(xrEndFrame, hook_end_frame, gOriginalEndFrame)
    WRAP_XR(xrPollEvent, hook_poll_event, gOriginalPollEvent)
    WRAP_XR(xrCreateAction, hook_create_action, gOriginalCreateAction)
    WRAP_XR(xrDestroyAction, hook_destroy_action, gOriginalDestroyAction)
    WRAP_XR(xrSuggestInteractionProfileBindings, hook_suggest_bindings,
            gOriginalSuggestBindings)
    WRAP_XR(xrGetActionStateBoolean, hook_get_action_boolean,
            gOriginalGetActionStateBoolean)
    WRAP_XR(xrGetActionStateFloat, hook_get_action_float, gOriginalGetActionStateFloat)
#undef WRAP_XR
    return result;
}

bool install_gipa_target(void* target) {
    std::lock_guard<std::mutex> lock(gGipaHookMutex);
    if (gGipaHooked.load(std::memory_order_acquire)) return true;
    if (!target) return false;
    const int status = DobbyHook(target, reinterpret_cast<void*>(hook_gipa),
                                 reinterpret_cast<void**>(&gOriginalGipa));
    if (status != 0) {
        report("CANNOT RUN: hooking OpenXR failed (%d)", status);
        return false;
    }
    gGipaHooked.store(true, std::memory_order_release);
    report("Hooked xrGetInstanceProcAddr");
    return true;
}

bool install_gipa_hook(void* handle) {
    void* target = handle ? dlsym(handle, "xrGetInstanceProcAddr")
                          : dlsym(RTLD_DEFAULT, "xrGetInstanceProcAddr");
    if (!install_gipa_target(target)) return false;

    bool expected = false;
    if (gCoreExportsHooked.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) {
        void* library = handle;
        if (!library) library = dlopen("libopenxr_loader.so", RTLD_NOW | RTLD_NOLOAD);
        if (!library) library = RTLD_DEFAULT;
        uint32_t hookedCount = 0;
        uint32_t foundCount = 0;
#define HOOK_CORE_EXPORT(symbol, hookFunction, originalFunction) \
        do { \
            void* target = dlsym(library, #symbol); \
            if (target) { \
                ++foundCount; \
                if (DobbyHook(target, reinterpret_cast<void*>(hookFunction), \
                              reinterpret_cast<void**>(&originalFunction)) == 0) { \
                    ++hookedCount; \
                } else { \
                    LOGW("Could not hook exported %s", #symbol); \
                } \
            } \
        } while (false)
        HOOK_CORE_EXPORT(xrCreateInstance, hook_create_instance, gOriginalCreateInstance);
        HOOK_CORE_EXPORT(xrDestroyInstance, hook_destroy_instance, gOriginalDestroyInstance);
        HOOK_CORE_EXPORT(xrCreateSession, hook_create_session, gOriginalCreateSession);
        HOOK_CORE_EXPORT(xrDestroySession, hook_destroy_session, gOriginalDestroySession);
        HOOK_CORE_EXPORT(xrEndFrame, hook_end_frame, gOriginalEndFrame);
        HOOK_CORE_EXPORT(xrPollEvent, hook_poll_event, gOriginalPollEvent);
        HOOK_CORE_EXPORT(xrCreateAction, hook_create_action, gOriginalCreateAction);
        HOOK_CORE_EXPORT(xrDestroyAction, hook_destroy_action, gOriginalDestroyAction);
        HOOK_CORE_EXPORT(xrSuggestInteractionProfileBindings, hook_suggest_bindings,
                         gOriginalSuggestBindings);
        HOOK_CORE_EXPORT(xrGetActionStateBoolean, hook_get_action_boolean,
                         gOriginalGetActionStateBoolean);
        HOOK_CORE_EXPORT(xrGetActionStateFloat, hook_get_action_float,
                         gOriginalGetActionStateFloat);
#undef HOOK_CORE_EXPORT
        report("OpenXR direct exports hooked: %u/%u", hookedCount, foundCount);
    }

    report("OpenXR hooks installed, waiting for the game to start");
    return true;
}

bool try_hook() {
    if (install_gipa_hook(nullptr)) return true;
    // Loading the game's own loader early lets us hook before the game uses it.
    void* loader = dlopen("libopenxr_loader.so", RTLD_NOW);
    return loader && install_gipa_hook(loader);
}

void* watch(void*) {
    bool hooked = try_hook();
    for (uint32_t i = 0; i < 3000 && !hooked; ++i) {
        usleep(100000);
        hooked = try_hook();
    }
    if (!hooked) {
        report("CANNOT RUN: no libopenxr_loader.so found; VrApi is not implemented");
        return nullptr;
    }
    sleep(60);
    if (!gInstanceSeen.load())
        report("CANNOT RUN (so far): game never called OpenXR through the hook. "
               "It may use VrApi, call OpenXR directly, or have started before this mod loaded");
    return nullptr;
}

}  // namespace

void start_openxr_hooks() {
    report("Universal LIB 1.1.0 loaded");
    report("Compatibility: VrApi is not implemented; Vulkan requires Android surface");
    load_config(data_dir(), gConfig);
    if (gConfig.backend == Backend::VrApi) {
        report("CANNOT RUN: VrApi backend is not implemented");
        return;
    }
    gOpenXrEnabled.store(true, std::memory_order_release);
    try_hook();
    pthread_t worker{};
    if (pthread_create(&worker, nullptr, watch, nullptr) == 0) pthread_detach(worker);
}

extern "C" __attribute__((visibility("default"))) void ulib_hook_gipa(void* target) {
    if (gOpenXrEnabled.load(std::memory_order_acquire)) install_gipa_target(target);
}

// The Frida loader resolves exports from the game's linker namespace, which
// dlsym() in this library cannot see.
extern "C" __attribute__((visibility("default"))) void ulib_hook_export(const char* name,
                                                                       void* target) {
    if (!gOpenXrEnabled.load(std::memory_order_acquire) || !name || !target) return;
    std::lock_guard<std::mutex> lock(gGipaHookMutex);
#define HOOK_NAMED(symbol, hook, original) \
    if (std::strcmp(name, #symbol) == 0) { \
        if (original) return; \
        if (DobbyHook(target, reinterpret_cast<void*>(hook), \
                      reinterpret_cast<void**>(&original)) == 0) \
            report("Hooked export %s", name); \
        else \
            report("ERROR: could not hook exported %s", name); \
        return; \
    }
    HOOK_NAMED(xrCreateInstance, hook_create_instance, gOriginalCreateInstance)
    HOOK_NAMED(xrDestroyInstance, hook_destroy_instance, gOriginalDestroyInstance)
    HOOK_NAMED(xrCreateSession, hook_create_session, gOriginalCreateSession)
    HOOK_NAMED(xrDestroySession, hook_destroy_session, gOriginalDestroySession)
    HOOK_NAMED(xrEndFrame, hook_end_frame, gOriginalEndFrame)
    HOOK_NAMED(xrPollEvent, hook_poll_event, gOriginalPollEvent)
    HOOK_NAMED(xrCreateAction, hook_create_action, gOriginalCreateAction)
    HOOK_NAMED(xrDestroyAction, hook_destroy_action, gOriginalDestroyAction)
    HOOK_NAMED(xrSuggestInteractionProfileBindings, hook_suggest_bindings, gOriginalSuggestBindings)
    HOOK_NAMED(xrGetActionStateBoolean, hook_get_action_boolean, gOriginalGetActionStateBoolean)
    HOOK_NAMED(xrGetActionStateFloat, hook_get_action_float, gOriginalGetActionStateFloat)
#undef HOOK_NAMED
}
