// Platform-neutral desktop input state shared by Catalyst collectors.
#pragma once

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <mutex>

// Small platform-neutral input state used by the Catalyst collectors and by
// the native fixture.  Edges are consumed when queried, matching Unity's
// GetMouseButtonDown/GetMouseButtonUp semantics for one frame.
constexpr float UFR_DESKTOP_SCROLL_LIMIT = 32.0f;

// Input uses bottom-left coordinates in both the source and destination.
inline bool ufr_desktop_remap_pointer(double& x, double& y, double sourceWidth,
                                      double sourceHeight, int32_t width, int32_t height)
{
    if (!std::isfinite(x) || !std::isfinite(y) ||
        !std::isfinite(sourceWidth) || !std::isfinite(sourceHeight) ||
        sourceWidth <= 0 || sourceHeight <= 0 ||
        width < 64 || width > 8192 || height < 64 || height > 8192)
        return false;
    x *= width / sourceWidth;
    y *= height / sourceHeight;
    return true;
}

struct UFRDesktopScroll {
    float x = 0.0f;
    float y = 0.0f;
};

class UFRDesktopInputState {
public:
    static constexpr unsigned kButtonCount = 8;

    void buttonChanged(unsigned index, bool pressed)
    {
        if (index >= kButtonCount) return;
        std::lock_guard<std::mutex> lock(mutex_);
        bool previous = held_[index];
        if (previous == pressed) return;
        held_[index] = pressed;
        const auto until = std::chrono::steady_clock::now() + kEdgeHold;
        if (pressed) downUntil_[index] = until;
        else upUntil_[index] = until;
    }

    bool button(unsigned index) const
    {
        if (index >= kButtonCount) return false;
        std::lock_guard<std::mutex> lock(mutex_);
        return held_[index];
    }

    bool buttonDown(unsigned index)
    {
        if (index >= kButtonCount) return false;
        std::lock_guard<std::mutex> lock(mutex_);
        return std::chrono::steady_clock::now() < downUntil_[index];
    }

    bool buttonUp(unsigned index)
    {
        if (index >= kButtonCount) return false;
        std::lock_guard<std::mutex> lock(mutex_);
        return std::chrono::steady_clock::now() < upUntil_[index];
    }

    uint32_t buttonsMask() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        uint32_t mask = 0;
        for (unsigned index = 0; index < kButtonCount; ++index)
            if (held_[index]) mask |= (1u << index);
        return mask;
    }

    bool anyButton() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (unsigned index = 0; index < kButtonCount; ++index)
            if (held_[index]) return true;
        return false;
    }

    bool anyButtonDown() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto now = std::chrono::steady_clock::now();
        for (unsigned index = 0; index < kButtonCount; ++index)
            if (now < downUntil_[index]) return true;
        return false;
    }

    void clearEdges()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        downUntil_.fill(std::chrono::steady_clock::time_point::min());
        upUntil_.fill(std::chrono::steady_clock::time_point::min());
    }

    void reset()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        held_.fill(false);
        downUntil_.fill(std::chrono::steady_clock::time_point::min());
        upUntil_.fill(std::chrono::steady_clock::time_point::min());
        scroll_ = {};
    }

    void addScroll(float x, float y)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (std::isfinite(x)) scroll_.x = clampScroll(scroll_.x + x);
        if (std::isfinite(y)) scroll_.y = clampScroll(scroll_.y + y);
    }

    UFRDesktopScroll takeScroll()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        UFRDesktopScroll result = scroll_;
        scroll_ = {};
        return result;
    }

private:
    static constexpr auto kEdgeHold = std::chrono::milliseconds(250);
    static float clampScroll(float value)
    {
        if (!std::isfinite(value)) return 0.0f;
        return std::clamp(value, -UFR_DESKTOP_SCROLL_LIMIT, UFR_DESKTOP_SCROLL_LIMIT);
    }

    std::array<bool, kButtonCount> held_{};
    std::array<std::chrono::steady_clock::time_point, kButtonCount> downUntil_{};
    std::array<std::chrono::steady_clock::time_point, kButtonCount> upUntil_{};
    UFRDesktopScroll scroll_{};
    mutable std::mutex mutex_;
};

class UFRDesktopKeyboardState {
public:
    static constexpr unsigned kKeyCount = 512;

    void keyChanged(unsigned key, bool pressed)
    {
        if (key >= kKeyCount) return;
        std::lock_guard<std::mutex> lock(mutex_);
        if (held_[key] == pressed) return;
        held_[key] = pressed;
        const auto until = std::chrono::steady_clock::now() + kEdgeHold;
        if (pressed) downUntil_[key] = until;
        else upUntil_[key] = until;
    }

    bool key(unsigned key) const
    {
        if (key >= kKeyCount) return false;
        std::lock_guard<std::mutex> lock(mutex_);
        return held_[key];
    }

    bool keyDown(unsigned key)
    {
        if (key >= kKeyCount) return false;
        std::lock_guard<std::mutex> lock(mutex_);
        return std::chrono::steady_clock::now() < downUntil_[key];
    }

    bool keyUp(unsigned key)
    {
        if (key >= kKeyCount) return false;
        std::lock_guard<std::mutex> lock(mutex_);
        return std::chrono::steady_clock::now() < upUntil_[key];
    }

    bool anyKey() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        for (unsigned key = 0; key < kKeyCount; ++key)
            if (held_[key]) return true;
        return false;
    }

    bool anyKeyDown() const
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const auto now = std::chrono::steady_clock::now();
        for (unsigned key = 0; key < kKeyCount; ++key)
            if (now < downUntil_[key]) return true;
        return false;
    }

    void reset()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        held_.fill(false);
        downUntil_.fill(std::chrono::steady_clock::time_point::min());
        upUntil_.fill(std::chrono::steady_clock::time_point::min());
    }

private:
    static constexpr auto kEdgeHold = std::chrono::milliseconds(250);
    std::array<bool, kKeyCount> held_{};
    std::array<std::chrono::steady_clock::time_point, kKeyCount> downUntil_{};
    std::array<std::chrono::steady_clock::time_point, kKeyCount> upUntil_{};
    mutable std::mutex mutex_;
};

inline bool UFRDesktopShouldSuppressTouches(bool cursorVisible)
{
    return !cursorVisible;
}

// Quartz balances hide/show calls with a counter. Unity can set both lock
// and visibility for a single transition and can repeat either setter.
class UFRDesktopCursorCapture {
public:
    template<class SetHidden, class SetAssociated>
    void apply(bool capture, SetHidden setHidden, SetAssociated setAssociated)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (hidden_ != capture && setHidden(capture)) hidden_ = capture;
        if (disassociated_ != capture && setAssociated(!capture)) disassociated_ = capture;
    }

private:
    std::mutex mutex_;
    bool hidden_ = false;
    bool disassociated_ = false;
};
