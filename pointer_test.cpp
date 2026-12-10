#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <cstdio>
#include "pointer_math.h"
#include "mouse_activity.h"
#include "mouse_priority.h"

bool physicalMousePriority() {
    if (!MouseActivity::isPhysical(0, 0) ||
        MouseActivity::isPhysical(LLMHF_INJECTED, 0) ||
        MouseActivity::isPhysical(LLMHF_LOWER_IL_INJECTED, 0) ||
        MouseActivity::isPhysical(0, MouseActivity::injectedTag)) return false;
    MousePriority arbiter;
    return !arbiter.paused(1000, 0, false) &&
        arbiter.paused(1000, 1000, false) &&
        arbiter.paused(2249, 1000, false) &&
        !arbiter.paused(2250, 1000, false) &&
        arbiter.paused(4000, 0, true) &&
        arbiter.paused(6000, 0, true) &&
        arbiter.paused(7249, 0, false) &&
        !arbiter.paused(7250, 0, false) &&
        arbiter.paused(8000, 8001, false);
}

bool stableFixation() {
    PointerSmoother filter;
    XrTime time = 1000000000;
    constexpr XrTime step = 11111111;
    constexpr Point2 anchor{0.5, 0.5};
    filter.update(anchor, time);
    const auto same = [](Point2 a, Point2 b) { return a.x == b.x && a.y == b.y; };
    if (!same(filter.update({0.64, 0.39}, time += step), anchor)) {
        std::fputs("Fixation: one anomalous frame moved the pointer\n", stderr);
        return false;
    }
    for (int i = 0; i < 216; ++i) {
        const double drift = 0.0035 * std::sin(i * 0.21);
        if (!same(filter.update({anchor.x + drift, anchor.y - drift * 0.6}, time += step), anchor)) {
            std::fprintf(stderr, "Fixation: bounded drift moved the pointer at sample %d\n", i);
            return false;
        }
    }
    constexpr Point2 neighbor{0.507, 0.497};
    Point2 result{};
    for (int i = 0; i < 27; ++i) result = filter.update(neighbor, time += step);
    const double error = std::hypot(result.x - neighbor.x, result.y - neighbor.y);
    if (error > 0.0018) {
        std::fprintf(stderr, "Fixation: nearby switch residual %.6f after 300 ms\n", error);
        return false;
    }
    if (!same(filter.update({0.42, 0.63}, time += 320000000), result)) {
        std::fputs("Fixation: moved on the first frame after tracking loss\n", stderr);
        return false;
    }
    for (int i = 0; i < 18; ++i) result = filter.update({0.42, 0.63}, time += step);
    const double recoveryError = std::hypot(result.x - 0.42, result.y - 0.63);
    if (recoveryError <= 0.004) return true;
    std::fprintf(stderr, "Fixation: reacquisition residual %.6f after 200 ms\n", recoveryError);
    return false;
}

int main() {
    if (!physicalMousePriority()) {
        std::fputs("FAIL: mouse override ignored real input, captured injected input, or expired before release\n", stderr);
        return 1;
    }
    if (!stableFixation()) {
        std::fputs("FAIL: fixation spike/drift, nearby switch, or blink reacquisition\n", stderr);
        return 1;
    }
    Point2 p{};
    if (!gazePlane({0, 0, 0, 1}, p) || p.x != 0 || p.y != 0 ||
        !gazePlane({0, 0.130526f, 0, 0.991445f}, p) || p.x >= 0 ||
        !gazePlane({0, -0.130526f, 0, 0.991445f}, p) || p.x <= 0 ||
        !gazePlane({0.130526f, 0, 0, 0.991445f}, p) || p.y >= 0 ||
        !gazePlane({-0.130526f, 0, 0, 0.991445f}, p) || p.y <= 0 ||
        gazePlane({0, 1, 0, 0}, p) || inClient({1.1, 0.5})) {
        std::fputs("FAIL: gaze plane or invalid input rejection\n", stderr);
        return 1;
    }
    const Calibration expected{0.68, 0.12, 0.56, -0.07, 0.45, 0.39};
    CalibrationPoints points{{{{0, 0}, {}}, {{-0.4, 0}, {}}, {{0.4, 0}, {}},
                              {{0, -0.4}, {}}, {{0, 0.4}, {}}}};
    for (auto& point : points) point.cursor = expected.apply(point.gaze);
    Calibration fit{};
    if (!fitCalibration(points, fit)) {
        std::fputs("FAIL: rejected a usable skewed, offset five-point calibration\n", stderr);
        return 1;
    }
    const auto pExpected = expected.apply({0.22, -0.18});
    const auto pActual = fit.apply({0.22, -0.18});
    if (std::hypot(pActual.x - pExpected.x, pActual.y - pExpected.y) > 1e-9) {
        std::fputs("FAIL: missed an independent target between calibration points\n", stderr);
        return 1;
    }
    auto inconsistent = points;
    inconsistent[0].cursor.x += 0.2;
    auto tooNarrow = points;
    for (auto& point : tooNarrow) point.cursor.y = 0.50 + 0.1 * point.gaze.y;
    auto straightLine = points;
    for (auto& point : straightLine) point.gaze.y = point.gaze.x;
    auto reversed = points;
    for (auto& point : reversed) point.cursor.x = 1 - point.cursor.x;
    if (fitCalibration(inconsistent, fit) || fitCalibration(tooNarrow, fit) ||
        fitCalibration(straightLine, fit) || fitCalibration(reversed, fit)) {
        std::fputs("FAIL: accepted inconsistent, narrow, collinear, or reversed calibration\n", stderr);
        return 1;
    }
    const auto beforeTrim = fit.apply({0.22, -0.18});
    const CalibrationPoint reference{{0, 0}, {0.575, 0.380}};
    if (!trimCalibration(fit, reference) ||
        std::hypot(fit.apply(reference.gaze).x - reference.cursor.x,
                   fit.apply(reference.gaze).y - reference.cursor.y) > 1e-9 ||
        std::hypot(fit.apply({0.22, -0.18}).x - beforeTrim.x - 0.015,
                   fit.apply({0.22, -0.18}).y - beforeTrim.y + 0.010) > 1e-9 ||
        trimCalibration(fit, {{0, 0}, {0.92, 0.93}}) ||
        trimCalibration(fit, {{0, 0}, {1.01, 0.38}})) {
        std::fputs("FAIL: trim should translate both axes without changing scale or accepting a distant point\n", stderr);
        return 1;
    }
    PointerSmoother smooth;
    XrTime time = 1000000000;
    smooth.update({0.5, 0.5}, time);
    for (int i = 0; i < 120; ++i) {
        time += 11111111;
        const double noise = i % 2 == 0 ? 0.006 : -0.006;
        const auto position = smooth.update({0.5 + noise, 0.5 - noise}, time);
        if (std::hypot(position.x - 0.5, position.y - 0.5) > 0.002) {
            std::fputs("FAIL: stationary noise moved the pointer too far\n", stderr);
            return 1;
        }
    }
    const auto beforeJump = smooth.update({0.5, 0.5}, time += 11111111);
    const auto first = smooth.update({0.8, 0.3}, time += 11111111);
    const auto confirmed = smooth.update({0.8, 0.3}, time += 11111111);
    for (int i = 0; i < 11; ++i)
        p = smooth.update({0.8, 0.3}, time += 11111111);
    if (!(std::abs(first.x - beforeJump.x) < 0.002 && confirmed.x > 0.55 && confirmed.x < 0.8 &&
          std::hypot(p.x - 0.8, p.y - 0.3) < 0.015)) {
        std::fputs("FAIL: intentional pointer movement is either discontinuous or too slow\n", stderr);
        return 1;
    }
    const auto reacquired = smooth.update({0.2, 0.3}, time += 300000000);
    smooth.reset();
    const auto reset = smooth.update({0.7, 0.8}, time += 11111111);
    if (reacquired.x != p.x || reacquired.y != p.y || reset.x != 0.7 || reset.y != 0.8) {
        std::fputs("FAIL: stale or manually reset smoothing history was reused\n", stderr);
        return 1;
    }
    PointerGate gate;
    if (gate.update(true, true) || gate.update(true, false) ||
        !gate.update(true, true) || !gate.update(true, true) || !gate.update(true, false) ||
        gate.update(true, true) || gate.update(true, false) || !gate.update(true, true) ||
        gate.update(false, false) || gate.update(true, true) || gate.update(true, false) ||
        !gate.update(true, true)) {
        std::fputs("FAIL: toggle edge, loss of focus or restart gate\n", stderr);
        return 1;
    }
    std::puts("PASS: mouse priority, injected input rejection, button hold, calibration, fixation, and focus gate");
    return 0;
}
