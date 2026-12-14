// Runtime hooks for verified shader-cache lifecycle events.
#pragma once
#include "UFRShaderCache.hpp"
#include <map>

// Included after the runtime config/stop and probe-internal helpers. This
// bridge owns only local cache files, and never opens game asset/VFS paths.
static std::mutex& ufr_shader_cache_stores_mutex() { static auto* value=new std::mutex;return *value; }
static std::map<uint64_t,std::shared_ptr<UFRShaderCacheV1::Store>>& ufr_shader_cache_stores() {
    static auto* value=new std::map<uint64_t,std::shared_ptr<UFRShaderCacheV1::Store>>;return *value;
}
static std::atomic<uint64_t> g_ufrCacheUnsupportedFactories{0};
static bool ufr_shader_cache_requested() {
    static const bool value=cfg_integer("UFR_SHADER_CACHE",0,0,1)!=0;return value;
}
static std::shared_ptr<UFRShaderCacheV1::Store> ufr_shader_cache_store(id object) {
    if(!ufr_shader_cache_requested()||cfg_observe()||ufr_runtime_stopping()||g_probeInternal||UFRShaderCacheV1::internal)return {};
    if(![object conformsToProtocol:@protocol(MTLDevice)])return {};
    id<MTLDevice> device=object;
    const uint64_t registry=device.registryID;
    std::lock_guard<std::mutex> lock(ufr_shader_cache_stores_mutex());
    auto& stores=ufr_shader_cache_stores();auto found=stores.find(registry);
    if(found!=stores.end())return found->second;
    if(stores.size()>=2)return {}; // bounded multi-GPU bookkeeping
    UFRShaderCacheV1::Config config;config.enabled=true;
    config.recordEnabled=cfg_integer("UFR_SHADER_CACHE_RECORD",1,0,1)!=0;
    config.allowCompute=cfg_integer("UFR_SHADER_CACHE_COMPUTE_EXPERIMENT",0,0,1)!=0;
    config.enterObserverScope=[] {++g_probeInternal;};
    config.leaveObserverScope=[] {--g_probeInternal;};
    NSString* base=[NSSearchPathForDirectoriesInDomains(NSCachesDirectory,NSUserDomainMask,YES) firstObject];
    // Older experiments included compute or system HUD entries that failed
    // archival in the real game. Preserve, but never extend, those files.
    NSString* identity=[NSString stringWithFormat:@"ufr-local-metal-v3|%@|%@|%@|%llu|rtMSL=%d|computeArchive=%d",
        NSBundle.mainBundle.bundleIdentifier?:@"unknown",
        [NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleVersion"]?:@"unknown",
        NSProcessInfo.processInfo.operatingSystemVersionString,(unsigned long long)registry,cfg_rt_msl(),config.allowCompute];
    NSData* raw=[identity dataUsingEncoding:NSUTF8StringEncoding];unsigned char digest[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(raw.bytes,(CC_LONG)raw.length,digest);
    NSMutableString* key=[NSMutableString stringWithCapacity:64];
    for(unsigned char byte:digest)[key appendFormat:@"%02x",byte];
    config.directory=[[base stringByAppendingPathComponent:@"UnityFPSResolutionUnlocker/Metal"] stringByAppendingPathComponent:key];
    config.maxArchiveBytes=(uint64_t)cfg_integer("UFR_SHADER_CACHE_MAX_MB",128,1,256)*1024*1024;
    config.maxPending=(uint32_t)cfg_integer("UFR_SHADER_CACHE_PENDING",16,1,32);
    config.maxRecords=(uint32_t)cfg_integer("UFR_SHADER_CACHE_RECORDS",512,1,4096);
    config.verifyLoaded=cfg_integer("UFR_SHADER_CACHE_VERIFY",0,0,1)!=0;
    auto store=UFRShaderCacheV1::Store::Create(device,config);stores.emplace(registry,store);return store;
}
static UFRShaderCacheV1::Prepared ufr_shader_cache_prepare(id device,SEL selector,id descriptor,bool completion=true) {
    UFRShaderCacheV1::Prepared passthrough{descriptor,{}};
    if(!ufr_shader_cache_requested()||g_probeInternal||UFRShaderCacheV1::internal||ufr_runtime_stopping()||!selector)return passthrough;
    const char* name=sel_getName(selector);
    if(!name||(!strstr(name,"newRenderPipelineStateWith")&&!strstr(name,"newComputePipelineStateWith")))return passthrough;
    // Metal4/compiler, mesh/tile and function-only factories keep their
    // original calling convention. Their separate cache APIs need evidence.
    if(![descriptor isKindOfClass:MTLRenderPipelineDescriptor.class]&&![descriptor isKindOfClass:MTLComputePipelineDescriptor.class]) {
        ++g_ufrCacheUnsupportedFactories;return passthrough;
    }
    auto store=ufr_shader_cache_store(device);return store?store->Prepare(descriptor,completion):passthrough;
}
static void ufr_shader_cache_complete(const UFRShaderCacheV1::Prepared& prepared,id result) {
    if(!prepared.ticket)return;
    auto store=prepared.ticket->owner.lock();if(store)store->Complete(prepared,result);
}
static NSDictionary* ufr_shader_cache_status() {
    NSMutableArray* records=[NSMutableArray array];
    std::lock_guard<std::mutex> lock(ufr_shader_cache_stores_mutex());
    for(const auto& entry:ufr_shader_cache_stores())[records addObject:entry.second->Status()];
    return @{@"requested":@(ufr_shader_cache_requested()),@"stores":records,
        @"unsupportedFactoryCalls":@(g_ufrCacheUnsupportedFactories.load()),
        @"coverage":@"classic render descriptor factories, sync/async; system Metal HUD excluded; compute archives require qualified explicit experiment; original compute/function/Metal4 execution passes through",
        @"policy":@"GPU/OS/game-build/RT-policy namespace; utility-queue device compilation; atomic bounded files; normal Metal fallback preserved"};
}
