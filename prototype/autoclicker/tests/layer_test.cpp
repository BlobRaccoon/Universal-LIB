#include <openxr/openxr.h>
#include <openxr/openxr_loader_negotiation.h>

#include <cassert>
#include <chrono>
#include <cstring>
#include <thread>

extern "C" XrResult XRAPI_CALL xrNegotiateLoaderApiLayerInterface(
    const XrNegotiateLoaderInfo*, const char*, XrNegotiateApiLayerRequest*);

namespace {
const XrInstance instance = reinterpret_cast<XrInstance>(1);
const XrSession session = reinterpret_cast<XrSession>(2);
const XrAction a = reinterpret_cast<XrAction>(3);
const XrAction trigger = reinterpret_cast<XrAction>(4);
const XrAction other = reinterpret_cast<XrAction>(5);
const XrAction boolTrigger = reinterpret_cast<XrAction>(6);
bool aDown = false;
bool focused = true;
bool failFloat = false;
bool mixed = false;
bool missingFunction = false;
bool focusEvent = false;
float triggerValue = 0.25f;

XrResult XRAPI_CALL create(const XrInstanceCreateInfo*, const XrApiLayerCreateInfo* info,
                           XrInstance* out) {
    assert(info->nextInfo == nullptr);
    *out = instance;
    return XR_SUCCESS;
}
XrResult XRAPI_CALL destroyInstance(XrInstance) { return XR_SUCCESS; }
XrResult XRAPI_CALL createSession(XrInstance, const XrSessionCreateInfo*, XrSession* out) {
    *out = session;
    return XR_SUCCESS;
}
XrResult XRAPI_CALL destroySession(XrSession) { return XR_SUCCESS; }
XrResult XRAPI_CALL sync(XrSession, const XrActionsSyncInfo*) {
    return focused ? XR_SUCCESS : XR_SESSION_NOT_FOCUSED;
}
XrResult XRAPI_CALL pollEvent(XrInstance, XrEventDataBuffer* buffer) {
    if (!focusEvent) return XR_EVENT_UNAVAILABLE;
    auto* change = reinterpret_cast<XrEventDataSessionStateChanged*>(buffer);
    change->type = XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED;
    change->session = session;
    change->state = XR_SESSION_STATE_VISIBLE;
    focusEvent = false;
    return XR_SUCCESS;
}
XrResult XRAPI_CALL wait(XrSession, const XrFrameWaitInfo*, XrFrameState* state) {
    state->predictedDisplayTime += 10000000;
    return XR_SUCCESS;
}
XrResult XRAPI_CALL boolean(XrSession, const XrActionStateGetInfo* info,
                             XrActionStateBoolean* state) {
    state->isActive = focused ? XR_TRUE : XR_FALSE;
    state->currentState = info->action == a && aDown ? XR_TRUE : XR_FALSE;
    state->changedSinceLastSync = XR_FALSE;
    state->lastChangeTime = 123;
    return XR_SUCCESS;
}
XrResult XRAPI_CALL floating(XrSession, const XrActionStateGetInfo*, XrActionStateFloat* state) {
    if (failFloat) return XR_ERROR_RUNTIME_FAILURE;
    state->isActive = focused ? XR_TRUE : XR_FALSE;
    state->currentState = triggerValue;
    state->changedSinceLastSync = XR_FALSE;
    state->lastChangeTime = 123;
    return XR_SUCCESS;
}
XrResult XRAPI_CALL enumerate(XrSession, const XrBoundSourcesForActionEnumerateInfo* info,
                               uint32_t capacity, uint32_t* count, XrPath* paths) {
    *count = mixed && info->action == trigger ? 2 : 1;
    if (capacity) {
        paths[0] = info->action == a ? 11
                   : (info->action == trigger || info->action == boolTrigger) ? 12 : 13;
        if (*count == 2 && capacity >= 2) paths[1] = 13;
    }
    return XR_SUCCESS;
}
XrResult XRAPI_CALL path(XrInstance, XrPath value, uint32_t capacity, uint32_t* count, char* out) {
    const char* text = value == 11 ? "/user/hand/right/input/a/click"
                       : value == 12 ? "/user/hand/right/input/trigger/value"
                                     : "/user/hand/left/input/trigger/value";
    *count = static_cast<uint32_t>(std::strlen(text) + 1);
    if (capacity < *count) return XR_ERROR_SIZE_INSUFFICIENT;
    std::memcpy(out, text, *count);
    return XR_SUCCESS;
}
XrResult XRAPI_CALL get(XrInstance, const char* name, PFN_xrVoidFunction* out) {
    if (missingFunction && std::strcmp(name, "xrPathToString") == 0) {
        *out = nullptr;
        return XR_ERROR_FUNCTION_UNSUPPORTED;
    }
#define PROVIDE(n, f) if (std::strcmp(name, n) == 0) *out = reinterpret_cast<PFN_xrVoidFunction>(f)
    PROVIDE("xrDestroyInstance", destroyInstance);
    else PROVIDE("xrCreateSession", createSession);
    else PROVIDE("xrDestroySession", destroySession);
    else PROVIDE("xrSyncActions", sync);
    else PROVIDE("xrWaitFrame", wait);
    else PROVIDE("xrGetActionStateBoolean", boolean);
    else PROVIDE("xrGetActionStateFloat", floating);
    else PROVIDE("xrEnumerateBoundSourcesForAction", enumerate);
    else PROVIDE("xrPathToString", path);
    else PROVIDE("xrPollEvent", pollEvent);
    else { *out = nullptr; return XR_ERROR_FUNCTION_UNSUPPORTED; }
#undef PROVIDE
    return XR_SUCCESS;
}

template <typename T>
T proc(PFN_xrGetInstanceProcAddr getProc, const char* name) {
    PFN_xrVoidFunction result = nullptr;
    assert(getProc(instance, name, &result) == XR_SUCCESS);
    return reinterpret_cast<T>(result);
}
}

int main() {
    XrNegotiateLoaderInfo loader{};
    loader.structType = XR_LOADER_INTERFACE_STRUCT_LOADER_INFO;
    loader.structVersion = XR_LOADER_INFO_STRUCT_VERSION;
    loader.structSize = sizeof(loader);
    loader.minInterfaceVersion = loader.maxInterfaceVersion = 1;
    loader.minApiVersion = loader.maxApiVersion = XR_MAKE_VERSION(1, 0, 0);
    XrNegotiateApiLayerRequest request{};
    request.structType = XR_LOADER_INTERFACE_STRUCT_API_LAYER_REQUEST;
    request.structVersion = XR_API_LAYER_INFO_STRUCT_VERSION;
    request.structSize = sizeof(request);
    assert(xrNegotiateLoaderApiLayerInterface(&loader, "bad", &request) ==
           XR_ERROR_INITIALIZATION_FAILED);
    assert(xrNegotiateLoaderApiLayerInterface(&loader, "XR_APILAYER_BLOBRACCOON_autoclicker",
                                              &request) == XR_SUCCESS);
    XrApiLayerNextInfo next{};
    next.nextGetInstanceProcAddr = get;
    next.nextCreateApiLayerInstance = create;
    XrApiLayerCreateInfo layerInfo{};
    layerInfo.nextInfo = &next;
    XrInstance created = XR_NULL_HANDLE;
    assert(request.createApiLayerInstance(nullptr, &layerInfo, &created) == XR_SUCCESS);
    auto createSessionProc = proc<PFN_xrCreateSession>(request.getInstanceProcAddr, "xrCreateSession");
    auto destroySessionProc = proc<PFN_xrDestroySession>(request.getInstanceProcAddr, "xrDestroySession");
    auto destroyInstanceProc = proc<PFN_xrDestroyInstance>(request.getInstanceProcAddr, "xrDestroyInstance");
    auto syncProc = proc<PFN_xrSyncActions>(request.getInstanceProcAddr, "xrSyncActions");
    auto waitProc = proc<PFN_xrWaitFrame>(request.getInstanceProcAddr, "xrWaitFrame");
    auto booleanProc = proc<PFN_xrGetActionStateBoolean>(request.getInstanceProcAddr, "xrGetActionStateBoolean");
    auto floatProc = proc<PFN_xrGetActionStateFloat>(request.getInstanceProcAddr, "xrGetActionStateFloat");
    auto pollProc = proc<PFN_xrPollEvent>(request.getInstanceProcAddr, "xrPollEvent");
    XrSession createdSession = XR_NULL_HANDLE;
    assert(createSessionProc(created, nullptr, &createdSession) == XR_SUCCESS);
    XrFrameState frame{};
    assert(waitProc(session, nullptr, &frame) == XR_SUCCESS);
    assert(syncProc(session, nullptr) == XR_SUCCESS);
    XrActionStateGetInfo query{};
    XrActionStateBoolean button{};
    XrActionStateFloat value{};
    query.action = a;
    assert(booleanProc(session, &query, &button) == XR_SUCCESS);
    query.action = trigger;
    assert(floatProc(session, &query, &value) == XR_SUCCESS && value.currentState == 0.25f);
    aDown = true;
    assert(syncProc(session, nullptr) == XR_SUCCESS);
    assert(floatProc(session, &query, &value) == XR_SUCCESS && value.currentState == 1.0f);
    query.action = boolTrigger;
    assert(booleanProc(session, &query, &button) == XR_SUCCESS && button.currentState == XR_TRUE);
    query.action = trigger;
    mixed = true;
    assert(floatProc(session, &query, &value) == XR_SUCCESS && value.currentState == 0.25f);
    mixed = false;
    failFloat = true;
    assert(floatProc(session, &query, &value) == XR_ERROR_RUNTIME_FAILURE);
    failFloat = false;
    query.action = other;
    assert(floatProc(session, &query, &value) == XR_SUCCESS && value.currentState == 0.25f);
    std::this_thread::sleep_for(std::chrono::milliseconds(130));
    assert(waitProc(session, nullptr, &frame) == XR_SUCCESS);
    assert(syncProc(session, nullptr) == XR_SUCCESS);
    query.action = trigger;
    assert(floatProc(session, &query, &value) == XR_SUCCESS && value.currentState == 0.0f);
    assert(value.changedSinceLastSync == XR_TRUE);
    aDown = false;
    assert(syncProc(session, nullptr) == XR_SUCCESS);
    aDown = true;
    assert(syncProc(session, nullptr) == XR_SUCCESS);
    assert(floatProc(session, &query, &value) == XR_SUCCESS && value.currentState == 0.25f);
    assert(floatProc(session, &query, &value) == XR_SUCCESS && value.currentState == 0.25f);
    aDown = false;
    assert(syncProc(session, nullptr) == XR_SUCCESS);
    aDown = true;
    assert(syncProc(session, nullptr) == XR_SUCCESS);
    assert(floatProc(session, &query, &value) == XR_SUCCESS && value.currentState == 1.0f);
    XrEventDataBuffer event{};
    focusEvent = true;
    assert(pollProc(instance, &event) == XR_SUCCESS);
    aDown = false;
    assert(syncProc(session, nullptr) == XR_SUCCESS);
    assert(floatProc(session, &query, &value) == XR_SUCCESS && value.currentState == 0.25f);
    aDown = true;
    assert(syncProc(session, nullptr) == XR_SUCCESS);
    assert(floatProc(session, &query, &value) == XR_SUCCESS && value.currentState == 1.0f);
    focused = false;
    assert(syncProc(session, nullptr) == XR_SESSION_NOT_FOCUSED);
    focused = true;
    aDown = false;
    assert(syncProc(session, nullptr) == XR_SUCCESS);
    assert(floatProc(session, &query, &value) == XR_SUCCESS && value.currentState == 0.25f);
    assert(destroySessionProc(session) == XR_SUCCESS);
    assert(destroyInstanceProc(instance) == XR_SUCCESS);
    missingFunction = true;
    assert(request.createApiLayerInstance(nullptr, &layerInfo, &created) == XR_SUCCESS);
    assert(proc<PFN_xrGetActionStateFloat>(request.getInstanceProcAddr,
                                           "xrGetActionStateFloat") == floating);
    assert(proc<PFN_xrDestroyInstance>(request.getInstanceProcAddr,
                                      "xrDestroyInstance")(instance) == XR_SUCCESS);
}
