// Persistent companion to the existing full-feature plugin. It modifies real
// native requests only on the inspected build and never substitutes getters.
#import <Foundation/Foundation.h>
#import <CoreGraphics/CoreGraphics.h>
#import <libkern/OSCacheControl.h>
#import <dispatch/dispatch.h>
#include <sys/mman.h>
#include <unistd.h>
#include <cstdio>
#include <cstdarg>
#include <cstdlib>
#include <cstring>
#include <cerrno>
#include <cmath>
#include <dlfcn.h>
#include <algorithm>
#include <atomic>

static std::atomic<bool> g_guardStopping{false};

#ifndef UFR_BUILD_SOURCE_SHA
#define UFR_BUILD_SOURCE_SHA "development"
#endif
static void ULog(const char* format,...)
{
    if(g_guardStopping.load(std::memory_order_acquire)) return;
    va_list args;va_start(args,format);
    NSString* message=[[NSString alloc] initWithFormat:[NSString stringWithUTF8String:format] arguments:args];
    va_end(args);
    NSLog(@"UFRResolutionGuard %@",message);
    NSString* path=[NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-resolution-guard.log"];
    FILE* file=fopen(path.fileSystemRepresentation,"a");
    if(file){fprintf(file,"%.3f %s\n",NSDate.date.timeIntervalSince1970,message.UTF8String);fclose(file);}
}
#include "UFRNativeTrace.hpp"
#include "UFRNativeResolutionGuard.hpp"
#include "UFRNativeLODGuard.hpp"
#include "UFRNativeSceneStreamingGuard.hpp"
#include "UFRLegacyLODDelegation.hpp"

static unsigned g_guardLegacyLODAttempts=0;
static bool g_guardMainLODIdentityChecked=false;
static void guard_identify_lod_main(void)
{
    if(g_guardMainLODIdentityChecked) return;
    ufr_hg_lod_find_managed_bridge();
    if(g_hgLODManagedRawBridge.load()){
        g_hgLODLegacyParentPulseVerified.store(false);
        g_guardMainLODIdentityChecked=true;return;
    }
    const auto* main=ufr_legacy_lod_loaded_image();
    if(!main) return;
    UFRLegacyLODDiskProof proof;
    // Apply the legacy pulse heuristic only to the positively identified old
    // image AND full resident disk file. Unknown builds preserve raw8 requests.
    bool legacy=ufr_legacy_lod_image_identity(main) && ufr_legacy_lod_read_disk_proof(proof);
    g_hgLODLegacyParentPulseVerified.store(legacy);
    g_guardMainLODIdentityChecked=true;
}
static void guard_delegate_legacy_lod(void)
{
    ufr_hg_lod_find_managed_bridge();
    if(g_hgLODManagedRawBridge.load()) return;
    if(!g_hgLODParentInstalled.load() || !g_hgLODTagInstalled.load() ||
       ufr_legacy_lod_status().installed || g_guardLegacyLODAttempts>=3) return;
    ++g_guardLegacyLODAttempts;
    UFRLegacyLODNativeReady ready={g_hgLODParentInstalled.load(),g_hgLODTagInstalled.load(),
        __atomic_load_n(&g_hgLODOriginalParent,__ATOMIC_ACQUIRE),
        __atomic_load_n(&g_hgLODOriginalTag,__ATOMIC_ACQUIRE)};
    bool ok=ufr_legacy_lod_install(ready);
    auto state=ufr_legacy_lod_status();
    ULog("[HG-LOD] legacy delegation=%d attempt=%u: %s",ok,g_guardLegacyLODAttempts,state.reason);
}
static NSDictionary* guard_legacy_lod_status(void)
{
    if(g_hgLODManagedRawBridge.load()) return @{@"installed":@NO,@"required":@NO,
        @"reason":@"source-built main forwards raw HG requests; no legacy wrapper transaction required"};
    auto state=ufr_legacy_lod_status();
    return @{@"installed":@(state.installed),@"required":@YES,@"result":@((int)state.result),
        @"reason":[NSString stringWithUTF8String:state.reason],@"imageBase":@(state.imageBase),
        @"transactionAttempts":@(state.transactionAttempts),@"verifiedTransactions":@(state.verifiedTransactions)};
}

// A newly rebuilt main plugin passes original HG requests to this native
// owner, including while its policy is disabled, so restoration stays exact.
extern "C" __attribute__((visibility("default"))) bool ufr_hg_lod_policy_owner(void)
{
    return g_hgLODParentInstalled.load() && g_hgLODTagInstalled.load();
}

using UFRGuardPolicySet=void(*)(void*,int32_t,int32_t,int32_t,bool,const void*);
using UFRGuardScreenSet=void(*)(int32_t,int32_t,int32_t,int32_t);
static void* g_guardOriginalPolicy=nullptr;
static bool g_guardPolicyInstalled=false;
static std::atomic<uint64_t> g_guardPolicyCalls{0},g_guardPolicyRaised{0};
static UFRGuardScreenSet g_guardScreenSet=nullptr;
static UFRGuardReadInt g_guardScreenMode=nullptr;
static UFRGuardRecovery g_guardRecovery;
static uint64_t g_guardRecoveryRequests=0;
static dispatch_source_t g_guardTimer;
static void guard_stop(void)
{
    if(g_guardStopping.exchange(true,std::memory_order_acq_rel)) return;
    if(g_guardTimer) dispatch_source_cancel(g_guardTimer);
    // Do not run tick(false) or streaming recovery during Unity teardown.
    g_resolutionGuardEnabled.store(false,std::memory_order_release);
    g_resolutionGuardInputEnabled.store(false,std::memory_order_release);
    g_hgLODEnabled.store(false,std::memory_order_release);
    g_hgSceneStreamEnabled.store(false,std::memory_order_release);
}
static void guard_install_lifecycle(void)
{
    static dispatch_once_t once;
    dispatch_once(&once,^{
        [[NSNotificationCenter defaultCenter] addObserverForName:@"UIApplicationWillTerminateNotification"
            object:nil queue:nil usingBlock:^(NSNotification*) { guard_stop(); }];
        atexit(guard_stop);
    });
}

static NSString* guard_config_value(const char* key)
{
    const char* env=getenv(key);
    if(env) return [NSString stringWithUTF8String:env];
    static NSDictionary* config;
    static dispatch_once_t once;
    dispatch_once(&once,^{
        NSString* path=getenv("UFR_CONFIG") ? [NSString stringWithUTF8String:getenv("UFR_CONFIG")]
            : [NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-config.json"];
        NSData* data=[NSData dataWithContentsOfFile:path];
        id parsed=data ? [NSJSONSerialization JSONObjectWithData:data options:0 error:nullptr] : nil;
        config=[parsed isKindOfClass:NSDictionary.class] ? parsed : @{};
    });
    id value=config[[NSString stringWithUTF8String:key]];
    return [value isKindOfClass:NSString.class] || [value isKindOfClass:NSNumber.class] ? [value description] : nil;
}
static int32_t guard_config_int(const char* key,int32_t fallback,int32_t low,int32_t high)
{
    if(g_guardStopping.load(std::memory_order_acquire)) return fallback;
    NSString* text=guard_config_value(key);
    if(!text.length) return fallback;
    char* end=nullptr;errno=0;
    long value=strtol(text.UTF8String,&end,10);
    return !errno && end && !*end && value>=low && value<=high ? (int32_t)value : fallback;
}
static bool guard_active(void)
{
    Class cls=NSClassFromString(@"UIApplication");
    SEL shared=sel_registerName("sharedApplication"),state=sel_registerName("applicationState");
    if(![cls respondsToSelector:shared]) return false;
    id app=((id(*)(id,SEL))objc_msgSend)((id)cls,shared);
    return [app respondsToSelector:state] && ((NSInteger(*)(id,SEL))objc_msgSend)(app,state)==0;
}
static void guard_policy_hook(void* self,int32_t taauHeight,int32_t backHeight,int32_t mode,bool readSetting,const void* method)
{
    auto original=(UFRGuardPolicySet)__atomic_load_n(&g_guardOriginalPolicy,__ATOMIC_ACQUIRE);
    if(!original) return;
    g_guardPolicyCalls.fetch_add(1,std::memory_order_relaxed);
    int32_t oldTAAU=taauHeight,oldBack=backHeight;
    int32_t height=(int32_t)g_resolutionGuardTarget.load(std::memory_order_acquire);
    if(g_resolutionGuardEnabled.load(std::memory_order_acquire) && height>=64 && height<=8192){
        if(taauHeight>0) taauHeight=std::max(taauHeight,height);
        if(backHeight>0) backHeight=std::max(backHeight,height);
    }
    if((taauHeight!=oldTAAU || backHeight!=oldBack) && g_guardPolicyRaised.fetch_add(1,std::memory_order_relaxed)<32)
        ULog("[RESOLUTION-GUARD] HG heights %d/%d -> %d/%d mode=%d",oldTAAU,oldBack,taauHeight,backHeight,mode);
    // The original iFix dispatch and all non-size arguments run unchanged.
    original(self,taauHeight,backHeight,mode,readSetting,method);
}
static void guard_install_policy(void)
{
    if(!g_resolutionGuardPlatformInstalled || !g_resolutionGuardUnityBase || !g_resolutionGuardProfile) return;
    auto resolve=(void*(*)(const char*))dlsym(RTLD_DEFAULT,"il2cpp_resolve_icall");
    if(!resolve) return;
    auto setter=(UFRGuardScreenSet)resolve("UnityEngine.Screen::SetResolution(System.Int32,System.Int32,UnityEngine.FullScreenMode,System.Int32)");
    auto mode=(UFRGuardReadInt)resolve("UnityEngine.Screen::get_fullScreenMode()");
    if((uintptr_t)setter!=g_resolutionGuardUnityBase+g_resolutionGuardProfile->screenSet ||
       (uintptr_t)mode!=g_resolutionGuardUnityBase+g_resolutionGuardProfile->screenMode) return;
    g_guardScreenSet=setter;g_guardScreenMode=mode;
    if(!g_guardPolicyInstalled)
        g_guardPolicyInstalled=ufr_trace_entry((void*)(g_resolutionGuardUnityBase+g_resolutionGuardProfile->resolutionPolicy),
            (void*)guard_policy_hook,&g_guardOriginalPolicy,"version-gated HG resolution policy");
}
static void guard_write_status(bool enabled,bool active,int32_t width,int32_t height)
{
    uint64_t target=g_resolutionGuardTarget.load();
    NSDictionary* data=@{
        @"pid":@(getpid()),@"timeUTC":[[NSISO8601DateFormatter new] stringFromDate:[NSDate date]],
        @"sourceSHA256":@UFR_BUILD_SOURCE_SHA,@"bundleID":NSBundle.mainBundle.bundleIdentifier ?: @"",
        @"enabled":@(enabled),@"active":@(active),@"versionGate":[NSString stringWithUTF8String:g_resolutionGuardGate],
        @"expectedUnityUUID":g_resolutionGuardProfile?(id)[NSString stringWithUTF8String:g_resolutionGuardProfile->uuidString]:NSNull.null,
        @"nativeProfileVersion":g_resolutionGuardProfile?(id)[NSString stringWithUTF8String:g_resolutionGuardProfile->version]:NSNull.null,
        @"unityBase":@(g_resolutionGuardUnityBase),
        @"targetWidth":@((int32_t)(target>>32)),@"targetHeight":@((int32_t)target),
        @"actualScreenWidth":@(width),@"actualScreenHeight":@(height),
        @"inputEnabled":@(g_resolutionGuardInputEnabled.load()),
        @"inputGate":[NSString stringWithUTF8String:g_resolutionGuardInputGate],
        @"platformInstalled":@(g_resolutionGuardPlatformInstalled),@"inputInstalled":@(g_resolutionGuardInputInstalled),
        @"policyInstalled":@(g_guardPolicyInstalled),@"platformCalls":@(g_resolutionGuardCalls.load()),
        @"platformRaised":@(g_resolutionGuardRaised.load()),@"policyCalls":@(g_guardPolicyCalls.load()),
        @"policyRaised":@(g_guardPolicyRaised.load()),@"inputCalls":@(g_resolutionGuardInputCalls.load()),
        @"inputCacheRefreshes":@(g_resolutionGuardInputRefreshes.load()),
        @"inputDirectRefreshes":@(g_resolutionGuardInputDirectRefreshes.load()),
        @"recoveryRequests":@(g_guardRecoveryRequests),
        @"consecutiveRecoveryFailures":@(g_guardRecovery.failures),
        @"hgLOD":ufr_hg_lod_status(),
        @"hgSceneStreaming":ufr_hg_scene_stream_status(),
        @"legacyLODDelegation":guard_legacy_lod_status(),
        @"measurement":@"real Screen readback and request counters; GPU attachments must be verified separately"
    };
    NSData* bytes=[NSJSONSerialization dataWithJSONObject:data options:NSJSONWritingPrettyPrinted error:nullptr];
    NSString* path=[NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-resolution-guard-status.json"];
    [bytes writeToFile:path options:NSDataWritingAtomic error:nullptr];
}
using UFRGuardRuntimeFn=void*(*)();
// il2cpp_domain_get() is not a harmless readiness probe in this client: on
// a cold Unity process it lazily creates the AppDomain and can fault.  The
// corlib and current-thread probes are the same readiness gates used by the
// main plugin; call domain_get exactly once, and only after both are live.
static void* guard_domain_if_ready(UFRGuardRuntimeFn domainGet,UFRGuardRuntimeFn corlibGet,
                                   UFRGuardRuntimeFn threadCurrent)
{
    if(!domainGet||!corlibGet||!threadCurrent) return nullptr;
    if(!corlibGet()||!threadCurrent()) return nullptr;
    return domainGet();
}
static void guard_tick(void)
{
    guard_install_lifecycle();
    if(g_guardStopping.load(std::memory_order_acquire)) return;
    bool observe=guard_config_int("UFR_OBSERVE_ONLY",0,0,1);
    bool enabled=!observe && guard_config_int("UFR_RESOLUTION_GUARD",1,0,1);
    bool inputEnabled=!observe && guard_config_int("UFR_INPUT_SCALE_GUARD",1,0,1);
    bool active=guard_active();
    int32_t targetWidth=0,targetHeight=0;
    if(active){
        int32_t explicitW=guard_config_int("UFR_RENDER_WIDTH",0,64,8192);
        int32_t explicitH=guard_config_int("UFR_RENDER_HEIGHT",0,64,8192);
        if(ufr_guard_valid_size(explicitW,explicitH)){targetWidth=explicitW;targetHeight=explicitH;}
        else ufr_guard_view_target(targetWidth,targetHeight);
    }
    auto domainGet=(UFRGuardRuntimeFn)dlsym(RTLD_DEFAULT,"il2cpp_domain_get");
    auto corlibGet=(UFRGuardRuntimeFn)dlsym(RTLD_DEFAULT,"il2cpp_get_corlib");
    auto threadCurrent=(UFRGuardRuntimeFn)dlsym(RTLD_DEFAULT,"il2cpp_thread_current");
    void* domain=guard_domain_if_ready(domainGet,corlibGet,threadCurrent);
    const bool il2cppReady=domain!=nullptr;
    if(inputEnabled && il2cppReady) {
        g_resolutionGuardInputEnabled.store(true,std::memory_order_release);
        ufr_guard_install_input_only();
    } else {
        g_resolutionGuardInputEnabled.store(false,std::memory_order_release);
    }
    if(enabled && il2cppReady){
        ufr_guard_tick(true,targetWidth,targetHeight);guard_install_policy();
    }else g_resolutionGuardEnabled.store(false,std::memory_order_release);
    int32_t distance=guard_config_int("UFR_DISTANCE",2,0,2);
    bool legacyAggressive=!observe && guard_config_int("UFR_LEGACY_AGGRESSIVE_LOD",0,0,1);
    bool lodEnabled=legacyAggressive && distance==2 && guard_config_int("UFR_HG_LOD_FIX",1,0,1);
    guard_identify_lod_main();
    if(il2cppReady) ufr_hg_lod_tick(lodEnabled,distance);
    bool sceneEnabled=legacyAggressive && distance==2 &&
        guard_config_int("UFR_HG_SCENE_STREAM_FIX",1,0,1);
    const int32_t sceneRadius=guard_config_int("UFR_SCENE_STREAM_RADIUS",384,128,kUFRHGSceneStreamMaxRadius);
    const int32_t sceneDetailRadius=guard_config_int("UFR_SCENE_STREAM_DETAIL_RADIUS",0,0,kUFRHGSceneStreamMaxRadius);
    g_hgSceneStreamDetailRadius.store(sceneDetailRadius,std::memory_order_relaxed);
    if(il2cppReady) ufr_hg_scene_stream_tick(sceneEnabled,sceneRadius,
        guard_config_int("UFR_HG_SCENE_STREAM_ALL_LAYERS",0,0,1)!=0);
    else g_hgSceneStreamEnabled.store(false,std::memory_order_release);
    guard_delegate_legacy_lod();
    int32_t width=g_resolutionGuardWidth ? g_resolutionGuardWidth() : 0;
    int32_t height=g_resolutionGuardHeight ? g_resolutionGuardHeight() : 0;
    uint64_t target=g_resolutionGuardTarget.load(std::memory_order_acquire);
    if(g_guardScreenSet && g_resolutionGuardPlatformInstalled && g_guardPolicyInstalled &&
       g_guardRecovery.request(enabled,active,width,height,target)){
        int32_t mode=g_guardScreenMode();
        if(mode>=-1 && mode<=3){
            ++g_guardRecoveryRequests;
            ULog("[RESOLUTION-GUARD] real recovery %dx%d -> %dx%d attempt=%u",width,height,(int32_t)(target>>32),(int32_t)target,g_guardRecovery.failures);
            g_guardScreenSet((int32_t)(target>>32),(int32_t)target,mode,0);
        }
    }
    guard_write_status(enabled,active,width,height);
}
#ifndef UFR_GUARD_TESTING
__attribute__((constructor)) static void guard_start(void)
{
    @autoreleasepool {
        if(![NSBundle.mainBundle.bundleIdentifier isEqualToString:@"com.gryphline.endfield.ios"]) return;
        guard_install_lifecycle();
        dispatch_async(dispatch_get_main_queue(),^{
            if(g_guardStopping.load(std::memory_order_acquire)) return;
            ULog("[RESOLUTION-GUARD] loaded pid=%d source=%s",getpid(),UFR_BUILD_SOURCE_SHA);
            g_guardTimer=dispatch_source_create(DISPATCH_SOURCE_TYPE_TIMER,0,0,dispatch_get_main_queue());
            dispatch_source_set_timer(g_guardTimer,dispatch_time(DISPATCH_TIME_NOW,2*NSEC_PER_SEC),NSEC_PER_SEC,100*NSEC_PER_MSEC);
            dispatch_source_set_event_handler(g_guardTimer,^{
                if(g_guardStopping.load(std::memory_order_acquire)) return;
                @autoreleasepool { guard_tick(); }
            });
            dispatch_resume(g_guardTimer);
        });
    }
}
#endif
