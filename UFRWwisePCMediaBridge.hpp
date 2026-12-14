// Runtime bridge for verified PC Wwise media sources.
#pragma once
#include "UFRWwisePCMedia.hpp"
#include "UFRDualSensePCMediaContent.hpp"
#include <mach-o/loader.h>

// The encoded bytes below are extracted original PC media. They are decoded
// by the game's own Vorbis plugin, with its authored events, RTPCs and buses.
// The plugin supplies memory and endpoint transport, never replacement effects.
static ufrpcmedia::Original g_audioPCMediaSetOriginal=nullptr;
static ufrpcmedia::Original g_audioPCMediaUnsetOriginal=nullptr;
static void** g_audioPCMediaManagerGlobal=nullptr;
static const uint8_t* g_audioPCMediaInitFlag=nullptr;
static int (*g_audioPCMediaLock)(void*)=nullptr;
static int (*g_audioPCMediaUnlock)(void*)=nullptr;
static bool ufr_pc_media_readable(const void* address,size_t size) noexcept {
    // A snapshot runs while Wwise owns its media-manager lock. Do not
    // allocate a region vector or log while reading native bookkeeping.
    uintptr_t cursor=(uintptr_t)address;
    if (!cursor || !size || cursor>UINTPTR_MAX-size) return false;
    const uintptr_t end=cursor+size;
    while (cursor<end) {
        mach_vm_address_t base=cursor;mach_vm_size_t length=0;
        vm_region_basic_info_data_64_t info{};
        mach_msg_type_number_t count=VM_REGION_BASIC_INFO_COUNT_64;
        mach_port_t object=MACH_PORT_NULL;
        kern_return_t result=mach_vm_region(mach_task_self(),&base,&length,
            VM_REGION_BASIC_INFO_64,(vm_region_info_t)&info,&count,&object);
        if (object!=MACH_PORT_NULL) mach_port_deallocate(mach_task_self(),object);
        if (result!=KERN_SUCCESS || base>cursor || !length ||
            base>UINTPTR_MAX-length || base+length<=cursor || !(info.protection&VM_PROT_READ)) return false;
        cursor=std::min<uintptr_t>(end,base+length);
    }
    return true;
}
static ufrpcmedia::Remaining ufr_pc_media_snapshot(uint32_t id,const void* payload,void*) noexcept {
    const ufrpcmedia::Remaining unknown{0,0,false};
    if (!g_audioPCMediaManagerGlobal || !g_audioPCMediaInitFlag || !g_audioPCMediaLock || !g_audioPCMediaUnlock ||
        !ufr_pc_media_readable(g_audioPCMediaInitFlag,1) || *g_audioPCMediaInitFlag!=1 ||
        !ufr_pc_media_readable(g_audioPCMediaManagerGlobal,sizeof(void*))) return unknown;
    void* manager=*g_audioPCMediaManagerGlobal;
    if (!ufr_pc_media_readable(manager,0xb4)) return unknown;
    void* mutex=(char*)manager+0x60;
    if (g_audioPCMediaLock(mutex)) return unknown;
    struct Unlock {
        void* mutex;
        ~Unlock(){g_audioPCMediaUnlock(mutex);}
    } unlock{mutex};
    if (*g_audioPCMediaInitFlag!=1 || *g_audioPCMediaManagerGlobal!=manager) return unknown;
    uint32_t buckets=*(uint32_t*)((char*)manager+0xb0);
    if (!buckets) return {0,0,true};
    if (buckets>16u*1024u*1024u) return unknown;
    const void* table=*(void**)((char*)manager+0xa8);
    uintptr_t slot=(uintptr_t)table+size_t(id%buckets)*sizeof(void*);
    if (!table || slot<(uintptr_t)table || !ufr_pc_media_readable((void*)slot,sizeof(void*))) return unknown;
    const void* entry=*(const void**)slot;
    for (size_t visited=0;entry;++visited) {
        if (visited>=65536 || !ufr_pc_media_readable(entry,0x20)) return unknown;
        if (*(const uint32_t*)((const char*)entry+8)==id) {
            // Hash node data starts at +0x10; its media-list head is +8.
            const void* node=*(const void**)((const char*)entry+0x18);
            uint32_t remaining=0;
            for (size_t nodes=0;node;++nodes) {
                if (nodes>=65536 || !ufr_pc_media_readable(node,16)) return unknown;
                if (*(const void**)((const char*)node+8)==payload) ++remaining;
                node=*(const void**)node;
            }
            return {remaining,0,true};
        }
        entry=*(const void**)entry;
    }
    return {0,0,true};
}
static const ufrpcmedia::Media* ufr_pc_media_find(uint32_t id) {
    const auto* begin=ufrpcmedia::kMedia;
    const auto* end=begin+ufrpcmedia::kMediaCount;
    const auto* item=std::lower_bound(begin,end,id,[](const auto& media,uint32_t key){return media.id<key;});
    return item!=end && item->id==id?item:nullptr;
}
static ufrpcmedia::Replacement ufr_pc_media_match(uint32_t id,const void* input,uint32_t size,void*) {
    if (!g_audioPCContentReady.load(std::memory_order_acquire) || !cfg_hid_haptics_pcm()) return {};
    const auto* media=ufr_pc_media_find(id);
    if (!media || !input || !size) return {};
    const uint8_t* expected=nullptr;
    if (size==media->iosSize) expected=media->iosSHA;
    else for (size_t i=0;i<media->prefixCount;++i)
        if (size==media->prefixes[i].size) { expected=media->prefixes[i].sha;break; }
    if ((!expected && size!=media->pcSize) || media->pcOffset>ufrpcmedia::kBlobSize ||
        media->pcSize>ufrpcmedia::kBlobSize-media->pcOffset || !ufr_pc_media_readable(input,size)) return {};
    uint8_t digest[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(input,size,digest);
    if (size==media->pcSize && !memcmp(digest,media->pcSHA,sizeof(digest))) return {};
    if (!expected || memcmp(digest,expected,sizeof(digest))) { ++g_audioPCMediaRejected;return {}; }
    return {ufr_pc_media_blob+media->pcOffset,media->pcSize};
}
static ufrpcmedia::Registry& ufr_pc_media_registry() {
    static auto target=+[](uint32_t id,void*)->bool{return ufr_pc_media_find(id)!=nullptr;};
    static auto* registry=new ufrpcmedia::Registry(ufr_pc_media_match,nullptr,ufrpcmedia::Limits{},target,ufr_pc_media_snapshot);
    return *registry;
}
static void ufr_pc_media_publish() {
    auto stats=ufr_pc_media_registry().stats();
    g_audioPCMediaSet=stats.setEntriesTranslated;
    g_audioPCMediaUnset=stats.unsetEntriesTranslated;
    g_audioPCMediaRetained=stats.retainedBytes;
    g_audioPCMediaRegistryRejected=stats.budgetRejects+stats.allocationRejects+stats.conflictRejects+stats.snapshotRejects;
}
static bool ufr_pc_media_array(const ufrpcmedia::SourceSettings* settings,uint32_t count) {
    return !count || (count<=65536 && ufr_pc_media_readable(settings,size_t(count)*sizeof(*settings)));
}
static int ufr_pc_media_set(const ufrpcmedia::SourceSettings* settings,uint32_t count) {
    std::shared_lock<std::shared_mutex> operation(ufr_pc_bank_runtime().operations);
    if (!ufr_pc_media_array(settings,count)) return g_audioPCMediaSetOriginal(settings,count);
    int result=ufr_pc_media_registry().set(settings,count,g_audioPCMediaSetOriginal);
    g_audioPCMediaResult=result;ufr_pc_media_publish();
    return result;
}
static int ufr_pc_media_unset(const ufrpcmedia::SourceSettings* settings,uint32_t count) {
    std::shared_lock<std::shared_mutex> operation(ufr_pc_bank_runtime().operations);
    // Translation remains necessary for already-published addresses even if a
    // feature flag is disabled after a successful native SetMedia.
    if (!ufr_pc_media_array(settings,count)) return g_audioPCMediaUnsetOriginal(settings,count);
    int result=ufr_pc_media_registry().unset(settings,count,g_audioPCMediaUnsetOriginal);
    g_audioPCMediaResult=result;ufr_pc_media_publish();
    return result;
}
struct UFRPCStreamMedia {
    std::mutex mutex;
    bool registered[ufrpcmedia::kMediaCount]{};
};
static UFRPCStreamMedia& ufr_pc_stream_media() {
    static auto* resident=new UFRPCStreamMedia;
    return *resident;
}
static ufrpcmedia::SourceSettings ufr_pc_resident_source(size_t index) {
    const auto& media=ufrpcmedia::kMedia[index];
    return {media.id,ufr_pc_media_blob+media.pcOffset,media.pcSize};
}
static bool ufr_pc_media_register_locked(UFRPCStreamMedia& resident,size_t index) {
    if (resident.registered[index]) return true;
    auto source=ufr_pc_resident_source(index);
    int result=g_audioPCMediaSetOriginal(&source,1);
    g_audioPCMediaResult=result;
    if (result!=1) {
        ++g_audioPCMediaRejected;
        ULog("[HID-audio] original PC resident media registration failed id=0x%x result=%d",source.sourceID,result);
        return false;
    }
    resident.registered[index]=true;++g_audioPCMediaPreloads;
    return true;
}
static bool ufr_pc_media_require_all() {
    if (!g_audioPCMediaReady.load(std::memory_order_acquire) || !g_audioPCMediaSetOriginal) return false;
    auto& resident=ufr_pc_stream_media();std::lock_guard<std::mutex> lock(resident.mutex);
    for (size_t i=0;i<ufrpcmedia::kMediaCount;++i)
        if (!ufr_pc_media_register_locked(resident,i)) return false;
    return true;
}
static bool ufr_pc_media_require_bank(uint32_t bank) {
    if (!std::binary_search(std::begin(ufrpcmedia::kStreamBanks),std::end(ufrpcmedia::kStreamBanks),bank)) return true;
    if (!g_audioPCMediaReady.load(std::memory_order_acquire) || !g_audioPCMediaSetOriginal) return false;
    auto& resident=ufr_pc_stream_media();std::lock_guard<std::mutex> lock(resident.mutex);
    for (size_t i=0;i<ufrpcmedia::kStreamingMediaCount;++i) {
        if (!ufr_pc_media_register_locked(resident,ufrpcmedia::kStreamingMediaIndices[i])) return false;
    }
    return true;
}
static void ufr_pc_media_clear() {
    // The caller exclusively owns bank operations after native ClearBanks.
    // Unset is per-entry: an aggregate busy result can partially remove media.
    // Original PC bytes are static even when native users remain busy.
    if (!g_audioPCMediaUnsetOriginal) return;
    auto& resident=ufr_pc_stream_media();std::lock_guard<std::mutex> lock(resident.mutex);
    for (size_t i=0;i<ufrpcmedia::kMediaCount;++i) {
        if (!resident.registered[i]) continue;
        auto source=ufr_pc_resident_source(i);
        int result=g_audioPCMediaUnsetOriginal(&source,1);
        g_audioPCMediaResult=result;
        // Native GetMedia skips pending nodes (byte +0x17 bit 0). A busy
        // Unset marks this registration pending, so a later bank needs a new
        // Set even while old users still borrow these permanent static bytes.
        if (result==1 || result==99 || result==102) resident.registered[i]=false;
        else ULog("[HID-audio] PC resident media remains registered id=0x%x result=%d",source.sourceID,result);
    }
}
static bool ufr_pc_media_image_abi(const void* base,const UFRWwiseBuild& build) {
    // These private table offsets are accepted only for the exact independently
    // disassembled Unity image and the layout-bearing instructions below.
    const bool v172=&build==&kUFRWwise172;
    struct Guard {uintptr_t rva;uint32_t word;};
    const Guard guards[]={
        {0x115392f8,v172?0x39708108u:0x394e4108u}, // initialized byte
        {0x1153930c,v172?0xd002fde8u:0xf0031968u},{0x11539310,v172?0xf945e500u:0xf9419d00u}, // manager global
        {0x11550000,0x91018000},{0x11550004,v172?0x947ffb21u:0x948627ceu}, // mutex +0x60 / pthread_mutex_lock
        {0x115501ec,0x91018260},{0x115501f0,v172?0x947ffaacu:0x94862759u}, // same mutex / pthread_mutex_unlock
        {0x1154fa10,0xb940b268},{0x1154fa18,0x1ac80aa9},{0x1154fa1c,0x1b08d528}, // count / id modulo
        {0x1154fa20,0xf9405669},{0x1154fa28,0xf9400108},{0x1154fa30,0xb9400909}, // buckets / next / id
        {0x1154fa3c,0x91004100},{0x1154fa8c,0xf9400408}, // record +0x10 / head +8
        {0x1154faa0,0xf9400108},{0x1154fb34,0xf94006b7}, // node next / payload
        {0x1154fac4,0x39405d0a},{0x1154fac8,0x3707feca} // GetMedia excludes pending nodes
    };
    for (const auto& guard:guards) {
        const void* address=(const char*)base+build.mediaRva(guard.rva);
        if (!ufr_pc_media_readable(address,4) || *(const uint32_t*)address!=guard.word) return false;
    }
    return true;
}
static bool ufr_audio_install_pc_media(Il2CppClass* cls) {
    void* set=ufr_pc_bank_entry(cls,"CSharp_SetMedia",2,0x114328fc);
    void* unset=ufr_pc_bank_entry(cls,"CSharp_UnsetMedia",2,0x1143293c);
    const uint32_t prologue[]={0xa9be4ff4,0xa9017bfd,0x910043fd,0xaa0103f3};
    if (!set || !unset || memcmp(set,prologue,sizeof(prologue)) || memcmp(unset,prologue,sizeof(prologue))) {
        ULog("[HID-audio] original PC media disabled: SetMedia/UnsetMedia ABI differs");return false;
    }
    Dl_info image{};if (!dladdr(set,&image) || !image.dli_fbase) return false;
    const auto* build=ufr_wwise_build(image.dli_fbase);
    auto lock=(decltype(g_audioPCMediaLock))dlsym(RTLD_DEFAULT,"pthread_mutex_lock");
    auto unlock=(decltype(g_audioPCMediaUnlock))dlsym(RTLD_DEFAULT,"pthread_mutex_unlock");
    if (!lock || !unlock || !build || !ufr_pc_media_image_abi(image.dli_fbase,*build)) {
        ULog("[HID-audio] original PC media disabled: native media-table ABI differs");return false;
    }
    g_audioPCMediaManagerGlobal=(void**)((char*)image.dli_fbase+build->mediaManager);
    g_audioPCMediaInitFlag=(const uint8_t*)image.dli_fbase+build->mediaInitialized;
    g_audioPCMediaLock=lock;g_audioPCMediaUnlock=unlock;
    // The verified native core reads a 24-byte settings array synchronously,
    // then borrows each payload. Distinct original pointers keep distinct PC
    // allocations; native Unset locates nodes by ID and exact payload pointer.
    if (!ufr_trace_entry(unset,(void*)ufr_pc_media_unset,(void**)&g_audioPCMediaUnsetOriginal,"Wwise PC UnsetMedia identity") ||
        !ufr_trace_entry(set,(void*)ufr_pc_media_set,(void**)&g_audioPCMediaSetOriginal,"Wwise original PC SetMedia")) return false;
    g_audioPCMediaReady.store(true,std::memory_order_release);
    ULog("[HID-audio] original PC media enabled: %zu WEM, %zu bytes; %zu streaming sources use resident original data",
         ufrpcmedia::kMediaCount,ufrpcmedia::kBlobSize,ufrpcmedia::kStreamingMediaCount);
    return true;
}
