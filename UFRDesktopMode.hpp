// Catalyst desktop-mode integration and managed input forwarding.
#pragma once

#include "UFRDesktopInput.hpp"
#include "UFRDesktopInputSystem.hpp"

#if defined(UFR_DESKTOP_UIKIT) && UFR_DESKTOP_UIKIT
#define UFR_DESKTOP_HAS_UI 1
#else
#define UFR_DESKTOP_HAS_UI 0
#endif

// A source-level Catalyst implementation of the small desktop layer that was
// previously shipped as a second libUnityDesktopMode.dylib.  It intentionally
// keeps the surface narrow: select the game's verified Windows/keyboard path,
// feed real GCMouse deltas into Unity's legacy axes, hide touch input while a
// pointer is locked, and keep Cursor's native state coherent.  Every IL2CPP
// entry is resolved and signature-checked at runtime.

using UFRDesktopMousePresent = bool(*)(const MethodInfo*);
using UFRDesktopCursorSetVisible = void(*)(bool, const MethodInfo*);
using UFRDesktopCursorGetVisible = bool(*)(const MethodInfo*);
using UFRDesktopCursorSetLockState = void(*)(int32_t, const MethodInfo*);
using UFRDesktopCursorGetLockState = int32_t(*)(const MethodInfo*);

static std::atomic<bool> g_desktopEnabled{false};
static std::atomic<bool> g_desktopDeviceApplied{false};
static std::atomic<bool> g_desktopInputHooksInstalled{false};
static std::atomic<bool> g_desktopObjCSwizzled{false};
static std::atomic<bool> g_desktopMouseInstalled{false};
static std::atomic<bool> g_desktopMouseButtonInstalled{false};
static std::atomic<uint32_t> g_desktopMouseButtonInstallMask{0};
static std::atomic<bool> g_desktopKeyboardInstalled{false};
static std::atomic<bool> g_desktopPointerInstalled{false};
static std::atomic<bool> g_desktopScrollInstalled{false};
static std::atomic<float> g_desktopAxisX{0};
static std::atomic<float> g_desktopAxisY{0};
static std::atomic<float> g_desktopScrollX{0};
static std::atomic<float> g_desktopScrollY{0};
static std::atomic<uint64_t> g_desktopMouseEvents{0};
static std::atomic<uint64_t> g_desktopButtonEvents{0};
static std::atomic<uint64_t> g_desktopKeyboardEvents{0};
static std::atomic<uint64_t> g_desktopUIKitKeyboardEvents{0};
static std::atomic<uint64_t> g_desktopPointerEvents{0};
static std::atomic<uint64_t> g_desktopScrollEvents{0};
static std::atomic<uint64_t> g_desktopMousePositionCalls{0};
static std::atomic<uint64_t> g_desktopScrollCalls{0};
static std::atomic<uint64_t> g_desktopTouchesForwarded{0};
static std::atomic<uint64_t> g_desktopTouchesSuppressed{0};
static std::atomic<int32_t> g_desktopInputType{-1};
static std::atomic<int32_t> g_desktopPlatform{-1};
static std::atomic<bool> g_desktopCursorVisible{true};
static std::atomic<bool> g_desktopHasFocus{true};
static std::mutex g_desktopCollectorMutex;
static std::atomic<int32_t> g_desktopCursorLockState{0};
static UFRDesktopCursorCapture g_desktopCursorCapture;
static std::atomic<uint64_t> g_desktopAxisCalls{0};
static std::atomic<uint64_t> g_desktopAxisFallbacks{0};
static UFRDesktopInputState g_desktopInput;
static UFRDesktopKeyboardState g_desktopKeyboard;
static std::atomic<float> g_desktopPointerX{0};
static std::atomic<float> g_desktopPointerY{0};
static std::atomic<bool> g_desktopPointerKnown{false};
static std::atomic<bool> g_desktopBackendReady{false};
static std::atomic<bool> g_desktopInputSystemReady{false};
static std::mutex g_desktopInputHooksMutex;
static std::atomic<uint64_t> g_desktopInputSystemQueueAttempts{0};
static std::atomic<uint64_t> g_desktopInputSystemQueueSuccesses{0};
static std::atomic<uint64_t> g_desktopInputSystemQueueFailures{0};
static std::atomic<uint64_t> g_desktopInputSystemAddDeviceFailures{0};
static std::atomic<uint64_t> g_desktopInputSystemFormatMismatches{0};
static std::atomic<uint64_t> g_desktopInputSystemKeyboardEvents{0};
static std::atomic<uint64_t> g_desktopInputSystemMouseEvents{0};
static std::atomic<int32_t> g_desktopLastKeyCode{-1};
static std::atomic<float> g_desktopLastMouseDeltaX{0};
static std::atomic<float> g_desktopLastMouseDeltaY{0};
static std::atomic<bool> g_desktopFirstResponder{false};
static __weak id g_desktopInstalledMouseInput = nil;
static __weak id g_desktopInstalledScroll = nil;
static std::atomic<uint64_t> g_desktopMouseSourceGeneration{0};
static std::atomic<uint64_t> g_desktopKeyboardSourceGeneration{0};

struct UFRDesktopInputSystemMouseState {
    float positionX = 0.0f;
    float positionY = 0.0f;
    float deltaX = 0.0f;
    float deltaY = 0.0f;
    float scrollX = 0.0f;
    float scrollY = 0.0f;
    uint16_t buttons = 0;
    uint16_t padding = 0;
    uint32_t reserved = 0;
};
static_assert(sizeof(UFRDesktopInputSystemMouseState) == UFR_DESKTOP_INPUT_MOUSE_STATE_BYTES,
              "Unity Input System MouseState ABI");

static Il2CppObject* g_desktopInputSystemMouseDevice = nullptr;
static Il2CppObject* g_desktopInputSystemKeyboardDevice = nullptr;
static Il2CppObject* g_desktopInputSystemManager = nullptr;
static const MethodInfo* g_desktopInputSystemStateEventFrom = nullptr;
static const MethodInfo* g_desktopInputSystemQueueEvent = nullptr;
static const MethodInfo* g_desktopInputSystemAddDevice = nullptr;
static const MethodInfo* g_desktopInputSystemStaticAddDevice = nullptr;
static void* g_desktopInputSystemFieldManager = nullptr;
static std::mutex g_desktopInputSystemMutex;
static UFRDesktopInputSystemMouseState g_desktopInputSystemMouseState;
static uint8_t g_desktopInputSystemKeyboardState[UFR_DESKTOP_INPUT_KEYBOARD_STATE_BYTES]{};

static const MethodInfo* ufr_desktop_inputsystem_method(Il2CppClass* cls, const char* name, unsigned argc,
                                                         bool isStatic)
{
    if (!cls || !name || !f_class_get_methods || !f_method_get_name || !f_method_get_param_count ||
        !f_method_get_flags) return nullptr;
    void* iterator = nullptr;
    while (const MethodInfo* method = f_class_get_methods(cls, &iterator)) {
        uint32_t flags = 0;
        if (!f_method_get_name(method) || strcmp(f_method_get_name(method), name) ||
            f_method_get_param_count(method) != argc) continue;
        if (((f_method_get_flags(method, &flags) & 0x10) != 0) == isStatic) return method;
    }
    return nullptr;
}

static const MethodInfo* ufr_desktop_inputsystem_exact_method(Il2CppClass* cls, const char* name,
                                                               const std::initializer_list<const char*>& expected,
                                                               bool isStatic)
{
    if (!cls || !name || !f_class_get_methods || !f_method_get_name || !f_method_get_param_count ||
        !f_method_get_flags || !f_method_get_param) return nullptr;
    auto typeName = (const char*(*)(const Il2CppType*))dlsym(RTLD_DEFAULT, "il2cpp_type_get_name");
    if (!typeName) return ufr_desktop_inputsystem_method(cls, name, (unsigned)expected.size(), isStatic);
    void* iterator = nullptr;
    while (const MethodInfo* method = f_class_get_methods(cls, &iterator)) {
        uint32_t flags = 0;
        if (!f_method_get_name(method) || strcmp(f_method_get_name(method), name) ||
            f_method_get_param_count(method) != expected.size() ||
            (((f_method_get_flags(method, &flags) & 0x10) != 0) != isStatic)) continue;
        bool match = true;
        unsigned index = 0;
        for (const char* wanted : expected) {
            const char* actual = typeName(f_method_get_param(method, index++));
            if (!actual || !wanted || strcmp(actual, wanted)) { match = false; break; }
        }
        if (match) return method;
    }
    return nullptr;
}

static bool ufr_desktop_inputsystem_get_manager(void)
{
    if (g_desktopInputSystemManager) return true;
    auto fieldFromName = (void*(*)(Il2CppClass*, const char*))dlsym(RTLD_DEFAULT, "il2cpp_class_get_field_from_name");
    auto fieldStaticGet = (void(*)(void*, void*))dlsym(RTLD_DEFAULT, "il2cpp_field_static_get_value");
    if (!fieldFromName || !fieldStaticGet) return false;
    const char* assembly = "?";
    Il2CppClass* inputSystem = ufr_find_loaded_class("UnityEngine.InputSystem", "InputSystem", &assembly);
    if (!inputSystem) return false;
    if (!g_desktopInputSystemFieldManager)
        g_desktopInputSystemFieldManager = fieldFromName(inputSystem, "s_Manager");
    if (!g_desktopInputSystemFieldManager) return false;
    fieldStaticGet(g_desktopInputSystemFieldManager, &g_desktopInputSystemManager);
    return g_desktopInputSystemManager != nullptr;
}

static Il2CppObject* ufr_desktop_inputsystem_add_device(const char* layout)
{
    auto stringNew = (Il2CppObject*(*)(const char*))dlsym(RTLD_DEFAULT, "il2cpp_string_new");
    if (!stringNew || !layout) return nullptr;
    Il2CppObject* name = stringNew(layout);
    if (!name) return nullptr;
    Il2CppObject* exception = nullptr;
    void* oneArg[1] = {name};
    if (g_desktopInputSystemStaticAddDevice && f_runtime_invoke) {
        Il2CppObject* device = f_runtime_invoke(g_desktopInputSystemStaticAddDevice, nullptr, oneArg, &exception);
        if (device && !exception) return device;
    }
    if (!ufr_desktop_inputsystem_get_manager() || !g_desktopInputSystemAddDevice || !f_runtime_invoke) return nullptr;
    // InputManager.AddDevice(string layout, string name, InternedString variants).
    // A zero InternedString is the same empty-variants value used by the
    // verified legacy backend.
    uint64_t emptyVariants = 0;
    void* args[3] = {name, nullptr, &emptyVariants};
    exception = nullptr;
    Il2CppObject* device = f_runtime_invoke(g_desktopInputSystemAddDevice,
                                            g_desktopInputSystemManager, args, &exception);
    return (device && !exception) ? device : nullptr;
}

static bool ufr_desktop_inputsystem_queue_state(Il2CppObject* device, const void* state, size_t stateBytes,
                                                uint32_t expectedFourCC)
{
    if (!device || !state || stateBytes == 0 || !g_desktopInputSystemStateEventFrom || !f_runtime_invoke) return false;
    g_desktopInputSystemQueueAttempts.fetch_add(1, std::memory_order_relaxed);
    int32_t allocator = 2; // Unity.Collections.Allocator.Temp
    void* eventPtr = nullptr;
    void* fromArgs[3] = {device, &eventPtr, &allocator};
    Il2CppObject* exception = nullptr;
    f_runtime_invoke(g_desktopInputSystemStateEventFrom, nullptr, fromArgs, &exception);
    if (exception || !eventPtr) {
        g_desktopInputSystemQueueFailures.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    std::vector<UFRRegion> regions;
    if ((reinterpret_cast<uintptr_t>(eventPtr) & (alignof(void*) - 1)) != 0 ||
        !ufr_regions(eventPtr, UFR_DESKTOP_INPUT_EVENT_STATE_OFFSET + stateBytes, regions)) {
        g_desktopInputSystemQueueFailures.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    uint8_t* bytes = static_cast<uint8_t*>(eventPtr);
    uint32_t actual = 0;
    memcpy(&actual, bytes + 0x14, sizeof(actual));
    if (actual != expectedFourCC) {
        g_desktopInputSystemFormatMismatches.fetch_add(1, std::memory_order_relaxed);
        g_desktopInputSystemQueueFailures.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    memcpy(bytes + UFR_DESKTOP_INPUT_EVENT_STATE_OFFSET, state, stateBytes);
    void* queueArgs[1] = {eventPtr};
    exception = nullptr;
    if (g_desktopInputSystemQueueEvent) {
        if (g_desktopInputSystemManager)
            f_runtime_invoke(g_desktopInputSystemQueueEvent, g_desktopInputSystemManager, queueArgs, &exception);
        else
            f_runtime_invoke(g_desktopInputSystemQueueEvent, nullptr, queueArgs, &exception);
    }
    if (exception || !g_desktopInputSystemQueueEvent) {
        g_desktopInputSystemQueueFailures.fetch_add(1, std::memory_order_relaxed);
        return false;
    }
    g_desktopInputSystemQueueSuccesses.fetch_add(1, std::memory_order_relaxed);
    return true;
}

static void ufr_desktop_inputsystem_set_mouse_position(float x, float y)
{
    std::lock_guard<std::mutex> lock(g_desktopInputSystemMutex);
    g_desktopInputSystemMouseState.positionX = x;
    g_desktopInputSystemMouseState.positionY = y;
    if (ufr_desktop_inputsystem_queue_state(g_desktopInputSystemMouseDevice,
                                            &g_desktopInputSystemMouseState,
                                            sizeof(g_desktopInputSystemMouseState),
                                            UFR_DESKTOP_INPUT_FOURCC_MOUSE)) {
        g_desktopInputSystemMouseEvents.fetch_add(1, std::memory_order_relaxed);
    }
}

static void ufr_desktop_inputsystem_set_mouse_delta(float dx, float dy)
{
    if (!std::isfinite(dx) && !std::isfinite(dy)) return;
    std::lock_guard<std::mutex> lock(g_desktopInputSystemMutex);
    g_desktopInputSystemMouseState.deltaX += std::isfinite(dx) ? dx : 0.0f;
    g_desktopInputSystemMouseState.deltaY += std::isfinite(dy) ? dy : 0.0f;
    g_desktopLastMouseDeltaX.store(dx, std::memory_order_release);
    g_desktopLastMouseDeltaY.store(dy, std::memory_order_release);
    if (ufr_desktop_inputsystem_queue_state(g_desktopInputSystemMouseDevice,
                                            &g_desktopInputSystemMouseState,
                                            sizeof(g_desktopInputSystemMouseState),
                                            UFR_DESKTOP_INPUT_FOURCC_MOUSE)) {
        g_desktopInputSystemMouseState.deltaX = 0.0f;
        g_desktopInputSystemMouseState.deltaY = 0.0f;
        g_desktopInputSystemMouseEvents.fetch_add(1, std::memory_order_relaxed);
    }
}

static void ufr_desktop_inputsystem_set_mouse_scroll(float dx, float dy)
{
    std::lock_guard<std::mutex> lock(g_desktopInputSystemMutex);
    g_desktopInputSystemMouseState.scrollX += std::isfinite(dx) ? dx : 0.0f;
    g_desktopInputSystemMouseState.scrollY += std::isfinite(dy) ? dy : 0.0f;
    if (ufr_desktop_inputsystem_queue_state(g_desktopInputSystemMouseDevice,
                                            &g_desktopInputSystemMouseState,
                                            sizeof(g_desktopInputSystemMouseState),
                                            UFR_DESKTOP_INPUT_FOURCC_MOUSE)) {
        g_desktopInputSystemMouseState.scrollX = 0.0f;
        g_desktopInputSystemMouseState.scrollY = 0.0f;
        g_desktopInputSystemMouseEvents.fetch_add(1, std::memory_order_relaxed);
    }
}

static void ufr_desktop_inputsystem_set_mouse_button(unsigned index, bool pressed)
{
    if (index >= 5) return;
    std::lock_guard<std::mutex> lock(g_desktopInputSystemMutex);
    uint16_t mask = (uint16_t)(1u << index);
    if (pressed) g_desktopInputSystemMouseState.buttons |= mask;
    else g_desktopInputSystemMouseState.buttons &= (uint16_t)~mask;
    if (ufr_desktop_inputsystem_queue_state(g_desktopInputSystemMouseDevice,
                                            &g_desktopInputSystemMouseState,
                                            sizeof(g_desktopInputSystemMouseState),
                                            UFR_DESKTOP_INPUT_FOURCC_MOUSE))
        g_desktopInputSystemMouseEvents.fetch_add(1, std::memory_order_relaxed);
}

static void ufr_desktop_inputsystem_set_key(int32_t unityKey, bool pressed)
{
    std::lock_guard<std::mutex> lock(g_desktopInputSystemMutex);
    g_desktopLastKeyCode.store(unityKey, std::memory_order_release);
    ufr_desktop_inputsystem_set_key(g_desktopInputSystemKeyboardState, unityKey, pressed);
    if (ufr_desktop_inputsystem_queue_state(g_desktopInputSystemKeyboardDevice,
                                            g_desktopInputSystemKeyboardState,
                                            sizeof(g_desktopInputSystemKeyboardState),
                                            UFR_DESKTOP_INPUT_FOURCC_KEYBOARD)) {
        g_desktopInputSystemKeyboardEvents.fetch_add(1, std::memory_order_relaxed);
    }
}

static bool ufr_desktop_inputsystem_ready(void)
{
    return g_desktopInputSystemMouseDevice && g_desktopInputSystemKeyboardDevice &&
           g_desktopInputSystemStateEventFrom && g_desktopInputSystemQueueEvent;
}

static void ufr_desktop_inputsystem_initialize(void)
{
    if (g_desktopInputSystemReady.load(std::memory_order_acquire)) return;
    const char* assembly = "?";
    Il2CppClass* inputSystem = ufr_find_loaded_class("UnityEngine.InputSystem", "InputSystem", &assembly);
    Il2CppClass* inputManager = ufr_find_loaded_class("UnityEngine.InputSystem", "InputManager", &assembly);
    Il2CppClass* stateEvent = ufr_find_loaded_class("UnityEngine.InputSystem.LowLevel", "StateEvent", &assembly);
    if (!inputSystem || !inputManager || !stateEvent) return;
    // Collectors may already be installed when a later main-thread retry
    // resolves additional entry points or creates a missing device.
    std::lock_guard<std::mutex> lock(g_desktopInputSystemMutex);
    g_desktopInputSystemStaticAddDevice = g_desktopInputSystemStaticAddDevice ?:
        ufr_desktop_inputsystem_exact_method(inputSystem, "AddDevice", {"System.String"}, true);
    g_desktopInputSystemAddDevice = g_desktopInputSystemAddDevice ?:
        ufr_desktop_inputsystem_exact_method(inputManager, "AddDevice",
            {"System.String", "System.String", "UnityEngine.InputSystem.Utilities.InternedString"}, false);
    g_desktopInputSystemQueueEvent = g_desktopInputSystemQueueEvent ?:
        ufr_desktop_inputsystem_exact_method(inputSystem, "QueueEvent",
            {"UnityEngine.InputSystem.LowLevel.InputEvent*"}, true);
    if (!g_desktopInputSystemQueueEvent)
        g_desktopInputSystemQueueEvent = ufr_desktop_inputsystem_exact_method(inputManager, "QueueEvent",
            {"UnityEngine.InputSystem.LowLevel.InputEvent*"}, false);
    g_desktopInputSystemStateEventFrom = g_desktopInputSystemStateEventFrom ?:
        ufr_desktop_inputsystem_exact_method(stateEvent, "From",
            {"UnityEngine.InputSystem.InputDevice", "UnityEngine.InputSystem.LowLevel.InputEventPtr&",
             "Unity.Collections.Allocator"}, true);
    if (!g_desktopInputSystemMouseDevice) g_desktopInputSystemMouseDevice = ufr_desktop_inputsystem_add_device("Mouse");
    if (!g_desktopInputSystemKeyboardDevice) g_desktopInputSystemKeyboardDevice = ufr_desktop_inputsystem_add_device("Keyboard");
    if (!g_desktopInputSystemMouseDevice || !g_desktopInputSystemKeyboardDevice) {
        g_desktopInputSystemAddDeviceFailures.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    bool ready = ufr_desktop_inputsystem_ready();
    g_desktopInputSystemReady.store(ready, std::memory_order_release);
}

static float (*g_desktopOriginalAxis)(Il2CppObject*, const MethodInfo*) = nullptr;
static float (*g_desktopOriginalAxisRaw)(Il2CppObject*, const MethodInfo*) = nullptr;
static UFRDesktopMousePresent g_desktopOriginalMousePresent = nullptr;
static UFRDesktopCursorSetVisible g_desktopOriginalCursorSetVisible = nullptr;
static UFRDesktopCursorSetLockState g_desktopOriginalCursorSetLockState = nullptr;
static UFRDesktopCursorGetVisible g_desktopOriginalCursorGetVisible = nullptr;
static UFRDesktopCursorGetLockState g_desktopOriginalCursorGetLockState = nullptr;
struct UFRDesktopVector2 { float x = 0, y = 0; };
struct UFRDesktopVector3 { float x = 0, y = 0, z = 0; };
static_assert(sizeof(UFRDesktopVector2) == 8, "Unity Vector2 ABI");
static_assert(sizeof(UFRDesktopVector3) == 12, "Unity Vector3 ABI");
static bool (*g_desktopOriginalGetMouseButton)(int32_t, const MethodInfo*) = nullptr;
static bool (*g_desktopOriginalGetMouseButtonDown)(int32_t, const MethodInfo*) = nullptr;
static bool (*g_desktopOriginalGetMouseButtonUp)(int32_t, const MethodInfo*) = nullptr;
static bool (*g_desktopOriginalGetKey)(int32_t, const MethodInfo*) = nullptr;
static bool (*g_desktopOriginalGetKeyDown)(int32_t, const MethodInfo*) = nullptr;
static bool (*g_desktopOriginalGetKeyUp)(int32_t, const MethodInfo*) = nullptr;
static bool (*g_desktopOriginalAnyKey)(const MethodInfo*) = nullptr;
static bool (*g_desktopOriginalAnyKeyDown)(const MethodInfo*) = nullptr;
static UFRDesktopVector2 (*g_desktopOriginalMouseScrollDelta)(const MethodInfo*) = nullptr;
static UFRDesktopVector3 (*g_desktopOriginalMousePosition)(const MethodInfo*) = nullptr;
static const MethodInfo* g_desktopDeviceSetPlatform = nullptr;
static const MethodInfo* g_desktopDeviceSetInputType = nullptr;
static const MethodInfo* g_desktopDeviceGetPlatform = nullptr;
static const MethodInfo* g_desktopDeviceGetInputType = nullptr;
static int32_t g_desktopDeviceOriginalInputType = -1;
static int32_t g_desktopDeviceOriginalPlatform = -1;
static bool g_desktopDeviceOwnsInputType = false;
static bool g_desktopDeviceOwnsPlatform = false;
static constexpr unsigned kDesktopDeviceRestoreAttempts = 2;
static constexpr unsigned kDesktopDeviceRestoreCycles = 2;
static unsigned g_desktopDeviceRestoreCycles = 0;
static bool g_desktopDeviceRestoreFailed = false;
static IMP g_desktopOriginalTouchIMP[4] = {};
static IMP g_desktopOriginalPressesIMP[3] = {};
static IMP g_desktopOriginalCanBecomeFirstResponder = nullptr;
static void ufr_desktop_add_axis(std::atomic<float>& value, float delta);

#if UFR_DESKTOP_HAS_UI
static void ufr_desktop_store_pointer(UIView* view, CGPoint point)
{
    if (!g_desktopHasFocus.load(std::memory_order_acquire) ||
        !view || !std::isfinite(point.x) || !std::isfinite(point.y)) return;
    const CGRect bounds = view.bounds;
    double mappedX = point.x - CGRectGetMinX(bounds);
    double mappedY = CGRectGetMaxY(bounds) - point.y;
    // UIKit points are not the Unity surface pixels in Catalyst. Use the
    // current Screen dimensions so each axis tracks the render surface when
    // the panel tier differs from the viewport or the window moves displays.
    bool mapped = false;
    if (g_precisionReadScreenWidth && g_precisionReadScreenHeight) {
        const int32_t screenWidth = g_precisionReadScreenWidth(g_precisionScreenWidthGetterMethod);
        const int32_t screenHeight = g_precisionReadScreenHeight(g_precisionScreenHeightGetterMethod);
        mapped = ufr_desktop_remap_pointer(mappedX, mappedY, bounds.size.width, bounds.size.height,
                                           screenWidth, screenHeight);
    }
    if (!mapped) {
        const CGFloat scale = view.window.screen.scale;
        if (!(scale > 0)) return;
        mappedX *= scale;
        mappedY *= scale;
    }
    const float x = (float)mappedX;
    const float y = (float)mappedY;
    bool known = g_desktopPointerKnown.load(std::memory_order_acquire);
    float oldX = g_desktopPointerX.load(std::memory_order_acquire);
    float oldY = g_desktopPointerY.load(std::memory_order_acquire);
    if (known && !g_desktopCursorVisible.load(std::memory_order_acquire))
        ufr_desktop_inputsystem_set_mouse_delta(x - oldX, y - oldY);
    g_desktopPointerX.store(x, std::memory_order_release);
    g_desktopPointerY.store(y, std::memory_order_release);
    ufr_desktop_inputsystem_set_mouse_position(x, y);
    g_desktopPointerKnown.store(true, std::memory_order_release);
}

@interface UFRDesktopUIKitInputTarget : NSObject
@end

@implementation UFRDesktopUIKitInputTarget
- (void)ufr_hover:(UIHoverGestureRecognizer*)gesture
{
    CGPoint point = [gesture locationInView:gesture.view];
    ufr_desktop_store_pointer(gesture.view, point);
    g_desktopPointerEvents.fetch_add(1, std::memory_order_relaxed);
}
- (void)ufr_pan:(UIPanGestureRecognizer*)gesture
{
    if (!g_desktopHasFocus.load(std::memory_order_acquire)) {
        [gesture setTranslation:CGPointZero inView:gesture.view];
        return;
    }
    if (gesture.state != UIGestureRecognizerStateBegan &&
        gesture.state != UIGestureRecognizerStateChanged) return;
    CGPoint translation = [gesture translationInView:gesture.view];
    if (!std::isfinite(translation.x) || !std::isfinite(translation.y)) return;
    // When Unity locks the cursor, the same UIKit pan is the only relative
    // pointer source available under PlayCover.  Feed it into both the
    // legacy Mouse X/Y axes and Input System Mouse.delta so camera rotation
    // does not depend on a GCMouse device being enumerated.
    if (!g_desktopCursorVisible.load(std::memory_order_acquire)) {
        float dx = (float)translation.x;
        float dy = (float)-translation.y;
        ufr_desktop_add_axis(g_desktopAxisX, std::clamp(dx, -1.0f, 1.0f));
        ufr_desktop_add_axis(g_desktopAxisY, std::clamp(dy, -1.0f, 1.0f));
        ufr_desktop_inputsystem_set_mouse_delta(dx, dy);
        [gesture setTranslation:CGPointZero inView:gesture.view];
        return;
    }
    // Trackpad/Magic Mouse scrolling is delivered as a UIKit pan while the
    // cursor is visible.  Unity's UI/Input System decides whether the wheel
    // delta is consumed by a menu or by camera distance.
    g_desktopInput.addScroll((float)translation.x, (float)-translation.y);
    ufr_desktop_inputsystem_set_mouse_scroll((float)translation.x,
                                              (float)-translation.y);
    g_desktopScrollEvents.fetch_add(1, std::memory_order_relaxed);
    [gesture setTranslation:CGPointZero inView:gesture.view];
}
@end

@interface UFRDesktopPointerDelegate : NSObject <UIPointerInteractionDelegate>
@end

@implementation UFRDesktopPointerDelegate
- (UIPointerRegion*)pointerInteraction:(UIPointerInteraction*)interaction
                   regionForRequest:(UIPointerRegionRequest*)request
                   defaultRegion:(UIPointerRegion*)defaultRegion
{
    CGPoint point = request.location;
    if (interaction.view) {
        ufr_desktop_store_pointer(interaction.view, point);
    }
    if (std::isfinite(point.x) && std::isfinite(point.y)) {
        g_desktopPointerEvents.fetch_add(1, std::memory_order_relaxed);
    }
    (void)interaction;
    (void)defaultRegion;
    // Match the legacy bridge: observe pointer location without claiming a
    // pointer region that can leave PlayCover UI in hover-only mode.
    return nil;
}
@end

static UFRDesktopUIKitInputTarget* g_desktopUIKitTarget = nil;
static UFRDesktopPointerDelegate* g_desktopPointerDelegate = nil;
static __weak UIView* g_desktopInputView = nil;
static char g_desktopHoverKey, g_desktopPanKey, g_desktopPointerKey;
#endif

static unsigned ufr_desktop_touch_index(SEL selector)
{
    const char* name = selector ? sel_getName(selector) : nullptr;
    if (!name) return 4;
    if (!strcmp(name, "touchesBegan:withEvent:")) return 0;
    if (!strcmp(name, "touchesMoved:withEvent:")) return 1;
    if (!strcmp(name, "touchesEnded:withEvent:")) return 2;
    if (!strcmp(name, "touchesCancelled:withEvent:")) return 3;
    return 4;
}

static bool ufr_desktop_method_signature(const MethodInfo* method, int result, bool isStatic,
                                         std::initializer_list<int> arguments)
{
    if (!method || !f_method_get_flags || !f_method_get_param_count || !f_method_get_param ||
        !f_method_get_return_type || !f_type_get_type || f_method_get_param_count(method) != arguments.size()) return false;
    uint32_t implementation = 0;
    if (((f_method_get_flags(method, &implementation) & 0x10) != 0) != isStatic) return false;
    const Il2CppType* returned = f_method_get_return_type(method);
    auto byref = (bool(*)(const Il2CppType*))dlsym(RTLD_DEFAULT, "il2cpp_type_is_byref");
    if (!returned || (byref && byref(returned)) || f_type_get_type(returned) != result) return false;
    unsigned index = 0;
    for (int expected : arguments) {
        const Il2CppType* parameter = f_method_get_param(method, index++);
        if (!parameter || (byref && byref(parameter)) || f_type_get_type(parameter) != expected) return false;
    }
    return true;
}

static bool ufr_desktop_vector_type(const Il2CppType* type, const char* name)
{
    auto byref = (bool(*)(const Il2CppType*))dlsym(RTLD_DEFAULT, "il2cpp_type_is_byref");
    auto fromType = (Il2CppClass*(*)(const Il2CppType*))dlsym(RTLD_DEFAULT, "il2cpp_class_from_type");
    auto className = (const char*(*)(Il2CppClass*))dlsym(RTLD_DEFAULT, "il2cpp_class_get_name");
    auto classNamespace = (const char*(*)(Il2CppClass*))dlsym(RTLD_DEFAULT, "il2cpp_class_get_namespace");
    if (!type || !name || !byref || !fromType || !className || !classNamespace ||
        !f_type_get_type || f_type_get_type(type) != 17 || byref(type)) return false;
    Il2CppClass* cls = fromType(type);
    return cls && !strcmp(className(cls), name) && !strcmp(classNamespace(cls), "UnityEngine");
}

static const MethodInfo* ufr_desktop_vector_method(Il2CppClass* cls, const char* name, const char* resultName)
{
    if (!cls || !f_class_get_methods || !f_method_get_name || !f_method_get_flags ||
        !f_method_get_param_count || !f_method_get_return_type || !f_method_get_param) return nullptr;
    void* iterator = nullptr;
    while (const MethodInfo* method = f_class_get_methods(cls, &iterator)) {
        uint32_t implementation = 0;
        if (!f_method_get_name(method) || strcmp(f_method_get_name(method), name) ||
            (f_method_get_flags(method, &implementation) & 0x10) == 0 ||
            f_method_get_param_count(method) != 0) continue;
        if (ufr_desktop_vector_type(f_method_get_return_type(method), resultName)) return method;
    }
    return nullptr;
}

static bool ufr_desktop_button_index(int32_t index)
{
    return index >= 0 && index < (int32_t)UFRDesktopInputState::kButtonCount;
}

static bool ufr_desktop_get_mouse_button_hook(int32_t index, const MethodInfo* method)
{
    bool native = g_desktopOriginalGetMouseButton ? g_desktopOriginalGetMouseButton(index, method) : false;
    return native || (ufr_desktop_button_index(index) && g_desktopInput.button((unsigned)index));
}

static bool ufr_desktop_get_mouse_button_down_hook(int32_t index, const MethodInfo* method)
{
    bool native = g_desktopOriginalGetMouseButtonDown ? g_desktopOriginalGetMouseButtonDown(index, method) : false;
    return native || (ufr_desktop_button_index(index) && g_desktopInput.buttonDown((unsigned)index));
}

static bool ufr_desktop_get_mouse_button_up_hook(int32_t index, const MethodInfo* method)
{
    bool native = g_desktopOriginalGetMouseButtonUp ? g_desktopOriginalGetMouseButtonUp(index, method) : false;
    return native || (ufr_desktop_button_index(index) && g_desktopInput.buttonUp((unsigned)index));
}

static bool ufr_desktop_key_index(int32_t key)
{
    return key >= 0 && key < (int32_t)UFRDesktopKeyboardState::kKeyCount;
}

static int32_t ufr_desktop_mouse_button_from_keycode(int32_t key)
{
    // UnityEngine.KeyCode.Mouse0..Mouse6 are 323..329.
    const int32_t button = key - 323;
    return (button >= 0 && button < (int32_t)UFRDesktopInputState::kButtonCount) ? button : -1;
}

static bool ufr_desktop_get_key_hook(int32_t key, const MethodInfo* method)
{
    bool native = g_desktopOriginalGetKey ? g_desktopOriginalGetKey(key, method) : false;
    if (native) return true;
    const int32_t mouseButton = ufr_desktop_mouse_button_from_keycode(key);
    if (mouseButton >= 0 && g_desktopInput.button((unsigned)mouseButton)) return true;
    return ufr_desktop_key_index(key) && g_desktopKeyboard.key((unsigned)key);
}

static bool ufr_desktop_get_key_down_hook(int32_t key, const MethodInfo* method)
{
    bool native = g_desktopOriginalGetKeyDown ? g_desktopOriginalGetKeyDown(key, method) : false;
    if (native) return true;
    const int32_t mouseButton = ufr_desktop_mouse_button_from_keycode(key);
    if (mouseButton >= 0 && g_desktopInput.buttonDown((unsigned)mouseButton)) return true;
    return ufr_desktop_key_index(key) && g_desktopKeyboard.keyDown((unsigned)key);
}

static bool ufr_desktop_get_key_up_hook(int32_t key, const MethodInfo* method)
{
    bool native = g_desktopOriginalGetKeyUp ? g_desktopOriginalGetKeyUp(key, method) : false;
    if (native) return true;
    const int32_t mouseButton = ufr_desktop_mouse_button_from_keycode(key);
    if (mouseButton >= 0 && g_desktopInput.buttonUp((unsigned)mouseButton)) return true;
    return ufr_desktop_key_index(key) && g_desktopKeyboard.keyUp((unsigned)key);
}

static bool ufr_desktop_any_key_hook(const MethodInfo* method)
{
    bool native = g_desktopOriginalAnyKey ? g_desktopOriginalAnyKey(method) : false;
    return native || g_desktopKeyboard.anyKey() || g_desktopInput.anyButton();
}

static bool ufr_desktop_any_key_down_hook(const MethodInfo* method)
{
    bool native = g_desktopOriginalAnyKeyDown ? g_desktopOriginalAnyKeyDown(method) : false;
    return native || g_desktopKeyboard.anyKeyDown() || g_desktopInput.anyButtonDown();
}

static UFRDesktopVector2 ufr_desktop_mouse_scroll_delta_hook(const MethodInfo* method)
{
    g_desktopScrollCalls.fetch_add(1, std::memory_order_relaxed);
    UFRDesktopVector2 native = g_desktopOriginalMouseScrollDelta ? g_desktopOriginalMouseScrollDelta(method) : UFRDesktopVector2{};
    UFRDesktopScroll scroll = g_desktopInput.takeScroll();
    if (std::fabs(scroll.x) < 0.00001f && std::fabs(scroll.y) < 0.00001f) return native;
    return {scroll.x, scroll.y};
}

static UFRDesktopVector3 ufr_desktop_mouse_position_hook(const MethodInfo* method)
{
    g_desktopMousePositionCalls.fetch_add(1, std::memory_order_relaxed);
    UFRDesktopVector3 native = g_desktopOriginalMousePosition ? g_desktopOriginalMousePosition(method) : UFRDesktopVector3{};
    if (!g_desktopPointerKnown.load(std::memory_order_acquire)) return native;
    return {g_desktopPointerX.load(std::memory_order_acquire), g_desktopPointerY.load(std::memory_order_acquire), 0.0f};
}

static const MethodInfo* ufr_desktop_method(Il2CppClass* cls, const char* name, int result,
                                             bool isStatic, std::initializer_list<int> arguments)
{
    if (!cls || !f_class_get_methods || !f_method_get_name || !f_method_get_param_count) return nullptr;
    void* iterator = nullptr;
    while (const MethodInfo* method = f_class_get_methods(cls, &iterator)) {
        if (f_method_get_name(method) && !strcmp(f_method_get_name(method), name) &&
            ufr_desktop_method_signature(method, result, isStatic, arguments)) return method;
    }
    return nullptr;
}

static const MethodInfo* ufr_desktop_key_method(Il2CppClass* cls, const char* name)
{
    const MethodInfo* keyCode = ufr_desktop_method(cls, name, 2, true, {17});
    return keyCode ?: ufr_desktop_method(cls, name, 2, true, {8});
}

static bool ufr_desktop_string_equals(Il2CppObject* value, const char* expected)
{
    if (!value || !expected || !f_string_length || !f_string_chars) return false;
    int32_t length = f_string_length(value);
    if (length < 0 || length > 128) return false;
    uint16_t* chars = f_string_chars(value);
    if (!chars) return false;
    NSString* string = [[NSString alloc] initWithCharacters:(const unichar*)chars length:(NSUInteger)length];
    return string && [string isEqualToString:[NSString stringWithUTF8String:expected]];
}

static bool ufr_desktop_is_axis(Il2CppObject* value, bool x)
{
    const char* names[] = {x ? "Mouse X" : "Mouse Y", x ? "MouseAxis1" : "MouseAxis2"};
    return ufr_desktop_string_equals(value, names[0]) || ufr_desktop_string_equals(value, names[1]);
}

static float ufr_desktop_take_axis(bool x)
{
    std::atomic<float>& value = x ? g_desktopAxisX : g_desktopAxisY;
    float delta = value.exchange(0, std::memory_order_acq_rel);
    return std::isfinite(delta) ? std::clamp(delta, -1.0f, 1.0f) : 0.0f;
}

static void ufr_desktop_add_axis(std::atomic<float>& value, float delta)
{
    float old = value.load(std::memory_order_relaxed);
    while (!value.compare_exchange_weak(old, old + delta, std::memory_order_relaxed,
                                        std::memory_order_relaxed)) { }
}

// The actual Unity signature is static float GetAxis(string, MethodInfo*).
// Keep a separate adapter for the two axis hooks so the compiler emits the
// correct arm64 register ABI while the common helper can share the fallback.
static float ufr_desktop_axis_hook(Il2CppObject* name, const MethodInfo* method)
{
    float native = g_desktopOriginalAxis ? g_desktopOriginalAxis(name, method) : 0.0f;
    g_desktopAxisCalls.fetch_add(1, std::memory_order_relaxed);
    if (!ufr_desktop_is_axis(name, true) && !ufr_desktop_is_axis(name, false)) return native;
    bool x = ufr_desktop_is_axis(name, true);
    if (std::fabs(native) > 0.00001f) return native;
    float delta = ufr_desktop_take_axis(x);
    if (std::fabs(delta) > 0.00001f) g_desktopAxisFallbacks.fetch_add(1, std::memory_order_relaxed);
    return delta;
}

static float ufr_desktop_axis_raw_hook(Il2CppObject* name, const MethodInfo* method)
{
    float native = g_desktopOriginalAxisRaw ? g_desktopOriginalAxisRaw(name, method) : 0.0f;
    g_desktopAxisCalls.fetch_add(1, std::memory_order_relaxed);
    if (!ufr_desktop_is_axis(name, true) && !ufr_desktop_is_axis(name, false)) return native;
    bool x = ufr_desktop_is_axis(name, true);
    if (std::fabs(native) > 0.00001f) return native;
    float delta = ufr_desktop_take_axis(x);
    if (std::fabs(delta) > 0.00001f) g_desktopAxisFallbacks.fetch_add(1, std::memory_order_relaxed);
    return delta;
}

static bool ufr_desktop_mouse_present_hook(const MethodInfo* method)
{
    if (g_desktopOriginalMousePresent) (void)g_desktopOriginalMousePresent(method);
    return g_desktopEnabled.load(std::memory_order_acquire);
}

static void ufr_desktop_apply_cursor_capture(bool capture)
{
    capture = capture && g_desktopHasFocus.load(std::memory_order_acquire);
    g_desktopCursorCapture.apply(capture, [](bool hidden) {
        if (hidden && !g_desktopHasFocus.load(std::memory_order_acquire)) return false;
        const auto display = CGMainDisplayID();
        return (hidden ? CGDisplayHideCursor(display) : CGDisplayShowCursor(display)) == kCGErrorSuccess;
    }, [](bool associated) {
        if (!associated && !g_desktopHasFocus.load(std::memory_order_acquire)) return false;
        return CGAssociateMouseAndMouseCursorPosition(associated) == kCGErrorSuccess;
    });
}

static void ufr_desktop_neutralize_mouse_state_locked(void)
{
    g_desktopInput.reset();
    g_desktopAxisX.store(0, std::memory_order_relaxed);
    g_desktopAxisY.store(0, std::memory_order_relaxed);
    g_desktopScrollX.store(0, std::memory_order_relaxed);
    g_desktopScrollY.store(0, std::memory_order_relaxed);
    g_desktopPointerKnown.store(false, std::memory_order_release);
    g_desktopLastMouseDeltaX.store(0, std::memory_order_release);
    g_desktopLastMouseDeltaY.store(0, std::memory_order_release);
    std::lock_guard<std::mutex> inputSystem(g_desktopInputSystemMutex);
    auto& mouse = g_desktopInputSystemMouseState;
    mouse.deltaX = mouse.deltaY = mouse.scrollX = mouse.scrollY = 0;
    mouse.buttons = 0;
    ufr_desktop_inputsystem_queue_state(g_desktopInputSystemMouseDevice, &mouse, sizeof(mouse),
                                        UFR_DESKTOP_INPUT_FOURCC_MOUSE);
}

static void ufr_desktop_neutralize_keyboard_state_locked(void)
{
    g_desktopKeyboard.reset();
    g_desktopLastKeyCode.store(-1, std::memory_order_release);
    std::lock_guard<std::mutex> inputSystem(g_desktopInputSystemMutex);
    memset(g_desktopInputSystemKeyboardState, 0, sizeof(g_desktopInputSystemKeyboardState));
    ufr_desktop_inputsystem_queue_state(g_desktopInputSystemKeyboardDevice, g_desktopInputSystemKeyboardState,
                                        sizeof(g_desktopInputSystemKeyboardState),
                                        UFR_DESKTOP_INPUT_FOURCC_KEYBOARD);
}

#if UFR_DESKTOP_HAS_UI
static void ufr_desktop_set_focus(bool active)
{
    std::lock_guard<std::mutex> collector(g_desktopCollectorMutex);
    const bool previous = g_desktopHasFocus.exchange(active, std::memory_order_acq_rel);
    if (!active && previous) {
        ufr_desktop_neutralize_mouse_state_locked();
        ufr_desktop_neutralize_keyboard_state_locked();
    }
    if (!active) g_desktopFirstResponder.store(false, std::memory_order_release);
    ufr_desktop_apply_cursor_capture(active && !g_desktopCursorVisible.load(std::memory_order_acquire));
}

static void ufr_desktop_install_focus_observers()
{
    static dispatch_once_t once;
    dispatch_once(&once, ^{
        ufr_desktop_set_focus(UIApplication.sharedApplication.applicationState == UIApplicationStateActive);
        auto* center = NSNotificationCenter.defaultCenter;
        [center addObserverForName:UIApplicationWillResignActiveNotification object:nil queue:nil
            usingBlock:^(NSNotification*) { if (!ufr_runtime_stopping()) ufr_desktop_set_focus(false); }];
        [center addObserverForName:UIApplicationDidBecomeActiveNotification object:nil queue:nil
            usingBlock:^(NSNotification*) { if (!ufr_runtime_stopping()) ufr_desktop_set_focus(true); }];
    });
}
#endif

static void ufr_desktop_cursor_set_visible_hook(bool visible, const MethodInfo* method)
{
    if (g_desktopOriginalCursorSetVisible) g_desktopOriginalCursorSetVisible(visible, method);
    g_desktopCursorVisible.store(visible, std::memory_order_release);
    if (visible) g_desktopCursorLockState.store(0, std::memory_order_release);
    ufr_desktop_apply_cursor_capture(!visible);
}

static void ufr_desktop_cursor_set_lock_state_hook(int32_t state, const MethodInfo* method)
{
    if (g_desktopOriginalCursorSetLockState) g_desktopOriginalCursorSetLockState(state, method);
    if (!g_desktopEnabled.load(std::memory_order_acquire)) return;
    // Unity CursorLockMode values are None=0, Locked=1, Confined=2.  The PC
    // camera path uses Locked; mirror it so UIKit pointer movement is treated
    // as relative input while preserving the original call above.
    int32_t normalized = (state == 1 || state == 2) ? state : 0;
    g_desktopCursorLockState.store(normalized, std::memory_order_release);
    bool visible = normalized == 0;
    g_desktopCursorVisible.store(visible, std::memory_order_release);
    ufr_desktop_apply_cursor_capture(!visible);
}

static bool ufr_desktop_cursor_get_visible_hook(const MethodInfo* method)
{
    if (!g_desktopEnabled.load(std::memory_order_acquire) && g_desktopOriginalCursorGetVisible)
        return g_desktopOriginalCursorGetVisible(method);
    return g_desktopCursorVisible.load(std::memory_order_acquire);
}

static int32_t ufr_desktop_cursor_get_lock_state_hook(const MethodInfo* method)
{
    if (g_desktopEnabled.load(std::memory_order_acquire))
        return g_desktopCursorLockState.load(std::memory_order_acquire);
    return g_desktopOriginalCursorGetLockState ? g_desktopOriginalCursorGetLockState(method) : 0;
}

struct UFRDesktopMouseButtonSpec {
    const char* getter;
    unsigned index;
};

static constexpr UFRDesktopMouseButtonSpec kDesktopMouseButtons[] = {
    {"leftButton", 0}, {"rightButton", 1}, {"middleButton", 2}
};

static void ufr_desktop_clear_mouse_handlers(id input)
{
    if (!input) return;
    SEL setMoved = sel_registerName("setMouseMovedHandler:");
    if ([input respondsToSelector:setMoved])
        ((void(*)(id, SEL, id))objc_msgSend)(input, setMoved, nil);
    SEL scrollSelector = sel_registerName("scroll");
    SEL setValue = sel_registerName("setValueChangedHandler:");
    if ([input respondsToSelector:scrollSelector]) {
        id scroll = ((id(*)(id, SEL))objc_msgSend)(input, scrollSelector);
        if (scroll && [scroll respondsToSelector:setValue])
            ((void(*)(id, SEL, id))objc_msgSend)(scroll, setValue, nil);
    }
    SEL setPressed = sel_registerName("setPressedChangedHandler:");
    for (const UFRDesktopMouseButtonSpec& spec : kDesktopMouseButtons) {
        SEL getter = sel_registerName(spec.getter);
        if (![input respondsToSelector:getter]) continue;
        id button = ((id(*)(id, SEL))objc_msgSend)(input, getter);
        if (button && [button respondsToSelector:setPressed])
            ((void(*)(id, SEL, id))objc_msgSend)(button, setPressed, nil);
    }
}

static void ufr_desktop_reset_mouse_sources(void)
{
    id previous = g_desktopInstalledMouseInput;
    id previousScroll = g_desktopInstalledScroll;
    if (!previous && !previousScroll &&
        !g_desktopMouseInstalled.load(std::memory_order_acquire) &&
        !g_desktopMouseButtonInstalled.load(std::memory_order_acquire) &&
        !g_desktopMouseButtonInstallMask.load(std::memory_order_acquire)) return;
    g_desktopMouseSourceGeneration.fetch_add(1, std::memory_order_acq_rel);
    g_desktopInstalledMouseInput = nil;
    g_desktopInstalledScroll = nil;
    g_desktopMouseInstalled.store(false, std::memory_order_release);
    g_desktopMouseButtonInstalled.store(false, std::memory_order_release);
    g_desktopMouseButtonInstallMask.store(0, std::memory_order_release);
    {
        std::lock_guard<std::mutex> collector(g_desktopCollectorMutex);
        ufr_desktop_neutralize_mouse_state_locked();
    }
    ufr_desktop_clear_mouse_handlers(previous);
    if (!previous && previousScroll) {
        SEL setValue = sel_registerName("setValueChangedHandler:");
        if ([previousScroll respondsToSelector:setValue])
            ((void(*)(id, SEL, id))objc_msgSend)(previousScroll, setValue, nil);
    }
}

static void ufr_desktop_install_mouse(void)
{
    Class mouseClass = NSClassFromString(@"GCMouse");
    if (!mouseClass) {
        ufr_desktop_reset_mouse_sources();
        return;
    }
    SEL currentSelector = sel_registerName("current");
    id current = [mouseClass respondsToSelector:currentSelector]
        ? ((id(*)(id, SEL))objc_msgSend)((id)mouseClass, currentSelector) : nil;
    SEL miceSelector = sel_registerName("mice");
    bool supportsMouseList = [mouseClass respondsToSelector:miceSelector];
    NSArray* mice = supportsMouseList
        ? ((id(*)(id, SEL))objc_msgSend)((id)mouseClass, miceSelector) : nil;
    bool hasMouseList = [mice isKindOfClass:[NSArray class]];
    id mouse = supportsMouseList
        ? (hasMouseList && current && [mice containsObject:current]
            ? current : (hasMouseList && mice.count ? mice.firstObject : nil))
        : current;
    SEL inputSelector = sel_registerName("mouseInput");
    id input = mouse && [mouse respondsToSelector:inputSelector]
        ? ((id(*)(id, SEL))objc_msgSend)(mouse, inputSelector) : nil;
    if (!input) {
        ufr_desktop_reset_mouse_sources();
        return;
    }
    if (g_desktopInstalledMouseInput != input) ufr_desktop_reset_mouse_sources();
    const uint64_t generation = g_desktopMouseSourceGeneration.load(std::memory_order_acquire);

    bool changed = false;
    SEL setMovedSelector = sel_registerName("setMouseMovedHandler:");
    if (!g_desktopMouseInstalled.load(std::memory_order_acquire) &&
        [input respondsToSelector:setMovedSelector]) {
        id moved = ^(id _input, float deltaX, float deltaY) {
            (void)_input;
            if (g_desktopMouseSourceGeneration.load(std::memory_order_acquire) != generation) return;
            std::lock_guard<std::mutex> lock(g_desktopCollectorMutex);
            if (g_desktopMouseSourceGeneration.load(std::memory_order_acquire) != generation ||
                !g_desktopHasFocus.load(std::memory_order_acquire)) return;
            if (std::isfinite(deltaX)) ufr_desktop_add_axis(g_desktopAxisX, deltaX);
            if (std::isfinite(deltaY)) ufr_desktop_add_axis(g_desktopAxisY, -deltaY);
            ufr_desktop_inputsystem_set_mouse_delta(deltaX, -deltaY);
            g_desktopMouseEvents.fetch_add(1, std::memory_order_relaxed);
        };
        ((void(*)(id, SEL, id))objc_msgSend)(input, setMovedSelector, moved);
        g_desktopMouseInstalled.store(true, std::memory_order_release);
        changed = true;
    }

    SEL scrollSelector = sel_registerName("scroll");
    SEL setValueSelector = sel_registerName("setValueChangedHandler:");
    if ([input respondsToSelector:scrollSelector]) {
        id scroll = ((id(*)(id, SEL))objc_msgSend)(input, scrollSelector);
        if (scroll && scroll != g_desktopInstalledScroll && [scroll respondsToSelector:setValueSelector]) {
            id changedScroll = ^(id _scroll, float deltaX, float deltaY) {
                (void)_scroll;
                if (g_desktopMouseSourceGeneration.load(std::memory_order_acquire) != generation) return;
                std::lock_guard<std::mutex> lock(g_desktopCollectorMutex);
                if (g_desktopMouseSourceGeneration.load(std::memory_order_acquire) != generation ||
                    !g_desktopHasFocus.load(std::memory_order_acquire)) return;
                if (std::isfinite(deltaX) || std::isfinite(deltaY)) {
                    g_desktopInput.addScroll(std::isfinite(deltaX) ? deltaX : 0.0f,
                                             std::isfinite(deltaY) ? deltaY : 0.0f);
                    ufr_desktop_inputsystem_set_mouse_scroll(deltaX, deltaY);
                    g_desktopScrollEvents.fetch_add(1, std::memory_order_relaxed);
                }
            };
            ((void(*)(id, SEL, id))objc_msgSend)(scroll, setValueSelector, changedScroll);
            g_desktopInstalledScroll = scroll;
            changed = true;
        }
    }

    uint32_t mask = g_desktopMouseButtonInstallMask.load(std::memory_order_acquire);
    SEL setPressedSelector = sel_registerName("setPressedChangedHandler:");
    for (const UFRDesktopMouseButtonSpec& spec : kDesktopMouseButtons) {
        uint32_t bit = 1u << spec.index;
        if (mask & bit) continue;
        SEL getter = sel_registerName(spec.getter);
        if (![input respondsToSelector:getter]) continue;
        id button = ((id(*)(id, SEL))objc_msgSend)(input, getter);
        if (!button || ![button respondsToSelector:setPressedSelector]) continue;
        unsigned index = spec.index;
        id pressed = ^(id _button, float value, BOOL isPressed) {
            (void)_button;
            (void)value;
            if (g_desktopMouseSourceGeneration.load(std::memory_order_acquire) != generation) return;
            std::lock_guard<std::mutex> lock(g_desktopCollectorMutex);
            if (g_desktopMouseSourceGeneration.load(std::memory_order_acquire) != generation ||
                !g_desktopHasFocus.load(std::memory_order_acquire)) return;
            g_desktopInput.buttonChanged(index, isPressed == YES);
            ufr_desktop_inputsystem_set_mouse_button(index, isPressed == YES);
            g_desktopButtonEvents.fetch_add(1, std::memory_order_relaxed);
        };
        ((void(*)(id, SEL, id))objc_msgSend)(button, setPressedSelector, pressed);
        mask |= bit;
        changed = true;
    }
    g_desktopMouseButtonInstallMask.store(mask, std::memory_order_release);
    g_desktopMouseButtonInstalled.store((mask & 1u) != 0, std::memory_order_release);
    g_desktopInstalledMouseInput = input;
    if (changed)
        ULog("[DESKTOP] GCMouse handlers installed moved=%d buttons=0x%X",
             g_desktopMouseInstalled.load(std::memory_order_acquire), mask);
}

#if UFR_DESKTOP_HAS_UI
static int32_t ufr_desktop_unity_keycode(GCKeyCode code)
{
    return ufr_desktop_keycode_from_gc_usage((int32_t)code);
}

static __weak GCKeyboardInput* g_desktopKeyboardInput = nil;
static void ufr_desktop_reset_keyboard_source(void)
{
    GCKeyboardInput* previous = g_desktopKeyboardInput;
    if (!previous && !g_desktopKeyboardInstalled.load(std::memory_order_acquire)) return;
    g_desktopKeyboardSourceGeneration.fetch_add(1, std::memory_order_acq_rel);
    g_desktopKeyboardInput = nil;
    g_desktopKeyboardInstalled.store(false, std::memory_order_release);
    {
        std::lock_guard<std::mutex> collector(g_desktopCollectorMutex);
        ufr_desktop_neutralize_keyboard_state_locked();
    }
    previous.keyChangedHandler = nil;
}

static void ufr_desktop_install_keyboard(void)
{
    GCKeyboard* keyboard = GCKeyboard.coalescedKeyboard;
    GCKeyboardInput* input = keyboard.keyboardInput;
    if (!input) {
        ufr_desktop_reset_keyboard_source();
        return;
    }
    if (g_desktopKeyboardInstalled.load(std::memory_order_acquire) && g_desktopKeyboardInput == input) return;
    if (g_desktopKeyboardInput != input) ufr_desktop_reset_keyboard_source();
    const uint64_t generation = g_desktopKeyboardSourceGeneration.load(std::memory_order_acquire);
    input.keyChangedHandler = ^(GCKeyboardInput* _keyboard, GCDeviceButtonInput* key,
                                GCKeyCode code, BOOL pressed) {
        (void)_keyboard; (void)key;
        int32_t unityKey = ufr_desktop_unity_keycode(code);
        if (unityKey < 0) return;
        if (g_desktopKeyboardSourceGeneration.load(std::memory_order_acquire) != generation) return;
        std::lock_guard<std::mutex> lock(g_desktopCollectorMutex);
        if (g_desktopKeyboardSourceGeneration.load(std::memory_order_acquire) != generation ||
            !g_desktopHasFocus.load(std::memory_order_acquire)) return;
        g_desktopKeyboard.keyChanged((unsigned)unityKey, pressed == YES);
        ufr_desktop_inputsystem_set_key(unityKey, pressed == YES);
        g_desktopKeyboardEvents.fetch_add(1, std::memory_order_relaxed);
    };
    g_desktopKeyboardInput = input;
    g_desktopKeyboardInstalled.store(true, std::memory_order_release);
    ULog("[DESKTOP] GCKeyboard keyChangedHandler installed");
}
#else
static void ufr_desktop_install_keyboard(void) {}
#endif

static void ufr_desktop_route_touches(id self, SEL selector, NSSet* touches, id event)
{
    unsigned index = ufr_desktop_touch_index(selector);
    const bool desktopOwnsInput = g_desktopBackendReady.load(std::memory_order_acquire) &&
                                  g_desktopDeviceApplied.load(std::memory_order_acquire);
    if (desktopOwnsInput && g_desktopHasFocus.load(std::memory_order_acquire) &&
        UFRDesktopShouldSuppressTouches(g_desktopCursorVisible.load(std::memory_order_acquire))) {
        g_desktopTouchesSuppressed.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    g_desktopTouchesForwarded.fetch_add(1, std::memory_order_relaxed);
    if (index < 4 && g_desktopOriginalTouchIMP[index])
        ((void(*)(id, SEL, NSSet*, id))g_desktopOriginalTouchIMP[index])(self, selector, touches, event);
}

#if UFR_DESKTOP_HAS_UI
static unsigned ufr_desktop_press_index(SEL selector)
{
    const char* name = selector ? sel_getName(selector) : nullptr;
    if (!name) return 3;
    if (!strcmp(name, "pressesBegan:withEvent:")) return 0;
    if (!strcmp(name, "pressesEnded:withEvent:")) return 1;
    if (!strcmp(name, "pressesCancelled:withEvent:")) return 2;
    return 3;
}

static void ufr_desktop_route_presses(id self, SEL selector, NSSet* presses, id event)
{
    unsigned index = ufr_desktop_press_index(selector);
    if (g_desktopHasFocus.load(std::memory_order_acquire) && index < 3 && presses) {
        for (id press in presses) {
            if (!press) continue;
            SEL keySelector = sel_registerName("key");
            id key = [press respondsToSelector:keySelector]
                ? ((id(*)(id, SEL))objc_msgSend)(press, keySelector) : nil;
            SEL codeSelector = sel_registerName("keyCode");
            if (!key || ![key respondsToSelector:codeSelector]) continue;
            NSInteger usage = ((NSInteger(*)(id, SEL))objc_msgSend)(key, codeSelector);
            int32_t unityKey = ufr_desktop_keycode_from_gc_usage((int32_t)usage);
            if (unityKey < 0) continue;
            bool pressed = index == 0;
            g_desktopKeyboard.keyChanged((unsigned)unityKey, pressed);
            ufr_desktop_inputsystem_set_key(unityKey, pressed);
            g_desktopUIKitKeyboardEvents.fetch_add(1, std::memory_order_relaxed);
            g_desktopKeyboardEvents.fetch_add(1, std::memory_order_relaxed);
        }
    }
    if (index < 3 && g_desktopOriginalPressesIMP[index])
        ((void(*)(id, SEL, NSSet*, id))g_desktopOriginalPressesIMP[index])(self, selector, presses, event);
}
#endif

#if UFR_DESKTOP_HAS_UI
static BOOL ufr_desktop_can_become_first_responder(id self, SEL selector)
{
    (void)self;
    (void)selector;
    return YES;
}
#endif

static BOOL ufr_desktop_prefers_pointer_locked(id self, SEL selector)
{
    (void)self; (void)selector;
    return g_desktopHasFocus.load(std::memory_order_acquire) &&
        !g_desktopCursorVisible.load(std::memory_order_acquire);
}

static void ufr_desktop_swizzle_objc(void)
{
    Class view = objc_getClass("UnityView");
    Class controller = objc_getClass("UnityViewControllerBase");
    bool installed = false;
    if (view) {
#if UFR_DESKTOP_HAS_UI
        SEL canBecome = sel_registerName("canBecomeFirstResponder");
        Method canBecomeMethod = class_getInstanceMethod(view, canBecome);
        if (canBecomeMethod && !g_desktopOriginalCanBecomeFirstResponder) {
            g_desktopOriginalCanBecomeFirstResponder = method_getImplementation(canBecomeMethod);
            class_addMethod(view, canBecome, g_desktopOriginalCanBecomeFirstResponder,
                            method_getTypeEncoding(canBecomeMethod));
            canBecomeMethod = class_getInstanceMethod(view, canBecome);
            method_setImplementation(canBecomeMethod, (IMP)ufr_desktop_can_become_first_responder);
            installed = true;
        }
#endif
        struct TouchSelector { const char* name; };
        for (const TouchSelector& item : {TouchSelector{"touchesBegan:withEvent:"}, TouchSelector{"touchesMoved:withEvent:"},
                                          TouchSelector{"touchesEnded:withEvent:"}, TouchSelector{"touchesCancelled:withEvent:"}}) {
            SEL selector = sel_registerName(item.name);
            Method method = class_getInstanceMethod(view, selector);
            if (method) {
                unsigned index = ufr_desktop_touch_index(selector);
                if (index < 4 && !g_desktopOriginalTouchIMP[index]) {
                    g_desktopOriginalTouchIMP[index] = method_getImplementation(method);
                    // Copy an inherited UIResponder/UIView method onto UnityView
                    // before replacing it, so other UIKit views are untouched.
                    class_addMethod(view, selector, g_desktopOriginalTouchIMP[index], method_getTypeEncoding(method));
                    method = class_getInstanceMethod(view, selector);
                    method_setImplementation(method, (IMP)ufr_desktop_route_touches);
                    installed = true;
                }
            }
        }
#if UFR_DESKTOP_HAS_UI
        struct PressSelector { const char* name; };
        for (const PressSelector& item : {PressSelector{"pressesBegan:withEvent:"},
                                          PressSelector{"pressesEnded:withEvent:"},
                                          PressSelector{"pressesCancelled:withEvent:"}}) {
            SEL selector = sel_registerName(item.name);
            Method method = class_getInstanceMethod(view, selector);
            if (!method) continue;
            unsigned index = ufr_desktop_press_index(selector);
            if (index >= 3 || g_desktopOriginalPressesIMP[index]) continue;
            g_desktopOriginalPressesIMP[index] = method_getImplementation(method);
            class_addMethod(view, selector, g_desktopOriginalPressesIMP[index], method_getTypeEncoding(method));
            method = class_getInstanceMethod(view, selector);
            method_setImplementation(method, (IMP)ufr_desktop_route_presses);
            installed = true;
        }
#endif
    }
    if (controller) {
        SEL selector = sel_registerName("prefersPointerLocked");
        Method method = class_getInstanceMethod(controller, selector);
        if (method) { method_setImplementation(method, (IMP)ufr_desktop_prefers_pointer_locked); installed = true; }
    }
    if (installed) {
        g_desktopObjCSwizzled.store(true, std::memory_order_release);
        ULog("[DESKTOP] UnityView touch/pointer/key methods installed");
    }
}

#if UFR_DESKTOP_HAS_UI
static UIView* ufr_desktop_find_view(UIView* root, Class wanted)
{
    if (!root || !wanted) return nil;
    if ([root isKindOfClass:wanted]) return root;
    for (UIView* child in root.subviews) {
        if (UIView* match = ufr_desktop_find_view(child, wanted)) return match;
    }
    return nil;
}

static UIView* ufr_desktop_unity_view(void)
{
    Class wanted = objc_getClass("UnityView");
    if (!wanted) return nil;
    UIApplication* application = UIApplication.sharedApplication;
    for (UIScene* scene in application.connectedScenes) {
        if (![scene isKindOfClass:[UIWindowScene class]]) continue;
        for (UIWindow* window in ((UIWindowScene*)scene).windows) {
            if (UIView* match = ufr_desktop_find_view(window, wanted)) return match;
        }
    }
    return nil;
}

#if TARGET_OS_MACCATALYST
static bool (*g_ufrLegacyPointerPollsAppKit)() = nullptr;
static UIView* (*g_ufrLegacyPointerGetView)() = nullptr;
static int32_t (*g_ufrLegacyPointerScreenWidth)() = nullptr;
static int32_t (*g_ufrLegacyPointerScreenHeight)() = nullptr;
static bool g_ufrLegacyPointerInstallAttempted = false;
static bool g_ufrLegacyPointerCorrectionLogged = false;

static void ufr_desktop_legacy_pointer_notify(void* source, float x, float y)
{
    if (!source) return;
    if ([NSThread isMainThread] && !ufr_runtime_stopping()) {
        // Both inspected callers publish point-space coordinates multiplied
        // by the same cached scale. AppKit polling normalizes into UIWindow
        // bounds, while the UIKit pointer interaction uses UnityView bounds.
        UIView* view = g_ufrLegacyPointerGetView();
        if (view) {
            const bool appKit = g_ufrLegacyPointerPollsAppKit();
            const CGRect bounds = (appKit ? view.window : view).bounds;
            float legacyScale = 0.0f;
            memcpy(&legacyScale, static_cast<const uint8_t*>(source) + 0x18, sizeof(legacyScale));
            const int32_t width = g_ufrLegacyPointerScreenWidth();
            const int32_t height = g_ufrLegacyPointerScreenHeight();
            double mappedX = x, mappedY = y;
            if (!appKit) {
                // The old interaction forwards (point.x, height - point.y).
                mappedX -= bounds.origin.x * legacyScale;
                mappedY += bounds.origin.y * legacyScale;
            }
            if (legacyScale > 0 &&
                ufr_desktop_remap_pointer(mappedX, mappedY, bounds.size.width * legacyScale,
                                          bounds.size.height * legacyScale, width, height)) {
                if (!g_ufrLegacyPointerCorrectionLogged &&
                    (std::abs(mappedX - x) > 1.0 || std::abs(mappedY - y) > 1.0)) {
                    g_ufrLegacyPointerCorrectionLogged = true;
                    ULog("[DESKTOP] legacy pointer corrected extent=%.1fx%.1f cachedScale=%.4f Screen=%dx%d",
                         bounds.size.width, bounds.size.height, legacyScale, width, height);
                }
                x = static_cast<float>(mappedX);
                y = static_cast<float>(mappedY);
            }
        }
    }
    // Exact equivalent of the verified 6-instruction body at libUnityDesktopMode+0x91b0:
    //   ldr x0, [x0, #8]; cbz x0, ret; ldr x8, [x0]; ldr x1, [x8, #0x20]; br x1; ret
    void* listener = nullptr;
    memcpy(&listener, static_cast<const uint8_t*>(source) + 0x8, sizeof(listener));
    if (!listener) return;
    void** vtable = nullptr;
    memcpy(&vtable, listener, sizeof(vtable));
    if (!vtable || !vtable[4]) return;
    auto forward = reinterpret_cast<void(*)(void*, float, float)>(vtable[4]);
    forward(listener, x, y);
}

static void ufr_desktop_install_legacy_pointer(void)
{
    if (g_ufrLegacyPointerInstallAttempted || cfg_observe()) return;
    for (uint32_t i = 0; i < _dyld_image_count(); ++i) {
        const char* path = _dyld_get_image_name(i);
        const char* leaf = path ? strrchr(path, '/') : nullptr;
        if (!leaf || strcmp(leaf + 1, "libUnityDesktopMode.dylib")) continue;
        const auto* image = _dyld_get_image_header(i);
        constexpr uint8_t expectedUUID[] = {
            0x74, 0x73, 0xdc, 0xb4, 0x7d, 0xf5, 0x3d, 0xd3, 0x8d, 0x95, 0xb3, 0x41, 0x2c, 0x06, 0x83, 0x57
        };
        uint8_t uuid[16];
        if (!ufr_terrain_vt_read_image_uuid(image, uuid) || memcmp(uuid, expectedUUID, sizeof(uuid))) {
            g_ufrLegacyPointerInstallAttempted = true;
            ULog("[DESKTOP] legacy pointer correction skipped: unsupported libUnityDesktopMode UUID");
            return;
        }
        auto resolve = reinterpret_cast<void*(*)(const char*)>(dlsym(RTLD_DEFAULT, "il2cpp_resolve_icall"));
        if (!resolve) return;
        g_ufrLegacyPointerScreenWidth = reinterpret_cast<int32_t(*)()>(resolve("UnityEngine.Screen::get_width()"));
        g_ufrLegacyPointerScreenHeight = reinterpret_cast<int32_t(*)()>(resolve("UnityEngine.Screen::get_height()"));
        g_ufrLegacyPointerInstallAttempted = true;
        if (!g_ufrLegacyPointerScreenWidth || !g_ufrLegacyPointerScreenHeight) {
            ULog("[DESKTOP] legacy pointer correction skipped: Screen size icalls unavailable");
            return;
        }
        const uintptr_t base = reinterpret_cast<uintptr_t>(image);
        auto* notify = reinterpret_cast<uint32_t*>(base + 0x91b0);
        constexpr uint32_t expectedBody[] = {
            0xf9400400u, 0xb4000080u, 0xf9400008u, 0xf9401101u, 0xd61f0020u, 0xd65f03c0u
        };
        if (memcmp(notify, expectedBody, sizeof(expectedBody))) {
            ULog("[DESKTOP] legacy pointer correction skipped: NotifyMousePositionChanged body mismatch");
            return;
        }
        g_ufrLegacyPointerPollsAppKit = reinterpret_cast<bool(*)()>(base + 0x6d38);
        g_ufrLegacyPointerGetView = reinterpret_cast<UIView*(*)()>(base + 0xa488);
        // Instruction 1 is cbz x0, #0x10 so ufr_trace_entry's 16-byte far trampoline
        // refuses relocation when no +/-128 MiB island is available. Because we verified
        // the entire 6-instruction body above, patch a direct 16-byte jump and perform
        // the identical vtable[4] dispatch in ufr_desktop_legacy_pointer_notify.
        uint32_t jump[4] = {0x58000050u, 0xd61f0200u, 0, 0};
        void* replacement = reinterpret_cast<void*>(&ufr_desktop_legacy_pointer_notify);
        memcpy(jump + 2, &replacement, sizeof(replacement));
        if (!patch_code_bytes(notify, jump, 4)) {
            ULog("[DESKTOP] legacy pointer correction skipped: direct entry patch refused");
            return;
        }
        ULog("[DESKTOP] legacy pointer correction installed at %p (direct 16-byte jump)", notify);
        return;
    }
}
#endif

static void ufr_desktop_install_view_input(void)
{
    if (!g_desktopHasFocus.load(std::memory_order_acquire)) {
        g_desktopFirstResponder.store(false, std::memory_order_release);
        return;
    }
    UIView* view = ufr_desktop_unity_view();
    if (!view) {
        g_desktopInputView = nil;
        g_desktopFirstResponder.store(false, std::memory_order_release);
        return;
    }
    g_desktopInputView = view;
    if (![view isFirstResponder] && [view canBecomeFirstResponder])
        (void)[view becomeFirstResponder];
    g_desktopFirstResponder.store([view isFirstResponder], std::memory_order_release);
    if (!g_desktopUIKitTarget) g_desktopUIKitTarget = [UFRDesktopUIKitInputTarget new];
    if (!objc_getAssociatedObject(view, &g_desktopHoverKey)) {
        UIHoverGestureRecognizer* hover = [[UIHoverGestureRecognizer alloc]
            initWithTarget:g_desktopUIKitTarget action:@selector(ufr_hover:)];
        hover.cancelsTouchesInView = NO;
        [view addGestureRecognizer:hover];
        objc_setAssociatedObject(view, &g_desktopHoverKey, hover, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    if (!objc_getAssociatedObject(view, &g_desktopPanKey)) {
        UIPanGestureRecognizer* pan = [[UIPanGestureRecognizer alloc]
            initWithTarget:g_desktopUIKitTarget action:@selector(ufr_pan:)];
        pan.cancelsTouchesInView = NO;
        pan.maximumNumberOfTouches = 0;
        SEL allowed = sel_registerName("setAllowedScrollTypesMask:");
        if ([pan respondsToSelector:allowed])
            ((void(*)(id, SEL, NSInteger))objc_msgSend)(pan, allowed,
                (NSInteger)(UIScrollTypeMaskDiscrete | UIScrollTypeMaskContinuous));
        SEL allowedTouches = sel_registerName("setAllowedTouchTypes:");
        if ([pan respondsToSelector:allowedTouches])
            ((void(*)(id, SEL, NSArray*))objc_msgSend)(pan, allowedTouches, @[]);
        [view addGestureRecognizer:pan];
        objc_setAssociatedObject(view, &g_desktopPanKey, pan, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    if (!g_desktopPointerDelegate) g_desktopPointerDelegate = [UFRDesktopPointerDelegate new];
    if (!objc_getAssociatedObject(view, &g_desktopPointerKey) &&
        [view respondsToSelector:@selector(addInteraction:)]) {
        UIPointerInteraction* pointer = [[UIPointerInteraction alloc] initWithDelegate:g_desktopPointerDelegate];
        [view addInteraction:pointer];
        objc_setAssociatedObject(view, &g_desktopPointerKey, pointer, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
    }
    g_desktopPointerInstalled.store(objc_getAssociatedObject(view, &g_desktopPointerKey) != nil,
                                    std::memory_order_release);
    g_desktopScrollInstalled.store(objc_getAssociatedObject(view, &g_desktopPanKey) != nil,
                                   std::memory_order_release);
}
#else
static void ufr_desktop_install_view_input(void) {}
#endif

static bool ufr_desktop_device_read_field(bool inputType, int32_t& value)
{
    const MethodInfo* getter = inputType ? g_desktopDeviceGetInputType : g_desktopDeviceGetPlatform;
    value = -1;
    bool ok = getter && ufr_quality_read_boxed_int(getter, nullptr, value);
    if (inputType) g_desktopInputType.store(ok ? value : -1, std::memory_order_release);
    else g_desktopPlatform.store(ok ? value : -1, std::memory_order_release);
    return ok;
}

static bool ufr_desktop_device_read_values(int32_t& inputType, int32_t& platform)
{
    bool inputOk = ufr_desktop_device_read_field(true, inputType);
    bool platformOk = ufr_desktop_device_read_field(false, platform);
    return inputOk && platformOk;
}

static bool ufr_desktop_device_restore_field(bool inputType, int32_t original)
{
    const MethodInfo* setter = inputType ? g_desktopDeviceSetInputType : g_desktopDeviceSetPlatform;
    if (!setter) return false;
    for (unsigned attempt = 0; attempt < kDesktopDeviceRestoreAttempts; ++attempt) {
        (void)ufr_quality_call_value(setter, nullptr, original);
        int32_t current = -1;
        if (!ufr_desktop_device_read_field(inputType, current)) return false;
        if (current == original) return true;
    }
    return false;
}

static bool ufr_desktop_device_restore_owned_field(bool inputType, int32_t original,
                                                   int32_t desired)
{
    int32_t current = -1;
    if (!ufr_desktop_device_read_field(inputType, current)) return false;
    if (current == original) return true;
    if (current != desired) return true; // Preserve a value changed outside the plugin.
    return ufr_desktop_device_restore_field(inputType, original);
}

static bool ufr_desktop_device_reconcile_owned_fields(bool& inputRestored,
                                                       bool& platformRestored)
{
    if (!g_desktopDeviceOwnsInputType && !g_desktopDeviceOwnsPlatform) {
        inputRestored = platformRestored = true;
        g_desktopDeviceRestoreCycles = 0;
        g_desktopDeviceRestoreFailed = false;
        return true;
    }
    if (g_desktopDeviceRestoreFailed) {
        inputRestored = !g_desktopDeviceOwnsInputType;
        platformRestored = !g_desktopDeviceOwnsPlatform;
        return false;
    }

    ++g_desktopDeviceRestoreCycles;
    inputRestored = !g_desktopDeviceOwnsInputType ||
        ufr_desktop_device_restore_owned_field(
            true, g_desktopDeviceOriginalInputType, 0);
    if (inputRestored) {
        g_desktopDeviceOwnsInputType = false;
        g_desktopDeviceOriginalInputType = -1;
    }
    platformRestored = !g_desktopDeviceOwnsPlatform ||
        ufr_desktop_device_restore_owned_field(
            false, g_desktopDeviceOriginalPlatform, 2);
    if (platformRestored) {
        g_desktopDeviceOwnsPlatform = false;
        g_desktopDeviceOriginalPlatform = -1;
    }

    const bool restored = !g_desktopDeviceOwnsInputType && !g_desktopDeviceOwnsPlatform;
    if (restored) {
        g_desktopDeviceRestoreCycles = 0;
        g_desktopDeviceRestoreFailed = false;
    } else if (g_desktopDeviceRestoreCycles >= kDesktopDeviceRestoreCycles) {
        g_desktopDeviceRestoreFailed = true;
    }
    return restored;
}

static void ufr_desktop_device_release_takeover(void)
{
    if (!g_desktopDeviceApplied.load(std::memory_order_acquire) &&
        !g_desktopDeviceOwnsInputType && !g_desktopDeviceOwnsPlatform) return;

    g_desktopDeviceApplied.store(false, std::memory_order_release);
    bool inputRestored = false, platformRestored = false;
    const bool restored =
        ufr_desktop_device_reconcile_owned_fields(inputRestored, platformRestored);
    int32_t inputType = -1, platform = -1;
    bool readable = ufr_desktop_device_read_values(inputType, platform);
    ULog("[DESKTOP] DeviceInfo takeover released restored=%d inputRestored=%d "
         "platformRestored=%d owns=%d/%d cycles=%u failed=%d readable=%d actual=%d/%d",
         restored, inputRestored, platformRestored, g_desktopDeviceOwnsInputType,
         g_desktopDeviceOwnsPlatform, g_desktopDeviceRestoreCycles,
         g_desktopDeviceRestoreFailed, readable, inputType, platform);
}

static void ufr_desktop_apply_device(void)
{
    if (!g_desktopBackendReady.load(std::memory_order_acquire)) return;
    if (g_desktopDeviceApplied.load(std::memory_order_acquire)) return;
    if (g_desktopDeviceOwnsInputType || g_desktopDeviceOwnsPlatform ||
        g_desktopDeviceRestoreFailed) return;
    const char* assembly = "?";
    Il2CppClass* device = ufr_find_loaded_class("Beyond", "DeviceInfo", &assembly);
    if (!device) return;
    g_desktopDeviceGetInputType = g_desktopDeviceGetInputType ?:
        ufr_desktop_method(device, "get_inputType", 17, true, {});
    g_desktopDeviceGetPlatform = g_desktopDeviceGetPlatform ?:
        ufr_desktop_method(device, "get_platform", 17, true, {});
    g_desktopDeviceSetInputType = g_desktopDeviceSetInputType ?:
        ufr_desktop_method(device, "set_inputType", 1, true, {17});
    g_desktopDeviceSetPlatform = g_desktopDeviceSetPlatform ?:
        ufr_desktop_method(device, "set_platform", 1, true, {17});

    g_desktopDeviceApplied.store(false, std::memory_order_release);
    g_desktopDeviceOwnsInputType = false;
    g_desktopDeviceOwnsPlatform = false;
    g_desktopDeviceRestoreCycles = 0;
    g_desktopDeviceRestoreFailed = false;
    int32_t originalInputType = -1, originalPlatform = -1;
    if (!ufr_desktop_device_read_values(originalInputType, originalPlatform)) {
        ULog("[DESKTOP] DeviceInfo takeover rejected because both getters were not readable");
        return;
    }

    if (originalInputType == 0 && originalPlatform == 2) {
        g_desktopDeviceApplied.store(true, std::memory_order_release);
        ULog("[DESKTOP] DeviceInfo already verified inputType=0 platform=2 (assembly=%s)",
             assembly);
        return;
    }
    if (originalInputType != 1) {
        ULog("[DESKTOP] DeviceInfo takeover skipped unsupported inputType=%d platform=%d",
             originalInputType, originalPlatform);
        return;
    }
    if (!g_desktopDeviceSetInputType || !g_desktopDeviceSetPlatform) {
        ULog("[DESKTOP] DeviceInfo takeover rejected missing mobile setters");
        return;
    }

    g_desktopDeviceOriginalInputType = originalInputType;
    g_desktopDeviceOriginalPlatform = originalPlatform;
    g_desktopDeviceOwnsInputType = true;
    g_desktopDeviceOwnsPlatform = true;
    bool platformOk = ufr_quality_call_value(g_desktopDeviceSetPlatform, nullptr, 2);
    bool inputOk = ufr_quality_call_value(g_desktopDeviceSetInputType, nullptr, 0);
    int32_t inputType = -1, platform = -1;
    bool readable = ufr_desktop_device_read_values(inputType, platform);
    if (inputOk && platformOk && readable && inputType == 0 && platform == 2) {
        g_desktopDeviceApplied.store(true, std::memory_order_release);
        ULog("[DESKTOP] DeviceInfo switched and verified inputType=0 platform=2 (assembly=%s)",
             assembly);
        return;
    }

    g_desktopDeviceApplied.store(false, std::memory_order_release);
    bool inputRestored = false, platformRestored = false;
    const bool restored =
        ufr_desktop_device_reconcile_owned_fields(inputRestored, platformRestored);
    int32_t restoredInputType = -1, restoredPlatform = -1;
    bool restoredReadable = ufr_desktop_device_read_values(restoredInputType, restoredPlatform);
    ULog("[DESKTOP] DeviceInfo takeover rejected setterOk=%d/%d readback=%d actual=%d/%d "
         "restored=%d inputRestored=%d platformRestored=%d owns=%d/%d cycles=%u "
         "failed=%d final=%d/%d readable=%d",
         inputOk, platformOk, readable, inputType, platform,
         restored, inputRestored, platformRestored, g_desktopDeviceOwnsInputType,
         g_desktopDeviceOwnsPlatform, g_desktopDeviceRestoreCycles,
         g_desktopDeviceRestoreFailed, restoredInputType, restoredPlatform, restoredReadable);
}

static bool ufr_desktop_ui_keyboard_ready(void)
{
#if UFR_DESKTOP_HAS_UI
    return g_desktopHasFocus.load(std::memory_order_acquire) &&
           g_desktopFirstResponder.load(std::memory_order_acquire) &&
           g_desktopOriginalPressesIMP[0] && g_desktopOriginalPressesIMP[1] &&
           g_desktopOriginalPressesIMP[2];
#else
    return false;
#endif
}

static bool ufr_desktop_input_hooks_complete(void)
{
    bool keys = g_desktopOriginalGetKey && g_desktopOriginalGetKeyDown && g_desktopOriginalGetKeyUp;
    bool buttons = g_desktopOriginalGetMouseButton && g_desktopOriginalGetMouseButtonDown &&
                   g_desktopOriginalGetMouseButtonUp;
    return keys && buttons;
}

static bool ufr_desktop_refresh_input_hooks_state(void)
{
    bool complete = ufr_desktop_input_hooks_complete();
    bool previous = g_desktopInputHooksInstalled.exchange(complete, std::memory_order_acq_rel);
    if (complete && !previous) {
        ULog("[DESKTOP] Unity minimum input hooks complete axis=%d raw=%d present=%d "
             "buttons=%d/%d/%d keys=%d/%d/%d position=%d scroll=%d cursor=%d/%d/%d/%d",
             g_desktopOriginalAxis != nullptr, g_desktopOriginalAxisRaw != nullptr,
             g_desktopOriginalMousePresent != nullptr,
             g_desktopOriginalGetMouseButton != nullptr, g_desktopOriginalGetMouseButtonDown != nullptr,
             g_desktopOriginalGetMouseButtonUp != nullptr,
             g_desktopOriginalGetKey != nullptr, g_desktopOriginalGetKeyDown != nullptr,
             g_desktopOriginalGetKeyUp != nullptr, g_desktopOriginalMousePosition != nullptr,
             g_desktopOriginalMouseScrollDelta != nullptr,
             g_desktopOriginalCursorSetVisible != nullptr, g_desktopOriginalCursorGetVisible != nullptr,
             g_desktopOriginalCursorSetLockState != nullptr, g_desktopOriginalCursorGetLockState != nullptr);
    }
    return complete;
}

static bool ufr_desktop_backend_ready(void)
{
    bool keyboard = g_desktopKeyboardInstalled.load(std::memory_order_acquire) ||
                    ufr_desktop_ui_keyboard_ready();
    bool mouseButtons = g_desktopMouseButtonInstalled.load(std::memory_order_acquire);
    std::lock_guard<std::mutex> lock(g_desktopInputHooksMutex);
    bool hooks = ufr_desktop_refresh_input_hooks_state();
    bool inputSystem = g_desktopInputSystemReady.load(std::memory_order_acquire);
    bool ready = keyboard && mouseButtons && hooks && inputSystem;
    g_desktopBackendReady.store(ready, std::memory_order_release);
    return ready;
}

static void ufr_desktop_install_input_hooks(void)
{
    if (!cfg_desktop_force()) return;
    std::lock_guard<std::mutex> lock(g_desktopInputHooksMutex);
    if (ufr_desktop_refresh_input_hooks_state()) return;
    const char* assembly = "?";
    Il2CppClass* inputClass = ufr_find_loaded_class("UnityEngine", "Input", &assembly);
    if (inputClass) {
        const MethodInfo* axis = ufr_desktop_method(inputClass, "GetAxis", 12, true, {14});
        const MethodInfo* raw = ufr_desktop_method(inputClass, "GetAxisRaw", 12, true, {14});
        const MethodInfo* present = ufr_desktop_method(inputClass, "get_mousePresent", 2, true, {});
        const MethodInfo* button = ufr_desktop_method(inputClass, "GetMouseButton", 2, true, {8});
        const MethodInfo* buttonDown = ufr_desktop_method(inputClass, "GetMouseButtonDown", 2, true, {8});
        const MethodInfo* buttonUp = ufr_desktop_method(inputClass, "GetMouseButtonUp", 2, true, {8});
        const MethodInfo* key = ufr_desktop_key_method(inputClass, "GetKey");
        const MethodInfo* keyDown = ufr_desktop_key_method(inputClass, "GetKeyDown");
        const MethodInfo* keyUp = ufr_desktop_key_method(inputClass, "GetKeyUp");
        const MethodInfo* anyKey = ufr_desktop_method(inputClass, "get_anyKey", 2, true, {});
        const MethodInfo* anyKeyDown = ufr_desktop_method(inputClass, "get_anyKeyDown", 2, true, {});
        const MethodInfo* mousePosition = ufr_desktop_vector_method(inputClass, "get_mousePosition", "Vector3");
        const MethodInfo* mouseScroll = ufr_desktop_vector_method(inputClass, "get_mouseScrollDelta", "Vector2");
        if (axis) ufr_trace_entry(ufr_method_address(axis, "Input.GetAxis"), (void*)ufr_desktop_axis_hook,
                                  (void**)&g_desktopOriginalAxis, "Input.GetAxis");
        if (raw) ufr_trace_entry(ufr_method_address(raw, "Input.GetAxisRaw"), (void*)ufr_desktop_axis_raw_hook,
                                 (void**)&g_desktopOriginalAxisRaw, "Input.GetAxisRaw");
        if (present) ufr_trace_entry(ufr_method_address(present, "Input.get_mousePresent"), (void*)ufr_desktop_mouse_present_hook,
                                     (void**)&g_desktopOriginalMousePresent, "Input.get_mousePresent");
        if (button) ufr_trace_entry(ufr_method_address(button, "Input.GetMouseButton"), (void*)ufr_desktop_get_mouse_button_hook,
                                    (void**)&g_desktopOriginalGetMouseButton, "Input.GetMouseButton");
        if (buttonDown) ufr_trace_entry(ufr_method_address(buttonDown, "Input.GetMouseButtonDown"), (void*)ufr_desktop_get_mouse_button_down_hook,
                                        (void**)&g_desktopOriginalGetMouseButtonDown, "Input.GetMouseButtonDown");
        if (buttonUp) ufr_trace_entry(ufr_method_address(buttonUp, "Input.GetMouseButtonUp"), (void*)ufr_desktop_get_mouse_button_up_hook,
                                      (void**)&g_desktopOriginalGetMouseButtonUp, "Input.GetMouseButtonUp");
        if (mousePosition) ufr_trace_entry(ufr_method_address(mousePosition, "Input.get_mousePosition"), (void*)ufr_desktop_mouse_position_hook,
                                           (void**)&g_desktopOriginalMousePosition, "Input.get_mousePosition");
        if (mouseScroll) ufr_trace_entry(ufr_method_address(mouseScroll, "Input.get_mouseScrollDelta"), (void*)ufr_desktop_mouse_scroll_delta_hook,
                                         (void**)&g_desktopOriginalMouseScrollDelta, "Input.get_mouseScrollDelta");
        if (key) ufr_trace_entry(ufr_method_address(key, "Input.GetKey(KeyCode)"), (void*)ufr_desktop_get_key_hook,
                                 (void**)&g_desktopOriginalGetKey, "Input.GetKey(KeyCode)");
        if (keyDown) ufr_trace_entry(ufr_method_address(keyDown, "Input.GetKeyDown(KeyCode)"), (void*)ufr_desktop_get_key_down_hook,
                                     (void**)&g_desktopOriginalGetKeyDown, "Input.GetKeyDown(KeyCode)");
        if (keyUp) ufr_trace_entry(ufr_method_address(keyUp, "Input.GetKeyUp(KeyCode)"), (void*)ufr_desktop_get_key_up_hook,
                                   (void**)&g_desktopOriginalGetKeyUp, "Input.GetKeyUp(KeyCode)");
        if (anyKey) ufr_trace_entry(ufr_method_address(anyKey, "Input.get_anyKey"), (void*)ufr_desktop_any_key_hook,
                                    (void**)&g_desktopOriginalAnyKey, "Input.get_anyKey");
        if (anyKeyDown) ufr_trace_entry(ufr_method_address(anyKeyDown, "Input.get_anyKeyDown"), (void*)ufr_desktop_any_key_down_hook,
                                        (void**)&g_desktopOriginalAnyKeyDown, "Input.get_anyKeyDown");
    }
    Il2CppClass* cursor = ufr_find_loaded_class("UnityEngine", "Cursor", &assembly);
    if (cursor) {
        const MethodInfo* setVisible = ufr_desktop_method(cursor, "set_visible", 1, true, {2});
        const MethodInfo* getVisible = ufr_desktop_method(cursor, "get_visible", 2, true, {});
        const MethodInfo* setLock = ufr_desktop_method(cursor, "set_lockState", 1, true, {17});
        const MethodInfo* getLock = ufr_desktop_method(cursor, "get_lockState", 17, true, {});
        if (setVisible) ufr_trace_entry(ufr_method_address(setVisible, "Cursor.set_visible"), (void*)ufr_desktop_cursor_set_visible_hook,
                                         (void**)&g_desktopOriginalCursorSetVisible, "Cursor.set_visible");
        if (getVisible) ufr_trace_entry(ufr_method_address(getVisible, "Cursor.get_visible"), (void*)ufr_desktop_cursor_get_visible_hook,
                                         (void**)&g_desktopOriginalCursorGetVisible, "Cursor.get_visible");
        if (setLock) ufr_trace_entry(ufr_method_address(setLock, "Cursor.set_lockState"), (void*)ufr_desktop_cursor_set_lock_state_hook,
                                     (void**)&g_desktopOriginalCursorSetLockState, "Cursor.set_lockState");
        if (getLock) ufr_trace_entry(ufr_method_address(getLock, "Cursor.get_lockState"), (void*)ufr_desktop_cursor_get_lock_state_hook,
                                     (void**)&g_desktopOriginalCursorGetLockState, "Cursor.get_lockState");
    }
    ufr_desktop_refresh_input_hooks_state();
}

static void ufr_desktop_write_status(void)
{
    NSDictionary* status = @{
        @"enabled": @(cfg_desktop_force()),
        @"deviceApplied": @(g_desktopDeviceApplied.load(std::memory_order_acquire)),
        @"deviceOwnsInputType": @(g_desktopDeviceOwnsInputType),
        @"deviceOwnsPlatform": @(g_desktopDeviceOwnsPlatform),
        @"deviceRestoreCycles": @(g_desktopDeviceRestoreCycles),
        @"deviceRestoreFailed": @(g_desktopDeviceRestoreFailed),
        @"inputType": @(g_desktopInputType.load(std::memory_order_acquire)),
        @"platform": @(g_desktopPlatform.load(std::memory_order_acquire)),
        @"inputHooksInstalled": @(g_desktopInputHooksInstalled.load(std::memory_order_acquire)),
        @"backendReady": @(g_desktopBackendReady.load(std::memory_order_acquire)),
        @"objcSwizzled": @(g_desktopObjCSwizzled.load(std::memory_order_acquire)),
        @"mouseInstalled": @(g_desktopMouseInstalled.load(std::memory_order_acquire)),
        @"mouseButtonInstalled": @(g_desktopMouseButtonInstalled.load(std::memory_order_acquire)),
        @"mouseButtonInstallMask": @(g_desktopMouseButtonInstallMask.load(std::memory_order_acquire)),
        @"keyboardInstalled": @(g_desktopKeyboardInstalled.load(std::memory_order_acquire)),
        @"keyboardSourceReady": @(g_desktopKeyboardInstalled.load(std::memory_order_acquire) ||
                                    ufr_desktop_ui_keyboard_ready()),
        @"uiKeyboardInstalled": @(ufr_desktop_ui_keyboard_ready()),
        @"pointerInstalled": @(g_desktopPointerInstalled.load(std::memory_order_acquire)),
        @"scrollInstalled": @(g_desktopScrollInstalled.load(std::memory_order_acquire)),
        @"mouseEvents": @(g_desktopMouseEvents.load(std::memory_order_relaxed)),
        @"buttonEvents": @(g_desktopButtonEvents.load(std::memory_order_relaxed)),
        @"keyboardEvents": @(g_desktopKeyboardEvents.load(std::memory_order_relaxed)),
        @"uiKeyboardEvents": @(g_desktopUIKitKeyboardEvents.load(std::memory_order_relaxed)),
        @"pointerEvents": @(g_desktopPointerEvents.load(std::memory_order_relaxed)),
        @"scrollEvents": @(g_desktopScrollEvents.load(std::memory_order_relaxed)),
        @"touchesForwarded": @(g_desktopTouchesForwarded.load(std::memory_order_relaxed)),
        @"touchesSuppressed": @(g_desktopTouchesSuppressed.load(std::memory_order_relaxed)),
        @"mousePositionCalls": @(g_desktopMousePositionCalls.load(std::memory_order_relaxed)),
        @"scrollCalls": @(g_desktopScrollCalls.load(std::memory_order_relaxed)),
        @"buttonsMask": @(g_desktopInput.buttonsMask()),
        @"pointerKnown": @(g_desktopPointerKnown.load(std::memory_order_acquire)),
        @"axisCalls": @(g_desktopAxisCalls.load(std::memory_order_relaxed)),
        @"axisFallbacks": @(g_desktopAxisFallbacks.load(std::memory_order_relaxed)),
        @"inputSystemReady": @(g_desktopInputSystemReady.load(std::memory_order_acquire)),
        @"inputSystemQueueAttempts": @(g_desktopInputSystemQueueAttempts.load(std::memory_order_relaxed)),
        @"inputSystemQueueSuccesses": @(g_desktopInputSystemQueueSuccesses.load(std::memory_order_relaxed)),
        @"inputSystemQueueFailures": @(g_desktopInputSystemQueueFailures.load(std::memory_order_relaxed)),
        @"inputSystemAddDeviceFailures": @(g_desktopInputSystemAddDeviceFailures.load(std::memory_order_relaxed)),
        @"inputSystemFormatMismatches": @(g_desktopInputSystemFormatMismatches.load(std::memory_order_relaxed)),
        @"inputSystemMouseEvents": @(g_desktopInputSystemMouseEvents.load(std::memory_order_relaxed)),
        @"inputSystemKeyboardEvents": @(g_desktopInputSystemKeyboardEvents.load(std::memory_order_relaxed)),
        @"lastKeyCode": @(g_desktopLastKeyCode.load(std::memory_order_acquire)),
        @"cursorLockState": @(g_desktopCursorLockState.load(std::memory_order_acquire)),
        @"cursorVisible": @(g_desktopCursorVisible.load(std::memory_order_acquire)),
        @"firstResponder": @(g_desktopFirstResponder.load(std::memory_order_acquire)),
        @"lastMouseDeltaX": @(g_desktopLastMouseDeltaX.load(std::memory_order_acquire)),
        @"lastMouseDeltaY": @(g_desktopLastMouseDeltaY.load(std::memory_order_acquire)),
        @"timeUTC": [[NSISO8601DateFormatter new] stringFromDate:[NSDate date]]
    };
    NSData* data = [NSJSONSerialization dataWithJSONObject:status options:NSJSONWritingPrettyPrinted error:nullptr];
    if (data) [data writeToFile:[NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-desktop.status.json"] atomically:YES];
}

static bool ufr_desktop_module_loaded(void)
{
    return cfg_desktop_force();
}

static void ufr_desktop_initialize(void)
{
    if (!cfg_desktop_force()) return;
#if UFR_DESKTOP_HAS_UI
    ufr_desktop_install_focus_observers();
#endif
    g_desktopEnabled.store(true, std::memory_order_release);
    ufr_desktop_inputsystem_initialize();
    ufr_desktop_install_mouse();
    ufr_desktop_install_keyboard();
    ufr_desktop_swizzle_objc();
    ufr_desktop_install_input_hooks();
    ufr_desktop_install_view_input();
    if (ufr_desktop_backend_ready()) ufr_desktop_apply_device();
    ufr_desktop_write_status();
}

static void ufr_desktop_tick(void)
{
#if UFR_DESKTOP_HAS_UI && TARGET_OS_MACCATALYST
    ufr_desktop_install_legacy_pointer();
#endif
    if (!cfg_desktop_force()) return;
    if (!g_desktopInputSystemReady.load(std::memory_order_acquire)) ufr_desktop_inputsystem_initialize();
    // Re-query GCMouse every tick so a stale current object or a hot-unplug
    // clears the installed source before backend readiness is recomputed.
    ufr_desktop_install_mouse();
    ufr_desktop_install_keyboard();
    ufr_desktop_swizzle_objc();
    if (!g_desktopInputHooksInstalled.load(std::memory_order_acquire)) ufr_desktop_install_input_hooks();
    ufr_desktop_install_view_input();
    if (!ufr_desktop_backend_ready()) {
        g_desktopBackendReady.store(false, std::memory_order_release);
        ufr_desktop_device_release_takeover();
    } else if (g_desktopDeviceOwnsInputType || g_desktopDeviceOwnsPlatform ||
               g_desktopDeviceRestoreFailed) {
        ufr_desktop_device_release_takeover();
    } else if (!g_desktopDeviceApplied.load(std::memory_order_acquire)) {
        ufr_desktop_apply_device();
    }
    ufr_desktop_write_status();
}
