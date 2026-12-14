#include <cmath>
#include <cstdio>
#include <cstdlib>

#include "../UFRDesktopInput.hpp"
#include "../UFRDesktopInputSystem.hpp"

static void require(bool condition, const char* message)
{
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}

int main()
{
    for (const auto& target : {std::array<int, 2>{3024, 1898}, {3024, 1964}, {3628, 2278},
                               {2294, 1440}, {1720, 1080}, {1920, 1080}}) {
        // The same off-center point is published through fresh UIKit points,
        // old backing pixels, or an X-corrected legacy scale on both axes.
        for (double legacyScale : {1.0, 2.0, target[0] / 1512.0}) {
            const double sourceWidth = 1512.0 * legacyScale;
            const double sourceHeight = 949.0 * legacyScale;
            double x = sourceWidth * 0.73, y = sourceHeight * 0.19;
            require(ufr_desktop_remap_pointer(x, y, sourceWidth, sourceHeight, target[0], target[1]) &&
                    std::abs(x - target[0] * 0.73) < 1.e-6 && std::abs(y - target[1] * 0.19) < 1.e-6,
                    "both pointer axes preserve normalized position across render tiers");
        }
    }

    UFRDesktopCursorCapture capture;
    int hideBalance = 0, associationChanges = 0;
    const auto hidden = [&](bool hide) { hideBalance += hide ? 1 : -1; return true; };
    const auto associated = [&](bool) { ++associationChanges; return true; };
    capture.apply(true, hidden, associated);
    capture.apply(true, hidden, associated);
    require(hideBalance == 1 && associationChanges == 1, "repeated capture owns exactly one Quartz hide");
    capture.apply(false, hidden, associated);
    capture.apply(false, hidden, associated);
    require(hideBalance == 0 && associationChanges == 2, "repeated release only returns owned Quartz state");
    capture.apply(true, [](bool) { return false; }, associated);
    capture.apply(true, hidden, associated);
    require(hideBalance == 1 && associationChanges == 3, "failed hide retries without repeating disassociation");
    capture.apply(false, hidden, associated);

    require(ufr_desktop_keycode_from_gc_usage(0x04) == 97, "GC A maps to Unity KeyCode.A");
    require(ufr_desktop_keycode_from_gc_usage(0x1d) == 122, "GC Z maps to Unity KeyCode.Z");
    for (int index = 0; index < 10; ++index) {
        const int keyCode = index == 9 ? '0' : '1' + index;
        require(ufr_desktop_keycode_from_gc_usage(0x1e + index) == keyCode,
                "GC number row preserves the digit in Unity KeyCode");
        require(ufr_desktop_inputsystem_key_from_unity_keycode(keyCode) == 41 + index,
                "Unity KeyCode and Input System agree on number-row digits");
    }
    require(ufr_desktop_keycode_from_gc_usage(0x29) == 27, "GC Escape maps to Unity KeyCode.Escape");
    require(ufr_desktop_keycode_from_gc_usage(0x2d) == 45, "GC minus maps to Unity KeyCode.Minus");
    require(ufr_desktop_keycode_from_gc_usage(0x38) == 47, "GC slash maps to Unity KeyCode.Slash");
    require(ufr_desktop_keycode_from_gc_usage(0x3a) == 282, "GC F1 maps to Unity KeyCode.F1");
    require(ufr_desktop_keycode_from_gc_usage(0x49) == 277, "GC insert maps to Unity KeyCode.Insert");
    require(ufr_desktop_keycode_from_gc_usage(0x4e) == 281, "GC page down maps to Unity KeyCode.PageDown");
    require(ufr_desktop_keycode_from_gc_usage(0xe1) == 304, "GC left shift maps to Unity KeyCode.LeftShift");
    require(ufr_desktop_keycode_from_gc_usage(0x50) == 276, "GC left arrow maps to Unity KeyCode.LeftArrow");
    require(ufr_desktop_keycode_from_gc_usage(0xff) == -1, "unknown GC usage is rejected");
    require(UFR_DESKTOP_INPUT_MOUSE_STATE_BYTES == 32 &&
                UFR_DESKTOP_INPUT_KEYBOARD_STATE_BYTES == 14 &&
                UFR_DESKTOP_INPUT_EVENT_STATE_OFFSET == 0x18,
            "Input System state/event layout matches the verified desktop backend");
    uint8_t keyboardState[UFR_DESKTOP_INPUT_KEYBOARD_STATE_BYTES]{};
    ufr_desktop_inputsystem_set_key(keyboardState, 27, true);
    require((keyboardState[60 >> 3] & (1u << (60 & 7))) != 0,
            "Escape sets the Input System keyboard bit");
    ufr_desktop_inputsystem_set_key(keyboardState, 27, false);
    require((keyboardState[60 >> 3] & (1u << (60 & 7))) == 0,
            "Escape release clears the Input System keyboard bit");
    require(ufr_desktop_inputsystem_key_from_unity_keycode(273) == 63,
            "Up uses the legacy Input System key index");
    require(ufr_desktop_inputsystem_key_from_unity_keycode(274) == 64,
            "Down uses the legacy Input System key index");
    require(ufr_desktop_inputsystem_key_from_unity_keycode(276) == 61,
            "Left uses the legacy Input System key index");
    require(ufr_desktop_inputsystem_key_from_unity_keycode(275) == 62,
            "Right uses the legacy Input System key index");
    require(ufr_desktop_inputsystem_key_from_unity_keycode(127) == 71,
            "Delete uses the legacy Input System key index");

    UFRDesktopAxisState axes;
    axes.add(0.5f, -0.25f);
    axes.add(0.75f, -1.0f);
    require(std::fabs(axes.x() - 1.0f) < 0.0001f && std::fabs(axes.y() + 1.0f) < 0.0001f,
            "mouse axis deltas aggregate without first-read loss");
    require(std::fabs(axes.x() - 1.0f) < 0.0001f && std::fabs(axes.y() + 1.0f) < 0.0001f,
            "mouse axis deltas remain latched for repeated Unity reads");
    axes.clear();
    require(axes.x() == 0.0f && axes.y() == 0.0f, "mouse axis deltas clear at frame boundary");

    UFRDesktopInputState input;

    require(!input.button(0), "mouse button starts released");
    require(!input.buttonDown(0), "mouse button has no initial down edge");
    require(!input.buttonUp(0), "mouse button has no initial up edge");

    input.buttonChanged(0, true);
    require(input.button(0), "press sets held state");
    require(input.buttonDown(0), "press produces down edge");
    require(input.buttonDown(0), "down edge is latched for multiple Unity readers");
    UFRDesktopInputState focusMouse;
    UFRDesktopKeyboardState focusKeyboard;
    focusMouse.buttonChanged(0, true);
    focusMouse.addScroll(3, 4);
    focusKeyboard.keyChanged(27, true);
    focusMouse.reset();
    focusKeyboard.reset();
    require(!focusMouse.button(0) && !focusMouse.buttonDown(0) && !focusMouse.buttonUp(0) &&
            focusMouse.takeScroll().x == 0, "focus loss clears held mouse, old edges and scroll");
    require(!focusKeyboard.key(27) && !focusKeyboard.keyDown(27) && !focusKeyboard.keyUp(27),
            "focus loss clears held keyboard and old edges");
    input.buttonChanged(0, true);
    require(input.button(0), "duplicate press keeps held state");
    input.clearEdges();
    require(!input.buttonDown(0), "clearing the frame edge hides the old press");
    input.buttonChanged(0, true);
    require(!input.buttonDown(0), "duplicate press does not produce a new edge");

    input.buttonChanged(0, false);
    require(!input.button(0), "release clears held state");
    require(input.buttonUp(0), "release produces up edge");
    require(input.buttonUp(0), "up edge is latched for multiple Unity readers");

    input.buttonChanged(1, true);
    input.buttonChanged(2, true);
    require(input.buttonsMask() == 0b110, "right and middle buttons share a mask");
    input.clearEdges();
    require(!input.buttonDown(1) && !input.buttonDown(2), "clearEdges clears pending edges");
    input.buttonChanged(1, false);
    input.buttonChanged(2, false);
    require(input.buttonsMask() == 0, "all buttons can be released");

    input.addScroll(1.5f, -2.0f);
    input.addScroll(100000.0f, -100000.0f);
    UFRDesktopScroll scroll = input.takeScroll();
    require(std::isfinite(scroll.x) && std::isfinite(scroll.y), "scroll remains finite");
    require(scroll.x <= UFR_DESKTOP_SCROLL_LIMIT && scroll.x >= -UFR_DESKTOP_SCROLL_LIMIT,
            "scroll x is bounded");
    require(scroll.y <= UFR_DESKTOP_SCROLL_LIMIT && scroll.y >= -UFR_DESKTOP_SCROLL_LIMIT,
            "scroll y is bounded");
    UFRDesktopScroll empty = input.takeScroll();
    require(empty.x == 0.0f && empty.y == 0.0f, "scroll is consumed exactly once");

    require(!UFRDesktopShouldSuppressTouches(true), "visible cursor forwards touches");
    require(UFRDesktopShouldSuppressTouches(false), "locked cursor suppresses touches");

    UFRDesktopKeyboardState keyboard;
    keyboard.keyChanged(97, true); // Unity KeyCode.A
    require(keyboard.key(97), "keyboard press sets held state");
    require(keyboard.keyDown(97), "keyboard press produces down edge");
    require(keyboard.keyDown(97), "keyboard down edge is latched for multiple Unity readers");
    keyboard.keyChanged(97, false);
    require(!keyboard.key(97), "keyboard release clears held state");
    require(keyboard.keyUp(97), "keyboard release produces up edge");

    // Zipline / legacy Input.anyKey & Mouse0/Mouse1 synchronization
    keyboard.reset();
    input.reset();
    require(!keyboard.anyKey() && !keyboard.anyKeyDown() && !input.anyButton() && !input.anyButtonDown(),
            "reset clears anyKey and anyButton state");
    input.buttonChanged(1, true); // right mouse button (e.g. zipline exit)
    require(input.anyButton() && input.anyButtonDown(), "mouse press activates anyButton and anyButtonDown");
    input.reset();
    require(!input.anyButton() && !input.anyButtonDown(), "focus-loss reset clears mouse anyButton edges");
    keyboard.keyChanged(32, true); // Space
    require(keyboard.anyKey() && keyboard.anyKeyDown(), "key press activates anyKey and anyKeyDown");
    keyboard.reset();
    require(!keyboard.anyKey() && !keyboard.anyKeyDown(), "focus-loss reset clears keyboard anyKey edges");

    std::puts("PASS: desktop input state machine and keyboard edges");
    return 0;
}
