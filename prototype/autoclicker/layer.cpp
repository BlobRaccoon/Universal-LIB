#include <openxr/openxr.h>
#include <openxr/openxr_loader_negotiation.h>

#include <array>
#include <chrono>
#include <cstring>
#include <map>
#include <mutex>
#include <string>
#include <vector>

namespace {
constexpr const char* kLayerName = "XR_APILAYER_BLOBRACCOON_autoclicker";
constexpr auto kHalfPeriod = std::chrono::milliseconds(100);

struct Key {
    XrAction action;
    XrPath subaction;
    bool operator<(const Key& other) const {
        return std::less<XrAction>{}(action, other.action) ||
               (action == other.action && subaction < other.subaction);
    }
};

struct Output {
    bool initialized = false;
    bool synthetic = false;
    bool overrideThisSync = false;
    float value = 0.0f;
    uint64_t sync = 0;
    bool changed = false;
    XrTime time = 0;
};

struct Session {
    XrInstance instance = XR_NULL_HANDLE;
    std::vector<Key> buttons;
    bool buttonDown = false;
    bool enabled = false;
    bool pulse = false;
    uint64_t sync = 0;
    XrTime frameTime = 0;
    std::chrono::steady_clock::time_point started;
    std::map<Key, Output> outputs;
};

struct Instance {
    PFN_xrGetInstanceProcAddr get = nullptr;
    bool active = false;
    PFN_xrDestroyInstance destroy = nullptr;
    PFN_xrCreateSession createSession = nullptr;
    PFN_xrDestroySession destroySession = nullptr;
    PFN_xrSyncActions sync = nullptr;
    PFN_xrWaitFrame wait = nullptr;
    PFN_xrGetActionStateBoolean getBoolean = nullptr;
    PFN_xrGetActionStateFloat getFloat = nullptr;
    PFN_xrEnumerateBoundSourcesForAction enumerate = nullptr;
    PFN_xrPathToString pathToString = nullptr;
    PFN_xrPollEvent pollEvent = nullptr;
};

std::mutex gMutex;
std::map<XrInstance, Instance> gInstances;
std::map<XrSession, Session> gSessions;

template <typename T>
bool load(PFN_xrGetInstanceProcAddr get, XrInstance instance, const char* name, T& out) {
    PFN_xrVoidFunction function = nullptr;
    if (XR_FAILED(get(instance, name, &function)) || !function) return false;
    out = reinterpret_cast<T>(function);
    return true;
}

enum class Binding { Other, Toggle, Trigger };

bool pathString(const Instance& instance, XrInstance handle, XrPath path, std::string& out) {
    std::array<char, XR_MAX_PATH_LENGTH> text{};
    uint32_t length = 0;
    if (XR_FAILED(instance.pathToString(handle, path, static_cast<uint32_t>(text.size()),
                                        &length, text.data())) ||
        length == 0 || length > text.size()) return false;
    out.assign(text.data(), length - 1);
    return true;
}

Binding binding(const Instance& instance, XrInstance handle, XrSession session, const Key& key) {
    XrBoundSourcesForActionEnumerateInfo info{};
    info.type = XR_TYPE_BOUND_SOURCES_FOR_ACTION_ENUMERATE_INFO;
    info.action = key.action;
    std::array<XrPath, 64> paths{};
    uint32_t count = 0;
    if (XR_FAILED(instance.enumerate(session, &info, static_cast<uint32_t>(paths.size()),
                                     &count, paths.data())) || count > paths.size())
        return Binding::Other;
    std::string subaction;
    if (key.subaction != XR_NULL_PATH &&
        !pathString(instance, handle, key.subaction, subaction)) return Binding::Other;
    Binding found = Binding::Other;
    bool any = false;
    for (uint32_t i = 0; i < count; ++i) {
        std::string path;
        if (!pathString(instance, handle, paths[i], path)) return Binding::Other;
        if (!subaction.empty() && path.compare(0, subaction.size() + 1, subaction + "/") != 0)
            continue;
        Binding current = Binding::Other;
        if (path == "/user/hand/right/input/a/click") current = Binding::Toggle;
        if (path == "/user/hand/right/input/trigger/value" ||
            path == "/user/hand/right/input/trigger/click")
            current = Binding::Trigger;
        if (current == Binding::Other || (any && current != found)) return Binding::Other;
        found = current;
        any = true;
    }
    return any ? found : Binding::Other;
}

void rememberButton(Session& session, const Key& key) {
    for (const auto& existing : session.buttons)
        if (existing.action == key.action && existing.subaction == key.subaction) return;
    if (session.buttons.size() < 64) session.buttons.push_back(key);
}

float output(Session& session, const Key& key, float physical, XrTime physicalTime,
             bool& changed, XrTime& time, bool& overrideState) {
    auto& out = session.outputs[key];
    if (out.sync != session.sync || !out.initialized) {
        const float current = session.enabled ? (session.pulse ? 1.0f : 0.0f) : physical;
        out.overrideThisSync = session.enabled || out.synthetic;
        out.changed = current != (out.initialized ? out.value : physical);
        if (!out.initialized) out.time = physicalTime;
        if (out.changed) out.time = session.frameTime;
        out.value = current;
        out.sync = session.sync;
        out.initialized = true;
        out.synthetic = session.enabled;
    }
    overrideState = out.overrideThisSync;
    changed = out.changed;
    time = out.time;
    return out.value;
}

XrResult XRAPI_CALL createSession(XrInstance handle, const XrSessionCreateInfo* info,
                                   XrSession* session) {
    std::lock_guard<std::mutex> lock(gMutex);
    auto it = gInstances.find(handle);
    if (it == gInstances.end()) return XR_ERROR_HANDLE_INVALID;
    XrResult result = it->second.createSession(handle, info, session);
    if (XR_SUCCEEDED(result) && session) {
        Session state;
        state.instance = handle;
        gSessions[*session] = state;
    }
    return result;
}

XrResult XRAPI_CALL destroySession(XrSession session) {
    std::lock_guard<std::mutex> lock(gMutex);
    auto it = gSessions.find(session);
    if (it == gSessions.end()) return XR_ERROR_HANDLE_INVALID;
    XrResult result = gInstances.at(it->second.instance).destroySession(session);
    if (XR_SUCCEEDED(result)) gSessions.erase(it);
    return result;
}

XrResult XRAPI_CALL destroyInstance(XrInstance instance) {
    std::lock_guard<std::mutex> lock(gMutex);
    auto it = gInstances.find(instance);
    if (it == gInstances.end()) return XR_ERROR_HANDLE_INVALID;
    XrResult result = it->second.destroy(instance);
    if (XR_SUCCEEDED(result)) {
        for (auto s = gSessions.begin(); s != gSessions.end();) {
            if (s->second.instance == instance) s = gSessions.erase(s);
            else ++s;
        }
        gInstances.erase(it);
    }
    return result;
}

XrResult XRAPI_CALL pollEvent(XrInstance handle, XrEventDataBuffer* event) {
    std::lock_guard<std::mutex> lock(gMutex);
    auto it = gInstances.find(handle);
    if (it == gInstances.end()) return XR_ERROR_HANDLE_INVALID;
    XrResult result = it->second.pollEvent(handle, event);
    if (result == XR_SUCCESS && event && event->type == XR_TYPE_EVENT_DATA_SESSION_STATE_CHANGED) {
        const auto* change = reinterpret_cast<const XrEventDataSessionStateChanged*>(event);
        auto session = gSessions.find(change->session);
        if (session != gSessions.end() && change->state != XR_SESSION_STATE_FOCUSED) {
            session->second.enabled = false;
            session->second.buttonDown = false;
            session->second.outputs.clear();
        }
    }
    return result;
}

XrResult XRAPI_CALL waitFrame(XrSession handle, const XrFrameWaitInfo* info, XrFrameState* state) {
    PFN_xrWaitFrame next;
    {
        std::lock_guard<std::mutex> lock(gMutex);
        auto it = gSessions.find(handle);
        if (it == gSessions.end()) return XR_ERROR_HANDLE_INVALID;
        next = gInstances.at(it->second.instance).wait;
    }
    XrResult result = next(handle, info, state);
    if (XR_SUCCEEDED(result) && state) {
        std::lock_guard<std::mutex> lock(gMutex);
        auto it = gSessions.find(handle);
        if (it != gSessions.end()) {
            it->second.frameTime = state->predictedDisplayTime > state->predictedDisplayPeriod
                                       ? state->predictedDisplayTime - state->predictedDisplayPeriod
                                       : state->predictedDisplayTime;
        }
    }
    return result;
}

XrResult XRAPI_CALL syncActions(XrSession handle, const XrActionsSyncInfo* info) {
    std::lock_guard<std::mutex> lock(gMutex);
    auto it = gSessions.find(handle);
    if (it == gSessions.end()) return XR_ERROR_HANDLE_INVALID;
    Session& s = it->second;
    Instance& instance = gInstances.at(s.instance);
    XrResult result = instance.sync(handle, info);
    if (XR_FAILED(result)) return result;
    ++s.sync;
    if (result == XR_SESSION_NOT_FOCUSED) {
        s.enabled = false;
        s.buttonDown = false;
        s.outputs.clear();
        return result;
    }
    bool down = false;
    for (const Key& key : s.buttons) {
        if (binding(instance, s.instance, handle, key) != Binding::Toggle) continue;
        XrActionStateGetInfo query{};
        query.type = XR_TYPE_ACTION_STATE_GET_INFO;
        query.action = key.action;
        query.subactionPath = key.subaction;
        XrActionStateBoolean state{};
        state.type = XR_TYPE_ACTION_STATE_BOOLEAN;
        if (XR_SUCCEEDED(instance.getBoolean(handle, &query, &state)) &&
            state.isActive && state.currentState) down = true;
    }
    if (down && !s.buttonDown) {
        s.enabled = !s.enabled;
        s.started = std::chrono::steady_clock::now();
    }
    s.buttonDown = down;
    s.pulse = s.enabled &&
              ((std::chrono::steady_clock::now() - s.started) / kHalfPeriod) % 2 == 0;
    return result;
}

XrResult XRAPI_CALL getBoolean(XrSession handle, const XrActionStateGetInfo* info,
                               XrActionStateBoolean* state) {
    std::lock_guard<std::mutex> lock(gMutex);
    auto it = gSessions.find(handle);
    if (it == gSessions.end()) return XR_ERROR_HANDLE_INVALID;
    Session& s = it->second;
    Instance& instance = gInstances.at(s.instance);
    XrResult result = instance.getBoolean(handle, info, state);
    if (XR_FAILED(result) || !info || !state) return result;
    Key key{info->action, info->subactionPath};
    Binding kind = binding(instance, s.instance, handle, key);
    if (kind == Binding::Toggle) rememberButton(s, key);
    if (kind != Binding::Trigger || !state->isActive) s.outputs.erase(key);
    if (kind == Binding::Trigger && state->isActive && s.frameTime != 0) {
        bool changed;
        bool overrideState;
        XrTime time;
        float current = output(s, key, state->currentState ? 1.0f : 0.0f,
                               state->lastChangeTime, changed, time, overrideState);
        if (overrideState) {
            state->currentState = current != 0.0f ? XR_TRUE : XR_FALSE;
            state->changedSinceLastSync = changed ? XR_TRUE : XR_FALSE;
            if (time) state->lastChangeTime = time;
        }
    }
    return result;
}

XrResult XRAPI_CALL getFloat(XrSession handle, const XrActionStateGetInfo* info,
                             XrActionStateFloat* state) {
    std::lock_guard<std::mutex> lock(gMutex);
    auto it = gSessions.find(handle);
    if (it == gSessions.end()) return XR_ERROR_HANDLE_INVALID;
    Session& s = it->second;
    Instance& instance = gInstances.at(s.instance);
    XrResult result = instance.getFloat(handle, info, state);
    if (XR_FAILED(result) || !info || !state) return result;
    Key key{info->action, info->subactionPath};
    const Binding kind = binding(instance, s.instance, handle, key);
    if (kind != Binding::Trigger || !state->isActive) s.outputs.erase(key);
    if (kind == Binding::Trigger && state->isActive && s.frameTime != 0) {
        bool changed;
        bool overrideState;
        XrTime time;
        float current = output(s, key, state->currentState, state->lastChangeTime,
                               changed, time, overrideState);
        if (overrideState) {
            state->currentState = current;
            state->changedSinceLastSync = changed ? XR_TRUE : XR_FALSE;
            if (time) state->lastChangeTime = time;
        }
    }
    return result;
}

XrResult XRAPI_CALL getProc(XrInstance handle, const char* name, PFN_xrVoidFunction* function) {
    std::lock_guard<std::mutex> lock(gMutex);
    auto it = gInstances.find(handle);
    if (it == gInstances.end()) return XR_ERROR_HANDLE_INVALID;
    XrResult result = it->second.get(handle, name, function);
    if (XR_FAILED(result) || !name || !function || !*function) return result;
#define WRAP(n, f) if (std::strcmp(name, n) == 0) *function = reinterpret_cast<PFN_xrVoidFunction>(f)
    if (std::strcmp(name, "xrDestroyInstance") == 0 && it->second.destroy)
        *function = reinterpret_cast<PFN_xrVoidFunction>(destroyInstance);
    else WRAP("xrGetInstanceProcAddr", getProc);
    else if (!it->second.active) return result;
    else WRAP("xrCreateSession", createSession);
    else WRAP("xrDestroySession", destroySession);
    else WRAP("xrSyncActions", syncActions);
    else WRAP("xrWaitFrame", waitFrame);
    else WRAP("xrGetActionStateBoolean", getBoolean);
    else WRAP("xrGetActionStateFloat", getFloat);
    else WRAP("xrPollEvent", pollEvent);
#undef WRAP
    return result;
}

XrResult XRAPI_CALL createLayer(const XrInstanceCreateInfo* info,
                                 const XrApiLayerCreateInfo* layerInfo, XrInstance* handle) {
    if (!layerInfo || !layerInfo->nextInfo || !layerInfo->nextInfo->nextCreateApiLayerInstance ||
        !layerInfo->nextInfo->nextGetInstanceProcAddr || !handle) return XR_ERROR_INITIALIZATION_FAILED;
    auto next = layerInfo->nextInfo;
    XrApiLayerCreateInfo forwarded = *layerInfo;
    forwarded.nextInfo = next->next;
    XrResult result = next->nextCreateApiLayerInstance(info, &forwarded, handle);
    if (XR_FAILED(result)) return result;
    Instance instance;
    instance.get = next->nextGetInstanceProcAddr;
    bool ready = load(instance.get, *handle, "xrDestroyInstance", instance.destroy) &&
                 load(instance.get, *handle, "xrCreateSession", instance.createSession) &&
                 load(instance.get, *handle, "xrDestroySession", instance.destroySession) &&
                 load(instance.get, *handle, "xrSyncActions", instance.sync) &&
                 load(instance.get, *handle, "xrWaitFrame", instance.wait) &&
                 load(instance.get, *handle, "xrGetActionStateBoolean", instance.getBoolean) &&
                 load(instance.get, *handle, "xrGetActionStateFloat", instance.getFloat) &&
                 load(instance.get, *handle, "xrEnumerateBoundSourcesForAction", instance.enumerate) &&
                 load(instance.get, *handle, "xrPathToString", instance.pathToString) &&
                 load(instance.get, *handle, "xrPollEvent", instance.pollEvent);
    instance.active = ready;
    std::lock_guard<std::mutex> lock(gMutex);
    gInstances[*handle] = instance;
    return result;
}
}

extern "C" XRAPI_ATTR XrResult XRAPI_CALL xrNegotiateLoaderApiLayerInterface(
    const XrNegotiateLoaderInfo* info, const char* name, XrNegotiateApiLayerRequest* request) {
    if (!info || !name || !request || std::strcmp(name, kLayerName) != 0 ||
        info->structType != XR_LOADER_INTERFACE_STRUCT_LOADER_INFO ||
        info->structVersion != XR_LOADER_INFO_STRUCT_VERSION ||
        info->structSize != sizeof(XrNegotiateLoaderInfo) ||
        request->structType != XR_LOADER_INTERFACE_STRUCT_API_LAYER_REQUEST ||
        request->structVersion != XR_API_LAYER_INFO_STRUCT_VERSION ||
        request->structSize != sizeof(XrNegotiateApiLayerRequest) ||
        info->minInterfaceVersion > 1 || info->maxInterfaceVersion < 1 ||
        info->minApiVersion > XR_MAKE_VERSION(1, 1, 0) ||
        info->maxApiVersion < XR_MAKE_VERSION(1, 0, 0)) return XR_ERROR_INITIALIZATION_FAILED;
    request->layerInterfaceVersion = 1;
    request->layerApiVersion = info->maxApiVersion < XR_MAKE_VERSION(1, 1, 0)
                                   ? info->maxApiVersion : XR_MAKE_VERSION(1, 1, 0);
    request->getInstanceProcAddr = getProc;
    request->createApiLayerInstance = createLayer;
    return XR_SUCCESS;
}
