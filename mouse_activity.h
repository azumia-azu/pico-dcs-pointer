#pragma once

#include <windows.h>
#include <cstdint>
#include <memory>

class MouseActivity {
public:
    enum class Status { unavailable, starting, ready };
    struct State;
    static constexpr ULONG_PTR injectedTag = 0x5049434F;
    static bool isPhysical(DWORD flags, ULONG_PTR tag) {
        return (flags & (LLMHF_INJECTED | LLMHF_LOWER_IL_INJECTED)) == 0 && tag != injectedTag;
    }

    MouseActivity() = default;
    ~MouseActivity();
    MouseActivity(const MouseActivity&) = delete;
    MouseActivity& operator=(const MouseActivity&) = delete;
    void start() noexcept;
    bool stop() noexcept;
    void watch(HWND window) const noexcept;
    Status status() const noexcept;
    uint64_t latest() const noexcept;

private:
    std::shared_ptr<State> state;
    HANDLE thread{};
};
