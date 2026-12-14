#import <Foundation/Foundation.h>
#import <CoreGraphics/CoreGraphics.h>
#import <objc/runtime.h>

#include <cstdio>
#include <cstdlib>

// Strictly separate UIKit types (UIWindow has .hidden, NO -isVisible) from
// AppKit types (NSWindow/UINSWindow has -isVisible, NO .hidden) so tests catch
// any Catalyst cross-framework selector mistake immediately.

@class UFRTestUIWindow;
@class UFRTestUIScene;

@interface UFRTestUIView : NSObject
@property(nonatomic, weak) UFRTestUIWindow* window;
@property(nonatomic, strong) NSMutableArray<UFRTestUIView*>* subviews;
@end

@implementation UFRTestUIView
- (instancetype)init
{
    self = [super init];
    if (!self) return nil;
    _subviews = [NSMutableArray array];
    return self;
}
@end

@interface UnityView : UFRTestUIView
@end
@implementation UnityView
@end

@interface UFRTestUIScene : NSObject
@property(nonatomic) NSInteger activationState;
@end
@implementation UFRTestUIScene
@end

@interface UFRTestUIWindow : UFRTestUIView
@property(nonatomic, getter=isHidden) BOOL hidden;
@property(nonatomic, weak) UFRTestUIScene* windowScene;
@end
@implementation UFRTestUIWindow
@end

@interface UFRTestUIWindowScene : UFRTestUIScene
@property(nonatomic, strong) UFRTestUIWindow* keyWindow;
@property(nonatomic, strong) NSArray<UFRTestUIWindow*>* windows;
@end
@implementation UFRTestUIWindowScene
@end

@interface UFRTestNSView : NSObject
@property(nonatomic, strong) NSMutableArray* trackingAreas;
@property(nonatomic) CGRect bounds;
@property(nonatomic) CGRect visibleRect;
- (void)addTrackingArea:(id)area;
- (void)removeTrackingArea:(id)area;
- (CGPoint)convertPoint:(CGPoint)point fromView:(id)view;
- (CGRect)convertRect:(CGRect)rect fromView:(id)view;
@end

@implementation UFRTestNSView
- (instancetype)init
{
    self = [super init];
    if (!self) return nil;
    _trackingAreas = [NSMutableArray array];
    return self;
}
- (void)addTrackingArea:(id)area
{
    if (area) [_trackingAreas addObject:area];
}
- (void)removeTrackingArea:(id)area
{
    if (area) [_trackingAreas removeObjectIdenticalTo:area];
}
- (CGPoint)convertPoint:(CGPoint)point fromView:(id)view
{
    (void)view;
    return point;
}
- (CGRect)convertRect:(CGRect)rect fromView:(id)view
{
    (void)view;
    return rect;
}
@end

static NSInteger gTestHitWindowNumber = 0;

@interface UFRTestNSWindow : NSObject
@property(nonatomic, getter=isVisible) BOOL visible;
@property(nonatomic, getter=isMainWindow) BOOL mainWindow;
@property(nonatomic) BOOL canBecomeMainWindow;
@property(nonatomic) NSInteger windowNumber;
@property(nonatomic, strong) UFRTestNSView* contentView;
@property(nonatomic) CGPoint mouseLocationOutsideOfEventStream;
@property(nonatomic) CGRect contentLayoutRect;
@property(nonatomic) BOOL exposesContentLayoutRect;
+ (NSInteger)windowNumberAtPoint:(CGPoint)point belowWindowWithWindowNumber:(NSInteger)number;
- (CGPoint)convertPointToScreen:(CGPoint)point;
- (BOOL)respondsToSelector:(SEL)selector;
@end

@implementation UFRTestNSWindow
+ (NSInteger)windowNumberAtPoint:(CGPoint)point belowWindowWithWindowNumber:(NSInteger)number
{
    (void)point;
    (void)number;
    return gTestHitWindowNumber;
}
- (instancetype)init
{
    self = [super init];
    if (!self) return nil;
    _visible = YES;
    _canBecomeMainWindow = YES;
    _exposesContentLayoutRect = YES;
    return self;
}
- (CGPoint)convertPointToScreen:(CGPoint)point { return point; }
- (BOOL)respondsToSelector:(SEL)selector
{
    if (sel_isEqual(selector, @selector(contentLayoutRect))) return _exposesContentLayoutRect;
    return [super respondsToSelector:selector];
}
@end

@interface UFRTestUINSWindow : UFRTestNSWindow
@end
@implementation UFRTestUINSWindow
@end

@interface UFRTestUIApplication : NSObject
@property(nonatomic, strong) NSArray<UFRTestUIScene*>* connectedScenes;
+ (instancetype)sharedApplication;
@end

static UFRTestUIApplication* gTestUIApp;

@implementation UFRTestUIApplication
+ (instancetype)sharedApplication
{
    if (!gTestUIApp) gTestUIApp = [UFRTestUIApplication new];
    return gTestUIApp;
}
- (instancetype)init
{
    self = [super init];
    if (!self) return nil;
    _connectedScenes = @[];
    return self;
}
@end

@interface UFRTestNSApplication : NSObject
@property(nonatomic, getter=isActive) BOOL active;
@property(nonatomic, strong) UFRTestNSWindow* keyWindow;
@property(nonatomic, strong) NSArray<UFRTestNSWindow*>* windows;
+ (instancetype)sharedApplication;
@end

static UFRTestNSApplication* gTestNSApp;

@implementation UFRTestNSApplication
+ (instancetype)sharedApplication
{
    if (!gTestNSApp) gTestNSApp = [UFRTestNSApplication new];
    return gTestNSApp;
}
- (instancetype)init
{
    self = [super init];
    if (!self) return nil;
    _active = YES;
    _windows = @[];
    return self;
}
@end

@interface UFRTestNSImage : NSObject
@property(nonatomic) CGSize size;
- (instancetype)initWithData:(NSData*)data;
@end

@implementation UFRTestNSImage
- (instancetype)init
{
    self = [super init];
    if (!self) return nil;
    _size = CGSizeMake(58, 58);
    return self;
}
- (instancetype)initWithData:(NSData*)data
{
    (void)data;
    return [self init];
}
@end

@interface UFRTestNSCursor : NSObject
@property(nonatomic, strong) UFRTestNSImage* image;
@property(nonatomic) NSInteger type;
+ (instancetype)arrowCursor;
+ (instancetype)currentCursor;
+ (instancetype)currentSystemCursor;
+ (instancetype)cursorWithSize:(CGSize)size type:(NSInteger)type;
- (instancetype)initWithImage:(id)image hotSpot:(CGPoint)hotSpot;
- (void)set;
- (void)_reallySet;
- (id)image;
- (CGSize)size;
@end

static UFRTestNSCursor* gTestArrowCursor;
static UFRTestNSCursor* gTestCurrentCursor;
static UFRTestNSCursor* gTestSystemCursor;
static uint32_t gTestCursorSeed = 1;
static BOOL gTestAcceptCursorSubmission = YES;
static NSUInteger gTestSetBodyCalls = 0;
static NSUInteger gTestReallySetBodyCalls = 0;

@implementation UFRTestNSCursor
+ (instancetype)cursorWithSize:(CGSize)size type:(NSInteger)type
{
    UFRTestNSCursor* cursor = [UFRTestNSCursor new];
    UFRTestNSImage* image = [UFRTestNSImage new];
    image.size = size;
    cursor.image = image;
    cursor.type = type;
    return cursor;
}
+ (instancetype)arrowCursor
{
    if (!gTestArrowCursor)
        gTestArrowCursor = [UFRTestNSCursor cursorWithSize:CGSizeMake(24, 24) type:0];
    return gTestArrowCursor;
}
+ (instancetype)currentCursor { return gTestCurrentCursor; }
+ (instancetype)currentSystemCursor { return gTestSystemCursor; }
- (instancetype)initWithImage:(id)image hotSpot:(CGPoint)hotSpot
{
    (void)hotSpot;
    self = [super init];
    if (!self) return nil;
    _image = image;
    _type = 0;
    return self;
}
- (void)set
{
    ++gTestSetBodyCalls;
    [self _reallySet];
}
- (void)_reallySet
{
    ++gTestReallySetBodyCalls;
    gTestCurrentCursor = self;
    if (gTestAcceptCursorSubmission) {
        gTestSystemCursor = self;
        ++gTestCursorSeed;
    }
}
- (id)image { return _image; }
- (CGSize)size { return _image.size; }
@end

@interface UFRTestUINSCursor : UFRTestNSCursor
@end

@implementation UFRTestUINSCursor
+ (instancetype)arrowCursor
{
    static UFRTestUINSCursor* cursor;
    if (!cursor) {
        cursor = [UFRTestUINSCursor new];
        UFRTestNSImage* image = [UFRTestNSImage new];
        image.size = CGSizeMake(24, 24);
        cursor.image = image;
        cursor.type = 0;
    }
    return cursor;
}
@end

@interface UFRTestNSTrackingArea : NSObject
@property(nonatomic, weak) id owner;
- (instancetype)initWithRect:(CGRect)rect options:(NSUInteger)options owner:(id)owner userInfo:(NSDictionary*)info;
@end

@implementation UFRTestNSTrackingArea
- (instancetype)initWithRect:(CGRect)rect options:(NSUInteger)options owner:(id)owner userInfo:(NSDictionary*)info
{
    (void)rect;
    (void)options;
    (void)info;
    self = [super init];
    if (!self) return nil;
    _owner = owner;
    return self;
}
@end

static BOOL gTestUINSWindowAvailable = YES;
static BOOL gTestStopping = NO;
static BOOL gTestObserve = NO;

static Class ufr_test_class(NSString* name)
{
    if ([name isEqualToString:@"NSApplication"]) return UFRTestNSApplication.class;
    if ([name isEqualToString:@"NSCursor"]) return UFRTestNSCursor.class;
    if ([name isEqualToString:@"NSImage"]) return UFRTestNSImage.class;
    if ([name isEqualToString:@"NSWindow"]) return UFRTestNSWindow.class;
    if ([name isEqualToString:@"NSTrackingArea"]) return UFRTestNSTrackingArea.class;
    if ([name isEqualToString:@"UINSCursor"]) return UFRTestUINSCursor.class;
    if ([name isEqualToString:@"UINSWindow"])
        return gTestUINSWindowAvailable ? UFRTestUINSWindow.class : Nil;
    return Nil;
}

static UFRTestUIView* ufr_desktop_find_view(UFRTestUIView* root, Class wanted)
{
    if (!root || !wanted) return nil;
    if ([root isKindOfClass:wanted]) return root;
    for (UFRTestUIView* child in root.subviews) {
        if (UFRTestUIView* match = ufr_desktop_find_view(child, wanted)) return match;
    }
    return nil;
}

static bool ufr_runtime_stopping(void) { return gTestStopping; }
static bool cfg_observe(void) { return gTestObserve; }

#undef TARGET_OS_MACCATALYST
#define TARGET_OS_MACCATALYST 1
#define UFR_DESKTOP_HAS_UI 1
#define UIApplication UFRTestUIApplication
#define UIWindow UFRTestUIWindow
#define UIWindowScene UFRTestUIWindowScene
#define UIScene UFRTestUIScene
#define UIView UFRTestUIView
#define UISceneActivationStateForegroundActive 0
#define UIWindowDidBecomeKeyNotification @"UIWindowDidBecomeKeyNotification"
#define UIWindowDidResignKeyNotification @"UIWindowDidResignKeyNotification"
#define UIApplicationDidBecomeActiveNotification @"UIApplicationDidBecomeActiveNotification"
#define UIApplicationDidFinishLaunchingNotification @"UIApplicationDidFinishLaunchingNotification"
#define UIApplicationWillResignActiveNotification @"UIApplicationWillResignActiveNotification"
#define UIApplicationDidEnterBackgroundNotification @"UIApplicationDidEnterBackgroundNotification"
#define UISceneDidActivateNotification @"UISceneDidActivateNotification"
#define UISceneWillDeactivateNotification @"UISceneWillDeactivateNotification"
#define NSClassFromString(name) ufr_test_class(name)

#include "../UFRPCCursor.hpp"

#undef NSClassFromString
#undef UISceneWillDeactivateNotification
#undef UISceneDidActivateNotification
#undef UIApplicationDidEnterBackgroundNotification
#undef UIApplicationWillResignActiveNotification
#undef UIApplicationDidFinishLaunchingNotification
#undef UIApplicationDidBecomeActiveNotification
#undef UIWindowDidResignKeyNotification
#undef UIWindowDidBecomeKeyNotification
#undef UISceneActivationStateForegroundActive
#undef UIView
#undef UIScene
#undef UIWindowScene
#undef UIWindow
#undef UIApplication
#undef UFR_DESKTOP_HAS_UI
#undef TARGET_OS_MACCATALYST

@interface UFRPCCursorTracker (UFRPCTestActions)
- (void)cursorUpdate:(id)event;
- (void)mouseEntered:(id)event;
@end

static int gFailures = 0;

static void Check(bool condition, const char* message)
{
    if (condition) {
        std::printf("PASS: %s\n", message);
    } else {
        std::printf("FAIL: %s\n", message);
        ++gFailures;
    }
}

static UFRTestUIWindowScene* gTestScene;
static UFRTestUIWindow* gTestUIWindow;
static UFRTestUINSWindow* gTestHost;
static UFRTestNSView* gTestContent;
static UnityView* gTestUnityView;

static uint32_t ufr_test_cursor_seed(void) { return gTestCursorSeed; }

static bool IsGameCursor(id cursor)
{
    if (!cursor || cursor == [UFRTestNSCursor arrowCursor]) return false;
    UFRTestNSImage* image = [(UFRTestNSCursor*)cursor image];
    return image.size.width == 58 && image.size.height == 58;
}

static void ResetCursorState(void)
{
    gTestCurrentCursor = [UFRTestNSCursor arrowCursor];
    gTestSystemCursor = gTestCurrentCursor;
    gTestCursorSeed = 100;
    gTestAcceptCursorSubmission = YES;
    gTestSetBodyCalls = 0;
    gTestReallySetBodyCalls = 0;
    g_ufrPCCursorSeedGetterTestingEnabled = true;
    g_ufrPCCursorSeedGetterForTesting = ufr_test_cursor_seed;
}

static void Setup(bool includeUINSClass)
{
    ufr_pc_cursor_stop();
    gTestStopping = NO;
    gTestObserve = NO;
    gTestUINSWindowAvailable = includeUINSClass;
    ResetCursorState();

    gTestUIApp = [UFRTestUIApplication new];
    gTestNSApp = [UFRTestNSApplication new];
    gTestNSApp.active = YES;

    gTestScene = [UFRTestUIWindowScene new];
    gTestScene.activationState = 0;

    gTestUIWindow = [UFRTestUIWindow new];
    gTestUIWindow.hidden = NO;
    gTestUIWindow.windowScene = gTestScene;

    gTestUnityView = [UnityView new];
    gTestUnityView.window = gTestUIWindow;
    [gTestUIWindow.subviews addObject:gTestUnityView];

    gTestScene.keyWindow = gTestUIWindow;
    gTestScene.windows = @[gTestUIWindow];
    gTestUIApp.connectedScenes = @[gTestScene];

    gTestHost = [UFRTestUINSWindow new];
    gTestHost.visible = YES;
    gTestHost.mainWindow = YES;
    gTestHost.canBecomeMainWindow = YES;
    gTestHost.windowNumber = 41;
    gTestHost.mouseLocationOutsideOfEventStream = CGPointMake(600, 400);
    gTestHost.contentLayoutRect = CGRectMake(0, 0, 1366, 854);

    gTestContent = [UFRTestNSView new];
    gTestContent.bounds = CGRectMake(0, 0, 1366, 854);
    gTestContent.visibleRect = CGRectMake(0, 0, 1366, 882);
    gTestHost.contentView = gTestContent;

    gTestNSApp.keyWindow = gTestHost;
    gTestNSApp.windows = @[gTestHost];
    gTestHitWindowNumber = gTestHost.windowNumber;
}

static void Post(NSString* name, id object)
{
    [NSNotificationCenter.defaultCenter postNotificationName:name object:object];
}

static void TestSwizzleAndWindowServerDrift(void)
{
    Setup(true);
    ufr_pc_cursor_tick();
    Check(IsGameCursor([UFRTestNSCursor currentCursor]), "-set hook applies the PC cursor");
    Check(gTestContent.trackingAreas.count == 1, "tracking area binds to the game content view");

    const NSUInteger applied = gTestReallySetBodyCalls;
    ufr_pc_cursor_tick();
    Check(gTestReallySetBodyCalls == applied, "steady 1Hz tick does not resubmit the cursor");

    gTestSystemCursor = [UFRTestNSCursor arrowCursor];
    ++gTestCursorSeed;
    ufr_pc_cursor_tick();
    Check(gTestReallySetBodyCalls > applied, "WindowServer seed drift reapplies the PC cursor");
    Check(IsGameCursor([UFRTestNSCursor currentCursor]), "drift repair leaves the PC cursor selected");
    Check([UFRTestNSCursor currentSystemCursor] == [UFRTestNSCursor currentCursor],
          "drift repair commits to the WindowServer cursor");

    const NSUInteger beforeExplicit = gTestReallySetBodyCalls;
    [g_pcCursorTracker cursorUpdate:nil];
    Check(gTestReallySetBodyCalls > beforeExplicit, "cursorUpdate forces a reapply");
    const NSUInteger beforeEntered = gTestReallySetBodyCalls;
    [g_pcCursorTracker mouseEntered:nil];
    Check(gTestReallySetBodyCalls > beforeEntered, "mouseEntered forces a reapply");

    UFRTestNSCursor* ibeam = [UFRTestNSCursor cursorWithSize:CGSizeMake(24, 24) type:1];
    gTestCurrentCursor = ibeam;
    gTestSystemCursor = ibeam;
    ++gTestCursorSeed;
    const NSUInteger beforeIBeam = gTestReallySetBodyCalls;
    ufr_pc_cursor_tick();
    Check([UFRTestNSCursor currentCursor] == ibeam, "legitimate IBeam cursor is not overwritten");
    Check(gTestReallySetBodyCalls == beforeIBeam, "non-arrow cursor causes no submission");

    gTestCurrentCursor = [UFRTestUINSCursor arrowCursor];
    gTestSystemCursor = [UFRTestNSCursor arrowCursor];
    ufr_pc_cursor_tick();
    Check(IsGameCursor([UFRTestNSCursor currentCursor]),
          "Catalyst UINSCursor default arrow is recognized");

    gTestCurrentCursor = [UFRTestNSCursor arrowCursor];
    gTestSystemCursor = gTestCurrentCursor;
    ++gTestCursorSeed;
    [[UFRTestUINSCursor arrowCursor] _reallySet];
    Check(IsGameCursor([UFRTestNSCursor currentCursor]),
          "direct _reallySet override bypass is intercepted");

    gTestCurrentCursor = [UFRTestNSCursor arrowCursor];
    gTestSystemCursor = gTestCurrentCursor;
    ++gTestCursorSeed;
    [[UFRTestUINSCursor arrowCursor] set];
    Check(IsGameCursor([UFRTestNSCursor currentCursor]),
          "normal -set override path is intercepted");
}

static void TestFailedCommitAndSizeFallback(void)
{
    Setup(true);
    gTestAcceptCursorSubmission = NO;
    ufr_pc_cursor_tick();
    Check(IsGameCursor([UFRTestNSCursor currentCursor]),
          "failed WindowServer commit still leaves AppKit reporting the PC cursor");
    Check([UFRTestNSCursor currentSystemCursor] == [UFRTestNSCursor arrowCursor],
          "failed WindowServer commit remains visibly a system arrow");

    const NSUInteger beforeRetry = gTestReallySetBodyCalls;
    ufr_pc_cursor_tick();
    Check(gTestReallySetBodyCalls > beforeRetry,
          "unconfirmed commit retries on the next refresh");

    g_ufrPCCursorSeedGetterTestingEnabled = true;
    g_ufrPCCursorSeedGetterForTesting = nullptr;
    gTestAcceptCursorSubmission = YES;
    ufr_pc_cursor_tick();
    const NSUInteger beforeStable = gTestReallySetBodyCalls;
    ufr_pc_cursor_tick();
    Check(gTestReallySetBodyCalls == beforeStable,
          "size fallback does not resubmit a stable cursor");

    gTestSystemCursor = [UFRTestNSCursor arrowCursor];
    ufr_pc_cursor_tick();
    Check(gTestReallySetBodyCalls > beforeStable,
          "system cursor size mismatch repairs drift without a seed symbol");
}

static void TestContentAndHostBinding(void)
{
    Setup(true);
    gTestHost.mouseLocationOutsideOfEventStream = CGPointMake(600, 860);
    ufr_pc_cursor_tick();
    Check(!IsGameCursor([UFRTestNSCursor currentCursor]),
          "28pt title bar inside visibleRect is not game content");

    gTestHost.mouseLocationOutsideOfEventStream = CGPointMake(600, 400);
    ufr_pc_cursor_tick();
    Check(IsGameCursor([UFRTestNSCursor currentCursor]),
          "game content below the title bar receives the PC cursor");

    gTestHost.contentLayoutRect = CGRectMake(0, 0, 1366, 700);
    gTestHost.mouseLocationOutsideOfEventStream = CGPointMake(600, 760);
    ufr_pc_cursor_tick();
    Check(!IsGameCursor([UFRTestNSCursor currentCursor]),
          "contentLayoutRect constrains the hit region");

    gTestHost.contentLayoutRect = CGRectMake(0, 0, 1366, 854);
    gTestHost.mouseLocationOutsideOfEventStream = CGPointMake(600, 400);
    ufr_pc_cursor_tick();

    UFRTestNSWindow* auxiliary = [UFRTestNSWindow new];
    auxiliary.visible = YES;
    auxiliary.canBecomeMainWindow = YES;
    auxiliary.windowNumber = 99;
    gTestNSApp.windows = @[gTestHost, auxiliary];
    ufr_pc_cursor_tick();
    Check(IsGameCursor([UFRTestNSCursor currentCursor]),
          "non-UINS auxiliary AppKit window does not break host binding");

    // Simulate UITextEffectsWindow becoming UIKit keyWindow (distinct UIWindow
    // class without AppKit -isVisible!) while the host UINSWindow stays main.
    UFRTestUIWindow* textEffects = [UFRTestUIWindow new];
    textEffects.hidden = NO;
    textEffects.windowScene = gTestScene;
    gTestScene.windows = @[textEffects, gTestUIWindow];
    gTestScene.keyWindow = textEffects;
    Post(@"UIWindowDidResignKeyNotification", gTestUIWindow);
    Check(IsGameCursor([UFRTestNSCursor currentCursor]),
          "UITextEffects key window falls back to the scene Unity UIWindow without crashing or flickering");
    Check(gTestContent.trackingAreas.count == 1,
          "fallback retains the real UINS host tracking area");

    UFRTestUIWindowScene* secondScene = [UFRTestUIWindowScene new];
    secondScene.activationState = 0;
    secondScene.windows = @[];
    gTestUIApp.connectedScenes = @[gTestScene, secondScene];
    ufr_pc_cursor_tick();
    Check(!IsGameCursor([UFRTestNSCursor currentCursor]),
          "multiple active UIWindowScenes disable cursor binding");
    Check(gTestContent.trackingAreas.count == 0,
          "multiple active scenes detach tracking");

    gTestUIApp.connectedScenes = @[gTestScene];
    gTestScene.keyWindow = gTestUIWindow;
    gTestScene.windows = @[gTestUIWindow];
    gTestNSApp.keyWindow = gTestHost;
    gTestNSApp.windows = @[gTestHost];
    ufr_pc_cursor_tick();

    UFRTestUINSWindow* secondHost = [UFRTestUINSWindow new];
    secondHost.visible = YES;
    secondHost.windowNumber = 42;
    gTestNSApp.windows = @[gTestHost, secondHost];
    ufr_pc_cursor_tick();
    Check(!IsGameCursor([UFRTestNSCursor currentCursor]),
          "multiple visible UINS hosts disable cursor binding");

    // Non-main UINSWindow must not claim cursor ownership.
    gTestNSApp.windows = @[gTestHost];
    gTestHost.mainWindow = NO;
    ufr_pc_cursor_tick();
    Check(!IsGameCursor([UFRTestNSCursor currentCursor]),
          "non-main UINSWindow does not claim game cursor");
}

static void TestAppKitNotifications(void)
{
    Setup(true);
    ufr_pc_cursor_tick();
    Check(IsGameCursor([UFRTestNSCursor currentCursor]), "notification test starts with PC cursor");

    Post(@"NSApplicationWillResignActiveNotification", gTestNSApp);
    Check(!IsGameCursor([UFRTestNSCursor currentCursor]),
          "NSApplicationWillResignActive restores the arrow");
    Check(gTestContent.trackingAreas.count == 0,
          "NSApplicationWillResignActive detaches tracking");

    Post(@"NSApplicationDidBecomeActiveNotification", gTestNSApp);
    Check(IsGameCursor([UFRTestNSCursor currentCursor]),
          "NSApplicationDidBecomeActive rebinds the PC cursor");
    Check(gTestContent.trackingAreas.count == 1,
          "NSApplicationDidBecomeActive restores tracking");

    Post(@"NSWindowDidEnterFullScreenNotification", gTestHost);
    Post(@"NSWindowDidExitFullScreenNotification", gTestHost);
    Check(IsGameCursor([UFRTestNSCursor currentCursor]),
          "full-screen transition notifications preserve the PC cursor");

    Post(@"NSWindowDidResignMainNotification", gTestHost);
    Check(!IsGameCursor([UFRTestNSCursor currentCursor]),
          "NSWindowDidResignMain restores the arrow");

    Post(@"NSWindowDidBecomeMainNotification", gTestHost);
    Check(IsGameCursor([UFRTestNSCursor currentCursor]),
          "NSWindowDidBecomeMain rebinds the PC cursor");

    Post(@"NSApplicationDidResignActiveNotification", gTestNSApp);
    Check(!IsGameCursor([UFRTestNSCursor currentCursor]),
          "NSApplicationDidResignActive restores the arrow");
}

static void TestStopCleanup(void)
{
    Setup(true);
    ufr_pc_cursor_tick();
    Check(IsGameCursor([UFRTestNSCursor currentCursor]), "cleanup test starts with PC cursor");
    Check(g_pcCursorHooksInstalled, "cleanup test installs cursor hooks");

    ufr_pc_cursor_stop();
    Check(!IsGameCursor([UFRTestNSCursor currentCursor]),
          "stop restores the system arrow");
    Check(gTestContent.trackingAreas.count == 0, "stop removes the tracking area");
    Check(!g_pcCursorHooksInstalled, "stop uninstalls cursor hooks");

    gTestCurrentCursor = [UFRTestNSCursor arrowCursor];
    [[UFRTestUINSCursor arrowCursor] set];
    Check([UFRTestNSCursor currentCursor] == [UFRTestUINSCursor arrowCursor],
          "after stop, -set passes through without replacement");

    ufr_pc_cursor_tick();
    Check(IsGameCursor([UFRTestNSCursor currentCursor]), "tick can restart after stop");
    ufr_pc_cursor_stop();
    ufr_pc_cursor_stop();
    Check(!IsGameCursor([UFRTestNSCursor currentCursor]),
          "repeated stop remains idempotent and restores the arrow");
}

int main(void)
{
    @autoreleasepool {
        TestSwizzleAndWindowServerDrift();
        TestFailedCommitAndSizeFallback();
        TestContentAndHostBinding();
        TestAppKitNotifications();
        TestStopCleanup();
        ufr_pc_cursor_stop();
    }
    if (gFailures) {
        std::printf("FAIL: %d pc cursor checks failed\n", gFailures);
        return 1;
    }
    std::printf("PASS: all PC cursor checks\n");
    return 0;
}
