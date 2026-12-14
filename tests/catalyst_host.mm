#import <Foundation/Foundation.h>
#import <dispatch/dispatch.h>
#import <objc/runtime.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
extern "C" int fake_verify(bool force, bool observe);
extern "C" void fake_mark_runtime_ready(void);
extern "C" bool fake_frame_rate_before_override(bool observe);
extern "C" bool fake_frame_rate_after_override(bool observe);
extern "C" bool fake_texture_before_override(const char* mode);
extern "C" bool fake_texture_after_override(const char* mode);
extern "C" bool fake_frame_pacing_matches(int targetFPS, int targetVSync);
extern "C" void fake_unity_set_focus(bool focused);

@interface UFRFixtureApplication : NSObject
@property(nonatomic) NSInteger applicationState;
@end
@implementation UFRFixtureApplication
@end

static bool background_write_matches(int after)
{
    NSString* path = [NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-frame.status.json"];
    NSData* data = [NSData dataWithContentsOfFile:path];
    NSDictionary* report = data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nullptr] : nil;
    const char* fingerprint = getenv("UFR_FIXTURE_SOURCE_SHA");
    id write = report[@"backgroundFrameRateWrite"];
    if ([report[@"pid"] intValue] != getpid() || ![write isKindOfClass:NSDictionary.class] ||
        (fingerprint && ![report[@"sourceSHA256"] isEqualToString:@(fingerprint)])) {
        puts("FAIL: background write status missing from current process or build");
        return false;
    }
    return [write[@"requested"] isEqual:@15] && [write[@"setterSucceeded"] boolValue] &&
           [write[@"after"] isEqual:@(after)];
}

static void test_background_pacing(bool useUnityFocus, bool clamp = false)
{
    Class application = NSClassFromString(@"UIApplication");
    Method shared = class_getClassMethod(application, sel_registerName("sharedApplication"));
    if (!shared) { puts("FAIL: Catalyst UIApplication is unavailable"); exit(1); }
    auto* fixture = [UFRFixtureApplication new];
    method_setImplementation(shared, imp_implementationWithBlock(^id(id ignored) {
        (void)ignored;
        return fixture;
    }));
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 1800 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        fake_mark_runtime_ready();
    });
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 3900 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        if (!fake_frame_pacing_matches(120, 2)) exit(1);
        if (useUnityFocus) fake_unity_set_focus(false);
        else fixture.applicationState = 1; // UIApplicationStateInactive
    });
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 5400 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        if (!fake_frame_pacing_matches(clamp ? 60 : 15, 0) || !background_write_matches(clamp ? 60 : 15)) exit(1);
        if (useUnityFocus) fake_unity_set_focus(true);
        else fixture.applicationState = 0; // UIApplicationStateActive
    });
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 6900 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        const bool restored = fake_frame_pacing_matches(120, 2);
        printf("%s: Catalyst pacing across a simulated %s focus transition%s\n",
               restored ? "PASS" : "FAIL", useUnityFocus ? "Unity" : "UIKit", clamp ? " with a clamped setter" : "");
        exit(restored ? 0 : 1);
    });
    dispatch_main();
}
int main(int argc, const char** argv)
{
    if (argc > 1 && !strcmp(argv[1], "background-pacing")) test_background_pacing(false);
    if (argc > 1 && !strcmp(argv[1], "unity-focus-pacing")) test_background_pacing(true);
    if (argc > 1 && !strcmp(argv[1], "unity-clamped-pacing")) test_background_pacing(true, true);
    bool observe = argc > 1 && (!strcmp(argv[1], "observe") || !strcmp(argv[1], "json-config") || !strcmp(argv[1], "textures-global-observe"));
    bool force = argc > 1 && (!strcmp(argv[1], "force") || !strcmp(argv[1], "native-cap"));
    // domain_get fails before initialization, so the fixture starts the runtime after the plugin’s minimum delay.
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 1800 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        fake_mark_runtime_ready();
    });
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 3500 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        if (!fake_frame_rate_before_override(observe) || !fake_texture_before_override(argc > 1 ? argv[1] : "unknown")) {
            puts("FAIL: redundant FPS/vSync setter calls"); exit(1);
        }
    });
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 4500 * NSEC_PER_MSEC), dispatch_get_main_queue(), ^{
        int ok = fake_verify(force, observe) && fake_frame_rate_after_override(observe) &&
                 fake_texture_after_override(argc > 1 ? argv[1] : "unknown");
        printf("%s: Catalyst dylib constructor / IL2CPP thread attachment / direct entry calls / mode=%s\n",
               ok ? "PASS" : "FAIL", argc > 1 ? argv[1] : "unknown");
        exit(ok ? 0 : 1);
    });
    dispatch_main();
}
