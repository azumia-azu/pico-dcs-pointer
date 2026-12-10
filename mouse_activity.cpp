#define WIN32_LEAN_AND_MEAN
#include "mouse_activity.h"

#include <atomic>
#include <new>

struct MouseActivity::State {
    HANDLE stop = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    std::atomic<HWND> target{};
    std::atomic<uint64_t> latest{};
    std::atomic<Status> status{Status::starting};
    ~State() { if (stop) CloseHandle(stop); }
};

namespace {
struct StartInfo {
    std::shared_ptr<MouseActivity::State> state;
    HMODULE module{};
};
int moduleAnchor{};
thread_local MouseActivity::State* watcher{};

LRESULT CALLBACK mouseHook(int code, WPARAM message, LPARAM data) {
    if (code == HC_ACTION && watcher) {
        const auto window = watcher->target.load(std::memory_order_relaxed);
        if (window) {
            const auto& event = *reinterpret_cast<const MSLLHOOKSTRUCT*>(data);
            if (MouseActivity::isPhysical(event.flags, event.dwExtraInfo) && GetForegroundWindow() == window) {
                switch (message) {
                case WM_MOUSEMOVE:
                case WM_MOUSEWHEEL:
                case WM_MOUSEHWHEEL:
                case WM_LBUTTONDOWN: case WM_LBUTTONUP:
                case WM_RBUTTONDOWN: case WM_RBUTTONUP:
                case WM_MBUTTONDOWN: case WM_MBUTTONUP:
                case WM_XBUTTONDOWN: case WM_XBUTTONUP:
                    watcher->latest.store(GetTickCount64(), std::memory_order_relaxed);
                    break;
                }
            }
        }
    }
    return CallNextHookEx(nullptr, code, message, data);
}

DWORD WINAPI watchThread(void* raw) {
    std::unique_ptr<StartInfo> init(static_cast<StartInfo*>(raw));
    const auto module = init->module;
    auto state = std::move(init->state);
    init.reset();
    watcher = state.get();
    MSG message{};
    PeekMessageW(&message, nullptr, 0, 0, PM_NOREMOVE);
    const auto hook = SetWindowsHookExW(WH_MOUSE_LL, mouseHook, module, 0);
    if (hook) {
        state->status.store(MouseActivity::Status::ready, std::memory_order_release);
        bool running = true;
        while (running && MsgWaitForMultipleObjects(1, &state->stop, FALSE, INFINITE, QS_ALLINPUT)
                          == WAIT_OBJECT_0 + 1) {
            while (WaitForSingleObject(state->stop, 0) == WAIT_TIMEOUT &&
                   PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
                if (message.message == WM_QUIT) {
                    running = false;
                    break;
                }
                DispatchMessageW(&message);
            }
        }
        UnhookWindowsHookEx(hook);
    }
    state->status.store(MouseActivity::Status::unavailable, std::memory_order_release);
    watcher = nullptr;
    state.reset();
    FreeLibraryAndExitThread(module, 0);
}
}

MouseActivity::~MouseActivity() { stop(); }

void MouseActivity::start() noexcept {
    if (state) return;
    try {
        auto shared = std::make_shared<State>();
        if (!shared->stop) return;
        std::unique_ptr<StartInfo> init(new StartInfo{shared});
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                               reinterpret_cast<LPCWSTR>(&moduleAnchor), &init->module)) return;
        const auto module = init->module;
        auto* args = init.release();
        thread = CreateThread(nullptr, 0, watchThread, args, 0, nullptr);
        if (!thread) {
            delete args;
            FreeLibrary(module);
            return;
        }
        state = std::move(shared);
    } catch (const std::bad_alloc&) {
        // An unavailable listener must not change how the game handles mouse input.
    }
}

bool MouseActivity::stop() noexcept {
    if (!state) return true;
    state->target.store(nullptr, std::memory_order_relaxed);
    SetEvent(state->stop);
    // The thread holds a module reference if a slow hook delays teardown.
    const bool stopped = WaitForSingleObject(thread, 150) == WAIT_OBJECT_0;
    CloseHandle(thread);
    thread = nullptr;
    state.reset();
    return stopped;
}

void MouseActivity::watch(HWND window) const noexcept {
    if (state) state->target.store(window, std::memory_order_relaxed);
}

MouseActivity::Status MouseActivity::status() const noexcept {
    return state ? state->status.load(std::memory_order_acquire) : Status::unavailable;
}

uint64_t MouseActivity::latest() const noexcept {
    return state ? state->latest.load(std::memory_order_relaxed) : 0;
}
