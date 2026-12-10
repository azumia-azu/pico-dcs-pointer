#pragma once

#include <cstdint>

struct MousePriority {
    static constexpr uint64_t idleMs = 1250;
    uint64_t lastHeld{};

    bool paused(uint64_t now, uint64_t physicalEvent, bool buttonHeld) {
        if (buttonHeld) lastHeld = now;
        return buttonHeld || recent(now, physicalEvent) || recent(now, lastHeld);
    }

    static bool recent(uint64_t now, uint64_t event) {
        return event != 0 && (event > now || now - event < idleMs);
    }
};
