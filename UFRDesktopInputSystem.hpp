// Unity and HID key-code translation for the desktop input bridge.
#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>

// Unity's KeyCode values are not ASCII for letters/arrows. GameController's
// GCKeyCode values use the HID keyboard usage numbers, so keep the conversion
// in a platform-neutral helper that can be verified without UIKit.
inline int32_t ufr_desktop_keycode_from_gc_usage(int32_t usage)
{
    if (usage >= 0x04 && usage <= 0x1d) return 97 + (usage - 0x04); // A-Z
    if (usage >= 0x1e && usage <= 0x26) return '1' + (usage - 0x1e); // 1-9
    if (usage == 0x27) return '0';
    if (usage == 0x28) return 13; // Return
    if (usage == 0x29) return 27; // Escape
    if (usage == 0x2a) return 8;  // Backspace
    if (usage == 0x2b) return 9;  // Tab
    if (usage == 0x2c) return 32; // Space
    if (usage == 0x2d) return 45; // Minus
    if (usage == 0x2e) return 61; // Equals
    if (usage == 0x2f) return 91; // Left bracket
    if (usage == 0x30) return 93; // Right bracket
    if (usage == 0x31) return 92; // Backslash
    if (usage == 0x33) return 59; // Semicolon
    if (usage == 0x34) return 39; // Quote
    if (usage == 0x35) return 96; // Back quote
    if (usage == 0x36) return 44; // Comma
    if (usage == 0x37) return 46; // Period
    if (usage == 0x38) return 47; // Slash
    if (usage == 0x39) return 301; // Caps Lock
    if (usage >= 0x3a && usage <= 0x45) return 282 + (usage - 0x3a); // F1-F12
    if (usage == 0x49) return 277; // Insert
    if (usage == 0x4a) return 278; // Home
    if (usage == 0x4b) return 280; // Page Up
    if (usage == 0x4c) return 127; // Delete
    if (usage == 0x4d) return 279; // End
    if (usage == 0x4e) return 281; // Page Down
    if (usage == 0x4f) return 275; // Right
    if (usage == 0x50) return 276; // Left
    if (usage == 0x51) return 274; // Down
    if (usage == 0x52) return 273; // Up
    if (usage == 0xe0) return 306; // Left Control
    if (usage == 0xe1) return 304; // Left Shift
    if (usage == 0xe2) return 308; // Left Alt
    if (usage == 0xe3) return 310; // Left Meta
    if (usage == 0xe4) return 305; // Right Control
    if (usage == 0xe5) return 303; // Right Shift
    if (usage == 0xe6) return 307; // Right Alt
    if (usage == 0xe7) return 309; // Right Meta
    return -1;
}

// Unity Input.GetAxis is queried more than once by Endfield's camera/UI
// layers. Keep the virtual mouse delta latched until the plugin's next frame
// boundary instead of consuming it on the first getter call.
class UFRDesktopAxisState {
public:
    void add(float dx, float dy)
    {
        if (std::isfinite(dx)) addOne(x_, dx);
        if (std::isfinite(dy)) addOne(y_, dy);
    }

    float x() const { return x_.load(std::memory_order_acquire); }
    float y() const { return y_.load(std::memory_order_acquire); }

    void clear()
    {
        x_.store(0.0f, std::memory_order_release);
        y_.store(0.0f, std::memory_order_release);
    }

private:
    static void addOne(std::atomic<float>& target, float delta)
    {
        float old = target.load(std::memory_order_relaxed);
        while (!target.compare_exchange_weak(old, std::clamp(old + delta, -1.0f, 1.0f),
                                             std::memory_order_relaxed,
                                             std::memory_order_relaxed)) { }
    }

    std::atomic<float> x_{0.0f};
    std::atomic<float> y_{0.0f};
};

constexpr size_t UFR_DESKTOP_INPUT_MOUSE_STATE_BYTES = 32;
constexpr size_t UFR_DESKTOP_INPUT_KEYBOARD_STATE_BYTES = 14;
constexpr size_t UFR_DESKTOP_INPUT_EVENT_STATE_OFFSET = 0x18;
// StateEvent stores the FourCC as the little-endian integer used by the
// package's generated IL2CPP wrappers (the immediates are visible in the
// supplied legacy dylib's QueueMouseEvent/QueueKeyboardEvent code).
constexpr uint32_t UFR_DESKTOP_INPUT_FOURCC_MOUSE = 0x4d4f5553;
constexpr uint32_t UFR_DESKTOP_INPUT_FOURCC_KEYBOARD = 0x4b455953;

inline int32_t ufr_desktop_inputsystem_key_from_unity_keycode(int32_t key)
{
    if (key >= 97 && key <= 122) return 15 + key - 97; // A-Z
    if (key >= '1' && key <= '9') return 41 + key - '1';
    if (key == '0') return 50; // Digit0 follows Digit9.
    if (key == 32) return 1;  // Space
    if (key == 13) return 2;  // Enter
    if (key == 9) return 3;   // Tab
    if (key == 27) return 60; // Escape
    if (key == 8) return 65;  // Backspace
    if (key == 304) return 51; // Left Shift
    if (key == 303) return 52; // Right Shift
    if (key == 308) return 53; // Left Alt
    if (key == 307) return 54; // Right Alt
    if (key == 306) return 55; // Left Control
    if (key == 305) return 56; // Right Control
    if (key == 310) return 57; // Left Meta
    if (key == 309) return 58; // Right Meta
    if (key == 273) return 63; // Up
    if (key == 274) return 64; // Down
    if (key == 275) return 62; // Right
    if (key == 276) return 61; // Left
    if (key == 277) return 70; // Insert
    if (key == 278) return 68; // Home
    if (key == 279) return 69; // End
    if (key == 280) return 67; // Page Up
    if (key == 281) return 66; // Page Down
    if (key == 127) return 71; // Delete
    if (key == 301) return 72; // Caps Lock
    if (key >= 282 && key <= 293) return 94 + key - 282; // F1-F12
    return -1;
}

inline void ufr_desktop_inputsystem_set_key(uint8_t* state, int32_t key, bool pressed)
{
    if (!state) return;
    int32_t mapped = ufr_desktop_inputsystem_key_from_unity_keycode(key);
    if (mapped < 0 || mapped >= (int32_t)(UFR_DESKTOP_INPUT_KEYBOARD_STATE_BYTES * 8)) return;
    uint8_t& byte = state[mapped >> 3];
    uint8_t mask = (uint8_t)(1u << (mapped & 7));
    if (pressed) byte = (uint8_t)(byte | mask);
    else byte = (uint8_t)(byte & (uint8_t)~mask);
}
