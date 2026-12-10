#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define XR_USE_PLATFORM_WIN32
#include <windows.h>
#include <unknwn.h>
#include <openxr/openxr_platform.h>
#include <openxr/openxr_loader_negotiation.h>

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <map>
#include <mutex>
#include <vector>
#include "pointer_math.h"
#include "mouse_activity.h"
#include "mouse_priority.h"

namespace {
constexpr char layerName[] = "XR_APILAYER_PICO_DCS_pointer";
constexpr char gazeExtension[] = XR_EXT_EYE_GAZE_INTERACTION_EXTENSION_NAME;
constexpr char timingExtension[] = XR_KHR_WIN32_CONVERT_PERFORMANCE_COUNTER_TIME_EXTENSION_NAME;

bool userFilePath(const wchar_t* overrideName, const wchar_t* filename, wchar_t (&path)[MAX_PATH]) {
    const auto overrideLength = GetEnvironmentVariableW(overrideName, path, MAX_PATH);
    if (overrideLength != 0) return overrideLength < MAX_PATH;
    const auto length = GetEnvironmentVariableW(L"LOCALAPPDATA", path, MAX_PATH);
    return length != 0 && length < MAX_PATH && wcscat_s(path, filename) == 0;
}

bool picoRuntimeSelected() {
    wchar_t manifest[MAX_PATH]{};
    const auto count = GetEnvironmentVariableW(L"XR_RUNTIME_JSON", manifest, MAX_PATH);
    if (count >= MAX_PATH) return false;
    if (count == 0) {
        DWORD length = sizeof(manifest);
        if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Khronos\\OpenXR\\1", L"ActiveRuntime",
                         RRF_RT_REG_SZ | RRF_SUBKEY_WOW6464KEY, nullptr, manifest, &length) != ERROR_SUCCESS)
            return false;
    }
    const auto* filename = manifest;
    for (const auto* p = manifest; *p; ++p)
        if (*p == L'\\' || *p == L'/') filename = p + 1;
    return _wcsicmp(filename, L"picostreaming-openxr.json") == 0;
}

void log(const char* text) {
    wchar_t path[MAX_PATH]{};
    if (!userFilePath(L"PICO_DCS_POINTER_LOG", L"\\PicoDcsPointer.log", path)) return;
    FILE* file{};
    if (_wfopen_s(&file, path, L"a") == 0) {
        std::fprintf(file, "[%lu] %s\n", GetCurrentProcessId(), text);
        std::fclose(file);
    }
}

template <class T>
T xr(XrStructureType type) {
    T value{};
    value.type = type;
    return value;
}

struct Instance {
    PFN_xrGetInstanceProcAddr next{};
    bool enabled{};
    bool dryRun{};
    XrActionSet set{};
    XrAction gaze{};
    XrPath profile{};
    XrPath path{};
    std::vector<XrActionSuggestedBinding> appGazeBindings;
    MouseActivity mouse;
    bool reportedMouseWatcher{};
};

struct WindowShape {
    int width{}, height{};
    XrViewConfigurationType view{};
    bool matches(const WindowShape& other) const {
        return width == other.width && height == other.height && view == other.view;
    }
};

struct GazeReading { Point2 point{}; XrTime time{}; };
enum class CaptureMode { off, fivePoints, trim };

struct Session {
    XrInstance owner{};
    XrViewConfigurationType views{};
    XrSpace gaze{};
    XrSpace view{};
    bool attached{};
    bool reportedFocus{};
    bool reportedSample{};
    bool reportedMove{};
    bool reportedMoveFailure{};
    bool loadedCalibration{};
    CaptureMode mode = CaptureMode::off;
    bool previousCalibrationChord = true;
    bool previousTrimChord = true;
    bool reportedCalibrationNeeded{};
    WindowShape calibratedShape{}, captureShape{};
    HWND captureWindow{};
    Calibration calibration{};
    CalibrationPoints points{};
    size_t captureCount{};
    std::array<GazeReading, 64> readings{};
    size_t nextReading{};
    PointerGate gate;
    PointerSmoother smoother;
    MousePriority mousePriority;
    bool mouseOverridden{};
    bool seedFromMouse{};
};

std::recursive_mutex guard;
std::map<XrInstance, Instance> instances;
std::map<XrSession, Session> sessions;
PFN_xrGetInstanceProcAddr globalNext{};

template <class Fn>
Fn proc(XrInstance handle, const char* name) {
    const auto instance = instances.find(handle);
    const auto next = instance == instances.end() ? globalNext : instance->second.next;
    PFN_xrVoidFunction value{};
    if (next && XR_SUCCEEDED(next(handle, name, &value))) return reinterpret_cast<Fn>(value);
    return nullptr;
}

bool keyDown(int key) { return (GetAsyncKeyState(key) & 0x8000) != 0; }

bool mouseButtonHeld() {
    return keyDown(VK_LBUTTON) || keyDown(VK_RBUTTON) || keyDown(VK_MBUTTON) ||
           keyDown(VK_XBUTTON1) || keyDown(VK_XBUTTON2);
}

HWND foregroundGame() {
    const auto window = GetForegroundWindow();
    DWORD process{};
    if (window) GetWindowThreadProcessId(window, &process);
    return process == GetCurrentProcessId() && !IsIconic(window) ? window : nullptr;
}

bool windowShape(HWND window, XrViewConfigurationType view, WindowShape& shape, POINT& origin) {
    RECT client{};
    origin = {};
    if (!window || !GetClientRect(window, &client) || !ClientToScreen(window, &origin) ||
        client.right < 2 || client.bottom < 2)
        return false;
    shape = {static_cast<int>(client.right), static_cast<int>(client.bottom), view};
    return true;
}

void loadCalibration(Session& session) {
    wchar_t path[MAX_PATH]{};
    if (!userFilePath(L"PICO_DCS_POINTER_CALIBRATION", L"\\PicoDcsPointer-calibration.txt", path)) return;
    FILE* file{};
    if (_wfopen_s(&file, path, L"r") != 0) return;
    WindowShape shape{};
    Calibration fit{};
    int view{};
    const int fields = fscanf_s(file, "PICO_GAZE_CAL_1 %d %d %d %lf %lf %lf %lf %lf %lf",
        &shape.width, &shape.height, &view, &fit.xx, &fit.xy, &fit.x0, &fit.yx, &fit.yy, &fit.y0);
    std::fclose(file);
    if (fields != 9 || shape.width < 2 || shape.height < 2 || !fit.plausible()) return;
    shape.view = static_cast<XrViewConfigurationType>(view);
    session.calibration = fit;
    session.calibratedShape = shape;
    log("Saved cockpit calibration loaded");
}

bool saveCalibration(const Session& session) {
    wchar_t path[MAX_PATH]{}, staging[MAX_PATH]{};
    if (!userFilePath(L"PICO_DCS_POINTER_CALIBRATION", L"\\PicoDcsPointer-calibration.txt", path) ||
        std::wcslen(path) + 4 >= MAX_PATH || swprintf_s(staging, L"%ls.tmp", path) < 0) return false;
    FILE* file{};
    if (_wfopen_s(&file, staging, L"w") != 0) return false;
    const auto& s = session.calibratedShape;
    const auto& f = session.calibration;
    const auto wrote = std::fprintf(file, "PICO_GAZE_CAL_1 %d %d %d %.12g %.12g %.12g %.12g %.12g %.12g\n",
        s.width, s.height, static_cast<int>(s.view), f.xx, f.xy, f.x0, f.yx, f.yy, f.y0);
    const auto closed = std::fclose(file);
    const bool saved = wrote > 0 && closed == 0 &&
        MoveFileExW(staging, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
    if (!saved) DeleteFileW(staging);
    return saved;
}

void capturePoint(Session& session, HWND window, const WindowShape& shape, POINT origin, XrTime now) {
    constexpr const char* progress[] = {"Calibration 1/5 captured", "Calibration 2/5 captured",
        "Calibration 3/5 captured", "Calibration 4/5 captured", "Calibration 5/5 captured"};
    Point2 average{};
    size_t count{};
    double loX = 9, loY = 9, hiX = -9, hiY = -9;
    for (const auto& reading : session.readings) {
        if (!reading.time || now - reading.time > 300000000) continue;
        average.x += reading.point.x;
        average.y += reading.point.y;
        loX = std::min(loX, reading.point.x);
        hiX = std::max(hiX, reading.point.x);
        loY = std::min(loY, reading.point.y);
        hiY = std::max(hiY, reading.point.y);
        ++count;
    }
    POINT mouse{};
    if (count < 5 || hiX - loX > 0.10 || hiY - loY > 0.10 ||
        !GetCursorPos(&mouse) || GetForegroundWindow() != window) {
        log("Calibration point rejected: hold eyes and mouse steady, then retry this point");
        Beep(330, 70);
        return;
    }
    const Point2 cursor{static_cast<double>(mouse.x - origin.x) / (shape.width - 1),
                        static_cast<double>(mouse.y - origin.y) / (shape.height - 1)};
    const double n = static_cast<double>(count);
    const CalibrationPoint reading{{average.x / n, average.y / n}, cursor};
    if (session.mode == CaptureMode::trim) {
        if (!trimCalibration(session.calibration, reading)) {
            log("Trim rejected: choose a central target close to the current gaze pointer, or redo five-point calibration");
            Beep(330, 100);
            return;
        }
        session.mode = CaptureMode::off;
        log(saveCalibration(session) ? "Trim PASS and saved; Ctrl+Alt+G enables pointer"
                                     : "Trim PASS for this session only; profile could not be saved");
        Beep(1100, 200);
        return;
    }
    const auto last = session.captureCount;
    if (!inClient(cursor) ||
        std::any_of(session.points.begin(), session.points.begin() + last, [cursor](const auto& point) {
            return std::hypot(point.cursor.x - cursor.x, point.cursor.y - cursor.y) < 0.08;
        })) {
        log("Calibration point rejected: move the real mouse to a different target in the DCS window");
        Beep(330, 70);
        return;
    }
    session.points[session.captureCount++] = reading;
    log(progress[last]);
    if (session.captureCount < session.points.size()) {
        Beep(880, 55);
        return;
    }
    session.mode = CaptureMode::off;
    Calibration fit{};
    if (fitCalibration(session.points, fit)) {
        session.calibration = fit;
        session.calibratedShape = shape;
        session.reportedCalibrationNeeded = false;
        log(saveCalibration(session) ? "Calibration PASS and saved; Ctrl+Alt+G enables pointer"
                                     : "Calibration PASS for this session only; profile could not be saved");
        Beep(1100, 200);
    } else {
        log("Calibration FAIL: points too close or inconsistent; restart calibration with wider, steadier points");
        Beep(330, 260);
    }
}

bool movePointer(HWND window, Point2 point) {
    RECT client{};
    if (!GetClientRect(window, &client) || client.right < 2 || client.bottom < 2) return false;
    POINT screen{std::lround(point.x * (client.right - 1)), std::lround(point.y * (client.bottom - 1))};
    if (!ClientToScreen(window, &screen)) return false;
    const int left = GetSystemMetrics(SM_XVIRTUALSCREEN);
    const int top = GetSystemMetrics(SM_YVIRTUALSCREEN);
    const int width = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    const int height = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (width <= 1 || height <= 1 || screen.x < left || screen.x >= left + width ||
        screen.y < top || screen.y >= top + height || GetForegroundWindow() != window)
        return false;
    POINT cursor{};
    if (GetCursorPos(&cursor) && cursor.x == screen.x && cursor.y == screen.y) return true;
    INPUT input{};
    input.type = INPUT_MOUSE;
    input.mi.dx = std::lround(65535.0 * (screen.x - left) / (width - 1));
    input.mi.dy = std::lround(65535.0 * (screen.y - top) / (height - 1));
    input.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE | MOUSEEVENTF_VIRTUALDESK;
    input.mi.dwExtraInfo = MouseActivity::injectedTag;
    return SendInput(1, &input, sizeof(input)) == 1;
}

bool createGazeAction(XrInstance handle, Instance& instance) {
    if (instance.gaze) return true;
    if (instance.set) return false;
    const auto createSet = proc<PFN_xrCreateActionSet>(handle, "xrCreateActionSet");
    const auto createAction = proc<PFN_xrCreateAction>(handle, "xrCreateAction");
    const auto toPath = proc<PFN_xrStringToPath>(handle, "xrStringToPath");
    if (!createSet || !createAction || !toPath) return false;
    if (XR_FAILED(toPath(handle, "/interaction_profiles/ext/eye_gaze_interaction", &instance.profile)) ||
        XR_FAILED(toPath(handle, "/user/eyes_ext/input/gaze_ext/pose", &instance.path))) return false;
    auto set = xr<XrActionSetCreateInfo>(XR_TYPE_ACTION_SET_CREATE_INFO);
    strcpy_s(set.actionSetName, "pico_dcs_pointer");
    strcpy_s(set.localizedActionSetName, "PICO DCS Pointer");
    if (XR_FAILED(createSet(handle, &set, &instance.set))) return false;
    auto action = xr<XrActionCreateInfo>(XR_TYPE_ACTION_CREATE_INFO);
    action.actionType = XR_ACTION_TYPE_POSE_INPUT;
    strcpy_s(action.actionName, "pico_dcs_gaze");
    strcpy_s(action.localizedActionName, "PICO DCS Gaze");
    return XR_SUCCEEDED(createAction(instance.set, &action, &instance.gaze));
}

bool sampleGaze(XrSession handle, Session& session, Point2& point, XrTime& now) {
    const auto& instance = instances.at(session.owner);
    const auto get = proc<PFN_xrGetActionStatePose>(session.owner, "xrGetActionStatePose");
    const auto locate = proc<PFN_xrLocateSpace>(session.owner, "xrLocateSpace");
    const auto convert = proc<PFN_xrConvertWin32PerformanceCounterToTimeKHR>(
        session.owner, "xrConvertWin32PerformanceCounterToTimeKHR");
    if (!get || !locate || !convert) return false;
    auto getInfo = xr<XrActionStateGetInfo>(XR_TYPE_ACTION_STATE_GET_INFO);
    getInfo.action = instance.gaze;
    auto pose = xr<XrActionStatePose>(XR_TYPE_ACTION_STATE_POSE);
    if (get(handle, &getInfo, &pose) != XR_SUCCESS || !pose.isActive) return false;
    LARGE_INTEGER counter{};
    if (!QueryPerformanceCounter(&counter) || XR_FAILED(convert(session.owner, &counter, &now))) return false;

    auto stamp = xr<XrEyeGazeSampleTimeEXT>(XR_TYPE_EYE_GAZE_SAMPLE_TIME_EXT);
    auto gaze = xr<XrSpaceLocation>(XR_TYPE_SPACE_LOCATION);
    gaze.next = &stamp;
    constexpr auto tracked = XR_SPACE_LOCATION_ORIENTATION_VALID_BIT | XR_SPACE_LOCATION_ORIENTATION_TRACKED_BIT;
    if (locate(session.gaze, session.view, now, &gaze) != XR_SUCCESS ||
        (gaze.locationFlags & tracked) != tracked || (stamp.time > 0 && now - stamp.time > 250000000))
        return false;
    if (!session.reportedSample) {
        session.reportedSample = true;
        log("Tracked gaze sample received inside application session");
    }

    return gazePlane(gaze.pose.orientation, point);
}

void updatePointer(XrSession handle, Session& s, Instance& instance, HWND window) {
    WindowShape shape{};
    POINT origin{};
    const bool activeWindow = windowShape(window, s.views, shape, origin);
    if (!s.loadedCalibration && activeWindow) {
        s.loadedCalibration = true;
        loadCalibration(s);
    }
    const bool hasCalibration = activeWindow && s.calibratedShape.matches(shape);
    const bool modifiers = activeWindow && keyDown(VK_CONTROL) && keyDown(VK_MENU);
    const bool calibrationChord = modifiers && keyDown('C');
    const bool trimChord = modifiers && keyDown('T');
    const bool toggleChord = modifiers && keyDown('G');
    const bool calibrationPressed = calibrationChord && !s.previousCalibrationChord;
    const bool trimPressed = trimChord && !s.previousTrimChord;
    s.previousCalibrationChord = !activeWindow || calibrationChord;
    s.previousTrimChord = !activeWindow || trimChord;

    if (s.mode != CaptureMode::off &&
        (!activeWindow || window != s.captureWindow || !shape.matches(s.captureShape) || toggleChord)) {
        s.mode = CaptureMode::off;
        s.gate.update(false, false);
        s.smoother.reset();
        instance.mouse.watch(nullptr);
        log("Calibration cancelled");
        return;
    }
    bool capture = false;
    if (calibrationPressed != trimPressed) {
        const auto requested = calibrationPressed ? CaptureMode::fivePoints : CaptureMode::trim;
        if (s.mode == requested) {
            capture = true;
        } else if (s.mode == CaptureMode::off && (requested == CaptureMode::fivePoints || hasCalibration)) {
            s.mode = requested;
            s.captureCount = 0;
            s.captureShape = shape;
            s.captureWindow = window;
            s.readings = {};
            s.nextReading = 0;
            log(requested == CaptureMode::trim
                ? "Trim started; aim the real mouse, look at the same point, then press Ctrl+Alt+T"
                : "Calibration started; Ctrl+Alt+C captures each point, Ctrl+Alt+G cancels");
            Beep(660, 150);
        } else if (s.mode == CaptureMode::off && requested == CaptureMode::trim) {
            log("Trim not started: no matching five-point calibration; use Ctrl+Alt+C first");
            Beep(330, 100);
        }
    }

    const bool wasEnabled = s.gate.enabled;
    const bool capturing = s.mode != CaptureMode::off;
    s.gate.update(activeWindow && !capturing, toggleChord);
    if (s.gate.enabled && !hasCalibration) {
        s.gate.enabled = false;
        if (!s.reportedCalibrationNeeded || toggleChord) {
            log("Pointer OFF: no calibration for this DCS window size and VR view mode; use Ctrl+Alt+C");
            s.reportedCalibrationNeeded = true;
        }
    }
    if (s.gate.enabled != wasEnabled) {
        s.smoother.reset();
        s.mouseOverridden = s.seedFromMouse = false;
        s.mousePriority = {};
        log(s.gate.enabled ? "Pointer ON" : "Pointer OFF");
    }
    const auto watcherStatus = instance.mouse.status();
    if (!instance.reportedMouseWatcher && watcherStatus != MouseActivity::Status::starting) {
        log(watcherStatus == MouseActivity::Status::ready
            ? "Physical mouse override watcher ready"
            : "Physical mouse override unavailable; gaze movement disabled for safety");
        instance.reportedMouseWatcher = true;
    }
    instance.mouse.watch(s.gate.enabled ? window : nullptr);
    if (s.gate.enabled) {
        if (watcherStatus != MouseActivity::Status::ready) return;
        const bool override = s.mousePriority.paused(GetTickCount64(), instance.mouse.latest(), mouseButtonHeld());
        if (override) {
            if (!s.mouseOverridden) log("Physical mouse override active");
            s.mouseOverridden = true;
            return;
        }
        if (s.mouseOverridden) {
            s.mouseOverridden = false;
            s.smoother.reset();
            s.seedFromMouse = true;
            log("Physical mouse override ended; gaze resumes");
        }
    }

    Point2 gaze{};
    XrTime now{};
    const bool tracked = (capturing || s.gate.enabled || !s.reportedSample) && sampleGaze(handle, s, gaze, now);
    if (capturing) {
        if (tracked) {
            s.readings[s.nextReading] = {gaze, now};
            s.nextReading = (s.nextReading + 1) % s.readings.size();
        }
        if (capture && tracked) capturePoint(s, window, shape, origin, now);
        else if (capture) {
            log("Calibration point rejected: no fresh gaze, retry this point");
            Beep(330, 70);
        }
        return;
    }
    if (!s.gate.enabled || !tracked) return;
    const auto point = s.calibration.apply(gaze);
    if (!inClient(point)) return;
    if (s.seedFromMouse) {
        POINT cursor{};
        if (!GetCursorPos(&cursor)) return;
        const Point2 current{static_cast<double>(cursor.x - origin.x) / (shape.width - 1),
                             static_cast<double>(cursor.y - origin.y) / (shape.height - 1)};
        if (!inClient(current)) return;
        s.smoother.update(current, now);
        s.seedFromMouse = false;
    }
    if (s.mousePriority.paused(GetTickCount64(), instance.mouse.latest(), mouseButtonHeld())) return;
    if (movePointer(window, s.smoother.update(point, now))) {
        if (!s.reportedMove) {
            s.reportedMove = true;
            log("DCS pointer move submitted");
        }
    } else if (!s.reportedMoveFailure) {
        s.reportedMoveFailure = true;
        log("Pointer move not accepted; check DCS focus and window");
    }
}

XRAPI_ATTR XrResult XRAPI_CALL createSession(XrInstance handle, const XrSessionCreateInfo* info, XrSession* output) {
    std::lock_guard lock(guard);
    const auto next = proc<PFN_xrCreateSession>(handle, "xrCreateSession");
    const auto result = next(handle, info, output);
    if (XR_SUCCEEDED(result)) {
        try {
            sessions.try_emplace(*output).first->second.owner = handle;
            instances.at(handle).mouse.start();
            log("Application session created (pointer OFF)");
        } catch (...) {
            proc<PFN_xrDestroySession>(handle, "xrDestroySession")(*output);
            return XR_ERROR_OUT_OF_MEMORY;
        }
    }
    return result;
}

XRAPI_ATTR XrResult XRAPI_CALL destroySession(XrSession handle) {
    std::lock_guard lock(guard);
    const auto session = sessions.find(handle);
    if (session == sessions.end()) return XR_ERROR_HANDLE_INVALID;
    instances.at(session->second.owner).mouse.watch(nullptr);
    const auto result = proc<PFN_xrDestroySession>(session->second.owner, "xrDestroySession")(handle);
    if (XR_SUCCEEDED(result)) sessions.erase(session);
    return result;
}

XRAPI_ATTR XrResult XRAPI_CALL beginSession(XrSession handle, const XrSessionBeginInfo* info) {
    std::lock_guard lock(guard);
    const auto session = sessions.find(handle);
    if (session == sessions.end()) return XR_ERROR_HANDLE_INVALID;
    const auto result = proc<PFN_xrBeginSession>(session->second.owner, "xrBeginSession")(handle, info);
    if (XR_SUCCEEDED(result)) session->second.views = info->primaryViewConfigurationType;
    return result;
}

XRAPI_ATTR XrResult XRAPI_CALL endSession(XrSession handle) {
    std::lock_guard lock(guard);
    const auto session = sessions.find(handle);
    if (session == sessions.end()) return XR_ERROR_HANDLE_INVALID;
    instances.at(session->second.owner).mouse.watch(nullptr);
    session->second.gate.update(false, false);
    session->second.mode = CaptureMode::off;
    session->second.smoother.reset();
    return proc<PFN_xrEndSession>(session->second.owner, "xrEndSession")(handle);
}

XRAPI_ATTR XrResult XRAPI_CALL suggest(XrInstance handle, const XrInteractionProfileSuggestedBinding* info) {
    std::lock_guard lock(guard);
    const auto next = proc<PFN_xrSuggestInteractionProfileBindings>(handle, "xrSuggestInteractionProfileBindings");
    const auto result = next(handle, info);
    auto& instance = instances.at(handle);
    if (XR_SUCCEEDED(result) && createGazeAction(handle, instance) && info->interactionProfile == instance.profile) {
        try {
            instance.appGazeBindings.clear();
            if (info->countSuggestedBindings)
                instance.appGazeBindings.assign(info->suggestedBindings, info->suggestedBindings + info->countSuggestedBindings);
        } catch (...) {
            // Do not replace a binding list we failed to preserve.
            instance.gaze = XR_NULL_HANDLE;
        }
    }
    return result;
}

XRAPI_ATTR XrResult XRAPI_CALL attach(XrSession handle, const XrSessionActionSetsAttachInfo* info) {
    std::lock_guard lock(guard);
    const auto session = sessions.find(handle);
    if (session == sessions.end()) return XR_ERROR_HANDLE_INVALID;
    auto& s = session->second;
    auto& instance = instances.at(s.owner);
    const auto next = proc<PFN_xrAttachSessionActionSets>(s.owner, "xrAttachSessionActionSets");
    if (s.attached || !createGazeAction(s.owner, instance)) return next(handle, info);
    try {
        auto bindings = instance.appGazeBindings;
        bindings.push_back({instance.gaze, instance.path});
        auto suggestion = xr<XrInteractionProfileSuggestedBinding>(XR_TYPE_INTERACTION_PROFILE_SUGGESTED_BINDING);
        suggestion.interactionProfile = instance.profile;
        suggestion.countSuggestedBindings = static_cast<uint32_t>(bindings.size());
        suggestion.suggestedBindings = bindings.data();
        if (XR_FAILED(proc<PFN_xrSuggestInteractionProfileBindings>(s.owner, "xrSuggestInteractionProfileBindings")(
                s.owner, &suggestion))) {
            log("Gaze binding rejected; original application action sets kept");
            return next(handle, info);
        }
        const auto createSpace = proc<PFN_xrCreateActionSpace>(s.owner, "xrCreateActionSpace");
        const auto createView = proc<PFN_xrCreateReferenceSpace>(s.owner, "xrCreateReferenceSpace");
        auto gaze = xr<XrActionSpaceCreateInfo>(XR_TYPE_ACTION_SPACE_CREATE_INFO);
        gaze.action = instance.gaze;
        gaze.poseInActionSpace.orientation.w = 1;
        auto view = xr<XrReferenceSpaceCreateInfo>(XR_TYPE_REFERENCE_SPACE_CREATE_INFO);
        view.referenceSpaceType = XR_REFERENCE_SPACE_TYPE_VIEW;
        view.poseInReferenceSpace.orientation.w = 1;
        const bool hasSpaces = XR_SUCCEEDED(createSpace(handle, &gaze, &s.gaze)) &&
                               XR_SUCCEEDED(createView(handle, &view, &s.view));
        if (!hasSpaces) {
            log("Could not create gaze/view space; original action sets kept");
            return next(handle, info);
        }
        std::vector<XrActionSet> sets;
        if (info->countActionSets) sets.assign(info->actionSets, info->actionSets + info->countActionSets);
        sets.push_back(instance.set);
        auto merged = *info;
        merged.countActionSets = static_cast<uint32_t>(sets.size());
        merged.actionSets = sets.data();
        const auto result = next(handle, &merged);
        if (XR_SUCCEEDED(result)) {
            s.attached = true;
            log("Gaze action appended to application action sets");
        } else {
            log("Combined action attachment rejected; trying original application action sets");
            return next(handle, info);
        }
        return result;
    } catch (...) {
        return next(handle, info);
    }
}

XRAPI_ATTR XrResult XRAPI_CALL sync(XrSession handle, const XrActionsSyncInfo* info) {
    std::lock_guard lock(guard);
    const auto session = sessions.find(handle);
    if (session == sessions.end()) return XR_ERROR_HANDLE_INVALID;
    auto& s = session->second;
    auto& instance = instances.at(s.owner);
    const auto next = proc<PFN_xrSyncActions>(s.owner, "xrSyncActions");
    if (!s.attached) return next(handle, info);
    try {
        std::vector<XrActiveActionSet> sets;
        if (info->countActiveActionSets)
            sets.assign(info->activeActionSets, info->activeActionSets + info->countActiveActionSets);
        sets.push_back({instance.set, XR_NULL_PATH});
        auto merged = *info;
        merged.countActiveActionSets = static_cast<uint32_t>(sets.size());
        merged.activeActionSets = sets.data();
        const auto result = next(handle, &merged);
        const auto window = result == XR_SUCCESS && !instance.dryRun ? foregroundGame() : nullptr;
        if (result == XR_SUCCESS) {
            if (!s.reportedFocus) {
                s.reportedFocus = true;
                log("Application is synchronizing gaze actions");
            }
            updatePointer(handle, s, instance, window);
        } else {
            instance.mouse.watch(nullptr);
            s.gate.update(false, false);
            s.previousCalibrationChord = true;
            s.previousTrimChord = true;
            s.smoother.reset();
            if (s.mode != CaptureMode::off) {
                s.mode = CaptureMode::off;
                log("Calibration cancelled: VR session lost focus");
            }
        }
        return result;
    } catch (...) {
        instance.mouse.watch(nullptr);
        s.gate.update(false, false);
        return next(handle, info);
    }
}

XRAPI_ATTR XrResult XRAPI_CALL destroyInstance(XrInstance handle) {
    std::lock_guard lock(guard);
    auto instance = instances.find(handle);
    if (instance != instances.end()) instance->second.mouse.watch(nullptr);
    const auto result = proc<PFN_xrDestroyInstance>(handle, "xrDestroyInstance")(handle);
    if (XR_SUCCEEDED(result)) {
        for (auto it = sessions.begin(); it != sessions.end();) {
            if (it->second.owner == handle) it = sessions.erase(it);
            else ++it;
        }
        if (instance != instances.end()) {
            auto& mouse = instance->second.mouse;
            if (mouse.status() != MouseActivity::Status::unavailable) {
                log(mouse.stop() ? "Physical mouse override watcher stopped"
                                 : "Physical mouse override watcher releasing asynchronously");
            }
            instances.erase(instance);
        }
    }
    return result;
}

XRAPI_ATTR XrResult XRAPI_CALL getProc(XrInstance handle, const char* name, PFN_xrVoidFunction* output) {
    if (!name || !output) return XR_ERROR_VALIDATION_FAILURE;
    std::lock_guard lock(guard);
    const auto instance = instances.find(handle);
    const auto next = instance != instances.end() ? instance->second.next : globalNext;
    if (!next) return XR_ERROR_FUNCTION_UNSUPPORTED;
    const auto result = next(handle, name, output);
    if (XR_FAILED(result) || instance == instances.end()) return result;
#define HOOK(api, fn) if (std::strcmp(name, #api) == 0) *output = reinterpret_cast<PFN_xrVoidFunction>(fn)
    HOOK(xrDestroyInstance, destroyInstance);
    if (instance->second.enabled) {
        HOOK(xrCreateSession, createSession);
        HOOK(xrDestroySession, destroySession);
        HOOK(xrBeginSession, beginSession);
        HOOK(xrEndSession, endSession);
        HOOK(xrSuggestInteractionProfileBindings, suggest);
        HOOK(xrAttachSessionActionSets, attach);
        HOOK(xrSyncActions, sync);
    }
#undef HOOK
    return result;
}

XRAPI_ATTR XrResult XRAPI_CALL createInstance(const XrInstanceCreateInfo* info, const XrApiLayerCreateInfo* chain,
                                            XrInstance* output) {
    if (!info || !chain || !chain->nextInfo || !output) return XR_ERROR_VALIDATION_FAILURE;
    const auto* link = chain->nextInfo;
    if (std::strcmp(link->layerName, layerName) != 0 || !link->nextCreateApiLayerInstance || !link->nextGetInstanceProcAddr)
        return XR_ERROR_INITIALIZATION_FAILED;
    auto nextChain = *chain;
    nextChain.nextInfo = link->next;
    std::lock_guard lock(guard);
    globalNext = link->nextGetInstanceProcAddr;

    wchar_t exe[MAX_PATH]{};
    const auto length = GetModuleFileNameW(nullptr, exe, MAX_PATH);
    const auto slash = std::wcsrchr(exe, L'\\');
    const auto filename = slash ? slash + 1 : exe;
    wchar_t testFlag[2]{};
    const bool dryRun = length < MAX_PATH && _wcsicmp(filename, L"PicoGazeProbe.exe") == 0 &&
        GetEnvironmentVariableW(L"PICO_DCS_POINTER_SELF_TEST", testFlag, 2) == 1 && testFlag[0] == L'1';
    const bool enabled = (dryRun || (length < MAX_PATH && _wcsicmp(filename, L"DCS.exe") == 0)) &&
                         picoRuntimeSelected();
    if (!enabled) return link->nextCreateApiLayerInstance(info, &nextChain, output);
    try {
        std::vector<const char*> extensions;
        auto merged = *info;
        if (info->enabledExtensionCount)
            extensions.assign(info->enabledExtensionNames, info->enabledExtensionNames + info->enabledExtensionCount);
        for (const auto* needed : {gazeExtension, timingExtension}) {
            if (std::none_of(extensions.begin(), extensions.end(), [needed](const char* name) {
                    return std::strcmp(name, needed) == 0;
                })) extensions.push_back(needed);
        }
        merged.enabledExtensionCount = static_cast<uint32_t>(extensions.size());
        merged.enabledExtensionNames = extensions.data();
        const auto result = link->nextCreateApiLayerInstance(&merged, &nextChain, output);
        if (result == XR_ERROR_EXTENSION_NOT_PRESENT && merged.enabledExtensionCount != info->enabledExtensionCount) {
            log("PICO gaze extensions unavailable; running without gaze pointer");
            return link->nextCreateApiLayerInstance(info, &nextChain, output);
        }
        if (XR_SUCCEEDED(result)) {
            try {
                auto& instance = instances.try_emplace(*output).first->second;
                instance.next = globalNext;
                instance.enabled = true;
                instance.dryRun = dryRun;
            } catch (...) {
                const auto destroy = proc<PFN_xrDestroyInstance>(*output, "xrDestroyInstance");
                if (destroy) destroy(*output);
                return XR_ERROR_OUT_OF_MEMORY;
            }
            log(dryRun ? "Layer loaded (dry run; no mouse events)" : "Layer loaded for DCS");
        }
        return result;
    } catch (...) {
        return XR_ERROR_OUT_OF_MEMORY;
    }
}
}

extern "C" __declspec(dllexport) XRAPI_ATTR XrResult XRAPI_CALL
xrNegotiateLoaderApiLayerInterface(const XrNegotiateLoaderInfo* loader, const char* name,
                                   XrNegotiateApiLayerRequest* request) {
    if (!loader || !request || !name || std::strcmp(name, layerName) != 0 ||
        loader->structType != XR_LOADER_INTERFACE_STRUCT_LOADER_INFO ||
        request->structType != XR_LOADER_INTERFACE_STRUCT_API_LAYER_REQUEST ||
        loader->structVersion != XR_LOADER_INFO_STRUCT_VERSION ||
        request->structVersion != XR_API_LAYER_INFO_STRUCT_VERSION ||
        loader->structSize < sizeof(*loader) || request->structSize < sizeof(*request) ||
        loader->minInterfaceVersion > XR_CURRENT_LOADER_API_LAYER_VERSION ||
        loader->maxInterfaceVersion < XR_CURRENT_LOADER_API_LAYER_VERSION ||
        XR_VERSION_MAJOR(loader->maxApiVersion) != 1)
        return XR_ERROR_INITIALIZATION_FAILED;
    request->layerInterfaceVersion = XR_CURRENT_LOADER_API_LAYER_VERSION;
    request->layerApiVersion = std::min(loader->maxApiVersion, XR_MAKE_VERSION(1, 1, 0));
    request->getInstanceProcAddr = getProc;
    request->createApiLayerInstance = createInstance;
    return XR_SUCCESS;
}
