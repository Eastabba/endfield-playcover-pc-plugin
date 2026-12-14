// Native PC cursor state and pointer-lock policy.
#pragma once

#if UFR_DESKTOP_HAS_UI && TARGET_OS_MACCATALYST

#include "UFRPCCursorImage.hpp"
#include <cmath>
#include <cstdint>
#include <CoreGraphics/CoreGraphics.h>
#include <dlfcn.h>
#import <objc/message.h>

// AppKit types are unavailable to the Catalyst compiler. These private
// protocol declarations give the runtime messages their native signatures.
@protocol UFRPCCursorAppKit
+ (id)sharedApplication;
+ (NSInteger)windowNumberAtPoint:(CGPoint)point belowWindowWithWindowNumber:(NSInteger)number;
+ (id)arrowCursor;
+ (id)currentCursor;
+ (id)currentSystemCursor;
+ (BOOL)respondsToSelector:(SEL)selector;
- (id)keyWindow;
- (NSArray<id<UFRPCCursorAppKit>>*)windows;
- (BOOL)isActive;
- (BOOL)isMainWindow;
- (BOOL)isVisible;
- (BOOL)canBecomeMainWindow;
- (BOOL)isKindOfClass:(Class)cls;
- (BOOL)respondsToSelector:(SEL)selector;
- (NSInteger)windowNumber;
- (NSInteger)type;
- (id)contentView;
- (id)image;
- (CGRect)bounds;
- (CGRect)visibleRect;
- (CGRect)contentLayoutRect;
- (CGPoint)mouseLocationOutsideOfEventStream;
- (CGPoint)convertPointToScreen:(CGPoint)point;
- (CGPoint)convertPoint:(CGPoint)point fromView:(id)view;
- (CGRect)convertRect:(CGRect)rect fromView:(id)view;
- (void)addTrackingArea:(id)area;
- (void)removeTrackingArea:(id)area;
- (instancetype)initWithRect:(CGRect)rect options:(NSUInteger)options owner:(id)owner userInfo:(NSDictionary*)info;
- (instancetype)initWithData:(NSData*)data;
- (instancetype)initWithImage:(id)image hotSpot:(CGPoint)point;
@end

enum : NSUInteger {
    kUFRTrackingMouseEnteredAndExited = 0x01,
    kUFRTrackingCursorUpdate = 0x04,
    kUFRTrackingActiveInKeyWindow = 0x20,
    kUFRTrackingInVisibleRect = 0x200,
    kUFRTrackingEnabledDuringMouseDrag = 0x400,
};

using UFRPCCursorSetIMP = void (*)(id, SEL);
using UFRPCCursorSeedGetter = uint32_t (*)(void);

// Test-only injection point. Production leaves the injected-getter flag off
// and resolves SkyLight's uint32_t SLSCurrentCursorSeed(void) lazily.
static UFRPCCursorSeedGetter g_ufrPCCursorSeedGetterForTesting = nullptr;
static bool g_ufrPCCursorSeedGetterTestingEnabled = false;

static UFRPCCursorSeedGetter ufr_pc_cursor_seed_getter(void)
{
    if (g_ufrPCCursorSeedGetterTestingEnabled)
        return g_ufrPCCursorSeedGetterForTesting;
    static UFRPCCursorSeedGetter getter =
        reinterpret_cast<UFRPCCursorSeedGetter>(dlsym(RTLD_DEFAULT, "SLSCurrentCursorSeed"));
    return getter;
}

@interface UFRPCCursorTracker : NSObject
- (id)cursorForSubmission:(id)requested;
- (void)recordSubmittedCursorSeed:(id)cursor;
- (void)updateWindow;
- (void)stop;
@end

static UIWindow* ufr_pc_cursor_game_scene_key_window(void)
{
    Class unityViewClass = objc_getClass("UnityView");
    if (!unityViewClass) return nil;

    UIWindowScene* activeScene = nil;
    NSUInteger activeSceneCount = 0;
    for (UIScene* scene in UIApplication.sharedApplication.connectedScenes) {
        if (scene.activationState != UISceneActivationStateForegroundActive ||
            ![scene isKindOfClass:UIWindowScene.class]) continue;
        ++activeSceneCount;
        activeScene = (UIWindowScene*)scene;
    }
    if (activeSceneCount != 1) return nil;

    UIWindow* keyWindow = activeScene.keyWindow;
    if (keyWindow && !keyWindow.hidden && ufr_desktop_find_view(keyWindow, unityViewClass))
        return keyWindow;

    // Text input / IME can transiently move UIKit keyWindow to UITextEffectsWindow
    // inside the same active UIWindowScene. Fall back to the unique visible UnityView
    // window in that scene instead of dropping the game cursor.
    UIWindow* match = nil;
    for (UIWindow* window in activeScene.windows) {
        if (window.hidden || !ufr_desktop_find_view(window, unityViewClass))
            continue;
        if (match) return nil;
        match = window;
    }
    return match;
}

static UFRPCCursorTracker* g_pcCursorTracker = nil;
static Method g_pcCursorSetMethod = nullptr;
static Method g_pcCursorReallySetMethod = nullptr;
static UFRPCCursorSetIMP g_pcCursorOriginalSet = nullptr;
static UFRPCCursorSetIMP g_pcCursorOriginalReallySet = nullptr;
static IMP g_pcCursorSetHook = nullptr;
static IMP g_pcCursorReallySetHook = nullptr;
static bool g_pcCursorHooksInstalled = false;

static void ufr_pc_cursor_uninstall_hooks(void)
{
    // Restore original IMPs without freeing block trampolines so any in-flight
    // call frame or AppKit shutdown path remains safe.
    if (g_pcCursorSetMethod && g_pcCursorOriginalSet)
        method_setImplementation(g_pcCursorSetMethod, (IMP)g_pcCursorOriginalSet);
    if (g_pcCursorReallySetMethod && g_pcCursorOriginalReallySet)
        method_setImplementation(g_pcCursorReallySetMethod, (IMP)g_pcCursorOriginalReallySet);
    g_pcCursorHooksInstalled = false;
}

static void ufr_pc_cursor_install_hooks(void)
{
    if (g_pcCursorHooksInstalled) return;
    Class cursorClass = NSClassFromString(@"NSCursor");
    if (!cursorClass) return;

    const SEL set = @selector(set);
    Method setMethod = class_getInstanceMethod(cursorClass, set);
    if (setMethod) {
        if (g_pcCursorSetMethod != setMethod) {
            g_pcCursorSetMethod = setMethod;
            g_pcCursorOriginalSet =
                reinterpret_cast<UFRPCCursorSetIMP>(method_getImplementation(setMethod));
            UFRPCCursorSetIMP original = g_pcCursorOriginalSet;
            g_pcCursorSetHook = imp_implementationWithBlock(^(id requested) {
                if (![NSThread isMainThread]) {
                    original(requested, set);
                    return;
                }
                UFRPCCursorTracker* tracker = g_pcCursorTracker;
                id actual = tracker ? [tracker cursorForSubmission:requested] : requested;
                original(actual, set);
                if (tracker) [tracker recordSubmittedCursorSeed:actual];
            });
        }
        method_setImplementation(setMethod, g_pcCursorSetHook);
    }

    const SEL reallySet = NSSelectorFromString(@"_reallySet");
    Method reallySetMethod = class_getInstanceMethod(cursorClass, reallySet);
    if (reallySetMethod) {
        if (g_pcCursorReallySetMethod != reallySetMethod) {
            g_pcCursorReallySetMethod = reallySetMethod;
            g_pcCursorOriginalReallySet =
                reinterpret_cast<UFRPCCursorSetIMP>(method_getImplementation(reallySetMethod));
            UFRPCCursorSetIMP original = g_pcCursorOriginalReallySet;
            g_pcCursorReallySetHook = imp_implementationWithBlock(^(id requested) {
                if (![NSThread isMainThread]) {
                    original(requested, reallySet);
                    return;
                }
                UFRPCCursorTracker* tracker = g_pcCursorTracker;
                id actual = tracker ? [tracker cursorForSubmission:requested] : requested;
                original(actual, reallySet);
                if (tracker) [tracker recordSubmittedCursorSeed:actual];
            });
        }
        method_setImplementation(reallySetMethod, g_pcCursorReallySetHook);
    }

    g_pcCursorHooksInstalled = setMethod != nullptr;
}

@implementation UFRPCCursorTracker {
    id<UFRPCCursorAppKit> _app;
    Class<UFRPCCursorAppKit> _cursorClass;
    id _cursor;
    CGSize _cursorImageSize;
    UFRPCCursorSetIMP _setCursorShape;
    uint32_t _appliedCursorSeed;
    bool _hasAppliedCursor;
    bool _cursorSubmissionUnconfirmed;
    __weak id<UFRPCCursorAppKit> _window;
    __weak id<UFRPCCursorAppKit> _content;
    __weak UIView* _unityView;
    id _trackingArea;
}

- (instancetype)init
{
    self = [super init];
    if (!self) return nil;
    _app = [(Class<UFRPCCursorAppKit>)NSClassFromString(@"NSApplication") sharedApplication];
    _cursorClass = (Class<UFRPCCursorAppKit>)NSClassFromString(@"NSCursor");
    NSData* png = [NSData dataWithBytesNoCopy:(void*)kUFRPCCursorPNG
                                      length:sizeof(kUFRPCCursorPNG) freeWhenDone:NO];
    id image = [(id<UFRPCCursorAppKit>)[NSClassFromString(@"NSImage") alloc] initWithData:png];
    _cursor = [(id<UFRPCCursorAppKit>)[(Class)_cursorClass alloc] initWithImage:image hotSpot:kUFRPCCursorHotSpot];
    if (!_app || !_cursorClass || !_cursor) return nil;

    ufr_pc_cursor_install_hooks();
    _setCursorShape = g_pcCursorOriginalSet;
    if (!_setCursorShape) return nil;
    id cursorImage = [(id<UFRPCCursorAppKit>)_cursor image];
    _cursorImageSize = cursorImage ?
        ((CGSize (*)(id, SEL))objc_msgSend)(cursorImage, @selector(size)) : CGSizeZero;

    NSNotificationCenter* center = NSNotificationCenter.defaultCenter;
    for (NSString* name in @[@"NSWindowDidBecomeKeyNotification",
                             @"NSWindowDidBecomeMainNotification",
                             @"NSWindowDidEnterFullScreenNotification",
                             @"NSWindowDidExitFullScreenNotification",
                             UIWindowDidBecomeKeyNotification,
                             UIWindowDidResignKeyNotification,
                             UIApplicationDidBecomeActiveNotification,
                             UIApplicationDidFinishLaunchingNotification,
                             UISceneDidActivateNotification,
                             @"NSApplicationDidBecomeActiveNotification"])
        [center addObserver:self selector:@selector(windowStateChanged:) name:name object:nil];

    for (NSString* name in @[@"NSWindowDidResignKeyNotification",
                             @"NSWindowDidResignMainNotification",
                             UIApplicationWillResignActiveNotification,
                             UIApplicationDidEnterBackgroundNotification,
                             UISceneWillDeactivateNotification,
                             @"NSApplicationWillResignActiveNotification",
                             @"NSApplicationDidResignActiveNotification"])
        [center addObserver:self selector:@selector(windowStateLost:) name:name object:nil];
    return self;
}

- (BOOL)isDefaultArrowCursor:(id)cursor
{
    if (!cursor) return NO;
    if (cursor == [_cursorClass arrowCursor]) return YES;
    Class uiCursorClass = NSClassFromString(@"UINSCursor");
    if (!uiCursorClass || ![cursor isKindOfClass:uiCursorClass] ||
        ![cursor respondsToSelector:@selector(type)]) return NO;
    return ((NSInteger (*)(id, SEL))objc_msgSend)(cursor, @selector(type)) == 0;
}

- (CGSize)imageSizeForCursor:(id)cursor
{
    id image = [cursor image];
    if (!image || ![image respondsToSelector:@selector(size)]) return CGSizeZero;
    return ((CGSize (*)(id, SEL))objc_msgSend)(image, @selector(size));
}

- (BOOL)systemCursorSizeMismatch
{
    if (![_cursorClass respondsToSelector:@selector(currentSystemCursor)]) return NO;
    id systemCursor = [_cursorClass currentSystemCursor];
    if (!systemCursor || _cursorImageSize.width <= 0 || _cursorImageSize.height <= 0)
        return NO;
    const CGSize size = [self imageSizeForCursor:systemCursor];
    if (size.width <= 0 || size.height <= 0) return NO;
    return std::fabs(size.width - _cursorImageSize.width) > 0.5 ||
        std::fabs(size.height - _cursorImageSize.height) > 0.5;
}

- (BOOL)windowServerDrifted
{
    if (!_hasAppliedCursor) return YES;
    UFRPCCursorSeedGetter getter = ufr_pc_cursor_seed_getter();
    if (getter && getter() != _appliedCursorSeed) return YES;
    return _cursorSubmissionUnconfirmed || [self systemCursorSizeMismatch];
}

- (void)restoreArrow
{
    if (_cursor && _setCursorShape && [_cursorClass currentCursor] == _cursor)
        _setCursorShape([_cursorClass arrowCursor], @selector(set));
    _appliedCursorSeed = 0;
    _hasAppliedCursor = false;
    _cursorSubmissionUnconfirmed = false;
}

- (void)detachTrackingArea
{
    id<UFRPCCursorAppKit> content = _content;
    id area = _trackingArea;
    _trackingArea = nil;
    _window = nil;
    _content = nil;
    if (area && content) [content removeTrackingArea:area];
}

- (id<UFRPCCursorAppKit>)gameHostWindow
{
    if (![_app isActive]) return nil;
    id<UFRPCCursorAppKit> keyWindow = [_app keyWindow];
    if (!keyWindow) return nil;

    Class uinsWindowClass = NSClassFromString(@"UINSWindow");
    if (uinsWindowClass) {
        NSUInteger visibleHosts = 0;
        id<UFRPCCursorAppKit> host = nil;
        for (id<UFRPCCursorAppKit> candidate in [_app windows]) {
            if (![candidate isVisible] || ![candidate isKindOfClass:uinsWindowClass]) continue;
            ++visibleHosts;
            host = candidate;
        }
        return (visibleHosts == 1 && host && [host isMainWindow]) ? host : nil;
    }

    if (![keyWindow isVisible] || ![keyWindow isMainWindow]) return nil;
    for (id<UFRPCCursorAppKit> candidate in [_app windows]) {
        if (candidate != keyWindow && [candidate isVisible] && [candidate canBecomeMainWindow])
            return nil;
    }
    return keyWindow;
}

- (BOOL)pointerIsInGameContent
{
    id<UFRPCCursorAppKit> window = _window;
    id<UFRPCCursorAppKit> content = _content;
    UIWindow* unityWindow = _unityView.window;
    if (ufr_runtime_stopping() || !window || window != [self gameHostWindow] ||
        !unityWindow || unityWindow != ufr_pc_cursor_game_scene_key_window() ||
        content != [window contentView]) return NO;

    const CGPoint inWindow = [window mouseLocationOutsideOfEventStream];
    const CGPoint inContent = [content convertPoint:inWindow fromView:nil];
    CGRect contentRect = CGRectIntersection([content bounds], [content visibleRect]);
    if (CGRectIsNull(contentRect) || CGRectIsEmpty(contentRect)) return NO;

    // Catalyst's visibleRect can include the native 28pt title bar. The
    // contentLayoutRect, when available, is the authoritative game viewport.
    if ([window respondsToSelector:@selector(contentLayoutRect)]) {
        const CGRect layoutInContent =
            [content convertRect:[window contentLayoutRect] fromView:nil];
        contentRect = CGRectIntersection(contentRect, layoutInContent);
        if (CGRectIsNull(contentRect) || CGRectIsEmpty(contentRect)) return NO;
    }
    if (!CGRectContainsPoint(contentRect, inContent)) return NO;

    const CGPoint onScreen = [window convertPointToScreen:inWindow];
    return [(Class<UFRPCCursorAppKit>)NSClassFromString(@"NSWindow")
        windowNumberAtPoint:onScreen belowWindowWithWindowNumber:0] == [window windowNumber];
}

- (id)cursorForSubmission:(id)requested
{
    // AppKit's override/restore paths call -_reallySet directly. Translate a
    // default arrow there too, but pass our already-selected custom cursor
    // through unchanged so -set -> -_reallySet has no recursion or flash.
    return [self isDefaultArrowCursor:requested] && [self pointerIsInGameContent] ?
        _cursor : requested;
}

- (void)recordSubmittedCursorSeed:(id)cursor
{
    // Keep hook post-processing lock-safe and IPC-free: only snapshot the
    // SkyLight cursor seed when our custom cursor was submitted.
    if (!_cursor || cursor != _cursor) return;
    UFRPCCursorSeedGetter getter = ufr_pc_cursor_seed_getter();
    _hasAppliedCursor = true;
    _appliedCursorSeed = getter ? getter() : 0;
}

- (void)applyGameCursor
{
    UFRPCCursorSeedGetter getter = ufr_pc_cursor_seed_getter();
    const uint32_t seedBefore = getter ? getter() : 0;
    // Always go through AppKit's original -[NSCursor set] so _cursorLock and
    // any active window-border override cursor are respected; for custom image
    // cursors AppKit always re-registers with SkyLight when no override is active.
    _setCursorShape(_cursor, @selector(set));
    const uint32_t seedAfter = getter ? getter() : 0;
    _hasAppliedCursor = true;
    _appliedCursorSeed = seedAfter;
    _cursorSubmissionUnconfirmed =
        (!getter || seedAfter == seedBefore) ? [self systemCursorSizeMismatch] : false;
}

- (void)refreshCursorForExplicitEvent:(BOOL)explicitEvent
{
    if (![self pointerIsInGameContent]) {
        [self restoreArrow];
        return;
    }
    id current = [_cursorClass currentCursor];
    if ([self isDefaultArrowCursor:current]) {
        [self applyGameCursor];
    } else if (current == _cursor && (explicitEvent || [self windowServerDrifted])) {
        [self applyGameCursor];
    }
}

- (void)updateWindow
{
    UIWindow* unityWindow = ufr_pc_cursor_game_scene_key_window();
    if (!unityWindow) {
        [self detachTrackingArea];
        [self restoreArrow];
        return;
    }
    if (!_unityView || _unityView.window != unityWindow)
        _unityView = ufr_desktop_find_view(unityWindow, objc_getClass("UnityView"));

    id<UFRPCCursorAppKit> window = _unityView ? [self gameHostWindow] : nil;
    id<UFRPCCursorAppKit> content = [window contentView];
    if (window != _window || content != _content) {
        [self detachTrackingArea];
        [self restoreArrow];
        if (content) {
            const NSUInteger options = kUFRTrackingMouseEnteredAndExited | kUFRTrackingCursorUpdate |
                kUFRTrackingActiveInKeyWindow | kUFRTrackingInVisibleRect | kUFRTrackingEnabledDuringMouseDrag;
            _window = window;
            _content = content;
            _trackingArea = [(id<UFRPCCursorAppKit>)[NSClassFromString(@"NSTrackingArea") alloc]
                initWithRect:CGRectZero options:options owner:self userInfo:nil];
            [content addTrackingArea:_trackingArea];
        }
    }
    [self refreshCursorForExplicitEvent:NO];
}

- (void)cursorUpdate:(id)event
{
    (void)event;
    [self refreshCursorForExplicitEvent:YES];
}

- (void)mouseEntered:(id)event
{
    (void)event;
    [self refreshCursorForExplicitEvent:YES];
}

- (void)mouseExited:(id)event
{
    (void)event;
    [self refreshCursorForExplicitEvent:NO];
}

- (void)windowStateChanged:(NSNotification*)notification
{
    (void)notification;
    [self updateWindow];
}

- (void)windowStateLost:(NSNotification*)notification
{
    NSString* name = notification.name;
    id object = notification.object;
    const bool appLostActive =
        [name isEqualToString:@"NSApplicationWillResignActiveNotification"] ||
        [name isEqualToString:@"NSApplicationDidResignActiveNotification"] ||
        [name isEqualToString:UIApplicationWillResignActiveNotification] ||
        [name isEqualToString:UIApplicationDidEnterBackgroundNotification];
    const bool relatedWindow = object && (
        object == _window ||
        object == _unityView.window ||
        object == _unityView.window.windowScene);
    if (appLostActive || relatedWindow) {
        [self detachTrackingArea];
        [self restoreArrow];
    }
}

- (void)stop
{
    [NSNotificationCenter.defaultCenter removeObserver:self];
    [self detachTrackingArea];
    [self restoreArrow];
}
@end

static void ufr_pc_cursor_stop(void);

static void ufr_pc_cursor_tick(void)
{
    if (cfg_observe()) {
        ufr_pc_cursor_stop();
        return;
    }
    if (!g_pcCursorTracker) {
        UFRPCCursorTracker* tracker = [UFRPCCursorTracker new];
        if (!tracker) return;
        g_pcCursorTracker = tracker;
    }
    [g_pcCursorTracker updateWindow];
}

static void ufr_pc_cursor_stop(void)
{
    [g_pcCursorTracker stop];
    g_pcCursorTracker = nil;
    ufr_pc_cursor_uninstall_hooks();
}

#else

static void ufr_pc_cursor_tick(void) {}
static void ufr_pc_cursor_stop(void) {}

#endif
