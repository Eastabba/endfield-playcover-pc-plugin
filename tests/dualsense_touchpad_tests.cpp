#include "../UFRDualSenseTouchpad.hpp"
#include "dualsense_touchpad_golden.hpp"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

static unsigned checks = 0;
static void check(bool condition, const char* message)
{
    ++checks;
    if (!condition) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}
static bool near(float a, float b) { return std::fabs(a-b) < 0.000001f; }
static bool sameInput(const ufrds::Input& a, const ufrds::Input& b)
{
    return a.leftTrigger == b.leftTrigger && a.rightTrigger == b.rightTrigger &&
           a.buttons == b.buttons && a.jackKnown == b.jackKnown &&
           a.jackConnected == b.jackConnected && a.touchpad == b.touchpad;
}

static void protocolTests()
{
    for (bool bt : {false, true}) {
        auto transport = bt ? ufrds::Transport::Bluetooth : ufrds::Transport::USB;
        unsigned id = bt ? 0x31 : 1;
        auto* packet = bt ? golden::bluetoothTwo : golden::usbTwo;
        auto* inactive = bt ? golden::bluetoothInactive : golden::usbInactive;
        auto* boundary = bt ? golden::bluetoothBoundaries : golden::usbBoundaries;
        auto* indexOne = bt ? golden::bluetoothIndexOne : golden::usbIndexOne;
        size_t length = bt ? sizeof(golden::bluetoothTwo) : sizeof(golden::usbTwo);
        ufrds::Input parsed;
        check(ufrds::input(transport, id, packet, length, parsed), "full input report accepted");
        check(parsed.leftTrigger == 64 && parsed.rightTrigger == 192 && parsed.jackConnected,
              "touchpad parsing preserves axes and jack fields");
        check(parsed.buttons == 0x73020 && parsed.touchpad.available && parsed.touchpad.pressed,
              "touchpad press differs from both Create and Options");
        check(parsed.touchpad.points[0].active && parsed.touchpad.points[0].id == 42 &&
              parsed.touchpad.points[0].x == 0xabc && parsed.touchpad.points[0].y == 0xdef,
              "first raw contact unpacks both coordinate nibbles and ID");
        check(parsed.touchpad.points[1].active && parsed.touchpad.points[1].id == 127 &&
              parsed.touchpad.points[1].x == 1919 && parsed.touchpad.points[1].y == 1079,
              "second raw contact has independent coordinates and ID");
        ufrds::Input withoutID;
        check(ufrds::input(transport, id, packet+1, length-1, withoutID) && sameInput(parsed, withoutID),
              "separate report ID uses length even when first axis equals report ID");
        check(ufrds::input(transport, id, inactive, length, parsed) && parsed.touchpad.available &&
              !parsed.touchpad.pressed && !parsed.touchpad.points[0].active && !parsed.touchpad.points[1].active &&
              parsed.touchpad.points[0].id == 42 && parsed.touchpad.points[1].id == 127,
              "inactive bit clears activity without damaging seven-bit identity");
        check(ufrds::input(transport, id, boundary, length, parsed) && parsed.touchpad.points[0].x == 0 &&
              parsed.touchpad.points[0].y == 0 && parsed.touchpad.points[1].x == 4095 && parsed.touchpad.points[1].y == 4095,
              "wire parser preserves all twelve coordinate bits without a display clamp");
        check(ufrds::input(transport, id, indexOne, length, parsed) && !parsed.touchpad.points[0].active &&
              parsed.touchpad.points[1].active && parsed.touchpad.points[1].id == 71,
              "contacts keep their hardware slot; second contact is not promoted");
        const auto previous = parsed;
        std::array<uint8_t, 82> malformed{};
        std::memcpy(malformed.data(), packet, length);
        for (size_t n = 0; n <= malformed.size(); ++n) {
            if (n == length || n == length-1) continue;
            check(!ufrds::input(transport, id, malformed.data(), n, parsed) && sameInput(previous, parsed),
                  "invalid report lengths leave every cached input field unchanged");
        }
        check(!ufrds::input(transport, id, nullptr, length, parsed) && sameInput(previous, parsed),
              "null reports preserve cached touch data");
        check(!ufrds::input(transport, id == 1 ? 0x31 : 1, packet, length, parsed) && sameInput(previous, parsed),
              "wrong transport report ID preserves cached touch data");
        check(!ufrds::input(transport, id+256, packet, length, parsed) && sameInput(previous, parsed),
              "non-byte report ID cannot alias an accepted ID");
        if (bt) {
            for (size_t byte = 0; byte < length; ++byte) {
                std::memcpy(malformed.data(), packet, length);
                malformed[byte] ^= 0x80;
                check(!ufrds::input(transport, id, malformed.data(), length, parsed) && sameInput(previous, parsed),
                      "CRC corruption anywhere rejects before publishing touch state");
            }
        }
    }
    ufrds::Input parsed;
    check(ufrds::input(ufrds::Transport::USB, 1, golden::usbTwo, sizeof(golden::usbTwo), parsed), "preload full touch state");
    check(ufrds::input(ufrds::Transport::Bluetooth, 1, golden::simple, sizeof(golden::simple), parsed) &&
          !parsed.touchpad.available && !parsed.touchpad.points[0].active && !parsed.touchpad.points[1].active &&
          parsed.touchpad.pressed && parsed.buttons == 0x73020,
          "simple Bluetooth explicitly clears coordinate availability while retaining physical click");
    check(ufrds::input(ufrds::Transport::Bluetooth, 1, golden::simple+1, sizeof(golden::simple)-1, parsed) &&
          !parsed.touchpad.available && parsed.touchpad.pressed, "separate simple report ID has no coordinates");
}

static void positionAndSwipeTests()
{
    ufrds::Touchpad state;
    state.available = true;
    state.points[0] = {960, 540, 31, true};
    ufrds::TouchpadPosition position{9,9};
    check(ufrds::touchpadPosition(state, 0, position) && near(position.x, 960.0f/1912.0f) &&
          near(position.y, 401.0f/941.0f), "PC normalization uses actual native bounds and bottom-left origin");
    check(!ufrds::touchpadPosition(state, -1, position) && position.x == 0 && position.y == 0,
          "invalid contact index returns false and zero vector like Rewired");
    check(!ufrds::touchpadPosition(state, 1, position), "inactive contact cannot produce a position");
    state.points[1] = {4095, 4095, 127, true};
    check(ufrds::touchpadPosition(state, 1, position) && position.x == 1 && position.y == 0,
          "normalized coordinates clamp to physical PC panel bounds");
    state.points[0].x=0; state.points[0].y=0;
    ufrds::TouchpadSwipeTracker swipe;
    auto event = swipe.advance(state, true);
    check(event.kind == ufrds::TouchpadSwipeKind::Start && event.position.x == 0 && event.position.y == 1,
          "PC starts swipe at first valid slot-zero contact");
    state.points[0].x=1919; state.points[0].y=1079;
    event = swipe.advance(state, true);
    check(event.kind == ufrds::TouchpadSwipeKind::Move && event.position.x == 1 && event.position.y == 0 &&
          event.delta.x == 1 && event.delta.y == -1, "PC swipe arguments are current-minus-last then current position");
    event = swipe.advance(state, true);
    check(event.kind == ufrds::TouchpadSwipeKind::Move && event.delta.x == 0 && event.delta.y == 0,
          "PC emits continued swipe even when position is unchanged");
    state.points[0].id=32;
    event = swipe.advance(state, true);
    check(event.kind == ufrds::TouchpadSwipeKind::Move, "PC slot-zero stream does not invent identity-switch gestures");
    state.points[0].active=false;
    check(swipe.advance(state, true).kind == ufrds::TouchpadSwipeKind::End,
          "PC ends swipe when slot zero lifts despite active second contact");
    check(swipe.advance(state, true).kind == ufrds::TouchpadSwipeKind::None, "lift sends a single end event");
    state.points[0].active=true;
    check(swipe.advance(state, true).kind == ufrds::TouchpadSwipeKind::Start, "new touch restarts stream");
    state.available=false;
    check(swipe.advance(state, true).kind == ufrds::TouchpadSwipeKind::End, "simple-report transition finishes coordinate stream");
    state.available=true;
    check(swipe.advance(state, true).kind == ufrds::TouchpadSwipeKind::Start, "enhanced report restores coordinate stream");
    check(swipe.advance(state, false).kind == ufrds::TouchpadSwipeKind::End, "lost focus or disconnected input ends existing swipe once");
    check(swipe.advance(state, false).kind == ufrds::TouchpadSwipeKind::None, "unavailable input cannot repeat a swipe end");
}

static void mailboxAndClickTests()
{
    ufrds::TouchpadMailbox mailbox;
    ufrds::TouchpadButtonFrame frame;
    ufrds::Input input;
    mailbox.publish(input, 100);
    frame.advance(mailbox.snapshot(), true);
    check(frame.valid && !frame.get(0) && !frame.get(1) && !frame.get(2), "first fresh report seeds button state without synthetic transitions");
    input.buttons=0x3000;
    mailbox.publish(input, 101);
    frame.advance(mailbox.snapshot(), true);
    check(!frame.get(0) && !frame.get(1), "Create and Options cannot press TouchPanel");
    input.touchpad.pressed=true;
    mailbox.publish(input, 102);
    auto snapshot = mailbox.snapshot();
    check(snapshot.hasReport && snapshot.timestampMs == 102 && snapshot.presses == 1 && snapshot.state.pressed,
          "mailbox publishes one coherent click and timestamp snapshot");
    frame.advance(snapshot, true);
    check(frame.get(0) && frame.get(1) && !frame.get(2), "separate touchpad press has Pressed and OnPress semantics");
    frame.advance(snapshot, true);
    check(frame.get(0) && !frame.get(1) && !frame.get(2), "button OnPress lasts one game input update");
    input.touchpad.pressed=false;
    mailbox.publish(input, 103);
    frame.advance(mailbox.snapshot(), true);
    check(!frame.get(0) && !frame.get(1) && frame.get(2), "touchpad OnRelease follows physical click release");
    input.touchpad.pressed=true; mailbox.publish(input, 104);
    input.touchpad.pressed=false; mailbox.publish(input, 105);
    frame.advance(mailbox.snapshot(), true);
    check(!frame.get(0) && frame.get(1) && frame.get(2), "complete click between Unity frames retains both edge states");
    frame.advance(mailbox.snapshot(), true);
    check(!frame.get(1) && !frame.get(2), "short click is not repeated next frame");
    input.touchpad.pressed=true; mailbox.publish(input, 106);
    frame.advance(mailbox.snapshot(), false);
    check(!frame.valid && !frame.get(0) && !frame.get(1) && !frame.get(2), "availability gate clears actions without stale click edges");
    frame.advance(mailbox.snapshot(), true);
    check(frame.valid && frame.get(0) && !frame.get(1), "returning availability cannot synthesize OnPress from held click");
    mailbox.reset();
    check(!mailbox.snapshot().hasReport, "disconnect resets report availability");
    input.touchpad.pressed=false; mailbox.publish(input, 1);
    frame.advance(mailbox.snapshot(), true);
    check(frame.valid && !frame.get(1) && !frame.get(2), "mailbox generation avoids phantom release after reconnect");
    check(!frame.get(-1) && !frame.get(3), "unknown game key state is rejected");
}

int main()
{
    protocolTests(); positionAndSwipeTests(); mailboxAndClickTests();
    std::printf("DualSense touchpad: %u checks passed\n", checks);
}
