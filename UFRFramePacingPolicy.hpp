// Pure frame-pacing policy used by runtime and fixture tests.
#pragma once

#include <algorithm>

namespace UFRFramePacing {

inline int TargetFPS(int foregroundFPS, int producerFPS, int backgroundFPS) {
    if (producerFPS > 0) return producerFPS;
    return backgroundFPS > 0 ? std::min(foregroundFPS, backgroundFPS) : foregroundFPS;
}

inline int VSyncCount(int configuredCount, int producerCount, int backgroundFPS) {
    if (producerCount >= 0) return producerCount;
    return backgroundFPS > 0 ? 0 : configuredCount;
}

// Unified CADisplayLink target rate selection:
// - Background throttling takes precedence (e.g. 15 Hz when unfocused).
// - Otherwise foreground explicit targets (e.g. 30/60/80/120 Hz) lift iOS 60 Hz
//   CADisplayLink caps when requested; 0 means restore original display link.
inline int DisplayLinkTargetFPS(int foregroundFPS, int backgroundFPS, bool foregroundOverrideEnabled) {
    if (backgroundFPS > 0) return std::clamp(backgroundFPS, 1, 240);
    if (!foregroundOverrideEnabled || foregroundFPS <= 0) return 0;
    return std::clamp(foregroundFPS, 1, 240);
}

// Align foreground CADisplayLink refresh request with the active 2x FrameGen
// output grid (e.g. 40->80 Hz, 30->60 Hz, 60->120 Hz) so ProMotion is not
// pulled to 120 Hz while the Pacer targets a lower output cadence, and so a
// 60 FPS in-game limit never caps an active 60->120 Hz FrameGen output grid.
inline int ForegroundDisplayLinkFPS(int foregroundFPS, int fgProducerFPS, bool syncDisplayLink) {
    if (syncDisplayLink && fgProducerFPS > 0) {
        return std::clamp(fgProducerFPS * 2, 1, 240);
    }
    return foregroundFPS > 0 ? std::clamp(foregroundFPS, 1, 240) : 0;
}

// Absolute-deadline presentation pacer for FG OFF sub-native caps (e.g. 60 or 90 FPS
// on a 120 Hz ProMotion display). Keeps DisplayLink at screenMaxHz to prevent ProMotion
// 48 Hz / 40 Hz downshifts while presenting on monotonic deadlines anchored to real time.
// Snaps cleanly on GPU overload or missed callbacks (>1.5 periods behind) with zero drift.
struct AbsoluteDeadlinePacer {
    double nextDeadline = 0.0;
    int lastTargetFps = 0;

    void reset() {
        nextDeadline = 0.0;
        lastTargetFps = 0;
    }

    double nextTarget(double now, int targetFps, int screenMaxHz, double lastPresented = 0.0) {
        if (!(now > 0.0) || targetFps <= 0 || screenMaxHz <= 0 || targetFps >= screenMaxHz) {
            reset();
            return 0.0;
        }
        const double period = 1.0 / static_cast<double>(targetFps);
        if (lastTargetFps != targetFps || nextDeadline <= 0.0 || now > nextDeadline + period * 1.5) {
            const double anchor = (lastPresented > 0.0 && lastPresented <= now && (now - lastPresented) <= period)
                ? lastPresented : now;
            nextDeadline = anchor + period;
            lastTargetFps = targetFps;
        } else {
            nextDeadline += period;
        }
        if (nextDeadline < now + 0.0005) {
            nextDeadline = now + 0.0005;
        }
        return nextDeadline;
    }
};

} // namespace UFRFramePacing
