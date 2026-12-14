#pragma once

static UFRPCPrepareSource prepareFixture{0x0967efe9,0x0967efe9,555,140,{},4};
static std::vector<uint8_t> prepareFile,prepareOwned;
static unsigned prepareFileCalls=0,prepareMemoryCalls=0;
static const void* prepareInput=nullptr;
static uint32_t prepareInputSize=0;
static bool prepareWrongCaller=false,prepareWrongReader=false,prepareFailMemory=false,prepareDirtyReader=false;
static int prepareNative(void* manager,const UFRPCPrepareSource* source) {
    auto* reader=(uint8_t*)manager+8;
    // This fixture follows the audited native Close -> Open -> Read -> Close
    // contract and owns its destination independently from either input.
    // Native Close zeros only the first 0x20 bytes and its stream/borrowed
    // pointers. It leaves the previous buffer index at +0x20 intact.
    memset(reader,0,0x20);
    *(const void**)(reader+0x28)=nullptr;*(const void**)(reader+0x40)=nullptr;*(const void**)(reader+0x50)=nullptr;
    prepareInput=nullptr;prepareInputSize=0;
    if (prepareDirtyReader) *(const void**)(reader+0x40)=(void*)0x66;
    int opened=ufr_pc_prepare_reader_open(prepareWrongReader?reader+8:reader,nullptr,source->fileID,0,
        source->flags,nullptr,source->format&1,prepareWrongCaller?(void*)0x11:g_audioPCPrepareReaderCaller);
    if (opened!=1) return opened;
    uint32_t copied=std::min(source->size,prepareInputSize);
    prepareOwned.assign((const uint8_t*)prepareInput,(const uint8_t*)prepareInput+copied);
    memset(reader,0,0x20);*(const void**)(reader+0x40)=nullptr;*(const void**)(reader+0x50)=nullptr;
    return copied==source->size?1:2;
}
static void pcPrepareBridgeTests() {
    if (!ufr_dualsense_fixture_available(
            @"validation/20261018-dualsense-pcm/pc-content/media/pc/0967efe9.wem",
            "original PC preparation fixture") ||
        !ufr_dualsense_fixture_available(
            @"validation/20261018-dualsense-pcm/pc-content/media/ios-prepare-0967efe9.wem",
            "original iOS preparation fixture")) return;
    PortTestConfig config;
    NSData* fixture=[NSData dataWithContentsOfFile:@"validation/20261018-dualsense-pcm/pc-content/media/pc/0967efe9.wem"];
    check(fixture.length==555,"exact original PC preparation regression asset exists");
    // Use the original iOS WEM whose 549-byte file is shorter than the PC
    // source header's requested 555 bytes, as reproduced in the live engine.
    NSString* path=@"validation/20261018-dualsense-pcm/pc-content/media/ios-prepare-0967efe9.wem";
    NSData* ios=[NSData dataWithContentsOfFile:path];
    check(ios.length==549,"original iOS short-read regression fixture exists");
    prepareFile.assign((const uint8_t*)ios.bytes,(const uint8_t*)ios.bytes+ios.length);
    alignas(16) uint8_t storage[0x110]{};void* manager=storage;uint8_t initialized=1;
    g_audioPCMediaManagerGlobal=&manager;g_audioPCMediaInitFlag=&initialized;
    g_audioPCPrepareReady=true;g_audioPCContentReady=true;
    g_audioPCPrepareReaderCaller=(void*)0x1154fe38;
    g_audioPCPrepareOriginal=prepareNative;
    g_audioPCReaderOpenOriginal=+[](void*,const void*,uint32_t,uint32_t,uint32_t,const void*,uint32_t)->int {
        ++prepareFileCalls;prepareInput=prepareFile.data();prepareInputSize=uint32_t(prepareFile.size());return 1;
    };
    g_audioPCReaderMemory=+[](void* reader,const void* bytes,uint32_t size)->int {
        ++prepareMemoryCalls;if (prepareFailMemory) return 52;
        prepareInput=bytes;prepareInputSize=size;
        *(const void**)((char*)reader+0x50)=bytes;*(uint32_t*)((char*)reader+0x18)=size;
        *(uint32_t*)((char*)reader+0x20)=0;return 1;
    };
    check(ufr_pc_media_prepare(manager,&prepareFixture)==1 && !prepareFileCalls && prepareMemoryCalls==1,
          "native event preparation reads all 555 original PC bytes instead of failing on the 549-byte iOS file");
    check(prepareOwned==std::vector<uint8_t>((const uint8_t*)fixture.bytes,(const uint8_t*)fixture.bytes+fixture.length) &&
          prepareOwned.data()!=prepareInput,"native-owned preparation buffer contains exact PC bytes and retains independent allocation identity");
    *(uint32_t*)(storage+8+0x20)=1;
    check(ufr_pc_media_prepare(manager,&prepareFixture)==1 && !*(uint32_t*)(storage+8+0x20) &&
          prepareOwned==std::vector<uint8_t>((const uint8_t*)fixture.bytes,(const uint8_t*)fixture.bytes+fixture.length),
          "a native closed reader may retain index 1; native SetMemory resets it and copies the complete original PC asset");
    prepareWrongCaller=true;
    check(ufr_pc_media_prepare(manager,&prepareFixture)==2 && prepareFileCalls==1,
          "an unrelated Open caller retains the original file API even within a target Prepare");
    prepareWrongCaller=false;prepareWrongReader=true;
    check(ufr_pc_media_prepare(manager,&prepareFixture)==2 && prepareFileCalls==2,
          "only manager+8 may borrow PC data; other readers retain native file behavior");
    prepareWrongReader=false;
    check(ufr_pc_prepare_reader_open(storage+8,nullptr,prepareFixture.fileID,0,4,nullptr,0,g_audioPCPrepareReaderCaller)==1 &&
          prepareFileCalls==3,"a completed scope never redirects a later Open");
    UFRPCPrepareSource unknown=prepareFixture;unknown.sourceID=0xdeadbeef;unknown.fileID=unknown.sourceID;
    check(ufr_pc_media_prepare(manager,&unknown)==2 && prepareFileCalls==4,"unknown media remains on the native path");
    UFRPCPrepareSource changed=prepareFixture;changed.size++;
    check(ufr_pc_media_prepare(manager,&changed)==2 && prepareFileCalls==5,"changed PC source sizes cannot select guessed data");
    prepareFailMemory=true;
    check(ufr_pc_media_prepare(manager,&prepareFixture)==52 && prepareFileCalls==5,
          "a native memory-reader failure propagates without a false success or a second file open");
    prepareFailMemory=false;
    prepareDirtyReader=true;
    check(ufr_pc_media_prepare(manager,&prepareFixture)==2,"a live native stream cannot be overwritten with borrowed memory");
    prepareDirtyReader=false;
    g_audioPCPrepareOriginal=+[](void* mgr,const UFRPCPrepareSource* source)->int {
        if (source->sourceID==prepareFixture.sourceID) {
            UFRPCPrepareSource nested=*source;nested.sourceID=0xdeadbeef;nested.fileID=nested.sourceID;
            check(ufr_pc_media_prepare(mgr,&nested)==2,"nested unrelated media keeps its native short-read result");
        }
        return prepareNative(mgr,source);
    };
    check(ufr_pc_media_prepare(manager,&prepareFixture)==1 && !g_audioPCPrepareScope,
          "a nested unrelated preparation restores the outer PC scope and removes it on return");
    static std::mutex isolationMutex;
    static std::condition_variable isolationCondition;
    static bool entered=false,continuePrepare=false;
    entered=continuePrepare=false;
    g_audioPCPrepareOriginal=+[](void* mgr,const UFRPCPrepareSource* source)->int {
        std::unique_lock<std::mutex> lock(isolationMutex);entered=true;isolationCondition.notify_all();
        isolationCondition.wait(lock,[]{return continuePrepare;});lock.unlock();return prepareNative(mgr,source);
    };
    int threadResult=0;
    std::thread preparation([&]{threadResult=ufr_pc_media_prepare(manager,&prepareFixture);});
    {
        std::unique_lock<std::mutex> lock(isolationMutex);isolationCondition.wait(lock,[]{return entered;});
        unsigned files=prepareFileCalls;
        check(ufr_pc_prepare_reader_open(storage+8,nullptr,prepareFixture.fileID,0,4,nullptr,0,g_audioPCPrepareReaderCaller)==1 &&
              prepareFileCalls==files+1,"another thread cannot inherit an active PC preparation scope");
        continuePrepare=true;isolationCondition.notify_all();
    }
    preparation.join();
    check(threadResult==1 && !g_audioPCPrepareScope,"native preparation resumes with its own scope and exact original PC data");
    g_audioPCPrepareOriginal=prepareNative;
    // Configuration can change after PC banks are loaded. Existing authored
    // PC source headers must retain readable PC bytes through unprepare.
    setenv("UFR_HID_HAPTICS_PCM","0",1);
    check(ufr_pc_media_prepare(manager,&prepareFixture)==1,"already-published PC source preparation survives a runtime setting change");
    g_audioPCPrepareReady=false;
    check(ufr_pc_media_prepare(manager,&prepareFixture)==2,"unavailable reader transport preserves original preparation result");
    g_audioPCContentReady=false;g_audioPCMediaManagerGlobal=nullptr;g_audioPCMediaInitFlag=nullptr;
    g_audioPCPrepareOriginal=nullptr;g_audioPCReaderOpenOriginal=nullptr;g_audioPCReaderMemory=nullptr;g_audioPCPrepareReaderCaller=nullptr;
}
