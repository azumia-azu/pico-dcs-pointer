#pragma once

#include <cmath>
#include <array>
#include <algorithm>
#include <openxr/openxr.h>

struct Point2 { double x, y; };

inline bool gazePlane(XrQuaternionf q, Point2& point) {
    const double x = -2.0 * (q.x * q.z + q.w * q.y);
    const double y = -2.0 * (q.y * q.z - q.w * q.x);
    const double z = 2.0 * (q.x * q.x + q.y * q.y) - 1.0;
    if (!(z < -0.1)) return false;
    const Point2 p{x / -z, -y / -z};
    if (!std::isfinite(p.x) || !std::isfinite(p.y)) return false;
    point = p;
    return true;
}

inline bool inClient(Point2 p) { return p.x >= 0 && p.x <= 1 && p.y >= 0 && p.y <= 1; }

struct CalibrationPoint { Point2 gaze, cursor; };
using CalibrationPoints = std::array<CalibrationPoint, 5>;

struct Calibration {
    double xx{}, xy{}, x0{}, yx{}, yy{}, y0{};

    Point2 apply(Point2 p) const { return {xx * p.x + xy * p.y + x0, yx * p.x + yy * p.y + y0}; }
    bool plausible() const {
        return xx > 0 && xx < 5 && yy > 0 && yy < 5 &&
            std::abs(xy) < xx && std::abs(yx) < yy &&
            x0 > -0.25 && x0 < 1.25 && y0 > -0.25 && y0 < 1.25;
    }
};

inline bool trimCalibration(Calibration& fit, CalibrationPoint reference) {
    const auto estimated = fit.apply(reference.gaze);
    const double dx = reference.cursor.x - estimated.x;
    const double dy = reference.cursor.y - estimated.y;
    if (!inClient(reference.cursor) || !inClient(estimated) || std::hypot(dx, dy) > 0.08) return false;
    auto adjusted = fit;
    adjusted.x0 += dx;
    adjusted.y0 += dy;
    if (!adjusted.plausible()) return false;
    fit = adjusted;
    return true;
}

struct PointerSmoother {
    Point2 filtered{}, output{};
    Point2 previousRaw{}, olderRaw{}, pendingDirection{};
    XrTime sampledAt{}, pendingSince{}, followingUntil{};

    void reset() { sampledAt = pendingSince = followingUntil = 0; }

    Point2 update(Point2 input, XrTime now) {
        const auto elapsed = now - sampledAt;
        if (sampledAt == 0 || elapsed < 0) {
            reset();
            sampledAt = now;
            return output = filtered = previousRaw = olderRaw = input;
        }
        if (elapsed == 0) return output;
        sampledAt = now;
        if (elapsed > 250000000) {
            // Keep the visible position through a blink; require a second valid frame before moving.
            pendingSince = followingUntil = 0;
            olderRaw = filtered = output;
            previousRaw = input;
            return output;
        }
        const Point2 clean{
            std::clamp(input.x, std::min(previousRaw.x, olderRaw.x), std::max(previousRaw.x, olderRaw.x)),
            std::clamp(input.y, std::min(previousRaw.y, olderRaw.y), std::max(previousRaw.y, olderRaw.y))};
        olderRaw = previousRaw;
        previousRaw = input;
        const double dx = clean.x - filtered.x;
        const double dy = clean.y - filtered.y;
        const double distance = std::hypot(dx, dy);
        // Keep fixations quiet but let a deliberate jump to another control catch up quickly.
        const double fast = std::clamp((distance - 0.008) / 0.035, 0.0, 1.0);
        const double timeConstant = std::min(0.115 - 0.090 * fast,
                                             now < followingUntil ? 0.040 : 0.115);
        const double alpha = -std::expm1(-static_cast<double>(elapsed) / 1e9 / timeConstant);
        filtered.x += alpha * dx;
        filtered.y += alpha * dy;
        const Point2 delta{filtered.x - output.x, filtered.y - output.y};
        const double shift = std::hypot(delta.x, delta.y);
        if (shift >= 0.014) followingUntil = now + 140000000;
        if (now < followingUntil && shift >= 0.0012) {
            output = filtered;
            pendingSince = 0;
        } else if (shift >= 0.0028) {
            // Small changes must persist in one direction before they move a settled pointer.
            if (!pendingSince || delta.x * pendingDirection.x + delta.y * pendingDirection.y <
                0.5 * shift * std::hypot(pendingDirection.x, pendingDirection.y)) {
                pendingSince = now;
                pendingDirection = delta;
            } else if (now - pendingSince >= 75000000) {
                output = filtered;
                followingUntil = now + 140000000;
                pendingSince = 0;
            }
        } else {
            pendingSince = 0;
        }
        return output;
    }
};

inline bool fitCalibration(const CalibrationPoints& points, Calibration& output) {
    double minX = 1, maxX = 0, minY = 1, maxY = 0;
    Point2 gazeMean{}, cursorMean{};
    for (const auto& p : points) {
        if (!inClient(p.cursor) || !std::isfinite(p.gaze.x) || !std::isfinite(p.gaze.y)) return false;
        gazeMean.x += p.gaze.x;
        gazeMean.y += p.gaze.y;
        cursorMean.x += p.cursor.x;
        cursorMean.y += p.cursor.y;
        minX = std::min(minX, p.cursor.x);
        maxX = std::max(maxX, p.cursor.x);
        minY = std::min(minY, p.cursor.y);
        maxY = std::max(maxY, p.cursor.y);
    }
    if (maxX - minX < 0.20 || maxY - minY < 0.20) return false;
    gazeMean.x /= points.size();
    gazeMean.y /= points.size();
    cursorMean.x /= points.size();
    cursorMean.y /= points.size();
    double xx = 0, xy = 0, yy = 0, dxX = 0, dyX = 0, dxY = 0, dyY = 0;
    for (const auto& p : points) {
        const double x = p.gaze.x - gazeMean.x, y = p.gaze.y - gazeMean.y;
        const double u = p.cursor.x - cursorMean.x, v = p.cursor.y - cursorMean.y;
        xx += x*x;
        xy += x*y;
        yy += y*y;
        dxX += x*u;
        dyX += y*u;
        dxY += x*v;
        dyY += y*v;
    }
    const double det = xx * yy - xy * xy;
    if (xx < 0.01 || yy < 0.01 || det <= 0.05 * xx * yy) return false;
    Calibration result{};
    result.xx = (yy * dxX - xy * dyX) / det;
    result.xy = (xx * dyX - xy * dxX) / det;
    result.yx = (yy * dxY - xy * dyY) / det;
    result.yy = (xx * dyY - xy * dxY) / det;
    result.x0 = cursorMean.x - result.xx * gazeMean.x - result.xy * gazeMean.y;
    result.y0 = cursorMean.y - result.yx * gazeMean.x - result.yy * gazeMean.y;
    if (!result.plausible()) return false;
    for (const auto& p : points) {
        const auto predicted = result.apply(p.gaze);
        if (std::hypot(predicted.x - p.cursor.x, predicted.y - p.cursor.y) > 0.045) return false;
    }
    output = result;
    return true;
}

struct PointerGate {
    bool enabled = false;
    bool previousChord = true; // Require a release before the first press.

    bool update(bool foreground, bool chord) {
        if (!foreground) {
            enabled = false;
            previousChord = true;
        } else {
            if (chord && !previousChord) enabled = !enabled;
            previousChord = chord;
        }
        return enabled;
    }
};
