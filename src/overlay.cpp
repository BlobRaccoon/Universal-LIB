#include <android/log.h>
#include <android/native_window.h>
#include <android/native_window_jni.h>
#include <dobby.h>
#include <dlfcn.h>
#include <jni.h>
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
#include <fstream>
#include <mutex>

namespace {

constexpr char kLogTag[] = "UniversalLIB";
constexpr char kSurfaceExtension[] = "XR_KHR_android_surface_swapchain";
constexpr XrResult kExtensionUnavailable = XR_ERROR_EXTENSION_NOT_PRESENT;
constexpr uint32_t kHistorySize = 120;
constexpr size_t kMaxLayers = 64;

#define LOGI(...) __android_log_print(ANDROID_LOG_INFO, kLogTag, __VA_ARGS__)
#define LOGW(...) __android_log_print(ANDROID_LOG_WARN, kLogTag, __VA_ARGS__)
#define LOGE(...) __android_log_print(ANDROID_LOG_ERROR, kLogTag, __VA_ARGS__)

void log_xr(const char* operation, XrResult result) {
    LOGE("%s failed: XrResult=%d", operation, static_cast<int>(result));
}

struct Config {
    float x = 0.78F;
    float y = 0.91F;
    float widthMeters = 0.44F;
    uint32_t updateMs = 250;
    bool visible = true;
};

enum class Button : uint8_t { None, Grip, Trigger };
struct ActionSlot {
    XrAction action = XR_NULL_HANDLE;
    Button button = Button::None;
    float value = 0.0F;
};

Config gConfig;
std::atomic<bool> gVisible{true};
std::atomic<bool> gSurfaceExtensionEnabled{false};
std::atomic<bool> gGipaHooked{false};
std::atomic<bool> gDlopenHooked{false};
std::mutex gActionMutex;
std::array<ActionSlot, 128> gActions{};
bool gComboLatched = false;
JavaVM* gJavaVm = nullptr;
jobject gActivity = nullptr;
char gConfigPath[512] = {};
XrInstance gInstance = XR_NULL_HANDLE;
XrSession gSession = XR_NULL_HANDLE;
XrSwapchain gOverlaySwapchain = XR_NULL_HANDLE;
XrSpace gViewSpace = XR_NULL_HANDLE;
ANativeWindow* gWindow = nullptr;
uint32_t gSurfaceWidth = 512;
uint32_t gSurfaceHeight = 160;
float gRefreshRate = 90.0F;
XrTime gPreviousDisplayTime = 0;
std::array<double, kHistorySize> gFrameTimes{};
uint32_t gFrameCount = 0;
uint32_t gFrameCursor = 0;
uint64_t gLastDrawNs = 0;
bool gOverlayReady = false;

PFN_xrGetInstanceProcAddr gOriginalGipa = nullptr;
PFN_xrCreateInstance gOriginalCreateInstance = nullptr;
PFN_xrDestroyInstance gOriginalDestroyInstance = nullptr;
PFN_xrCreateSession gOriginalCreateSession = nullptr;
PFN_xrDestroySession gOriginalDestroySession = nullptr;
PFN_xrEndFrame gOriginalEndFrame = nullptr;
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
using DlopenFn = void* (*)(const char*, int);
DlopenFn gOriginalDlopen = nullptr;

XrResult XRAPI_CALL hook_gipa(XrInstance, const char*, PFN_xrVoidFunction*);
XrResult XRAPI_CALL hook_create_instance(const XrInstanceCreateInfo*, XrInstance*);
XrResult XRAPI_CALL hook_destroy_instance(XrInstance);
XrResult XRAPI_CALL hook_create_session(XrInstance, const XrSessionCreateInfo*, XrSession*);
XrResult XRAPI_CALL hook_destroy_session(XrSession);
XrResult XRAPI_CALL hook_end_frame(XrSession, const XrFrameEndInfo*);
XrResult XRAPI_CALL hook_create_action(XrActionSet, const XrActionCreateInfo*, XrAction*);
XrResult XRAPI_CALL hook_destroy_action(XrAction);
XrResult XRAPI_CALL hook_suggest_bindings(XrInstance, const XrInteractionProfileSuggestedBinding*);
XrResult XRAPI_CALL hook_get_action_boolean(XrSession, const XrActionStateGetInfo*,
                                             XrActionStateBoolean*);
XrResult XRAPI_CALL hook_get_action_float(XrSession, const XrActionStateGetInfo*,
                                           XrActionStateFloat*);

void install_export_hook(void* handle, const char* name, void* replacement, void** original) {
    void* target = dlsym(handle, name);
    if (!target) return;
    const int status = DobbyHook(target, replacement, original);
    if (status != 0) LOGE("DobbyHook(%s) failed: %d", name, status);
}

void install_openxr_export_hooks(void* handle) {
    install_export_hook(handle, "xrCreateInstance",
                        reinterpret_cast<void*>(hook_create_instance),
                        reinterpret_cast<void**>(&gOriginalCreateInstance));
    install_export_hook(handle, "xrDestroyInstance",
                        reinterpret_cast<void*>(hook_destroy_instance),
                        reinterpret_cast<void**>(&gOriginalDestroyInstance));
    install_export_hook(handle, "xrCreateSession",
                        reinterpret_cast<void*>(hook_create_session),
                        reinterpret_cast<void**>(&gOriginalCreateSession));
    install_export_hook(handle, "xrDestroySession",
                        reinterpret_cast<void*>(hook_destroy_session),
                        reinterpret_cast<void**>(&gOriginalDestroySession));
    install_export_hook(handle, "xrEndFrame", reinterpret_cast<void*>(hook_end_frame),
                        reinterpret_cast<void**>(&gOriginalEndFrame));
    install_export_hook(handle, "xrCreateAction", reinterpret_cast<void*>(hook_create_action),
                        reinterpret_cast<void**>(&gOriginalCreateAction));
    install_export_hook(handle, "xrDestroyAction", reinterpret_cast<void*>(hook_destroy_action),
                        reinterpret_cast<void**>(&gOriginalDestroyAction));
    install_export_hook(handle, "xrSuggestInteractionProfileBindings",
                        reinterpret_cast<void*>(hook_suggest_bindings),
                        reinterpret_cast<void**>(&gOriginalSuggestBindings));
    install_export_hook(handle, "xrGetActionStateBoolean",
                        reinterpret_cast<void*>(hook_get_action_boolean),
                        reinterpret_cast<void**>(&gOriginalGetActionStateBoolean));
    install_export_hook(handle, "xrGetActionStateFloat",
                        reinterpret_cast<void*>(hook_get_action_float),
                        reinterpret_cast<void**>(&gOriginalGetActionStateFloat));
}

bool has_extension(const XrInstanceCreateInfo* info, const char* extension) {
    if (!info) return false;
    for (uint32_t i = 0; i < info->enabledExtensionCount; ++i) {
        if (std::strcmp(info->enabledExtensionNames[i], extension) == 0) return true;
    }
    return false;
}

JNIEnv* current_env(bool attach) {
    if (!gJavaVm) return nullptr;
    JNIEnv* env = nullptr;
    const jint status = gJavaVm->GetEnv(reinterpret_cast<void**>(&env), JNI_VERSION_1_6);
    if (status == JNI_OK) return env;
    if (!attach || status != JNI_EDETACHED) return nullptr;
    if (gJavaVm->AttachCurrentThread(&env, nullptr) != JNI_OK) return nullptr;
    return env;
}

void set_config_path_from_activity() {
    JNIEnv* env = current_env(false);
    if (!env || !gActivity) return;
    jclass activityClass = env->GetObjectClass(gActivity);
    if (!activityClass) return;
    jmethodID getExternalFilesDir =
        env->GetMethodID(activityClass, "getExternalFilesDir", "(Ljava/lang/String;)Ljava/io/File;");
    if (!getExternalFilesDir) {
        env->ExceptionClear();
        env->DeleteLocalRef(activityClass);
        return;
    }
    jobject file = env->CallObjectMethod(gActivity, getExternalFilesDir, nullptr);
    if (env->ExceptionCheck()) {
        env->ExceptionClear();
        file = nullptr;
    }
    if (file) {
        jclass fileClass = env->GetObjectClass(file);
        jmethodID getAbsolutePath = env->GetMethodID(fileClass, "getAbsolutePath", "()Ljava/lang/String;");
        if (getAbsolutePath) {
            auto path = static_cast<jstring>(env->CallObjectMethod(file, getAbsolutePath));
            if (!env->ExceptionCheck() && path) {
                const char* utf = env->GetStringUTFChars(path, nullptr);
                if (utf) {
                    std::snprintf(gConfigPath, sizeof(gConfigPath), "%s/universal-lib.ini", utf);
                    env->ReleaseStringUTFChars(path, utf);
                }
                env->DeleteLocalRef(path);
            } else {
                env->ExceptionClear();
            }
        } else {
            env->ExceptionClear();
        }
        env->DeleteLocalRef(fileClass);
        env->DeleteLocalRef(file);
    }
    env->DeleteLocalRef(activityClass);
}

void load_config() {
    if (gConfigPath[0] == '\0') {
        std::snprintf(gConfigPath, sizeof(gConfigPath), "%s",
                      "/sdcard/Universal-LIB/universal-lib.ini");
    }
    std::ifstream input(gConfigPath);
    if (!input) {
        std::ofstream output(gConfigPath);
        if (output) {
            output << "x=0.78\ny=0.91\nwidth_m=0.44\nupdate_ms=250\nvisible=1\n";
        } else {
            LOGW("Could not create config file at %s", gConfigPath);
        }
        gVisible.store(gConfig.visible, std::memory_order_relaxed);
        return;
    }
    char line[256];
    while (input.getline(line, sizeof(line))) {
        char* equals = std::strchr(line, '=');
        if (!equals) continue;
        *equals++ = '\0';
        if (std::strcmp(line, "x") == 0) gConfig.x = std::strtof(equals, nullptr);
        else if (std::strcmp(line, "y") == 0) gConfig.y = std::strtof(equals, nullptr);
        else if (std::strcmp(line, "width_m") == 0) gConfig.widthMeters = std::strtof(equals, nullptr);
        else if (std::strcmp(line, "update_ms") == 0) {
            const long value = std::strtol(equals, nullptr, 10);
            gConfig.updateMs = static_cast<uint32_t>(std::clamp(value, 16L, 5000L));
        } else if (std::strcmp(line, "visible") == 0) {
            gConfig.visible = std::strtol(equals, nullptr, 10) != 0;
        }
    }
    gConfig.x = std::clamp(gConfig.x, 0.0F, 1.0F);
    gConfig.y = std::clamp(gConfig.y, 0.0F, 1.0F);
    gConfig.widthMeters = std::clamp(gConfig.widthMeters, 0.1F, 1.5F);
    gVisible.store(gConfig.visible, std::memory_order_relaxed);
}

void save_activity_from_create_info(const XrInstanceCreateInfo* info) {
    if (!info) return;
    const auto* node = reinterpret_cast<const XrBaseInStructure*>(info->next);
    while (node) {
        if (node->type == XR_TYPE_INSTANCE_CREATE_INFO_ANDROID_KHR) {
            const auto* androidInfo = reinterpret_cast<const XrInstanceCreateInfoAndroidKHR*>(node);
            gJavaVm = static_cast<JavaVM*>(androidInfo->applicationVM);
            JNIEnv* env = current_env(false);
            if (env && androidInfo->applicationActivity) {
                if (gActivity) env->DeleteGlobalRef(gActivity);
                gActivity = env->NewGlobalRef(
                    reinterpret_cast<jobject>(androidInfo->applicationActivity));
                set_config_path_from_activity();
            }
            return;
        }
        node = node->next;
    }
}

struct Color {
    uint8_t r;
    uint8_t g;
    uint8_t b;
};
constexpr Color kWhite{255, 255, 255};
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
        case '%': { static constexpr uint8_t v[7] = {17,2,4,8,17,0,0}; return v[row]; }
        case '.': { static constexpr uint8_t v[7] = {0,0,0,0,0,12,12}; return v[row]; }
        case '-': { static constexpr uint8_t v[7] = {0,0,0,31,0,0,0}; return v[row]; }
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

double average_frame_ms() {
    if (gFrameCount == 0) return 0.0;
    double sum = 0.0;
    for (uint32_t i = 0; i < gFrameCount; ++i) sum += gFrameTimes[i];
    return sum / gFrameCount;
}

double latest_frame_ms() {
    if (gFrameCount == 0) return 0.0;
    return gFrameTimes[(gFrameCursor + kHistorySize - 1) % kHistorySize];
}

double one_percent_low() {
    if (gFrameCount == 0) return 0.0;
    double slowestMs = 0.0;
    for (uint32_t i = 0; i < gFrameCount; ++i)
        slowestMs = std::max(slowestMs, gFrameTimes[i]);
    return slowestMs > 0.0 ? 1000.0 / slowestMs : 0.0;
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
    }
    gComboLatched = combo;
}

bool draw_overlay_if_due() {
    if (!gOverlayReady || !gWindow || !gVisible.load(std::memory_order_relaxed)) return true;
    const uint64_t now = static_cast<uint64_t>(std::chrono::duration_cast<std::chrono::nanoseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count());
    if (gLastDrawNs && now - gLastDrawNs < static_cast<uint64_t>(gConfig.updateMs) * 1000000ULL)
        return true;
    gLastDrawNs = now;

    ANativeWindow_Buffer buffer{};
    const int lockResult = ANativeWindow_lock(gWindow, &buffer, nullptr);
    if (lockResult != 0) {
        LOGE("ANativeWindow_lock failed: %d", lockResult);
        return false;
    }
    if (buffer.format != WINDOW_FORMAT_RGBA_8888 && buffer.format != WINDOW_FORMAT_RGBX_8888) {
        ANativeWindow_unlockAndPost(gWindow);
        LOGE("Unsupported Surface buffer format: %d", buffer.format);
        return false;
    }
    for (int y = 0; y < buffer.height; ++y) {
        auto* row = static_cast<uint32_t*>(buffer.bits) + y * buffer.stride;
        for (int x = 0; x < buffer.width; ++x) row[x] = 0xB9000000U;
    }
    char text[48];
    const double averageMs = average_frame_ms();
    const double currentMs = latest_frame_ms();
    const double low = one_percent_low();
    const float fps = averageMs > 0.0 ? static_cast<float>(1000.0 / averageMs) : 0.0F;
    const int scale = std::max(1, buffer.width / 180);
    const int left = 14;
    const int top = std::max(8, (buffer.height - 21 * scale) / 2);
    std::snprintf(text, sizeof(text), "FPS %.1f", fps);
    draw_text(&buffer, left, top, text, scale, rate_color(fps));
    std::snprintf(text, sizeof(text), "FRAME %.1FMS", currentMs);
    draw_text(&buffer, left, top + 8 * scale, text, scale, frame_color(currentMs));
    std::snprintf(text, sizeof(text), "1%% LOW %.1F", low);
    draw_text(&buffer, left, top + 16 * scale, text, scale, rate_color(static_cast<float>(low)));
    const int postResult = ANativeWindow_unlockAndPost(gWindow);
    if (postResult != 0) {
        LOGE("ANativeWindow_unlockAndPost failed: %d", postResult);
        return false;
    }
    return true;
}

void load_instance_functions(XrInstance instance) {
    auto lookup = [instance](const char* name, PFN_xrVoidFunction* function) {
        const XrResult result = gOriginalGipa(instance, name, function);
        if (XR_FAILED(result)) log_xr(name, result);
        return XR_SUCCEEDED(result);
    };
    PFN_xrVoidFunction function = nullptr;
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
}

void destroy_overlay_resources() {
    gOverlayReady = false;
    if (gWindow) {
        ANativeWindow_release(gWindow);
        gWindow = nullptr;
    }
    if (gViewSpace != XR_NULL_HANDLE && gDestroySpace) {
        const XrResult result = gDestroySpace(gViewSpace);
        if (XR_FAILED(result)) log_xr("xrDestroySpace", result);
    }
    gViewSpace = XR_NULL_HANDLE;
    if (gOverlaySwapchain != XR_NULL_HANDLE && gDestroySwapchain) {
        const XrResult result = gDestroySwapchain(gOverlaySwapchain);
        if (XR_FAILED(result)) log_xr("xrDestroySwapchain", result);
    }
    gOverlaySwapchain = XR_NULL_HANDLE;
}

void create_overlay_resources(XrSession session) {
    if (!gSurfaceExtensionEnabled.load(std::memory_order_relaxed)) {
        log_xr("XR_KHR_android_surface_swapchain not enabled", kExtensionUnavailable);
        return;
    }
    if (!gCreateAndroidSurfaceSwapchain || !gCreateReferenceSpace) {
        log_xr("xrCreateSwapchainAndroidSurfaceKHR unavailable", kExtensionUnavailable);
        return;
    }
    if (!gJavaVm || !gActivity) {
        log_xr("Android VM/activity unavailable for surface", XR_ERROR_INITIALIZATION_FAILED);
        return;
    }
    XrSwapchainCreateInfo swapchainInfo{};
    swapchainInfo.type = XR_TYPE_SWAPCHAIN_CREATE_INFO;
    swapchainInfo.usageFlags = XR_SWAPCHAIN_USAGE_COLOR_ATTACHMENT_BIT;
    swapchainInfo.format = WINDOW_FORMAT_RGBA_8888;
    swapchainInfo.sampleCount = 1;
    swapchainInfo.width = gSurfaceWidth;
    swapchainInfo.height = gSurfaceHeight;
    swapchainInfo.faceCount = 1;
    swapchainInfo.arraySize = 1;
    swapchainInfo.mipCount = 1;
    jobject surface = nullptr;
    XrResult result = gCreateAndroidSurfaceSwapchain(session, &swapchainInfo,
                                                      &gOverlaySwapchain, &surface);
    if (XR_FAILED(result) || !surface) {
        if (XR_SUCCEEDED(result)) result = XR_ERROR_RUNTIME_FAILURE;
        log_xr("xrCreateSwapchainAndroidSurfaceKHR", result);
        return;
    }
    JNIEnv* env = current_env(true);
    if (env) {
        gWindow = ANativeWindow_fromSurface(env, surface);
        env->DeleteLocalRef(surface);
    }
    if (!gWindow) {
        log_xr("ANativeWindow_fromSurface", XR_ERROR_RUNTIME_FAILURE);
        if (gDestroySwapchain) gDestroySwapchain(gOverlaySwapchain);
        gOverlaySwapchain = XR_NULL_HANDLE;
        return;
    }
    const int geometry = ANativeWindow_setBuffersGeometry(
        gWindow, static_cast<int32_t>(gSurfaceWidth), static_cast<int32_t>(gSurfaceHeight),
        WINDOW_FORMAT_RGBA_8888);
    if (geometry != 0) {
        LOGE("ANativeWindow_setBuffersGeometry failed: %d", geometry);
        destroy_overlay_resources();
        return;
    }
    XrReferenceSpaceCreateInfo spaceInfo{};
    spaceInfo.type = XR_TYPE_REFERENCE_SPACE_CREATE_INFO;
    spaceInfo.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
    spaceInfo.poseInReferenceSpace.orientation.w = 1.0F;
    result = gCreateReferenceSpace(session, &spaceInfo, &gViewSpace);
    if (XR_FAILED(result)) {
        log_xr("xrCreateReferenceSpace(VIEW)", result);
        destroy_overlay_resources();
        return;
    }
    gOverlayReady = true;
    load_config();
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
    if (std::strncmp(path, "/user/hand/left/input/grip/", 27) != 0 &&
        std::strncmp(path, "/user/hand/left/input/trigger/", 30) != 0) return;
    const Button button = std::strncmp(path, "/user/hand/left/input/grip/", 27) == 0
                              ? Button::Grip : Button::Trigger;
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

XrResult XRAPI_CALL hook_get_action_boolean(XrSession session,
                                             const XrActionStateGetInfo* getInfo,
                                             XrActionStateBoolean* state) {
    const XrResult result = gOriginalGetActionStateBoolean(session, getInfo, state);
    if (XR_FAILED(result)) log_xr("xrGetActionStateBoolean", result);
    if (XR_SUCCEEDED(result) && getInfo && state)
        capture_action_state(getInfo->action, state->isActive && state->currentState ? 1.0F : 0.0F);
    return result;
}

XrResult XRAPI_CALL hook_get_action_float(XrSession session,
                                           const XrActionStateGetInfo* getInfo,
                                           XrActionStateFloat* state) {
    const XrResult result = gOriginalGetActionStateFloat(session, getInfo, state);
    if (XR_FAILED(result)) log_xr("xrGetActionStateFloat", result);
    if (XR_SUCCEEDED(result) && getInfo && state)
        capture_action_state(getInfo->action, state->isActive ? state->currentState : 0.0F);
    return result;
}

XrResult XRAPI_CALL hook_create_instance(const XrInstanceCreateInfo* createInfo,
                                          XrInstance* instance) {
    const bool surfaceEnabled = has_extension(createInfo, kSurfaceExtension);
    const XrResult result = gOriginalCreateInstance(createInfo, instance);
    if (XR_FAILED(result)) {
        log_xr("xrCreateInstance", result);
        return result;
    }
    save_activity_from_create_info(createInfo);
    gInstance = *instance;
    gSurfaceExtensionEnabled.store(surfaceEnabled, std::memory_order_relaxed);
    load_instance_functions(*instance);
    if (!surfaceEnabled) log_xr("XR_KHR_android_surface_swapchain not enabled", kExtensionUnavailable);
    return result;
}

XrResult XRAPI_CALL hook_destroy_instance(XrInstance instance) {
    const XrResult result = gOriginalDestroyInstance(instance);
    if (XR_FAILED(result)) log_xr("xrDestroyInstance", result);
    if (gActivity) {
        JNIEnv* env = current_env(false);
        if (env) env->DeleteGlobalRef(gActivity);
        gActivity = nullptr;
    }
    gJavaVm = nullptr;
    gInstance = XR_NULL_HANDLE;
    {
        std::lock_guard<std::mutex> lock(gActionMutex);
        gActions.fill({});
        gComboLatched = false;
    }
    return result;
}

XrResult XRAPI_CALL hook_create_session(XrInstance instance,
                                         const XrSessionCreateInfo* createInfo,
                                         XrSession* session) {
    const XrResult result = gOriginalCreateSession(instance, createInfo, session);
    if (XR_FAILED(result)) {
        log_xr("xrCreateSession", result);
        return result;
    }
    gSession = *session;
    gFrameCount = 0;
    gFrameCursor = 0;
    gPreviousDisplayTime = 0;
    gLastDrawNs = 0;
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
    destroy_overlay_resources();
    gSession = XR_NULL_HANDLE;
    const XrResult result = gOriginalDestroySession(session);
    if (XR_FAILED(result)) log_xr("xrDestroySession", result);
    return result;
}

XrResult XRAPI_CALL hook_end_frame(XrSession session, const XrFrameEndInfo* endInfo) {
    if (!endInfo || !gOriginalEndFrame) return XR_ERROR_VALIDATION_FAILURE;
    toggle_from_actions();
    if (endInfo->displayTime > 0 && gPreviousDisplayTime > 0 &&
        endInfo->displayTime > gPreviousDisplayTime) {
        const double milliseconds =
            static_cast<double>(endInfo->displayTime - gPreviousDisplayTime) / 1000000.0;
        gFrameTimes[gFrameCursor] = milliseconds;
        gFrameCursor = (gFrameCursor + 1) % kHistorySize;
        gFrameCount = std::min(gFrameCount + 1, kHistorySize);
    }
    gPreviousDisplayTime = endInfo->displayTime;
    const bool renderSucceeded = draw_overlay_if_due();

    if (!renderSucceeded) gOverlayReady = false;
    if (!gOverlayReady || !gVisible.load(std::memory_order_relaxed) ||
        endInfo->layerCount >= kMaxLayers) {
        const XrResult result = gOriginalEndFrame(session, endInfo);
        if (XR_FAILED(result)) log_xr("xrEndFrame", result);
        return result;
    }
    std::array<const XrCompositionLayerBaseHeader*, kMaxLayers> layers{};
    for (uint32_t i = 0; i < endInfo->layerCount; ++i) layers[i] = endInfo->layers[i];
    XrCompositionLayerQuad quad{};
    quad.type = XR_TYPE_COMPOSITION_LAYER_QUAD;
    quad.layerFlags = XR_COMPOSITION_LAYER_BLEND_TEXTURE_SOURCE_ALPHA_BIT;
    quad.space = gViewSpace;
    quad.eyeVisibility = XR_EYE_VISIBILITY_BOTH;
    quad.subImage.swapchain = gOverlaySwapchain;
    quad.subImage.imageRect.offset = {0, 0};
    quad.subImage.imageRect.extent = {static_cast<int32_t>(gSurfaceWidth),
                                      static_cast<int32_t>(gSurfaceHeight)};
    quad.subImage.imageArrayIndex = 0;
    quad.pose.orientation.w = 1.0F;
    quad.pose.position.x = (gConfig.x - 0.5F) * 1.5F;
    quad.pose.position.y = (gConfig.y - 0.5F) * 1.0F;
    quad.pose.position.z = -1.2F;
    quad.size.width = gConfig.widthMeters;
    quad.size.height = gConfig.widthMeters *
                       static_cast<float>(gSurfaceHeight) / static_cast<float>(gSurfaceWidth);
    layers[endInfo->layerCount] =
        reinterpret_cast<const XrCompositionLayerBaseHeader*>(&quad);
    XrFrameEndInfo modified = *endInfo;
    modified.layerCount = endInfo->layerCount + 1;
    modified.layers = layers.data();
    const XrResult result = gOriginalEndFrame(session, &modified);
    if (XR_FAILED(result)) log_xr("xrEndFrame", result);
    return result;
}

XrResult XRAPI_CALL hook_gipa(XrInstance instance, const char* name,
                               PFN_xrVoidFunction* function) {
    if (!gOriginalGipa || !name || !function) return XR_ERROR_VALIDATION_FAILURE;
    const XrResult result = gOriginalGipa(instance, name, function);
    if (XR_FAILED(result) || !*function) return result;
#define WRAP_XR(symbol, hook, original) \
    if (std::strcmp(name, #symbol) == 0) { \
        if (!original) original = reinterpret_cast<PFN_##symbol>(*function); \
        *function = reinterpret_cast<PFN_xrVoidFunction>(hook); \
    }
    WRAP_XR(xrCreateInstance, hook_create_instance, gOriginalCreateInstance)
    WRAP_XR(xrDestroyInstance, hook_destroy_instance, gOriginalDestroyInstance)
    WRAP_XR(xrCreateSession, hook_create_session, gOriginalCreateSession)
    WRAP_XR(xrDestroySession, hook_destroy_session, gOriginalDestroySession)
    WRAP_XR(xrEndFrame, hook_end_frame, gOriginalEndFrame)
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

bool install_gipa_hook(void* handle) {
    if (gGipaHooked.load(std::memory_order_acquire)) return true;
    void* target = handle ? dlsym(handle, "xrGetInstanceProcAddr")
                          : dlsym(RTLD_DEFAULT, "xrGetInstanceProcAddr");
    if (!target) return false;
    bool expected = false;
    if (!gGipaHooked.compare_exchange_strong(expected, true, std::memory_order_acq_rel)) return true;
    void* original = nullptr;
    const int status = DobbyHook(target, reinterpret_cast<void*>(hook_gipa), &original);
    if (status != 0) {
        gGipaHooked.store(false, std::memory_order_release);
        LOGE("DobbyHook(xrGetInstanceProcAddr) failed: %d", status);
        return false;
    }
    gOriginalGipa = reinterpret_cast<PFN_xrGetInstanceProcAddr>(original);
    LOGI("Hooked xrGetInstanceProcAddr");
    install_openxr_export_hooks(handle);
    return true;
}

void* hook_dlopen(const char* filename, int flags) {
    void* handle = gOriginalDlopen ? gOriginalDlopen(filename, flags) : nullptr;
    if (handle && filename && std::strstr(filename, "libopenxr_loader.so"))
        install_gipa_hook(handle);
    return handle;
}

void install_hooks() {
    void* dlopenTarget = dlsym(RTLD_DEFAULT, "dlopen");
    if (dlopenTarget && !gDlopenHooked.exchange(true, std::memory_order_acq_rel)) {
        void* original = nullptr;
        const int status = DobbyHook(dlopenTarget, reinterpret_cast<void*>(hook_dlopen), &original);
        if (status == 0) {
            gOriginalDlopen = reinterpret_cast<DlopenFn>(original);
        } else {
            gDlopenHooked.store(false, std::memory_order_release);
            LOGE("DobbyHook(dlopen) failed: %d", status);
        }
    }
    if (install_gipa_hook(nullptr)) return;
    void* loader = dlopen("libopenxr_loader.so", RTLD_NOW);
    if (loader) install_gipa_hook(loader);
    else LOGW("OpenXR loader not loaded yet; waiting for dlopen");
}

__attribute__((constructor)) void on_load() {
    install_hooks();
}

}  // namespace
