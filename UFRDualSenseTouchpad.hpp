// Touchpad report decoding and managed Vector2 bridge types.
#pragma once

#include "UFRDualSenseProtocol.hpp"
#include <mutex>

namespace ufrds {
inline constexpr uint32_t touchpadButton = 0x20000u;

// Native UnityEngine.Vector2 has this two-float layout. Use metadata validation
// before passing it through a managed hook or runtime_invoke.
struct TouchpadPosition {
    float x = 0, y = 0;
};
static_assert(sizeof(TouchpadPosition) == 8, "Unity Vector2 touchpad ABI");

inline bool touchpadPosition(const Touchpad& state, int32_t index, TouchpadPosition& result)
{
    result = {};
    if (!state.available || index < 0 || size_t(index) >= state.points.size()) return false;
    const auto& point = state.points[size_t(index)];
    if (!point.active) return false;
    // PC Rewired DualSenseDriver's actual TouchpadInfo bounds are 1912/941,
    // invertY=true, rather than the HID panel's advertised physical dimensions.
    // Its CalculateTouch calls ValueInNewRange, which clamps before rescaling.
    // Evidence: validation/20261018-dualsense-pcm/touchpad-pc-disasm.txt,
    // RVA 0xcdb5d61 (bounds), 0xcdbecf0 (Y flip), 0xcc9a6bc (clamp/rescale).
    result.x = float(point.x > 1912 ? 1912 : point.x) / 1912.0f;
    result.y = point.y >= 941 ? 0.0f : float(941 - point.y) / 941.0f;
    return true;
}

struct TouchpadSnapshot {
    Touchpad state{};
    uint64_t timestampMs = 0;
    uint32_t presses = 0, generation = 0;
    bool hasReport = false;
};

// IOHID callbacks and Unity input updates run on different threads. Publish both
// contacts, their validity and click edges together; a partial two-atomic sample
// could otherwise combine the contact ID from one report with another position.
class TouchpadMailbox {
public:
    void publish(const Input& input, uint64_t timestampMs) {
        std::lock_guard<std::mutex> guard(mutex_);
        if (input.touchpad.pressed && (!sample_.hasReport || !sample_.state.pressed)) ++sample_.presses;
        sample_.state = input.touchpad;
        sample_.timestampMs = timestampMs;
        sample_.hasReport = true;
    }
    TouchpadSnapshot snapshot() const {
        std::lock_guard<std::mutex> guard(mutex_);
        return sample_;
    }
    void reset() {
        std::lock_guard<std::mutex> guard(mutex_);
        uint32_t generation = sample_.generation + 1;
        sample_ = {};
        sample_.generation = generation;
    }
private:
    mutable std::mutex mutex_;
    TouchpadSnapshot sample_{};
};

// Advance once per game input update, before the game's key checks. Press counts
// preserve a complete click between updates. Queries are side-effect-free.
struct TouchpadButtonFrame {
    uint32_t presses = 0, generation = 0;
    bool held = false, down = false, up = false, valid = false;
    void advance(const TouchpadSnapshot& sample, bool available) {
        available = available && sample.hasReport;
        bool continuous = available && valid && generation == sample.generation;
        bool pressed = available && sample.state.pressed;
        down = continuous && presses != sample.presses;
        up = continuous && ((held && !pressed) || (down && (held || !pressed)));
        held = pressed;
        presses = sample.presses;
        generation = sample.generation;
        valid = available;
    }
    bool get(int32_t keyState) const {
        if (!valid) return false;
        return keyState == 0 ? held : keyState == 1 ? down : keyState == 2 ? up : false;
    }
};

enum class TouchpadSwipeKind { None, Start, Move, End };
struct TouchpadSwipeEvent {
    TouchpadSwipeKind kind = TouchpadSwipeKind::None;
    TouchpadPosition position{}, delta{};
};

// Equivalent to the PC/iOS InputManager._ControllerTouchPanelTick state machine:
// slot zero starts; following frames emit (position-last, position); lift ends.
// There is no threshold, axis shortcut, second-finger promotion or ID gesture.
// Prefer feeding the existing Rewired GetTouchPosition hook into the original
// tick. This tracker is useful when the iOS controller has no extension object.
class TouchpadSwipeTracker {
public:
    TouchpadSwipeEvent advance(const Touchpad& state, bool available) {
        TouchpadSwipeEvent event;
        if (!available || !touchpadPosition(state, 0, event.position)) {
            if (swiping_) event.kind = TouchpadSwipeKind::End;
            swiping_ = false;
            return event;
        }
        event.kind = swiping_ ? TouchpadSwipeKind::Move : TouchpadSwipeKind::Start;
        if (swiping_) event.delta = {event.position.x-last_.x, event.position.y-last_.y};
        last_ = event.position;
        swiping_ = true;
        return event;
    }
    bool swiping() const { return swiping_; }
    void reset() { swiping_ = false; last_ = {}; }
private:
    bool swiping_ = false;
    TouchpadPosition last_{};
};
} // namespace ufrds
