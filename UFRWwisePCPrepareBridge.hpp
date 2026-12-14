// Main-thread preparation bridge for PC Wwise bank and media state.
#pragma once

struct UFRPCPrepareSource {
    uint32_t sourceID,fileID,size;
    uint16_t format;
    uint8_t reserved[12];
    uint16_t flags;
};
static_assert(sizeof(UFRPCPrepareSource)==28 && offsetof(UFRPCPrepareSource,flags)==0x1a,
              "verified native PrepareMedia source layout");
using UFRPCPrepare=int(*)(void*,const UFRPCPrepareSource*);
using UFRPCReaderOpen=int(*)(void*,const void*,uint32_t,uint32_t,uint32_t,const void*,uint32_t);
using UFRPCReaderMemory=int(*)(void*,const void*,uint32_t);
static UFRPCPrepare g_audioPCPrepareOriginal=nullptr;
static UFRPCReaderOpen g_audioPCReaderOpenOriginal=nullptr;
static UFRPCReaderMemory g_audioPCReaderMemory=nullptr;
static const void* g_audioPCPrepareReaderCaller=nullptr;

struct UFRPCPrepareScope {
    UFRPCPrepareScope* previous;
    void* manager;
    const UFRPCPrepareSource* input;
    UFRPCPrepareSource source{};
    const ufrpcmedia::Media* media=nullptr;
    bool consumed=false;
};
static thread_local UFRPCPrepareScope* g_audioPCPrepareScope=nullptr;
static bool ufr_pc_prepare_source_equal(const UFRPCPrepareSource& a,const UFRPCPrepareSource& b) {
    return a.sourceID==b.sourceID && a.fileID==b.fileID && a.size==b.size &&
           a.format==b.format && a.flags==b.flags;
}
static int ufr_pc_prepare_reader_open(void* reader,const void* name,uint32_t file,uint32_t mode,
                                     uint32_t flags,const void* extra,uint32_t language,const void* caller) {
    auto* scope=g_audioPCPrepareScope;
    if (scope && scope->media && !scope->consumed && g_audioPCPrepareReady.load(std::memory_order_acquire) &&
        g_audioPCReaderMemory && caller==g_audioPCPrepareReaderCaller &&
        reader==(char*)scope->manager+8 && !name && !mode && !extra &&
        file==scope->source.fileID && flags==scope->source.flags && language==(scope->source.format&1u) &&
        ufr_pc_prepare_source_equal(*scope->input,scope->source) && ufr_pc_media_readable(reader,0x58)) {
        // Native PrepareMedia has already closed this reader. Borrow only its
        // input: the original Read still copies into the native aligned owned
        // allocation, and Wwise creates/releases its normal kind1 media node.
        // Close clears this borrowed pointer and never frees the static blob.
        // Close intentionally retains the old buffer index at +0x20.
        // SetMemory itself resets it, including the valid closed/index=1 case.
        if (!*(const void**)((char*)reader+0x40) && !*(const void**)((char*)reader+0x50) &&
            !*(const uint32_t*)((char*)reader+0x18)) {
            scope->consumed=true;++g_audioPCPrepareReads;
            return g_audioPCReaderMemory(reader,ufr_pc_media_blob+scope->media->pcOffset,scope->media->pcSize);
        }
        ++g_audioPCPrepareRejected;
    }
    return g_audioPCReaderOpenOriginal(reader,name,file,mode,flags,extra,language);
}
__attribute__((noinline)) static int ufr_pc_media_reader_open(void* reader,const void* name,uint32_t file,
                                                             uint32_t mode,uint32_t flags,const void* extra,uint32_t language) {
    return ufr_pc_prepare_reader_open(reader,name,file,mode,flags,extra,language,__builtin_return_address(0));
}
static int ufr_pc_media_prepare(void* manager,const UFRPCPrepareSource* source) {
    UFRPCPrepareScope scope{g_audioPCPrepareScope,manager,source};
    // An unqualified nested Prepare hides the outer scope as well. No heap
    // allocation, shared mutable lookup cache, or native media ref is added.
    g_audioPCPrepareScope=&scope;
    struct Restore {UFRPCPrepareScope* previous;~Restore(){g_audioPCPrepareScope=previous;}} restore{scope.previous};
    if (g_audioPCPrepareReady.load(std::memory_order_acquire) && g_audioPCContentReady.load(std::memory_order_acquire) &&
        g_audioPCMediaManagerGlobal && *g_audioPCMediaManagerGlobal==manager &&
        g_audioPCMediaInitFlag && *g_audioPCMediaInitFlag==1 && ufr_pc_media_readable(source,sizeof(*source))) {
        scope.source=*source;
        const auto* media=ufr_pc_media_find(source->sourceID);
        if (media && source->sourceID==source->fileID && source->size==media->pcSize &&
            (source->format&0x7eu)==0x0cu && (source->flags&~0x100u)==4u &&
            media->pcOffset<=ufrpcmedia::kBlobSize && media->pcSize<=ufrpcmedia::kBlobSize-media->pcOffset) {
            scope.media=media;++g_audioPCPrepareRequests;
        }
    }
    // Do not gate already-published PC source headers on a later setting or
    // focus change: their original bytes must survive preparation/unprepare.
    int result=g_audioPCPrepareOriginal(manager,source);
    if (scope.media) {
        if (result==1) {++g_audioPCPrepareSuccesses;if (!scope.consumed) ++g_audioPCPrepareWithoutRead;}
        else ++g_audioPCPrepareFailures;
    }
    return result;
}

static bool ufr_pc_prepare_image_abi(const void* base,const UFRWwiseBuild& build) {
    struct Guard {uintptr_t rva;uint32_t word;};
    // Exact image UUID/media-table layout was checked by the media installer.
    // These additional words bind the reader layout, allocation/Read/Close
    // call chain, owned-node identity, and both relocatable entry prologues.
    const Guard guards[]={
        {0x1154fc30,0xd10183ff},{0x1154fc34,0xa90167fa},{0x1154fc38,0xa9025ff8},{0x1154fc3c,0xa90357f6},
        {0x1154fc4c,0xb9400834},{0x1154fc54,0xaa0103f5},{0x1154fc58,0x79401828},{0x1154fc60,0x7100111f},
        {0x1154fc7c,0xb94002b6},{0x1154fd64,0x39405909},{0x1154fd68,0x7100053f},{0x1154fd6c,0x7a441924},
        {0x1154fd70,0x54ffff61},{0x1154fe0c,0x91002260},{0x1154fe10,0x94000bf4},
        {0x1154fe14,0xb94006a2},{0x1154fe18,0x794036a4},{0x1154fe1c,0x79401aa8},
        {0x1154fe28,0xd2800001},{0x1154fe2c,0x52800003},{0x1154fe30,0xd2800005},{0x1154fe34,0x94000c39},
        {0x1154fe44,0xb9400aa2},{0x1154fe54,0x12800004},{0x1154fe58,0x94000cf6},{0x1154fe80,0x94000bd8},
        {0x1154ff7c,0xf9000417},{0x1154ff80,0xb9001014},{0x1154ff90,0x39005808},
        {0x11552f04,0xf9002801},{0x11552f08,0xb9001802},{0x11552f0c,0xb900201f},{0x11552f10,0x52800020},{0x11552f14,0xd65f03c0},
        {0x11552f18,0xd10683ff},{0x11552f1c,0xa9166ffc},{0x11552f20,0xa91757f6},{0x11552f24,0xa9184ff4},
        {0x11553370,0xf9400321}
    };
    for (const auto& guard:guards) {
        const void* address=(const char*)base+build.mediaRva(guard.rva);
        if (!ufr_pc_media_readable(address,4) || *(const uint32_t*)address!=guard.word) return false;
    }
    return true;
}
static bool ufr_audio_install_pc_prepare(const void* base,const UFRWwiseBuild& build) {
    if (!g_audioPCMediaReady.load(std::memory_order_acquire)) return false;
    if (!ufr_pc_prepare_image_abi(base,build)) {
        ULog("[HID-audio] PC preparation disabled: native reader ABI differs");return false;
    }
    for (const auto& media:ufrpcmedia::kMedia) {
        if (media.pcOffset>ufrpcmedia::kBlobSize || media.pcSize>ufrpcmedia::kBlobSize-media.pcOffset) return false;
        uint8_t digest[CC_SHA256_DIGEST_LENGTH];
        CC_SHA256(ufr_pc_media_blob+media.pcOffset,media.pcSize,digest);
        if (memcmp(digest,media.pcSHA,sizeof(digest))) {
            ULog("[HID-audio] PC preparation disabled: embedded original media hash differs id=0x%x",media.id);return false;
        }
    }
    g_audioPCReaderMemory=(UFRPCReaderMemory)((const char*)base+build.mediaRva(0x11552f04));
    g_audioPCPrepareReaderCaller=(const char*)base+build.mediaRva(0x1154fe38);
    // Open first: without a qualified thread-local Prepare scope it is an
    // unchanged pass-through, including during partially installed hooks.
    if (!ufr_trace_entry((char*)base+build.mediaRva(0x11552f18),(void*)ufr_pc_media_reader_open,(void**)&g_audioPCReaderOpenOriginal,"Wwise PC prepared-media input") ||
        !ufr_trace_entry((char*)base+build.mediaRva(0x1154fc30),(void*)ufr_pc_media_prepare,(void**)&g_audioPCPrepareOriginal,"Wwise PC native media preparation")) return false;
    g_audioPCPrepareReady.store(true,std::memory_order_release);
    ULog("[HID-audio] original PC preparation enabled: %zu complete WEM; native owned allocations and refs retained",ufrpcmedia::kMediaCount);
    return true;
}
