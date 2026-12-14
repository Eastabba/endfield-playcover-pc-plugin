#pragma once

struct MediaTestNode {
    MediaTestNode* next=nullptr;
    const void* payload=nullptr;
    bool busy=false;
};
struct MediaTestRecord {
    uint64_t header=0;
    MediaTestNode* head=nullptr;
};
struct MediaTestHash {
    MediaTestHash* next=nullptr;
    uint32_t id=0,padding=0;
    MediaTestRecord record;
};
static_assert(offsetof(MediaTestHash,record)==0x10 && offsetof(MediaTestRecord,head)==8 &&
              offsetof(MediaTestNode,payload)==8,"verified native media-table fixture offsets");
static MediaTestHash* mediaHashHead=nullptr;
static std::vector<std::unique_ptr<MediaTestHash>> mediaHashes;
static std::vector<std::unique_ptr<MediaTestNode>> mediaNodes;
static const void* mediaPointerA=nullptr;
static const void* mediaPointerB=nullptr;
static uint32_t mediaIdA=0x2ff05833,mediaIdB=0;
static unsigned mediaPreloadCalls=0;
static MediaTestRecord* mediaTestRecord(uint32_t id,bool create=false) {
    for (auto* entry=mediaHashHead;entry;entry=entry->next) if (entry->id==id) return &entry->record;
    if (!create) return nullptr;
    auto entry=std::make_unique<MediaTestHash>();entry->id=id;entry->next=mediaHashHead;
    auto* result=&entry->record;mediaHashHead=entry.get();mediaHashes.push_back(std::move(entry));return result;
}
static int mediaTestSet(const ufrpcmedia::SourceSettings* source,uint32_t count) {
    for (uint32_t i=0;i<count;++i) {
        auto* record=mediaTestRecord(source[i].sourceID,true);
        auto node=std::make_unique<MediaTestNode>();node->payload=source[i].pMediaMemory;
        node->next=record->head;record->head=node.get();mediaNodes.push_back(std::move(node));
        if (source[i].sourceID==mediaIdA) mediaPointerA=source[i].pMediaMemory;
        else mediaPointerB=source[i].pMediaMemory;
    }
    return 1;
}
static int mediaTestRelease(MediaTestRecord* record,const ufrpcmedia::SourceSettings* source) {
    if (!record) return 0;
    for (auto** entry=&record->head;*entry;entry=&(*entry)->next) {
        if ((*entry)->payload!=source->pMediaMemory) continue;
        if ((*entry)->busy) return 1;
        *entry=(*entry)->next;return 0;
    }
    return 0;
}
static int mediaTestUnset(const ufrpcmedia::SourceSettings* source,uint32_t count) {
    for (unsigned pass=0;pass<2;++pass) {
        bool busy=false;
        for (uint32_t i=0;i<count;++i)
            busy|=mediaTestRelease(mediaTestRecord(source[i].sourceID),source+i)!=0;
        if (!busy) return 1;
    }
    return 99;
}
static void pcMediaBridgeTests() {
    if (!ufr_dualsense_fixture_available(
            @"validation/20261018-dualsense-pcm/pc-content/media/ios-sample-2ff05833.wem",
            "original iOS media fixture") ||
        !ufr_dualsense_fixture_available(
            @"validation/20261018-dualsense-pcm/pc-content/media/ios-prefix-fixtures/manifest.json",
            "iOS media prefix manifest")) return;
    PortTestConfig config;
    check(ufrpcmedia::kMediaCount==2208 && ufrpcmedia::kStreamingMediaCount==19,
          "complete original PC media and resident streaming-source counts");
    for (const auto& media:ufrpcmedia::kMedia) {
        uint8_t digest[CC_SHA256_DIGEST_LENGTH];
        check(media.pcOffset<=ufrpcmedia::kBlobSize && media.pcSize<=ufrpcmedia::kBlobSize-media.pcOffset &&
              !(uintptr_t(ufr_pc_media_blob+media.pcOffset)&63),"each embedded WEM is in bounds and aligned");
        CC_SHA256(ufr_pc_media_blob+media.pcOffset,media.pcSize,digest);
        check(!memcmp(digest,media.pcSHA,sizeof(digest)),"every embedded original PC WEM matches its extraction SHA-256");
    }
    check(!ufr_pc_media_readable((void*)1,16) && !ufr_pc_media_readable((void*)UINTPTR_MAX,16) &&
          !ufr_pc_media_readable(nullptr,16),"stack-only native observer rejects unreadable and overflowing ranges");
    size_t page=getpagesize();
    auto* region=(uint8_t*)mmap(nullptr,page*2,PROT_READ|PROT_WRITE,MAP_ANON|MAP_PRIVATE,-1,0);
    check(region!=MAP_FAILED && !mprotect(region+page,page,PROT_NONE),"allocate mixed-protection readability fixture");
    check(ufr_pc_media_readable(region,page) && !ufr_pc_media_readable(region,page+1),
          "stack-only observer checks every protection region");
    munmap(region,page*2);
    NSData* ios=[NSData dataWithContentsOfFile:@"validation/20261018-dualsense-pcm/pc-content/media/ios-sample-2ff05833.wem"];
    check(ios.length==1414,"original iOS media fixture exists");
    std::vector<uint8_t> mutableIOS((const uint8_t*)ios.bytes,(const uint8_t*)ios.bytes+ios.length);
    g_audioPCContentReady=false;
    check(!ufr_pc_media_match(mediaIdA,ios.bytes,1414,nullptr).bytes,"media conversion waits for complete bank hook installation");
    g_audioPCContentReady=true;
    const auto* sample=ufr_pc_media_find(mediaIdA);
    auto matched=ufr_pc_media_match(mediaIdA,mutableIOS.data(),1414,nullptr);
    check(sample && matched.size==1440 && matched.bytes==ufr_pc_media_blob+sample->pcOffset,
          "an exact original iOS WEM selects the complete original PC WEM");
    check(!ufr_pc_media_match(mediaIdA,matched.bytes,matched.size,nullptr).bytes &&
          !ufr_pc_media_match(mediaIdA,(void*)1,1414,nullptr).bytes,
          "already-PC and unreadable media pass through without duplicate conversion");
    mutableIOS[100]^=1;
    check(!ufr_pc_media_match(mediaIdA,mutableIOS.data(),1414,nullptr).bytes,"changed bytes under a known ID never receive a guessed replacement");
    mutableIOS[100]^=1;
    NSData* prefixData=[NSData dataWithContentsOfFile:@"validation/20261018-dualsense-pcm/pc-content/media/ios-prefix-fixtures/manifest.json"];
    NSArray* prefixes=[NSJSONSerialization JSONObjectWithData:prefixData options:0 error:nullptr];
    check(prefixes.count==19,"all observed iOS prefetch prefixes are available");
    for (NSDictionary* prefix in prefixes) {
        uint32_t id=(uint32_t)strtoul([prefix[@"id"] UTF8String],nullptr,16);
        NSData* bytes=[NSData dataWithContentsOfFile:prefix[@"fixture"]];
        const auto* media=ufr_pc_media_find(id);
        auto full=ufr_pc_media_match(id,bytes.bytes,(uint32_t)bytes.length,nullptr);
        check(media && full.bytes==ufr_pc_media_blob+media->pcOffset && full.size==media->pcSize,
              "an exact original prefetch prefix selects the complete original PC stream");
    }
    mediaIdB=ufrpcmedia::kMedia[0].id;
    const auto& second=ufrpcmedia::kMedia[0];
    alignas(16) uint8_t managerStorage[0x100]{};
    auto* nativeMutex=(pthread_mutex_t*)(managerStorage+0x60);
    pthread_mutexattr_t attributes;
    check(!pthread_mutexattr_init(&attributes) && !pthread_mutexattr_settype(&attributes,PTHREAD_MUTEX_RECURSIVE) &&
          !pthread_mutex_init(nativeMutex,&attributes),"native media snapshot uses the same recursive pthread mutex ABI");
    pthread_mutexattr_destroy(&attributes);
    void* manager=managerStorage;uint8_t initialized=1;
    void* buckets=&mediaHashHead;uint32_t bucketCount=1;
    memcpy(managerStorage+0xa8,&buckets,sizeof(buckets));memcpy(managerStorage+0xb0,&bucketCount,4);
    g_audioPCMediaManagerGlobal=&manager;g_audioPCMediaInitFlag=&initialized;
    g_audioPCMediaLock=(int(*)(void*))pthread_mutex_lock;g_audioPCMediaUnlock=(int(*)(void*))pthread_mutex_unlock;
    check(ufr_pc_media_snapshot(mediaIdA,ios.bytes,nullptr).exact &&
          !ufr_pc_media_snapshot(mediaIdA,ios.bytes,nullptr).count,"verified native table distinguishes absent IDs from an unreadable table");
    initialized=0;check(!ufr_pc_media_snapshot(mediaIdA,ios.bytes,nullptr).exact,"an uninitialized engine is never reported as an empty media table");initialized=1;
    g_audioPCMediaSetOriginal=mediaTestSet;
    ufrpcmedia::SourceSettings a{mediaIdA,mutableIOS.data(),1414};
    ufrpcmedia::SourceSettings b{mediaIdB,ufr_pc_media_blob+second.pcOffset,second.pcSize};
    auto activeBefore=ufr_pc_media_registry().stats().activeRegistrations;
    check(ufr_pc_media_set(&a,1)==1 && mediaPointerA!=a.pMediaMemory && !(uintptr_t(mediaPointerA)&63),
          "production Set wrapper publishes a separate aligned PC allocation");
    const void* firstPC=mediaPointerA;
    check(ufr_pc_media_set(&a,1)==1 && mediaPointerA==firstPC && ufr_pc_media_set(&b,1)==1,
          "duplicate native registrations preserve a stable PC pointer and already-PC identity");
    auto* recordA=mediaTestRecord(mediaIdA);auto* recordB=mediaTestRecord(mediaIdB);
    recordB->head->busy=true;
    check(ufr_pc_media_snapshot(mediaIdA,firstPC,nullptr).count==2,
          "production snapshot traverses native hash and duplicate media nodes under its lock");
    g_audioPCMediaUnsetOriginal=mediaTestUnset;
    ufrpcmedia::SourceSettings batch[]={a,b};
    check(ufr_pc_media_unset(batch,2)==99 && !recordA->head && recordB->head,
          "native two-pass partial failure can remove two duplicate A registrations while B remains busy");
    // Simulate the engine's separate pending-user release path, without any
    // ReleaseOne notification. The next call must reconcile the actual table.
    recordB->head=nullptr;
    check(ufr_pc_media_unset(batch,2)==1 &&
          ufr_pc_media_registry().stats().activeRegistrations==activeBefore,
          "native table reconciliation consumes asynchronously removed media even when no helper ran");
    mutableIOS[100]^=1;
    check(ufr_pc_media_set(&a,1)==1 && mediaPointerA==a.pMediaMemory,
          "a reused caller address with unknown bytes is registered under its actual original identity");
    check(ufr_pc_media_unset(&a,1)==1 && !recordA->head &&
          ufr_pc_media_registry().stats().activeRegistrations==activeBefore,
          "old cache entries cannot redirect an Unset after caller-address reuse");
    mutableIOS[100]^=1;
    check(ufr_pc_media_set(&a,1)==1,"prepare existing media before native failed-Set rollback");
    g_audioPCMediaSetOriginal=+[](const ufrpcmedia::SourceSettings* source,uint32_t count)->int {
        check(count==1 && source->pMediaMemory==mediaPointerA,"failed Set keeps the actual mapped identity");
        mediaTestRelease(mediaTestRecord(mediaIdA),source);return 52;
    };
    check(ufr_pc_media_set(&a,1)==52 && !recordA->head,
          "native failed-Set rollback is preserved without intercepting private release helpers");
    mutableIOS[100]^=1;g_audioPCMediaSetOriginal=mediaTestSet;
    check(ufr_pc_media_set(&a,1)==1 && mediaPointerA==a.pMediaMemory && ufr_pc_media_unset(&a,1)==1 &&
          ufr_pc_media_registry().stats().activeRegistrations==activeBefore,
          "the next native table snapshot removes rollback identities before caller-address reuse");

    mediaPreloadCalls=0;g_audioPCMediaReady=true;
    g_audioPCMediaSetOriginal=+[](const ufrpcmedia::SourceSettings* source,uint32_t count)->int {
        ++mediaPreloadCalls;const auto* media=ufr_pc_media_find(source->sourceID);
        check(count==1 && media && source->pMediaMemory==ufr_pc_media_blob+media->pcOffset &&
              source->uMediaSize==media->pcSize,"stream preload registers full static original PC WEM bytes");return mediaTestSet(source,count);
    };
    check(ufr_pc_media_require_bank(ufrpcmedia::kStreamBanks[0]) && mediaPreloadCalls==19 &&
          ufr_pc_media_require_bank(ufrpcmedia::kStreamBanks[0]) && mediaPreloadCalls==19,
          "affected banks lazily preload every stream once and reuse registered native media");
    mediaIdB=ufr_pc_resident_source(ufrpcmedia::kStreamingMediaIndices[0]).sourceID;
    g_audioPCMediaUnsetOriginal=+[](const ufrpcmedia::SourceSettings* source,uint32_t count)->int {
        check(count==1,"resident-media clear observes each native result independently");
        return source->sourceID==mediaIdB?99:mediaTestUnset(source,count);
    };
    ufr_pc_media_clear();
    check(!ufr_pc_stream_media().registered[ufrpcmedia::kStreamingMediaIndices[0]],"busy pending media keeps its static payload but needs a fresh native registration");
    check(ufr_pc_media_require_bank(ufrpcmedia::kStreamBanks[0]) && mediaPreloadCalls==38,
          "a new bank restores all 19 streams including the pending node excluded by native GetMedia");
    g_audioPCMediaUnsetOriginal=mediaTestUnset;
    ufr_pc_media_clear();
    for (bool registered:ufr_pc_stream_media().registered) check(!registered,"successful native cleanup clears every resident registration");
    g_audioPCMediaSetOriginal=nullptr;g_audioPCMediaUnsetOriginal=nullptr;g_audioPCMediaManagerGlobal=nullptr;g_audioPCMediaInitFlag=nullptr;
    g_audioPCMediaLock=nullptr;g_audioPCMediaUnlock=nullptr;pthread_mutex_destroy(nativeMutex);
    mediaHashHead=nullptr;mediaHashes.clear();mediaNodes.clear();
    g_audioPCContentReady=false;g_audioPCMediaReady=false;
}
