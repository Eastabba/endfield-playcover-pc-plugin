// Native LOD guard with verified instruction and restoration checks.
#pragma once
#include "UFRHGLODBias.hpp"
#include "UFRHGLODStreamingRefresh.hpp"
#include <array>

// Requires UFRNativeTrace and the inspected-image helpers from the resolution
// guard. These are low-frequency engine setter hooks, never Metal draw hooks.
using UFRNativeTagBiasSet=void(*)(uint32_t,float);
using UFRNativeParentBiasSet=void(*)(float);
static void* g_hgLODOriginalTag=nullptr;
static void* g_hgLODOriginalParent=nullptr;
static std::atomic<bool> g_hgLODEnabled{false};
static std::atomic<bool> g_hgLODManagedRawBridge{false};
static std::atomic<bool> g_hgLODLegacyParentPulseVerified{false};
static std::atomic<int> g_hgLODQuality{2};
static std::atomic<uint64_t> g_hgLODTagCalls{0},g_hgLODParentCalls{0},g_hgLODChanges{0};
static std::array<std::atomic<float>,35> g_hgLODRequestedTags{};
static std::array<std::atomic<bool>,35> g_hgLODHasTags{};
static std::atomic<float> g_hgLODRequestedParent{1};
static std::atomic<bool> g_hgLODHasParent{false};
static uintptr_t g_hgLODUnityBase=0;
static const UFRNativeBuildProfile* g_hgLODProfile=nullptr;
static std::atomic<bool> g_hgLODTagInstalled{false},g_hgLODParentInstalled{false};
static const char* g_hgLODGate="waiting for inspected engine";
static unsigned g_hgLODInstallAttempts=0;
static void* g_hgLODCulling=nullptr;
static std::mutex g_hgLODRequestMutex;
static std::atomic<bool> g_hgLODPendingRestore{false};
static std::atomic<bool> g_hgLODPendingStreamingRefresh{false};
static std::atomic<uint64_t> g_hgLODStreamingRefreshes{0};
static UFRHGStreamRecovery g_hgLODStreamingRecovery;
static void* ufr_hg_lod_culling(void);
static void ufr_hg_lod_find_managed_bridge(void)
{
    if(g_hgLODManagedRawBridge.load()) return;
    auto version=(uint32_t(*)(void))dlsym(RTLD_DEFAULT,"ufr_hg_lod_managed_bridge_version");
    const auto* main=ufr_guard_image("libUnityFPSResolutionUnlocker.dylib");
    Dl_info info={};
    if(version && main && dladdr((void*)version,&info) && info.dli_fbase==main && version()==1)
        g_hgLODManagedRawBridge.store(true);
}
// Called under the request mutex by both real setters and the timer. Capture
// the identity before recording a setter, so a new system cannot lose its
// original requests by being bootstrapped later from already-capped state.
static void ufr_hg_lod_track_system(void* culling)
{
    if(!culling || culling==g_hgLODCulling) return;
    if(g_hgLODCulling){for(auto& flag:g_hgLODHasTags)flag.store(false);g_hgLODHasParent.store(false);}
    g_hgLODCulling=culling;
}
// Compare real pre/post fields while our policy and original writes remain
// serialized. A replacement needs a later bootstrap/streaming observation.
static void ufr_hg_lod_observe_write(void* before,size_t offset,uint32_t previous,bool measured)
{
    if(!g_hgLODEnabled.load()) return;
    auto* current=(uint8_t*)ufr_hg_lod_culling();
    if(!current) return;
    if(current!=before){g_hgLODPendingStreamingRefresh.store(true);return;}
    uint32_t actual;memcpy(&actual,current+offset,4);
    if(measured && actual!=previous) g_hgLODPendingStreamingRefresh.store(true);
}

static void ufr_hg_lod_tag_hook(uint32_t tag,float requested)
{
    auto original=(UFRNativeTagBiasSet)__atomic_load_n(&g_hgLODOriginalTag,__ATOMIC_ACQUIRE);
    if(!original) return;
    std::lock_guard<std::mutex> lock(g_hgLODRequestMutex);
    auto* culling=(uint8_t*)ufr_hg_lod_culling();
    ufr_hg_lod_track_system(culling);
    uint32_t previousSquared=0;bool measured=false;
    if(culling && tag<35){memcpy(&previousSquared,culling+g_hgLODProfile->tagSquared+4*tag,4);measured=true;}
    if(tag<35){g_hgLODRequestedTags[tag].store(requested);g_hgLODHasTags[tag].store(true);}
    float selected=g_hgLODEnabled.load() ? ufr_hg_art_tag_bias(tag,requested,g_hgLODQuality.load()) : requested;
    g_hgLODTagCalls.fetch_add(1,std::memory_order_relaxed);
    if(selected!=requested && g_hgLODChanges.fetch_add(1,std::memory_order_relaxed)<48)
        ULog("[HG-LOD] native tag=%u bias %.7g -> %.7g",tag,requested,selected);
    original(tag,selected);
    if(tag<35) ufr_hg_lod_observe_write(culling,g_hgLODProfile->tagSquared+4*tag,previousSquared,measured);
}
static void ufr_hg_lod_parent_hook(float requested)
{
    auto original=(UFRNativeParentBiasSet)__atomic_load_n(&g_hgLODOriginalParent,__ATOMIC_ACQUIRE);
    if(!original) return;
    std::lock_guard<std::mutex> lock(g_hgLODRequestMutex);
    auto* culling=(uint8_t*)ufr_hg_lod_culling();
    ufr_hg_lod_track_system(culling);
    uint32_t previousSquared=0;bool measured=false;
    if(culling){memcpy(&previousSquared,culling+g_hgLODProfile->parentSquared,4);measured=true;}
    bool enabled=g_hgLODEnabled.load();
    // The preserved legacy main binary periodically emits exactly8.
    // Do not let that repair pulse erase a deliberate tiny game request.
    float previous=g_hgLODRequestedParent.load();
    bool legacyPulse=enabled && g_hgLODLegacyParentPulseVerified.load() && requested==8 && g_hgLODHasParent.load() &&
        std::isfinite(previous) && previous>0 && previous<1;
    if(!legacyPulse){g_hgLODRequestedParent.store(requested);g_hgLODHasParent.store(true);}
    float selected=enabled ? ufr_hg_parent_bias(legacyPulse?previous:requested) : requested;
    g_hgLODParentCalls.fetch_add(1,std::memory_order_relaxed);
    if(selected!=requested && g_hgLODChanges.fetch_add(1,std::memory_order_relaxed)<48)
        ULog("[HG-LOD] native parent bias %.7g -> %.7g",requested,selected);
    original(selected);
    ufr_hg_lod_observe_write(culling,g_hgLODProfile->parentSquared,previousSquared,measured);
}
static bool ufr_hg_lod_readable(const void* address,size_t size)
{
    std::vector<UFRRegion> regions;
    return ufr_regions((void*)address,size,regions);
}
static void* ufr_hg_lod_culling(void)
{
    if(!g_hgLODUnityBase || !g_hgLODProfile) return nullptr;
    auto slot=(void**)(g_hgLODUnityBase+g_hgLODProfile->lodManagerSlot);
    if(!ufr_hg_lod_readable(slot,sizeof(void*))) return nullptr;
    auto manager=(uint8_t*)*slot;
    if(!manager || !ufr_hg_lod_readable(manager+g_hgLODProfile->managerCulling,sizeof(void*))) return nullptr;
    auto culling=*(uint8_t**)(manager+g_hgLODProfile->managerCulling);
    return culling && ufr_hg_lod_readable(culling+g_hgLODProfile->parentSquared,0x800) ? culling : nullptr;
}
static bool ufr_hg_lod_read_stream_offset(const void* system,uint32_t tag,int32_t* value)
{
    if(!system || tag>=35 || !value) return false;
    auto* field=(const uint8_t*)system+0x74+4*tag;
    if(!ufr_hg_lod_readable(field,4)) return false;
    memcpy(value,field,4);return true;
}
static bool ufr_hg_lod_refresh_streaming(void)
{
    if(![NSThread isMainThread] || !g_hgLODUnityBase || !g_hgLODProfile) return false;
    auto resolve=(void*(*)(const char*))dlsym(RTLD_DEFAULT,"il2cpp_resolve_icall");
    if(!resolve) return false;
    auto setter=(UFRHGStreamOffsetSet)resolve("UnityEngine.HyperGryph.HGLODStreamingSystem::SetArtTagLODStreamingOffset(System.UInt32,System.Int32)");
    if((uintptr_t)setter!=g_hgLODUnityBase+g_hgLODProfile->lodStreamingSet) return false;
    auto slot=(void**)(g_hgLODUnityBase+g_hgLODProfile->lodManagerSlot);
    if(!ufr_hg_lod_readable(slot,sizeof(void*))) return false;
    auto* manager=(uint8_t*)*slot;
    if(!manager || !ufr_hg_lod_readable(manager+g_hgLODProfile->managerStreaming,sizeof(void*))) return false;
    auto* streaming=*(uint8_t**)(manager+g_hgLODProfile->managerStreaming);
    if(streaming && g_hgLODStreamingRecovery.system!=streaming) g_hgLODStreamingRecovery={};
    if(!streaming || !ufr_hg_lod_readable(streaming+0x38,0x46c) || streaming[0x38]!=1) return false;
    constexpr uint32_t tag=6;
    // The native setter invalidates last camera positions when the offset
    // changes. Bias setters alone never make a stationary view request newly
    // desired resources. No frame is dispatched between this API pair.
    bool wasRecovering=g_hgLODStreamingRecovery.pending;
    if(!ufr_hg_stream_refresh_recoverable(setter,ufr_hg_lod_read_stream_offset,
        streaming,tag,g_hgLODStreamingRecovery)){
        if(!wasRecovering && g_hgLODStreamingRecovery.pending)
            ULog("[HG-LOD] streaming offset restoration pending; original target=%d retained",g_hgLODStreamingRecovery.saved);
        return false;
    }
    g_hgLODStreamingRefreshes.fetch_add(1,std::memory_order_relaxed);
    ULog("[HG-LOD] real streaming view invalidation; tag=%u offset=%d preserved",tag,g_hgLODStreamingRecovery.saved);
    return true;
}
static bool ufr_hg_lod_install(void)
{
    const auto* unity=ufr_guard_image("UnityFramework");
    const auto* profile=ufr_guard_build_profile(unity);
    if(!profile){g_hgLODGate="engine UUID unavailable or mismatched";return false;}
    auto resolve=(void*(*)(const char*))dlsym(RTLD_DEFAULT,"il2cpp_resolve_icall");
    if(!resolve) return false;
    uintptr_t base=(uintptr_t)unity;
    void* parent=resolve("UnityEngine.HyperGryph.HGCullingSystem::set_parentLODBias(System.Single)");
    void* tag=resolve("UnityEngine.HyperGryph.HGCullingSystem::SetArtTagLODBias(System.UInt32,System.Single)");
    if((uintptr_t)parent!=base+profile->lodParentSet || (uintptr_t)tag!=base+profile->lodTagSet){
        g_hgLODGate="native culling icall identity mismatch";return false;
    }
    if(g_hgLODProfile && g_hgLODProfile!=profile){g_hgLODGate="engine profile changed";return false;}
    if(!g_hgLODProfile) g_hgLODProfile=profile;
    g_hgLODUnityBase=base;
    ufr_hg_lod_find_managed_bridge();
    if(!ufr_hg_lod_culling()){g_hgLODGate="waiting for real culling system";return false;}
    if((!g_hgLODParentInstalled || !g_hgLODTagInstalled) && g_hgLODInstallAttempts++<3){
        if(!g_hgLODParentInstalled)
            g_hgLODParentInstalled=ufr_trace_entry(parent,(void*)ufr_hg_lod_parent_hook,&g_hgLODOriginalParent,"HG native parent default restoration");
        if(!g_hgLODTagInstalled)
            g_hgLODTagInstalled=ufr_trace_entry(tag,(void*)ufr_hg_lod_tag_hook,&g_hgLODOriginalTag,"HG reciprocal LOD request policy");
    }
    bool ready=g_hgLODParentInstalled && g_hgLODTagInstalled;
    g_hgLODGate=ready ? "validated inspected native culling" : "native setter hook refused";
    return ready;
}
static bool ufr_hg_lod_api_equivalent(float squared,float negative,float& requested)
{
    if(!std::isfinite(squared) || squared<0 || !std::isfinite(negative)) return false;
    float expected=-std::min(squared,1.0f);
    if(std::abs(negative-expected)>1e-6f*std::max(1.0f,std::abs(expected))) return false;
    requested=std::sqrt(squared);return true;
}
static void ufr_hg_lod_tick(bool enabled,int quality)
{
    if(![NSThread isMainThread]) return;
    bool ready=g_hgLODParentInstalled.load() && g_hgLODTagInstalled.load();
    if(enabled && !ready) ready=ufr_hg_lod_install();
    std::lock_guard<std::mutex> lock(g_hgLODRequestMutex);
    g_hgLODQuality.store(quality);
    // A partially installed hook forwards requests until both native setters
    // are ready. A refused gate must not change rendering behind that gate.
    bool active=enabled && ready;
    bool wasEnabled=g_hgLODEnabled.exchange(active);
    if(wasEnabled && !active) g_hgLODPendingRestore.store(true);
    if(!ready) return;
    auto culling=(uint8_t*)ufr_hg_lod_culling();
    if(!culling || !g_hgLODParentInstalled || !g_hgLODTagInstalled) return;
    ufr_hg_lod_track_system(culling);
    bool restore=!enabled && g_hgLODPendingRestore.load();
    auto parent=(UFRNativeParentBiasSet)__atomic_load_n(&g_hgLODOriginalParent,__ATOMIC_ACQUIRE);
    auto tag=(UFRNativeTagBiasSet)__atomic_load_n(&g_hgLODOriginalTag,__ATOMIC_ACQUIRE);
    float parentSquared;memcpy(&parentSquared,culling+g_hgLODProfile->parentSquared,4);
    if(!g_hgLODHasParent.load() && std::isfinite(parentSquared) && parentSquared>=0){
        g_hgLODRequestedParent.store(std::sqrt(parentSquared));g_hgLODHasParent.store(true);
    }
    if(enabled && g_hgLODHasParent.load()){
        float desired=ufr_hg_parent_bias(g_hgLODRequestedParent.load());
        if(parentSquared>desired*desired){parent(desired);g_hgLODPendingStreamingRefresh.store(true);}
    }else if(restore && g_hgLODHasParent.load()){
        parent(g_hgLODRequestedParent.load());g_hgLODPendingStreamingRefresh.store(true);
    }
    for(uint32_t i=0;i<35;i++){
        float squared,negative,requested;
        memcpy(&squared,culling+g_hgLODProfile->tagSquared+i*4,4);memcpy(&negative,culling+g_hgLODProfile->tagNegative+i*4,4);
        if(!g_hgLODHasTags[i].load() && ufr_hg_lod_api_equivalent(squared,negative,requested)){
            g_hgLODRequestedTags[i].store(requested);g_hgLODHasTags[i].store(true);
        }
        if(!g_hgLODHasTags[i].load()) continue;
        if(enabled){
            float desired=ufr_hg_art_tag_bias(i,g_hgLODRequestedTags[i].load(),quality);
            if(std::isfinite(squared) && desired>0 && squared>desired*desired){
                tag(i,desired);g_hgLODChanges.fetch_add(1,std::memory_order_relaxed);
                g_hgLODPendingStreamingRefresh.store(true);
                ULog("[HG-LOD] initialized tag=%u squared %.7g -> %.7g",i,squared,desired*desired);
            }
        }else if(restore){tag(i,g_hgLODRequestedTags[i].load());g_hgLODPendingStreamingRefresh.store(true);}
    }
    g_hgLODPendingRestore.store(false);
    if(g_hgLODPendingStreamingRefresh.exchange(false) && !ufr_hg_lod_refresh_streaming())
        g_hgLODPendingStreamingRefresh.store(true);
}
static NSDictionary* ufr_hg_lod_status(void)
{
    std::lock_guard<std::mutex> lock(g_hgLODRequestMutex);
    NSMutableArray* tags=[NSMutableArray array];
    auto culling=(uint8_t*)ufr_hg_lod_culling();
    float parentSquared=0;
    if(culling){
        memcpy(&parentSquared,culling+g_hgLODProfile->parentSquared,4);
        for(uint32_t i=0;i<35;i++){
            float squared;memcpy(&squared,culling+g_hgLODProfile->tagSquared+i*4,4);
            [tags addObject:@{@"tag":@(i),@"squared":std::isfinite(squared)?(id)@(squared):NSNull.null}];
        }
    }
    return @{@"enabled":@(g_hgLODEnabled.load()),@"quality":@(g_hgLODQuality.load()),
        @"gate":[NSString stringWithUTF8String:g_hgLODGate],
        @"nativeProfileVersion":g_hgLODProfile?(id)[NSString stringWithUTF8String:g_hgLODProfile->version]:NSNull.null,@"parentInstalled":@(g_hgLODParentInstalled.load()),
        @"tagInstalled":@(g_hgLODTagInstalled.load()),@"parentCalls":@(g_hgLODParentCalls.load()),
        @"tagCalls":@(g_hgLODTagCalls.load()),@"changes":@(g_hgLODChanges.load()),
        @"managedRawBridge":@(g_hgLODManagedRawBridge.load()),
        @"legacyParentPulseVerified":@(g_hgLODLegacyParentPulseVerified.load()),
        @"streamingRefreshes":@(g_hgLODStreamingRefreshes.load()),
        @"pendingStreamingRefresh":@(g_hgLODPendingStreamingRefresh.load()),
        @"pendingStreamingOffsetRestore":@(g_hgLODStreamingRecovery.pending),
        @"streamingOffsetRestoreTarget":g_hgLODStreamingRecovery.pending?(id)@(g_hgLODStreamingRecovery.saved):NSNull.null,
        @"parentSquared":culling && std::isfinite(parentSquared)?(id)@(parentSquared):NSNull.null,
        @"tags":tags,@"measurement":@"actual CPU culling state; GPU mesh execution requires separate validation"};
}
