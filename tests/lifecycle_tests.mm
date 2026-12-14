#define UFR_TESTING 1
#include "fixture_temp_directory.hpp"
#include "../UnityFPSResolutionUnlocker.mm"
#include <atomic>
#include <thread>

static void require(bool ok, const char* reason)
{
    if (!ok) { fprintf(stderr, "FAIL: %s\n", reason); exit(1); }
}
static float forwardedScale = -1;
static void scale_original(void*, float value, const MethodInfo*) { forwardedScale = value; }
static void desktop_fixture_hook_target() {}
static id desktop_fixture_current_mouse(id self, SEL selector)
{
    (void)self;
    (void)selector;
    return @"stale-mouse";
}
static NSArray* desktop_fixture_empty_mice(id self, SEL selector)
{
    (void)self;
    (void)selector;
    return @[];
}

typedef void (^UFRFixtureMouseMovedHandler)(id, float, float);
typedef void (^UFRFixtureMouseScrollHandler)(id, float, float);
typedef void (^UFRFixtureMouseButtonHandler)(id, float, BOOL);
typedef void (^UFRFixtureKeyboardHandler)(GCKeyboardInput*, GCDeviceButtonInput*, GCKeyCode, BOOL);

@interface UFRFixtureMouseButton : NSObject
@property(nonatomic, copy) UFRFixtureMouseButtonHandler pressedChangedHandler;
@end
@implementation UFRFixtureMouseButton
@end

@interface UFRFixtureMouseScroll : NSObject
@property(nonatomic, copy) UFRFixtureMouseScrollHandler valueChangedHandler;
@end
@implementation UFRFixtureMouseScroll
@end

@interface UFRFixtureMouseInput : NSObject
@property(nonatomic, copy) UFRFixtureMouseMovedHandler mouseMovedHandler;
@property(nonatomic, strong) UFRFixtureMouseScroll* scroll;
@property(nonatomic, strong) UFRFixtureMouseButton* leftButton;
@property(nonatomic, strong) UFRFixtureMouseButton* rightButton;
@property(nonatomic, strong) UFRFixtureMouseButton* middleButton;
@end
@implementation UFRFixtureMouseInput
@end

@interface UFRFixtureMouse : NSObject
@property(nonatomic, strong) UFRFixtureMouseInput* mouseInput;
@end
@implementation UFRFixtureMouse
@end

@interface UFRFixtureKeyboardInput : NSObject
@property(nonatomic, copy) UFRFixtureKeyboardHandler keyChangedHandler;
@end
@implementation UFRFixtureKeyboardInput
@end

@interface UFRFixtureKeyboard : NSObject
@property(nonatomic, strong) UFRFixtureKeyboardInput* keyboardInput;
@end
@implementation UFRFixtureKeyboard
@end

static UFRFixtureMouse* g_desktopFixtureMouse = nil;
static UFRFixtureKeyboard* g_desktopFixtureKeyboard = nil;
static Method g_desktopFixtureMouseCurrentMethod = nullptr;
static Method g_desktopFixtureMouseMiceMethod = nullptr;
static Method g_desktopFixtureKeyboardMethod = nullptr;
static IMP g_desktopFixtureMouseCurrentIMP = nullptr;
static IMP g_desktopFixtureMouseMiceIMP = nullptr;
static IMP g_desktopFixtureKeyboardIMP = nullptr;

static id desktop_fixture_mouse_current(id self, SEL selector)
{
    (void)self;
    (void)selector;
    return g_desktopFixtureMouse;
}

static NSArray* desktop_fixture_mouse_list(id self, SEL selector)
{
    (void)self;
    (void)selector;
    return g_desktopFixtureMouse ? @[g_desktopFixtureMouse] : @[];
}

static id desktop_fixture_coalesced_keyboard(id self, SEL selector)
{
    (void)self;
    (void)selector;
    return g_desktopFixtureKeyboard;
}

static void install_desktop_source_fixtures()
{
    Class mouseClass = NSClassFromString(@"GCMouse");
    Class keyboardClass = NSClassFromString(@"GCKeyboard");
    g_desktopFixtureMouseCurrentMethod =
        mouseClass ? class_getClassMethod(mouseClass, sel_registerName("current")) : nullptr;
    g_desktopFixtureMouseMiceMethod =
        mouseClass ? class_getClassMethod(mouseClass, sel_registerName("mice")) : nullptr;
    g_desktopFixtureKeyboardMethod =
        keyboardClass ? class_getClassMethod(keyboardClass, sel_registerName("coalescedKeyboard")) : nullptr;
    require(g_desktopFixtureMouseCurrentMethod && g_desktopFixtureMouseMiceMethod &&
                g_desktopFixtureKeyboardMethod,
            "desktop source discovery fixture is available");
    g_desktopFixtureMouseCurrentIMP = method_setImplementation(
        g_desktopFixtureMouseCurrentMethod, reinterpret_cast<IMP>(desktop_fixture_mouse_current));
    g_desktopFixtureMouseMiceIMP = method_setImplementation(
        g_desktopFixtureMouseMiceMethod, reinterpret_cast<IMP>(desktop_fixture_mouse_list));
    g_desktopFixtureKeyboardIMP = method_setImplementation(
        g_desktopFixtureKeyboardMethod, reinterpret_cast<IMP>(desktop_fixture_coalesced_keyboard));
}

static void restore_desktop_source_fixtures()
{
    g_desktopFixtureMouse = nil;
    g_desktopFixtureKeyboard = nil;
    if (g_desktopFixtureMouseCurrentMethod)
        method_setImplementation(g_desktopFixtureMouseCurrentMethod, g_desktopFixtureMouseCurrentIMP);
    if (g_desktopFixtureMouseMiceMethod)
        method_setImplementation(g_desktopFixtureMouseMiceMethod, g_desktopFixtureMouseMiceIMP);
    if (g_desktopFixtureKeyboardMethod)
        method_setImplementation(g_desktopFixtureKeyboardMethod, g_desktopFixtureKeyboardIMP);
}

static UFRFixtureMouse* make_desktop_mouse_fixture()
{
    UFRFixtureMouse* mouse = [UFRFixtureMouse new];
    mouse.mouseInput = [UFRFixtureMouseInput new];
    mouse.mouseInput.scroll = [UFRFixtureMouseScroll new];
    mouse.mouseInput.leftButton = [UFRFixtureMouseButton new];
    mouse.mouseInput.rightButton = [UFRFixtureMouseButton new];
    mouse.mouseInput.middleButton = [UFRFixtureMouseButton new];
    return mouse;
}

static UFRFixtureKeyboard* make_desktop_keyboard_fixture()
{
    UFRFixtureKeyboard* keyboard = [UFRFixtureKeyboard new];
    keyboard.keyboardInput = [UFRFixtureKeyboardInput new];
    return keyboard;
}

static void seed_desktop_mouse_state()
{
    g_desktopInput.reset();
    g_desktopInput.buttonChanged(0, true);
    g_desktopInput.buttonChanged(1, true);
    g_desktopInput.buttonChanged(1, false);
    g_desktopInput.addScroll(3, 4);
    g_desktopAxisX.store(3);
    g_desktopAxisY.store(-2);
    g_desktopScrollX.store(5);
    g_desktopScrollY.store(-6);
    g_desktopPointerKnown.store(true);
    g_desktopInputSystemMouseState.buttons = 1;
    g_desktopInputSystemMouseState.deltaX = 7;
    g_desktopInputSystemMouseState.deltaY = -8;
    g_desktopInputSystemMouseState.scrollX = 9;
    g_desktopInputSystemMouseState.scrollY = -10;
    g_desktopLastMouseDeltaX.store(11);
    g_desktopLastMouseDeltaY.store(-12);
}

static void require_desktop_mouse_neutralized(const char* reason)
{
    UFRDesktopScroll scroll = g_desktopInput.takeScroll();
    require(!g_desktopInput.button(0) && !g_desktopInput.button(1) &&
                !g_desktopInput.buttonDown(0) && !g_desktopInput.buttonUp(1) &&
                scroll.x == 0 && scroll.y == 0 &&
                g_desktopAxisX.load() == 0 && g_desktopAxisY.load() == 0 &&
                g_desktopScrollX.load() == 0 && g_desktopScrollY.load() == 0 &&
                !g_desktopPointerKnown.load() &&
                g_desktopInputSystemMouseState.buttons == 0 &&
                g_desktopInputSystemMouseState.deltaX == 0 &&
                g_desktopInputSystemMouseState.deltaY == 0 &&
                g_desktopInputSystemMouseState.scrollX == 0 &&
                g_desktopInputSystemMouseState.scrollY == 0 &&
                g_desktopLastMouseDeltaX.load() == 0 && g_desktopLastMouseDeltaY.load() == 0,
            reason);
}

static void seed_desktop_keyboard_state()
{
    g_desktopKeyboard.reset();
    g_desktopKeyboard.keyChanged(27, true);
    g_desktopKeyboard.keyChanged(97, true);
    g_desktopKeyboard.keyChanged(97, false);
    memset(g_desktopInputSystemKeyboardState, 0, sizeof(g_desktopInputSystemKeyboardState));
    ufr_desktop_inputsystem_set_key(g_desktopInputSystemKeyboardState, 27, true);
    g_desktopLastKeyCode.store(27);
}

static void require_desktop_keyboard_neutralized(const char* reason)
{
    const unsigned escapeBit = 60;
    require(!g_desktopKeyboard.key(27) && !g_desktopKeyboard.key(97) &&
                !g_desktopKeyboard.keyDown(27) && !g_desktopKeyboard.keyUp(97) &&
                (g_desktopInputSystemKeyboardState[escapeBit >> 3] &
                 (uint8_t)(1u << (escapeBit & 7))) == 0 &&
                g_desktopLastKeyCode.load() == -1,
            reason);
}

template <typename T>
static T desktop_fixture_hook()
{
    return reinterpret_cast<T>(&desktop_fixture_hook_target);
}

struct DesktopDeviceFixture {
    unsigned char domainStorage = 0;
    unsigned char assemblyStorage = 0;
    unsigned char imageStorage = 0;
    unsigned char classStorage = 0;
    unsigned char inputGetterStorage = 0;
    unsigned char platformGetterStorage = 0;
    unsigned char inputSetterStorage = 0;
    unsigned char platformSetterStorage = 0;
    unsigned char typeStorage = 0;
    int32_t inputType = 1;
    int32_t platform = 1;
    int32_t originalInputType = 1;
    int32_t originalPlatform = 1;
    bool inputGetterReadable = true;
    bool platformGetterReadable = true;
    bool inputSetterThrows = false;
    bool platformSetterThrows = false;
    bool inputSetterApplies = true;
    bool platformSetterApplies = true;
    bool failInputRestore = false;
    bool failPlatformRestore = false;
    unsigned inputSetterCalls = 0;
    unsigned platformSetterCalls = 0;
};

static DesktopDeviceFixture* g_desktopDeviceFixture = nullptr;

static void install_desktop_device_fixture(DesktopDeviceFixture& fixture,
                                           int32_t inputType = 1,
                                           int32_t platform = 1)
{
    fixture.inputType = inputType;
    fixture.platform = platform;
    fixture.originalInputType = inputType;
    fixture.originalPlatform = platform;
    g_desktopDeviceFixture = &fixture;
    f_domain_get = []() -> Il2CppDomain* {
        return reinterpret_cast<Il2CppDomain*>(&g_desktopDeviceFixture->domainStorage);
    };
    f_domain_get_assemblies = [](Il2CppDomain*, size_t* count) -> const Il2CppAssembly** {
        static const Il2CppAssembly* assemblies[1];
        assemblies[0] = reinterpret_cast<const Il2CppAssembly*>(
            &g_desktopDeviceFixture->assemblyStorage);
        *count = g_desktopDeviceFixture ? 1 : 0;
        return assemblies;
    };
    f_assembly_get_image = [](const Il2CppAssembly*) -> const Il2CppImage* {
        return reinterpret_cast<const Il2CppImage*>(&g_desktopDeviceFixture->imageStorage);
    };
    f_class_from_name = [](const Il2CppImage*, const char* nameSpace,
                           const char* name) -> Il2CppClass* {
        if (g_desktopDeviceFixture && !strcmp(nameSpace, "Beyond") &&
            !strcmp(name, "DeviceInfo")) {
            return reinterpret_cast<Il2CppClass*>(&g_desktopDeviceFixture->classStorage);
        }
        return nullptr;
    };
    f_image_get_name = [](const Il2CppImage*) { return "fixture"; };
    f_object_unbox = [](Il2CppObject* object) -> void* { return object; };
    f_method_get_return_type = [](const MethodInfo*) -> const Il2CppType* {
        return reinterpret_cast<const Il2CppType*>(&g_desktopDeviceFixture->typeStorage);
    };
    f_type_get_type = [](const Il2CppType*) -> int { return 17; };
    f_runtime_invoke = [](const MethodInfo* method, void*, void** args,
                          Il2CppObject** exception) -> Il2CppObject* {
        if (exception) *exception = nullptr;
        DesktopDeviceFixture* fixture = g_desktopDeviceFixture;
        if (!fixture) return nullptr;
        if (method == reinterpret_cast<const MethodInfo*>(&fixture->inputGetterStorage)) {
            return fixture->inputGetterReadable
                ? reinterpret_cast<Il2CppObject*>(&fixture->inputType) : nullptr;
        }
        if (method == reinterpret_cast<const MethodInfo*>(&fixture->platformGetterStorage)) {
            return fixture->platformGetterReadable
                ? reinterpret_cast<Il2CppObject*>(&fixture->platform) : nullptr;
        }
        if (!args || !args[0]) return nullptr;
        int32_t desired = *reinterpret_cast<int32_t*>(args[0]);
        if (method == reinterpret_cast<const MethodInfo*>(&fixture->inputSetterStorage)) {
            fixture->inputSetterCalls++;
            bool restoreFailure = desired == fixture->originalInputType &&
                                  fixture->failInputRestore;
            if (fixture->inputSetterApplies && !restoreFailure) fixture->inputType = desired;
            if ((fixture->inputSetterThrows || restoreFailure) && exception)
                *exception = reinterpret_cast<Il2CppObject*>(&fixture->domainStorage);
            return nullptr;
        }
        if (method == reinterpret_cast<const MethodInfo*>(&fixture->platformSetterStorage)) {
            fixture->platformSetterCalls++;
            bool restoreFailure = desired == fixture->originalPlatform &&
                                  fixture->failPlatformRestore;
            if (fixture->platformSetterApplies && !restoreFailure)
                fixture->platform = desired;
            if ((fixture->platformSetterThrows || restoreFailure) && exception)
                *exception = reinterpret_cast<Il2CppObject*>(&fixture->domainStorage);
            return nullptr;
        }
        return nullptr;
    };
    g_desktopDeviceGetInputType =
        reinterpret_cast<const MethodInfo*>(&fixture.inputGetterStorage);
    g_desktopDeviceGetPlatform =
        reinterpret_cast<const MethodInfo*>(&fixture.platformGetterStorage);
    g_desktopDeviceSetInputType =
        reinterpret_cast<const MethodInfo*>(&fixture.inputSetterStorage);
    g_desktopDeviceSetPlatform =
        reinterpret_cast<const MethodInfo*>(&fixture.platformSetterStorage);
    g_desktopBackendReady.store(true);
    g_desktopDeviceApplied.store(false);
}

static void clear_desktop_device_fixture()
{
    g_desktopDeviceFixture = nullptr;
    g_desktopDeviceGetInputType = nullptr;
    g_desktopDeviceGetPlatform = nullptr;
    g_desktopDeviceSetInputType = nullptr;
    g_desktopDeviceSetPlatform = nullptr;
    g_desktopBackendReady.store(false);
    g_desktopDeviceApplied.store(false);
    g_desktopDeviceOriginalInputType = -1;
    g_desktopDeviceOriginalPlatform = -1;
    g_desktopDeviceOwnsInputType = false;
    g_desktopDeviceOwnsPlatform = false;
    g_desktopDeviceRestoreCycles = 0;
    g_desktopDeviceRestoreFailed = false;
}

static void set_complete_desktop_hooks()
{
    g_desktopOriginalAxis = desktop_fixture_hook<decltype(g_desktopOriginalAxis)>();
    g_desktopOriginalAxisRaw = desktop_fixture_hook<decltype(g_desktopOriginalAxisRaw)>();
    g_desktopOriginalMousePresent = desktop_fixture_hook<decltype(g_desktopOriginalMousePresent)>();
    g_desktopOriginalCursorSetVisible = desktop_fixture_hook<decltype(g_desktopOriginalCursorSetVisible)>();
    g_desktopOriginalCursorGetVisible = desktop_fixture_hook<decltype(g_desktopOriginalCursorGetVisible)>();
    g_desktopOriginalCursorSetLockState = desktop_fixture_hook<decltype(g_desktopOriginalCursorSetLockState)>();
    g_desktopOriginalCursorGetLockState = desktop_fixture_hook<decltype(g_desktopOriginalCursorGetLockState)>();
    g_desktopOriginalGetMouseButton = desktop_fixture_hook<decltype(g_desktopOriginalGetMouseButton)>();
    g_desktopOriginalGetMouseButtonDown = desktop_fixture_hook<decltype(g_desktopOriginalGetMouseButtonDown)>();
    g_desktopOriginalGetMouseButtonUp = desktop_fixture_hook<decltype(g_desktopOriginalGetMouseButtonUp)>();
    g_desktopOriginalGetKey = desktop_fixture_hook<decltype(g_desktopOriginalGetKey)>();
    g_desktopOriginalGetKeyDown = desktop_fixture_hook<decltype(g_desktopOriginalGetKeyDown)>();
    g_desktopOriginalGetKeyUp = desktop_fixture_hook<decltype(g_desktopOriginalGetKeyUp)>();
    g_desktopOriginalMouseScrollDelta =
        desktop_fixture_hook<decltype(g_desktopOriginalMouseScrollDelta)>();
    g_desktopOriginalMousePosition = desktop_fixture_hook<decltype(g_desktopOriginalMousePosition)>();
    g_desktopPointerInstalled.store(true);
    g_desktopScrollInstalled.store(true);
    g_desktopInputSystemReady.store(true);
    g_desktopMouseInstalled.store(true);
    g_desktopMouseButtonInstalled.store(true);
    g_desktopKeyboardInstalled.store(true);
    ufr_desktop_refresh_input_hooks_state();
}

static void verify_legacy_key_lookup()
{
    struct KeyMethod {
        const char* name;
        int parameter;
        bool staticMethod;
    };
    static const KeyMethod methods[] = {
        {"GetKey", 14, true}, {"GetKey", 17, false}, {"GetKey", 8, true},
        {"GetKey", 17, true},
        {"GetKeyDown", 8, true}, {"GetKeyUp", 17, true}
    };
    static const int boolType = 2;
    unsigned char fixtureClass = 0;
    auto* cls = reinterpret_cast<Il2CppClass*>(&fixtureClass);
    f_class_get_methods = [](Il2CppClass*, void** cursor) -> const MethodInfo* {
        const auto* method = *cursor ? static_cast<const KeyMethod*>(*cursor) + 1 : methods;
        if (method == methods + std::size(methods)) return nullptr;
        *cursor = const_cast<KeyMethod*>(method);
        return reinterpret_cast<const MethodInfo*>(method);
    };
    f_method_get_name = [](const MethodInfo* method) {
        return reinterpret_cast<const KeyMethod*>(method)->name;
    };
    f_method_get_flags = [](const MethodInfo* method, uint32_t*) -> uint32_t {
        return reinterpret_cast<const KeyMethod*>(method)->staticMethod ? 0x10 : 0;
    };
    f_method_get_param_count = [](const MethodInfo*) -> uint32_t { return 1; };
    f_method_get_return_type = [](const MethodInfo*) {
        return reinterpret_cast<const Il2CppType*>(&boolType);
    };
    f_method_get_param = [](const MethodInfo* method, uint32_t) {
        return reinterpret_cast<const Il2CppType*>(&reinterpret_cast<const KeyMethod*>(method)->parameter);
    };
    f_type_get_type = [](const Il2CppType* type) { return *reinterpret_cast<const int*>(type); };
    require(ufr_desktop_key_method(cls, "GetKey") == reinterpret_cast<const MethodInfo*>(&methods[3]),
            "legacy keyboard prefers static KeyCode over an earlier static Int32 and instance overload");
    require(ufr_desktop_key_method(cls, "GetKeyDown") == reinterpret_cast<const MethodInfo*>(&methods[4]) &&
            ufr_desktop_key_method(cls, "GetKeyUp") == reinterpret_cast<const MethodInfo*>(&methods[5]),
            "legacy keyboard resolves both edge methods and preserves their parameter types");
    puts("PASS: Catalyst legacy keyboard method signatures");
}

static void verify_desktop_hook_recovery()
{
    setenv("UFR_DESKTOP", "1", 1);
    f_domain_get = []() -> Il2CppDomain* { return nullptr; };
    f_domain_get_assemblies = [](Il2CppDomain*, size_t* count) -> const Il2CppAssembly** {
        *count = 0;
        return nullptr;
    };
    f_image_get_name = [](const Il2CppImage*) { return "fixture"; };

    set_complete_desktop_hooks();
    auto* existingKey = g_desktopOriginalGetKey;
    g_desktopOriginalGetKeyUp = nullptr;
    g_desktopInputHooksInstalled.store(true);

    ufr_desktop_install_input_hooks();
    require(!g_desktopInputHooksInstalled.load(),
            "a partial hook set is not retained as complete and remains retryable");

    g_desktopOriginalGetKeyUp = desktop_fixture_hook<decltype(g_desktopOriginalGetKeyUp)>();
    ufr_desktop_install_input_hooks();
    require(g_desktopInputHooksInstalled.load() && g_desktopOriginalGetKey == existingKey,
            "a later hook pass completes the set without replacing an installed original");

    void* installed = desktop_fixture_hook<void*>();
    require(ufr_trace_entry(reinterpret_cast<void*>(4), reinterpret_cast<void*>(8), &installed,
                            "desktop idempotence fixture") &&
                installed == desktop_fixture_hook<void*>(),
            "ufr_trace_entry reuses the installed original instead of patching twice");
    puts("PASS: desktop partial hooks recover without duplicate patching");
}

static void verify_desktop_minimum_readiness()
{
    set_complete_desktop_hooks();
    g_desktopKeyboardInstalled.store(true);
    g_desktopMouseButtonInstalled.store(true);
    g_desktopInputSystemReady.store(true);
    require(ufr_desktop_backend_ready(), "complete desktop sources admit minimum input");

    auto* completeAxis = g_desktopOriginalAxis;
    g_desktopOriginalAxis = nullptr;
    require(ufr_desktop_backend_ready(),
            "a missing optional GetAxis hook does not disable admitted desktop input");
    g_desktopOriginalAxis = completeAxis;
    auto* completeAxisRaw = g_desktopOriginalAxisRaw;
    g_desktopOriginalAxisRaw = nullptr;
    require(ufr_desktop_backend_ready(),
            "a missing optional GetAxisRaw hook does not disable admitted desktop input");
    g_desktopOriginalAxisRaw = completeAxisRaw;
    auto* completeMousePresent = g_desktopOriginalMousePresent;
    g_desktopOriginalMousePresent = nullptr;
    require(ufr_desktop_backend_ready(),
            "a missing optional mouse-present getter does not disable admitted desktop input");
    g_desktopOriginalMousePresent = completeMousePresent;
    auto* completeMousePosition = g_desktopOriginalMousePosition;
    g_desktopOriginalMousePosition = nullptr;
    g_desktopPointerInstalled.store(false);
    require(ufr_desktop_backend_ready(),
            "a missing optional mouse-position path does not disable admitted desktop input");
    g_desktopOriginalMousePosition = completeMousePosition;
    g_desktopPointerInstalled.store(true);
    auto* completeMouseScroll = g_desktopOriginalMouseScrollDelta;
    g_desktopOriginalMouseScrollDelta = nullptr;
    g_desktopScrollInstalled.store(false);
    require(ufr_desktop_backend_ready(),
            "a missing optional mouse-scroll path does not disable admitted desktop input");
    g_desktopOriginalMouseScrollDelta = completeMouseScroll;
    g_desktopScrollInstalled.store(true);

    auto* completeMouseButtonDown = g_desktopOriginalGetMouseButtonDown;
    g_desktopOriginalGetMouseButtonDown = nullptr;
    require(!ufr_desktop_backend_ready(),
            "the complete Legacy mouse-button method set remains required");
    g_desktopOriginalGetMouseButtonDown = completeMouseButtonDown;
    ufr_desktop_refresh_input_hooks_state();
    puts("PASS: optional desktop paths do not gate the minimum input backend");
}

static void verify_desktop_readiness()
{
    set_complete_desktop_hooks();
    require(ufr_desktop_backend_ready(), "complete desktop sources admit the backend");

    g_desktopKeyboardInstalled.store(false);
    for (IMP& original : g_desktopOriginalPressesIMP)
        original = reinterpret_cast<IMP>(&desktop_fixture_hook_target);
    g_desktopFirstResponder.store(true);
    g_desktopHasFocus.store(false);
    ufr_desktop_install_view_input();
    require(!g_desktopFirstResponder.load(),
            "periodic view refresh clears a stale first-responder state without focus");
    g_desktopHasFocus.store(true);
    g_desktopFirstResponder.store(false);
    require(!ufr_desktop_ui_keyboard_ready() && !ufr_desktop_backend_ready(),
            "UIKit keyboard fallback requires the UnityView to be first responder");
    g_desktopFirstResponder.store(true);
    require(ufr_desktop_ui_keyboard_ready() && ufr_desktop_backend_ready(),
            "UIKit keyboard fallback recovers when the UnityView becomes first responder");
    g_desktopHasFocus.store(false);
    require(!ufr_desktop_ui_keyboard_ready() && !ufr_desktop_backend_ready(),
            "UIKit keyboard fallback remains unavailable without application focus");
    g_desktopHasFocus.store(true);
    g_desktopKeyboardInstalled.store(true);
    verify_desktop_minimum_readiness();

    g_desktopMouseButtonInstalled.store(false);
    require(!ufr_desktop_backend_ready(),
            "GCMouse movement or disconnect state is not treated as a mouse button source");

    g_desktopMouseButtonInstalled.store(true);
    require(ufr_desktop_backend_ready(), "mouse button recovery restores admission");

    g_desktopMouseButtonInstallMask.store(1);
    ufr_desktop_reset_mouse_sources();
    require(!g_desktopMouseInstalled.load() && !g_desktopMouseButtonInstalled.load() &&
                !g_desktopMouseButtonInstallMask.load() && !ufr_desktop_backend_ready(),
            "GCMouse disconnect clears movement, button, and installation state");
    g_desktopMouseInstalled.store(true);
    g_desktopMouseButtonInstalled.store(true);

    Class mouseClass = NSClassFromString(@"GCMouse");
    SEL currentSelector = sel_registerName("current");
    SEL miceSelector = sel_registerName("mice");
    Method currentMethod = mouseClass ? class_getClassMethod(mouseClass, currentSelector) : nullptr;
    Method miceMethod = mouseClass ? class_getClassMethod(mouseClass, miceSelector) : nullptr;
    require(currentMethod && miceMethod, "GCMouse discovery fixture is available");
    IMP currentIMP = method_setImplementation(
        currentMethod, reinterpret_cast<IMP>(desktop_fixture_current_mouse));
    IMP miceIMP = method_setImplementation(
        miceMethod, reinterpret_cast<IMP>(desktop_fixture_empty_mice));
    ufr_desktop_tick();
    method_setImplementation(currentMethod, currentIMP);
    method_setImplementation(miceMethod, miceIMP);
    require(!g_desktopMouseInstalled.load() && !g_desktopMouseButtonInstalled.load() &&
                !g_desktopMouseButtonInstallMask.load(),
            "desktop tick clears a stale GCMouse current missing from the live mice list");
    g_desktopMouseInstalled.store(true);
    g_desktopMouseButtonInstalled.store(true);
    g_desktopMouseButtonInstallMask.store(1);

    g_desktopKeyboardInstalled.store(false);
    require(!ufr_desktop_backend_ready(), "missing native keyboard source blocks admission");
    for (IMP& original : g_desktopOriginalPressesIMP)
        original = reinterpret_cast<IMP>(&desktop_fixture_hook_target);
    g_desktopHasFocus.store(true);
    g_desktopFirstResponder.store(true);
    require(ufr_desktop_backend_ready(), "the complete UIKit keyboard fallback restores admission");
    g_desktopOriginalPressesIMP[2] = nullptr;
    require(!ufr_desktop_backend_ready(), "an incomplete UIKit keyboard fallback remains unavailable");
    g_desktopOriginalPressesIMP[2] = reinterpret_cast<IMP>(&desktop_fixture_hook_target);
    g_desktopKeyboardInstalled.store(true);

    g_desktopOriginalGetKeyUp = nullptr;
    ufr_desktop_refresh_input_hooks_state();
    require(!ufr_desktop_backend_ready(), "all three Legacy key methods are required");
    g_desktopOriginalGetKeyUp = desktop_fixture_hook<decltype(g_desktopOriginalGetKeyUp)>();
    ufr_desktop_refresh_input_hooks_state();
    require(ufr_desktop_backend_ready(), "Legacy key hook recovery restores admission");

    g_desktopInputSystemReady.store(false);
    require(!ufr_desktop_backend_ready(), "the verified InputSystem path is required");
    g_desktopInputSystemReady.store(true);
    g_desktopPointerInstalled.store(false);
    require(ufr_desktop_backend_ready(),
            "the optional mouse position collector does not gate the minimum desktop backend");
    g_desktopPointerInstalled.store(true);
    g_desktopScrollInstalled.store(false);
    require(ufr_desktop_backend_ready(),
            "the optional mouse scroll collector does not gate the minimum desktop backend");
    g_desktopScrollInstalled.store(true);

    install_desktop_source_fixtures();
    UFRFixtureMouse* firstMouse = make_desktop_mouse_fixture();
    UFRFixtureKeyboard* firstKeyboard = make_desktop_keyboard_fixture();
    g_desktopFixtureMouse = firstMouse;
    g_desktopFixtureKeyboard = firstKeyboard;
    ufr_desktop_reset_mouse_sources();
    ufr_desktop_install_mouse();
    ufr_desktop_install_keyboard();
    UFRFixtureMouseInput* firstMouseInput = firstMouse.mouseInput;
    UFRFixtureKeyboardInput* firstKeyboardInput = firstKeyboard.keyboardInput;
    UFRFixtureMouseMovedHandler staleMouseMoved = firstMouseInput.mouseMovedHandler;
    UFRFixtureMouseScrollHandler staleMouseScroll = firstMouseInput.scroll.valueChangedHandler;
    UFRFixtureMouseButtonHandler staleMouseButton =
        firstMouseInput.leftButton.pressedChangedHandler;
    UFRFixtureKeyboardHandler staleKeyboard = firstKeyboardInput.keyChangedHandler;
    require(staleMouseMoved && staleMouseScroll && staleMouseButton && staleKeyboard,
            "desktop source fixtures receive handlers");

    seed_desktop_keyboard_state();
    seed_desktop_mouse_state();
    g_desktopFixtureMouse = nil;
    ufr_desktop_install_mouse();
    staleMouseMoved(firstMouseInput, 13, -14);
    staleMouseScroll(firstMouseInput.scroll, 15, -16);
    staleMouseButton(firstMouseInput.leftButton, 1, YES);
    require_desktop_mouse_neutralized(
        "mouse disconnect clears held, edges, axes, scroll, deltas, and InputSystem buttons");
    const unsigned escapeBit = 60;
    require(g_desktopKeyboard.key(27) && g_desktopKeyboard.keyDown(27) &&
                (g_desktopInputSystemKeyboardState[escapeBit >> 3] &
                 (uint8_t)(1u << (escapeBit & 7))) != 0,
            "mouse disconnect preserves legacy and InputSystem keyboard state");
    require(firstMouseInput.mouseMovedHandler == nil &&
                firstMouseInput.scroll.valueChangedHandler == nil &&
                firstMouseInput.leftButton.pressedChangedHandler == nil,
            "mouse disconnect removes every installed handler");

    UFRFixtureMouse* secondMouse = make_desktop_mouse_fixture();
    g_desktopFixtureMouse = secondMouse;
    ufr_desktop_install_mouse();
    staleMouseMoved(firstMouseInput, 17, -18);
    staleMouseScroll(firstMouseInput.scroll, 19, -20);
    staleMouseButton(firstMouseInput.leftButton, 1, YES);
    require_desktop_mouse_neutralized("a stale mouse callback cannot write after source replacement");
    UFRFixtureMouseButtonHandler currentMouseButton =
        secondMouse.mouseInput.leftButton.pressedChangedHandler;
    require(currentMouseButton != nil, "the replacement mouse receives a button handler");
    currentMouseButton(secondMouse.mouseInput.leftButton, 1, YES);
    require(g_desktopInput.button(0) && g_desktopInputSystemMouseState.buttons == 1,
            "the current mouse callback still updates legacy and InputSystem state");

    seed_desktop_mouse_state();
    seed_desktop_keyboard_state();
    g_desktopFixtureKeyboard = nil;
    ufr_desktop_install_keyboard();
    staleKeyboard((GCKeyboardInput*)firstKeyboardInput, nil, (GCKeyCode)0x29, YES);
    require_desktop_keyboard_neutralized(
        "keyboard disconnect clears held keys, edges, InputSystem keys, and last key");
    require(g_desktopInput.button(0) && g_desktopInput.buttonDown(0) &&
                g_desktopInputSystemMouseState.buttons == 1 &&
                g_desktopInputSystemMouseState.deltaX == 7 &&
                g_desktopInputSystemMouseState.deltaY == -8,
            "keyboard disconnect preserves legacy and InputSystem mouse state");
    require(firstKeyboardInput.keyChangedHandler == nil,
            "keyboard disconnect removes the installed handler");

    UFRFixtureKeyboard* secondKeyboard = make_desktop_keyboard_fixture();
    g_desktopFixtureKeyboard = secondKeyboard;
    ufr_desktop_install_keyboard();
    staleKeyboard((GCKeyboardInput*)firstKeyboardInput, nil, (GCKeyCode)0x29, YES);
    require_desktop_keyboard_neutralized(
        "a stale keyboard callback cannot write after source replacement");
    UFRFixtureKeyboardHandler currentKeyboard =
        secondKeyboard.keyboardInput.keyChangedHandler;
    require(currentKeyboard != nil, "the replacement keyboard receives a key handler");
    currentKeyboard((GCKeyboardInput*)secondKeyboard.keyboardInput, nil, (GCKeyCode)0x04, YES);
    const unsigned keyABit = 15;
    require(g_desktopKeyboard.key(97) && g_desktopLastKeyCode.load() == 97 &&
                (g_desktopInputSystemKeyboardState[keyABit >> 3] &
                 (uint8_t)(1u << (keyABit & 7))) != 0,
            "the current keyboard callback still updates legacy and InputSystem state");
    restore_desktop_source_fixtures();
    puts("PASS: desktop readiness requires every native input source and recovery restores it");
}

static void verify_desktop_device_noop()
{
    set_complete_desktop_hooks();
    DesktopDeviceFixture exactTarget;
    install_desktop_device_fixture(exactTarget, 0, 2);
    ufr_desktop_apply_device();
    require(g_desktopDeviceApplied.load() && exactTarget.inputSetterCalls == 0 &&
                exactTarget.platformSetterCalls == 0 &&
                !g_desktopDeviceOwnsInputType && !g_desktopDeviceOwnsPlatform,
            "an exact PC target pair is recognized by getter readback without ownership");
    clear_desktop_device_fixture();

    DesktopDeviceFixture mobile;
    install_desktop_device_fixture(mobile, 1, 2);
    ufr_desktop_apply_device();
    require(g_desktopDeviceApplied.load() && mobile.inputSetterCalls == 1 &&
                mobile.platformSetterCalls == 1 && mobile.inputType == 0 &&
                mobile.platform == 2,
            "mobile inputType writes both DeviceInfo setters under the legacy precondition");
    clear_desktop_device_fixture();

    DesktopDeviceFixture unsupported;
    install_desktop_device_fixture(unsupported, 2, 1);
    ufr_desktop_apply_device();
    require(!g_desktopDeviceApplied.load() && unsupported.inputSetterCalls == 0 &&
                unsupported.platformSetterCalls == 0 && unsupported.inputType == 2 &&
                unsupported.platform == 1 && !g_desktopDeviceOwnsInputType &&
                !g_desktopDeviceOwnsPlatform,
            "an unknown DeviceInfo input type is never rewritten to PC");
    clear_desktop_device_fixture();

    DesktopDeviceFixture mismatched;
    install_desktop_device_fixture(mismatched, 0, 1);
    ufr_desktop_apply_device();
    require(!g_desktopDeviceApplied.load() && mismatched.inputSetterCalls == 0 &&
                mismatched.platformSetterCalls == 0 && mismatched.inputType == 0 &&
                mismatched.platform == 1,
            "a non-exact PC pair is not treated as the supported mobile transition");
    clear_desktop_device_fixture();

    DesktopDeviceFixture fixture;
    fixture.inputSetterApplies = false;
    fixture.platformSetterApplies = false;
    install_desktop_device_fixture(fixture);
    ufr_desktop_apply_device();
    require(fixture.inputSetterCalls == 1 && fixture.platformSetterCalls == 1,
            "DeviceInfo attempts both setters once when neither value needs rollback");
    require(fixture.inputType == 1 && fixture.platform == 1,
            "DeviceInfo fixture remains at its original values after no-op setters");
    require(!g_desktopDeviceApplied.load() &&
                g_desktopInputType.load() == 1 && g_desktopPlatform.load() == 1,
            "DeviceInfo does not claim no-op setters and reports the actual getter values");
    clear_desktop_device_fixture();

    DesktopDeviceFixture unreadable;
    unreadable.platformGetterReadable = false;
    install_desktop_device_fixture(unreadable);
    ufr_desktop_apply_device();
    require(unreadable.inputSetterCalls == 0 && unreadable.platformSetterCalls == 0 &&
                !g_desktopDeviceApplied.load(),
            "DeviceInfo performs no writes when either getter cannot verify the transaction");
    clear_desktop_device_fixture();
    puts("PASS: DeviceInfo rejects setter no-ops after getter readback");
}

static void verify_desktop_device_exception()
{
    set_complete_desktop_hooks();
    DesktopDeviceFixture partial;
    partial.inputSetterThrows = true;
    partial.inputSetterApplies = false;
    install_desktop_device_fixture(partial);
    ufr_desktop_apply_device();
    require(!g_desktopDeviceApplied.load(),
            "DeviceInfo keeps takeover disabled after a partial setter exception");
    require(partial.inputType == 1 && partial.platform == 1,
            "DeviceInfo restores a successful platform side effect after inputType throws");
    require(partial.platformSetterCalls == 2,
            "DeviceInfo verifies one bounded rollback after partial setter failure");
    require(g_desktopInputType.load() == 1 && g_desktopPlatform.load() == 1,
            "DeviceInfo publishes restored values after partial setter failure");
    clear_desktop_device_fixture();

    DesktopDeviceFixture bounded;
    bounded.inputSetterThrows = true;
    bounded.inputSetterApplies = false;
    bounded.failPlatformRestore = true;
    install_desktop_device_fixture(bounded);
    ufr_desktop_apply_device();
    require(!g_desktopDeviceApplied.load(),
            "DeviceInfo remains unclaimed when rollback cannot restore a field");
    require(bounded.platformSetterCalls >= 2 && bounded.platformSetterCalls <= 3,
            "DeviceInfo bounds rollback attempts when the restore setter keeps failing");
    require(g_desktopDeviceOwnsPlatform && g_desktopDeviceOriginalPlatform == 1 &&
                !g_desktopDeviceOwnsInputType,
            "DeviceInfo retains unresolved rollback ownership and its original value");
    ufr_desktop_device_release_takeover();
    require(bounded.platformSetterCalls >= 4 && bounded.platformSetterCalls <= 5,
            "DeviceInfo performs a bounded cross-attempt rollback retry");
    const unsigned retryCalls = bounded.platformSetterCalls;
    ufr_desktop_device_release_takeover();
    require(bounded.platformSetterCalls == retryCalls && g_desktopDeviceRestoreFailed,
            "DeviceInfo stops retry writes after the bounded rollback state is exhausted");
    ufr_desktop_apply_device();
    require(!g_desktopDeviceApplied.load() && g_desktopDeviceOwnsPlatform &&
                bounded.platformSetterCalls == retryCalls && bounded.inputType == 1 &&
                bounded.platform == 2,
            "DeviceInfo never reclaims a mixed state after unresolved rollback");
    clear_desktop_device_fixture();
    puts("PASS: DeviceInfo exceptions fail closed with bounded verified recovery");
}

static void verify_desktop_device_backend_reconcile()
{
    setenv("UFR_DESKTOP", "1", 1);
    set_complete_desktop_hooks();
    DesktopDeviceFixture fixture;
    install_desktop_device_fixture(fixture);
    ufr_desktop_apply_device();
    require(g_desktopDeviceApplied.load() &&
                fixture.inputType == 0 && fixture.platform == 2,
            "DeviceInfo claims both fields only after getter verification");

    fixture.inputType = 1; // external code changed one owned field
    g_desktopMouseButtonInstalled.store(false);
    ufr_desktop_tick();
    require(!g_desktopDeviceApplied.load(),
            "backend loss releases DeviceInfo takeover");
    require(fixture.inputType == 1 && fixture.platform == 1,
            "backend loss preserves the external field and restores the still-owned field");
    require(fixture.inputSetterCalls == 1 && fixture.platformSetterCalls == 2,
            "backend loss restores only fields still equal to plugin-owned values");
    require(g_desktopInputType.load() == 1 && g_desktopPlatform.load() == 1,
            "backend loss reports the actual reconciled DeviceInfo values");

    g_desktopMouseButtonInstalled.store(true);
    g_desktopBackendReady.store(true);
    ufr_desktop_apply_device();
    require(g_desktopDeviceApplied.load() &&
                fixture.inputType == 0 && fixture.platform == 2,
            "DeviceInfo re-applies after backend recovery");
    g_desktopMouseButtonInstalled.store(false);
    ufr_desktop_tick();
    require(!g_desktopDeviceApplied.load() &&
                fixture.inputType == 1 && fixture.platform == 1,
            "DeviceInfo leaves a clean baseline after the final backend loss");
    clear_desktop_device_fixture();

    DesktopDeviceFixture unreadableRollback;
    install_desktop_device_fixture(unreadableRollback);
    ufr_desktop_apply_device();
    require(g_desktopDeviceApplied.load(), "DeviceInfo fixture claims the mobile transition");
    unreadableRollback.inputGetterReadable = false;
    ufr_desktop_device_release_takeover();
    require(!g_desktopDeviceApplied.load() && g_desktopDeviceOwnsInputType &&
                !g_desktopDeviceOwnsPlatform &&
                g_desktopDeviceOriginalInputType == 1 &&
                unreadableRollback.inputType == 0 && unreadableRollback.platform == 1,
            "temporarily unreadable getter retains plugin ownership instead of forgetting it");
    const unsigned blockedInputCalls = unreadableRollback.inputSetterCalls;
    ufr_desktop_apply_device();
    require(!g_desktopDeviceApplied.load() && g_desktopDeviceOwnsInputType &&
                unreadableRollback.inputSetterCalls == blockedInputCalls,
            "DeviceInfo does not reclaim while rollback ownership remains unresolved");
    unreadableRollback.inputGetterReadable = true;
    ufr_desktop_device_release_takeover();
    require(!g_desktopDeviceOwnsInputType && unreadableRollback.inputType == 1 &&
                unreadableRollback.platform == 1,
            "bounded retry restores the field after getter readability returns");
    clear_desktop_device_fixture();
    puts("PASS: DeviceInfo backend loss restores only plugin-owned verified changes");
}

static void verify_desktop_admission()
{
    static unsigned scans = 0;
    f_domain_get = []() -> Il2CppDomain* { return nullptr; };
    f_domain_get_assemblies = [](Il2CppDomain*, size_t* count) -> const Il2CppAssembly** {
        ++scans;
        *count = 0;
        return nullptr;
    };
    f_image_get_name = [](const Il2CppImage*) { return "fixture"; };

    set_complete_desktop_hooks();
    g_desktopMouseButtonInstalled.store(false);
    require(!ufr_desktop_backend_ready(), "desktop DeviceInfo admission starts incomplete");
    ufr_desktop_apply_device();
    require(scans == 0, "desktop DeviceInfo handoff waits for the complete input backend");
    g_desktopMouseButtonInstalled.store(true);
    require(ufr_desktop_backend_ready(), "desktop DeviceInfo admission recovers after the missing source");
    ufr_desktop_apply_device();
    require(scans == 1 && !g_desktopDeviceApplied.load(),
            "desktop DeviceInfo discovery starts after admission and reports missing methods");
    static unsigned forwarded = 0;
    g_desktopOriginalTouchIMP[0] = reinterpret_cast<IMP>(+[](id, SEL, NSSet*, id) { ++forwarded; });
    g_desktopHasFocus.store(true);
    g_desktopCursorVisible.store(false);
    SEL began = sel_registerName("touchesBegan:withEvent:");
    ufr_desktop_route_touches(nil, began, nil, nil);
    require(forwarded == 1, "a hidden cursor does not swallow native touch before desktop handoff");
    g_desktopDeviceApplied.store(true);
    ufr_desktop_route_touches(nil, began, nil, nil);
    require(forwarded == 1 && g_desktopTouchesSuppressed.load() == 1,
            "an active desktop handoff suppresses native touch during pointer lock");
    g_desktopMouseButtonInstalled.store(false);
    require(!ufr_desktop_backend_ready(), "desktop admission drops when its button source disconnects");
    ufr_desktop_route_touches(nil, began, nil, nil);
    require(forwarded == 2, "native touch resumes if the input backend becomes unavailable");
    verify_desktop_device_noop();
    verify_desktop_device_exception();
    verify_desktop_device_backend_reconcile();
    puts("PASS: desktop DeviceInfo handoff waits for complete input");
}
static void verify_exit_fallback(void)
{
    require(ufr_runtime_stopping(), "normal main return without UIKit notification ran the exit fallback");
    require(!g_dsFeedbackTraceActive.load(), "exit fallback stopped active feedback trace");
    puts("PASS: native exit fallback after normal main return without UIKit notification");
}

@interface UnityAppController : NSObject
@property(nonatomic) unsigned resigns;
@property(nonatomic) unsigned backgrounds;
- (void)applicationWillResignActive:(id)app;
- (void)applicationDidEnterBackground:(id)app;
@end

@implementation UnityAppController
- (void)applicationWillResignActive:(id)app { (void)app; ++_resigns; }
- (void)applicationDidEnterBackground:(id)app { (void)app; ++_backgrounds; }
@end

static void verify_quit_cancellation()
{
    require(dlopen("/System/Library/Frameworks/AppKit.framework/AppKit", RTLD_LAZY | RTLD_LOCAL),
            "standalone Catalyst fixture can load AppKit");
    Method method = class_getInstanceMethod(NSClassFromString(@"NSApplication"), sel_registerName("terminate:"));
    require(method != nullptr, "AppKit exposes terminate:");
    IMP original = method_getImplementation(method);
    UnityAppController* controller = [UnityAppController new];
    NSObject* sender = [NSObject new];
    __block unsigned calls = 0;
    IMP host = imp_implementationWithBlock(^(id app, id request) {
        require(app == controller && request == sender, "quit wrapper forwards the host receiver and sender");
        ++calls;
        require(!ufr_background_keep_alive_enabled() && !ufr_runtime_stopping(),
                "host negotiates quit with keep-alive paused and shutdown still uncommitted");
        if (calls == 1) {
            auto nested = reinterpret_cast<void (*)(id, SEL, id)>(method_getImplementation(method));
            nested(app, method_getName(method), request);
            require(!ufr_background_keep_alive_enabled(),
                    "a nested quit return cannot resume keep-alive while the outer request is pending");
            return;
        }
        [controller applicationWillResignActive:nil];
        [controller applicationDidEnterBackground:nil];
        // Returning models AppKit dismissing its nested quit negotiation after a veto.
    });
    method_setImplementation(method, host);
    setenv("UFR_BACKGROUND_KEEP_ALIVE", "1", 1);
    ufr_runtime_install_lifecycle();
    ufr_background_keep_alive_install();
    [controller applicationWillResignActive:nil];
    [controller applicationDidEnterBackground:nil];
    require(controller.resigns == 0 && controller.backgrounds == 0,
            "ordinary backgrounding still suppresses the Unity pause callbacks");

    auto terminate = reinterpret_cast<void (*)(id, SEL, id)>(method_getImplementation(method));
    terminate(controller, method_getName(method), sender);
    require(calls == 2 && controller.resigns == 1 && controller.backgrounds == 1,
            "quit forwards both original Unity lifecycle callbacks");
    require(ufr_background_keep_alive_enabled() && !ufr_runtime_stopping(),
            "a cancelled quit resumes keep-alive without committing shutdown");
    require(!g_ufrExitWatchdogArmed.load(std::memory_order_acquire),
            "a cancelled quit must not arm the exit watchdog");
    [controller applicationDidEnterBackground:nil];
    require(controller.backgrounds == 1, "ordinary backgrounding after cancellation resumes suppression");
    method_setImplementation(method, original);
    puts("PASS: quit pauses Unity keep-alive only during host negotiation");
}

static void verify_exit_watchdog_disabled(void)
{
    setenv("UFR_EXIT_WATCHDOG_MS", "0", 1);
    ufr_runtime_install_lifecycle();
    [[NSNotificationCenter defaultCenter] postNotificationName:@"UIApplicationWillTerminateNotification" object:nil];
    require(ufr_runtime_stopping() && !g_ufrExitWatchdogArmed.load(std::memory_order_acquire),
            "UFR_EXIT_WATCHDOG_MS=0 disables the exit watchdog");
    puts("PASS: UFR_EXIT_WATCHDOG_MS=0 disables the exit watchdog");
}

static void verify_exit_watchdog_hang(void)
{
    setenv("UFR_EXIT_WATCHDOG_MS", "150", 1);
    ufr_runtime_install_lifecycle();
    [[NSNotificationCenter defaultCenter] postNotificationName:@"UIApplicationWillTerminateNotification" object:nil];
    require(ufr_runtime_stopping() && g_ufrExitWatchdogArmed.load(std::memory_order_acquire),
            "committed termination arms the exit watchdog");
    puts("PASS: exit watchdog armed for hung termination");
    fflush(stdout);
    // Simulate main thread trapped after UIApplicationWillTerminateNotification.
    for (;;) pause();
}

static void exit_watchdog_deadlocking_atexit(void)
{
    // Simulate a static destructor deadlocking inside __cxa_finalize_ranges.
    for (;;) pause();
}

static void verify_exit_watchdog_atexit_deadlock(void)
{
    setenv("UFR_EXIT_WATCHDOG_MS", "150", 1);
    // Registered first so LIFO atexit runs ufr_runtime_stop_at_exit before deadlocking here.
    atexit(exit_watchdog_deadlocking_atexit);
    ufr_runtime_install_lifecycle();
    puts("PASS: exit watchdog armed for atexit deadlock");
    fflush(stdout);
}

static void verify_termination_order(bool appKitFirst)
{
    ufr_runtime_install_lifecycle();
    CADisplayLink* link = [CADisplayLink displayLinkWithTarget:[NSObject new] selector:@selector(description)];
    const auto normal = CAFrameRateRangeMake(30, 60, 60);
    const auto override = CAFrameRateRangeMake(15, 15, 15);
    link.preferredFrameRateRange = normal;
    require([g_ufr_background_display_link.update(link, 15) isEqualToString:@"requested"],
            "fixture takes ownership of a real display-link range");
    (void)ufr_diagnostics_queue();
    g_captureOwned = true;
    NSNotificationCenter* center = NSNotificationCenter.defaultCenter;
    NSString* appKit = @"NSApplicationWillTerminateNotification";
    NSString* uiKit = @"UIApplicationWillTerminateNotification";
    [center postNotificationName:appKitFirst ? appKit : uiKit object:nil];
    require(ufr_runtime_stopping(), "either committed notification stops new work");
    if (appKitFirst) {
        require(g_captureOwned && CAFrameRateRangeIsEqualToRange(link.preferredFrameRateRange, override),
                "AppKit first leaves framework cleanup for UIKit");
        [center postNotificationName:uiKit object:nil];
    }
    require(!g_captureOwned && CAFrameRateRangeIsEqualToRange(link.preferredFrameRateRange, normal),
            "UIKit performs framework cleanup even after AppKit stopped new work");

    g_captureOwned = true;
    [center postNotificationName:appKit object:nil];
    [center postNotificationName:uiKit object:nil];
    require(g_captureOwned, "later notifications do not run framework cleanup twice");
    g_captureOwned = false;
    puts(appKitFirst ? "PASS: AppKit then UIKit stops work and runs framework cleanup once"
                     : "PASS: UIKit then AppKit stops work and runs framework cleanup once");
}

static bool until(bool (^condition)(void), double seconds)
{
    NSDate* limit = [NSDate dateWithTimeIntervalSinceNow:seconds];
    while (!condition() && limit.timeIntervalSinceNow > 0)
        [[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:.01]];
    return condition();
}

@interface UFRFixtureBackgroundLink : NSObject
@property(nonatomic) CAFrameRateRange preferredFrameRateRange;
@property(nonatomic) BOOL rejectsWrites;
@end

@implementation UFRFixtureBackgroundLink
@synthesize preferredFrameRateRange = _preferredFrameRateRange;
- (void)setPreferredFrameRateRange:(CAFrameRateRange)range
{
    if (!self.rejectsWrites) _preferredFrameRateRange = range;
}
@end

static void verify_background_display_link()
{
    NSObject* fixtureTarget = [NSObject new];
    CADisplayLink* link = [CADisplayLink displayLinkWithTarget:fixtureTarget selector:@selector(description)];
    CADisplayLink* replacement = [CADisplayLink displayLinkWithTarget:fixtureTarget selector:@selector(description)];
    const CAFrameRateRange foreground = CAFrameRateRangeMake(30, 60, 60);
    const CAFrameRateRange externallyChanged = CAFrameRateRangeMake(20, 40, 40);
    const CAFrameRateRange cap = CAFrameRateRangeMake(15, 15, 15);
    link.preferredFrameRateRange = foreground;
    replacement.preferredFrameRateRange = externallyChanged;

    UFRBackgroundDisplayLink limiter;
    require([limiter.update(link, 15) isEqualToString:@"requested"] &&
            CAFrameRateRangeIsEqualToRange(link.preferredFrameRateRange, cap),
            "background display link requests the cap through QuartzCore");
    require([limiter.update(nil, 0) isEqualToString:@"restored"] &&
            CAFrameRateRangeIsEqualToRange(link.preferredFrameRateRange, foreground),
            "foreground restores the range the limiter captured");
    limiter.update(link, 15);
    require([limiter.update(replacement, 15) isEqualToString:@"requested"] &&
            CAFrameRateRangeIsEqualToRange(link.preferredFrameRateRange, foreground),
            "link replacement releases the previous range before requesting the new one");
    replacement.preferredFrameRateRange = externallyChanged;
    require([limiter.update(nil, 0) isEqualToString:@"released"] &&
            CAFrameRateRangeIsEqualToRange(replacement.preferredFrameRateRange, externallyChanged),
            "foreground preserves a display range written by another owner");
    link.preferredFrameRateRange = CAFrameRateRangeMake(10, 10, 10);
    require([limiter.update(link, 15) isEqualToString:@"already-limited"] &&
            link.preferredFrameRateRange.maximum == 10,
            "background cap preserves an already lower display rate");
    [link invalidate];
    [replacement invalidate];

    auto* rejected = [UFRFixtureBackgroundLink new];
    rejected.preferredFrameRateRange = foreground;
    rejected.rejectsWrites = YES;
    auto* simulatedLink = (CADisplayLink*)rejected;
    require([limiter.update(simulatedLink, 15) isEqualToString:@"request-rejected"] &&
            CAFrameRateRangeIsEqualToRange(rejected.preferredFrameRateRange, foreground),
            "a failed display range write does not create ownership");
    rejected.rejectsWrites = NO;
    require([limiter.update(simulatedLink, 15) isEqualToString:@"requested"],
            "a later valid write captures the original display range");
    rejected.rejectsWrites = YES;
    require([limiter.update(nil, 0) isEqualToString:@"restore-rejected"],
            "a failed restoration keeps the saved ownership");
    rejected.rejectsWrites = NO;
    require([limiter.update(nil, 0) isEqualToString:@"restored"] &&
            CAFrameRateRangeIsEqualToRange(rejected.preferredFrameRateRange, foreground),
            "a subsequent foreground tick can restore the original range");

    g_ufr_target_frame_rate.store(120);
    g_ufr_background_fps_write = @{@"requested": @15, @"after": @120};
    ufr_update_background_display_link(15);
    require([g_ufr_background_display_link_status[@"state"] isEqualToString:@"unavailable"],
            "a clamped engine write does not select an unknown Unity build");
    for (id value in @[@15, @0, @(-1), NSNull.null]) {
        g_ufr_background_fps_write = @{@"requested": @15, @"after": value};
        ufr_update_background_display_link(15);
        require(g_ufr_background_display_link_status == nil,
                "an accepted or inconclusive engine readback cannot select the fallback");
    }
    g_ufr_background_fps_write = nil;
    puts("PASS: background display link requests and restores an owned range");
}

static void verify_snow_metal_isolation(bool enabled, bool rtMSL = false)
{
    setenv("UFR_MTL", "0", 1);
    setenv("UFR_CHAR_SNOW_SHADER", enabled ? "1" : "0", 1);
    setenv("UFR_CHAR_SNOW_PROBE", "1", 1);
    setenv("UFR_OBSERVE_ONLY", "0", 1);
    setenv("UFR_SHADER_CACHE", "0", 1);
    setenv("UFR_SHADER_TIMING_ENABLE", "0", 1);
    setenv("UFR_RT", "1", 1);
    setenv("UFR_RT_MSL", rtMSL ? "1" : "0", 1);
    require(ufr_character_snow_metal_requested() == enabled,
            "Snow shader opt-in is independent from the read-only probe");
    require(ufr_metal_rt_support_requested() == (enabled || rtMSL),
            "constructor and diagnostics admission recognize Snow without UFR_MTL");
    install_metal_rt_support();
    if (!enabled) {
        require(ufr_hook_registry().empty(), "Metal off and read-only Snow probe installs no Metal hooks");
        puts("PASS: read-only Snow probe does not opt in to Metal hooks");
        return;
    }

    require(g_metalSupportInstalled && g_metalDevice && UFRCharacterSnowShadow::Active(),
            "Snow alone installs device support");
    auto hooked = [](id object, const char* name) {
        return ufr_hook_registry().count({(uintptr_t)object_getClass(object),
                                         (uintptr_t)sel_registerName(name)}) != 0;
    };
    require(hooked(g_metalDevice, "newLibraryWithData:error:") &&
            hooked(g_metalDevice, "newRenderPipelineStateWithDescriptor:error:") &&
            !hooked(g_metalDevice, "supportsFamily:") && !hooked(g_metalDevice, "newHeapWithDescriptor:") &&
            !hooked(g_metalDevice, "newComputePipelineStateWithFunction:error:"),
            "Snow hooks packaged library and render PSO factories without device probing");
    require(hooked(g_metalDevice, "newLibraryWithSource:options:error:") == rtMSL,
            "Snow preserves an independent MSL compilation opt-in");

    id<MTLCommandQueue> queue = [g_metalDevice newCommandQueue];
    id<MTLCommandBuffer> buffer = [queue commandBuffer];
    MTLTextureDescriptor* texture = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
        width:8 height:8 mipmapped:NO];
    texture.usage = MTLTextureUsageRenderTarget;
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = [g_metalDevice newTextureWithDescriptor:texture];
    id<MTLRenderCommandEncoder> encoder = [buffer renderCommandEncoderWithDescriptor:pass];
    require(queue && buffer && encoder, "genuine Metal queue, buffer and render encoder discovered");
    require(hooked(buffer, "renderCommandEncoderWithDescriptor:") &&
            !hooked(buffer, "computeCommandEncoder") && !hooked(buffer, "commit") &&
            !hooked(buffer, "presentDrawable:") && !hooked(queue, "commit:count:"),
            "Snow discovery adds no compute, commit or presentation hooks");
    require(hooked(encoder, "setRenderPipelineState:") && hooked(encoder, "setFragmentTexture:atIndex:") &&
            hooked(encoder, "setFragmentSamplerState:atIndex:") &&
            hooked(encoder, "drawPrimitives:vertexStart:vertexCount:") && hooked(encoder, "endEncoding") &&
            !hooked(encoder, "setVertexTexture:atIndex:") && !hooked(encoder, "useResource:usage:") &&
            !hooked(encoder, "pushDebugGroup:"),
            "only Snow binding, draw, and encoder cleanup are installed");
    [encoder endEncoding];
    require(g_mtl_counts[CommandBuffer] == 0 && g_mtl_counts[RenderEncoder] == 0,
            "Snow discovery leaves per-frame counters untouched");
    puts("PASS: Snow-only real Metal factory and encoder isolation");
}

int main(int argc, char** argv)
{
    @autoreleasepool {
        clock_gettime(CLOCK_MONOTONIC, &g_startTS);
        setenv("UFR_MTL", "1", 1); setenv("UFR_CAPTURE", "0", 1);
        setenv("UFR_RT_MSL", "0", 1); setenv("UFR_RT_TRACE", "0", 1);
        setenv("UFR_SAMPLE_SECONDS", "3600", 1);
        if (argc > 1 && !strcmp(argv[1], "--snow-metal-isolation")) {
            verify_snow_metal_isolation(true);
            return 0;
        }
        if (argc > 1 && !strcmp(argv[1], "--snow-probe-isolation")) {
            verify_snow_metal_isolation(false);
            return 0;
        }
        if (argc > 1 && !strcmp(argv[1], "--snow-metal-with-msl")) {
            verify_snow_metal_isolation(true, true);
            return 0;
        }
        if (argc > 1 && !strcmp(argv[1], "--background-display-link")) {
            verify_background_display_link();
            return 0;
        }
        if (argc > 1 && !strcmp(argv[1], "--desktop-key-methods")) {
            verify_legacy_key_lookup();
            return 0;
        }
        if (argc > 1 && !strcmp(argv[1], "--desktop-admission")) {
            verify_desktop_admission();
            return 0;
        }
        if (argc > 1 && !strcmp(argv[1], "--desktop-hooks")) {
            verify_desktop_hook_recovery();
            return 0;
        }
        if (argc > 1 && !strcmp(argv[1], "--desktop-readiness")) {
            verify_desktop_readiness();
            return 0;
        }
        if (argc > 1 && !strcmp(argv[1], "--desktop-minimum-readiness")) {
            verify_desktop_minimum_readiness();
            return 0;
        }
        if (argc > 1 && !strcmp(argv[1], "--desktop-device-noop")) {
            verify_desktop_device_noop();
            return 0;
        }
        if (argc > 1 && !strcmp(argv[1], "--desktop-device-exception")) {
            verify_desktop_device_exception();
            return 0;
        }
        if (argc > 1 && !strcmp(argv[1], "--desktop-device-backend")) {
            verify_desktop_device_backend_reconcile();
            return 0;
        }
        if (argc > 1 && !strcmp(argv[1], "--desktop-focus")) {
            g_desktopInput.buttonChanged(0, true);
            g_desktopKeyboard.keyChanged(27, true);
            g_desktopInput.addScroll(1, 2);
            g_desktopAxisX = 3;
            g_desktopPointerKnown = true;
            g_desktopInputSystemMouseState.buttons = 1;
            g_desktopInputSystemKeyboardState[0] = 1;
            ufr_desktop_set_focus(false);
            require(!g_desktopHasFocus.load() && !g_desktopInput.button(0) &&
                    !g_desktopKeyboard.key(27) && !g_desktopInput.buttonDown(0) &&
                    !g_desktopKeyboard.keyDown(27) && g_desktopInput.takeScroll().y == 0 &&
                    g_desktopAxisX.load() == 0 && !g_desktopPointerKnown.load() &&
                    !g_desktopInputSystemMouseState.buttons && !g_desktopInputSystemKeyboardState[0],
                    "desktop focus loss neutralizes legacy and Input System state");
            ufr_desktop_set_focus(true);
            require(g_desktopHasFocus.load() && !g_desktopInput.buttonDown(0) && !g_desktopKeyboard.keyDown(27),
                    "desktop activation does not replay an old edge");
            ufr_frame_status_write();
            NSData* frameStatus = [NSData dataWithContentsOfFile:
                [NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-frame.status.json"]];
            require(frameStatus != nil, "frame status file written");
            NSDictionary* frame = [NSJSONSerialization JSONObjectWithData:frameStatus options:0 error:nil];
            require([frame[@"sourceSHA256"] isEqualToString:@UFR_BUILD_SOURCE_SHA] &&
                    [frame[@"pid"] intValue] == getpid(), "runtime status carries the compiled source identity and PID");
            puts("PASS: desktop focus transition neutralizes both input backends");
            return 0;
        }
        if (argc > 1 && !strcmp(argv[1], "--legacy-desktop")) {
            NSString* bundle = [NSTemporaryDirectory() stringByAppendingPathComponent:@"DesktopFixture.app"];
            NSString* plugins = [bundle stringByAppendingPathComponent:@"Frameworks/UserPlugins"];
            require(!ufr_legacy_desktop_plugin_present(bundle), "standalone bundle permits the built-in desktop path");
            require([NSFileManager.defaultManager createDirectoryAtPath:plugins
                        withIntermediateDirectories:YES attributes:nil error:nil], "create synthetic plugin directory");
            NSString* legacy = [plugins stringByAppendingPathComponent:@"libUnityDesktopMode.dylib"];
            require([NSData.data writeToFile:legacy atomically:YES], "create the legacy plugin marker");
            require(ufr_legacy_desktop_plugin_present(bundle), "legacy plugin is detected before either image initializes");
            puts("PASS: desktop ownership follows the installed legacy plugin");
            return 0;
        }
        bool exitOnly = argc > 1 && !strcmp(argv[1], "--exit-only");
        if (argc > 1 && !strcmp(argv[1], "--quit-cancellation")) {
            verify_quit_cancellation();
            return 0;
        }
        if (argc > 1 && !strcmp(argv[1], "--exit-watchdog-disabled")) {
            verify_exit_watchdog_disabled();
            return 0;
        }
        if (argc > 1 && !strcmp(argv[1], "--exit-watchdog-hang")) {
            verify_exit_watchdog_hang();
            return 1;
        }
        if (argc > 1 && !strcmp(argv[1], "--exit-watchdog-atexit-deadlock")) {
            verify_exit_watchdog_atexit_deadlock();
            return 0;
        }
        if (argc > 1 && !strcmp(argv[1], "--appkit-first")) {
            verify_termination_order(true);
            return 0;
        }
        if (argc > 1 && !strcmp(argv[1], "--uikit-first")) {
            verify_termination_order(false);
            return 0;
        }
        if (exitOnly) atexit(verify_exit_fallback);
        g_precisionOriginalScaleSetter = (void*)scale_original;
        ufr_precision_scale_setter_hook(nullptr, .5f, nullptr);
        require(forwardedScale > .5f, "live precision hook still raises a low-quality request");
        start_diagnostics();
        if (exitOnly) {
            ufr_feedback_begin(since_start());
            require(g_dsFeedbackTraceActive.load(), "exit-only test starts a real feedback trace before returning");
            return 0;
        }
        if (argc > 1 && !strcmp(argv[1], "--feedback")) {
            ufr_feedback_begin(since_start());
            require(g_dsFeedbackTraceActive.load(), "live feedback trace actually started");
            [[NSNotificationCenter defaultCenter] postNotificationName:@"UIApplicationWillTerminateNotification" object:nil];
            require(!g_dsFeedbackTraceActive.load(), "termination stopped active feedback trace");
            ufr_feedback_begin(since_start());
            require(!g_dsFeedbackTraceActive.load(), "late feedback begin cannot restart a timer after termination");
            puts("PASS: active feedback trace stops and a late begin cannot restart it");
            return 0;
        }
        if (argc > 1 && !strcmp(argv[1], "--inflight")) {
            std::atomic<bool> started{false}, release{false}, finished{false};
            auto* begun = &started; auto* allowed = &release; auto* done = &finished;
            dispatch_async(ufr_diagnostics_queue(), ^{
                begun->store(true);
                while (!allowed->load()) usleep(1000);
                done->store(true);
            });
            require(until(^bool { return begun->load(); }, 2), "diagnostics queue started controlled active work");
            std::atomic<bool> appKitReturned{false};
            std::thread appKit([&] {
                @autoreleasepool {
                    [[NSNotificationCenter defaultCenter] postNotificationName:@"NSApplicationWillTerminateNotification" object:nil];
                    appKitReturned.store(true);
                }
            });
            auto* returned = &appKitReturned;
            const bool appKitDidNotDrain = until(^bool { return returned->load(); }, 2);
            if (!appKitDidNotDrain) release.store(true);
            appKit.join();
            require(appKitDidNotDrain && ufr_runtime_stopping(),
                    "AppKit stops new work without waiting for in-flight diagnostics");

            std::thread releaser([&] {
                usleep(100000);
                release.store(true);
            });
            [[NSNotificationCenter defaultCenter] postNotificationName:@"UIApplicationWillTerminateNotification" object:nil];
            const bool drainedBeforeReturn = finished.load();
            releaser.join();
            require(drainedBeforeReturn, "UIKit waits for active diagnostics work before Foundation teardown");
            puts("PASS: AppKit stop is nonblocking and UIKit cleanup drains in-flight diagnostics");
            return 0;
        }
        NSString* request = [NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-snapshot.request"];
        NSFileManager* files = NSFileManager.defaultManager;
        require([@"before_termination" writeToFile:request atomically:YES encoding:NSUTF8StringEncoding error:nullptr],
                "fixture can write the pre-termination request");
        require(until(^bool { return ![files fileExistsAtPath:request]; }, 3), "live diagnostics consumed a real snapshot request before termination");
        require(g_feedbackState.load() == nullptr, "unused feedback trace has no state");
        [[NSNotificationCenter defaultCenter] postNotificationName:@"UIApplicationWillTerminateNotification" object:nil];
        require(g_feedbackState.load() == nullptr, "shutdown does not construct unused feedback state");
        require([@"after_termination" writeToFile:request atomically:YES encoding:NSUTF8StringEncoding error:nullptr],
                "fixture can write the post-termination request");
        until(^bool { return ![files fileExistsAtPath:request]; }, 2.1);
        bool untouched = [files fileExistsAtPath:request];
        [files removeItemAtPath:request error:nullptr];
        require(untouched, "diagnostics must leave requests untouched after UIApplicationWillTerminate");
        require(cfg_value("UFR_MTL") == nullptr, "configuration calls stop before any Objective-C work after termination");
        ufr_precision_scale_setter_hook(nullptr, .5f, nullptr);
        require(forwardedScale == .5f, "late native hook must forward original request without quality mutation after termination");
        puts("PASS: terminated diagnostics and configuration access remain inactive");
    }
    return 0;
}
