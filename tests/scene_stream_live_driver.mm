// Test-only loader for the exact production scene guard in an already-running
// inspected game. No constructor, timer, extra render/input hooks or dlclose.
#import <Foundation/Foundation.h>
#import <CoreGraphics/CoreGraphics.h>
#import <libkern/OSCacheControl.h>
#include <sys/mman.h>
#include <unistd.h>
#include <cstdio>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <dlfcn.h>
#include <algorithm>
#include <atomic>
static std::atomic<bool> g_guardStopping{false};
static void ULog(const char* format,...)
{
    if(g_guardStopping.load()) return;
    va_list args;va_start(args,format);
    NSString* text=[[NSString alloc] initWithFormat:[NSString stringWithUTF8String:format] arguments:args];
    va_end(args);NSLog(@"UFRSceneLive %@",text);
}
#include "../UFRNativeTrace.hpp"
#include "../UFRNativeResolutionGuard.hpp"
#include "../UFRNativeSceneStreamingGuard.hpp"
static void scene_live_stop()
{
    g_guardStopping.store(true,std::memory_order_release);
    g_hgSceneStreamEnabled.store(false,std::memory_order_release);
}
extern "C" __attribute__((visibility("default"))) int ufr_scene_live_set(int enabled,int radius)
{
    if(!pthread_main_np() || g_guardStopping.load() ||
       ![NSBundle.mainBundle.bundleIdentifier isEqualToString:@"com.gryphline.endfield.ios"]) return 0;
    static dispatch_once_t once;
    dispatch_once(&once,^{
        [[NSNotificationCenter defaultCenter] addObserverForName:@"UIApplicationWillTerminateNotification"
            object:nil queue:nil usingBlock:^(NSNotification*){scene_live_stop();}];
        atexit(scene_live_stop);
    });
    if(enabled>=0) ufr_hg_scene_stream_tick(enabled!=0,radius);
    NSDictionary* status=@{@"pid":@(getpid()),@"timeUTC":[[NSISO8601DateFormatter new] stringFromDate:[NSDate date]],
        @"driver":@"test-only exact production header; loaded for current process only",
        @"scene":ufr_hg_scene_stream_status()};
    NSData* data=[NSJSONSerialization dataWithJSONObject:status options:NSJSONWritingPrettyPrinted error:nullptr];
    [data writeToFile:[NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-scene-stream-live-status.json"]
        options:NSDataWritingAtomic error:nullptr];
    return g_hgSceneStreamInstalled ? 1 : 0;
}
