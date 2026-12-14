#pragma once

static unsigned fileBankNativeCalls=0,fileBankCopyCalls=0,fileBankMediaCalls=0,fileBankCallbacks=0;
static const void* fileBankNativeData=nullptr;
static void* fileBankNativeCookie=nullptr;
static bool fileBankCorrupt=false;
static unsigned initNameWithTypeOriginalCalls=0, initNameDefaultOriginalCalls=0, initNameMemoryCopyCalls=0;
static int initNameOriginalWithType(const uint16_t*, uint32_t* outBankId, uint32_t type)
{
    ++initNameWithTypeOriginalCalls;
    if (outBankId) *outBankId = 0x11111111u + type;
    return 17;
}
static int initNameOriginalDefault(const uint16_t*, uint32_t* outBankId)
{
    ++initNameDefaultOriginalCalls;
    if (outBankId) *outBankId = 0x22222222u;
    return 18;
}
static int initNameMemoryCopy(const void* data, uint32_t size, uint32_t* outBankId, uint32_t* outType)
{
    const auto* bank = ufrpcfilebank::find(kUFRPCInitBankId);
    check(data == ufr_pc_file_bank_blob + bank->pcOffset && size == bank->pcSize,
          "SWIG_0/SWIG_1 Init name wrappers forward the converted PC payload to MemoryCopy");
    ++initNameMemoryCopyCalls;
    if (outBankId) *outBankId = kUFRPCInitBankId;
    if (outType) *outType = 0;
    return 1;
}
static void pcFileBankEarlyHookBridgeTests()
{
    PortTestConfig config;
    alignas(8) std::array<uint8_t, 512> machFixture{};
    auto* mach = reinterpret_cast<mach_header_64*>(machFixture.data());
    auto* dylib = reinterpret_cast<dylib_command*>(machFixture.data() + sizeof(mach_header_64));
    const char imageName[] = "Frameworks/UnityFramework.framework/UnityFramework";
    mach->magic = MH_MAGIC_64; mach->cputype = CPU_TYPE_ARM64; mach->filetype = MH_DYLIB; mach->ncmds = 1;
    dylib->cmd = LC_ID_DYLIB; dylib->cmdsize = sizeof(dylib_command) + sizeof(imageName);
    dylib->dylib.name.offset = sizeof(dylib_command);
    memcpy(machFixture.data() + sizeof(mach_header_64) + sizeof(dylib_command), imageName, sizeof(imageName));
    mach->sizeofcmds = dylib->cmdsize;
    check(ufr_audio_dyld_is_unity_framework(reinterpret_cast<const mach_header*>(mach)),
          "dyld add-image parser accepts a bounded UnityFramework LC_ID_DYLIB name");
    dylib->dylib.name.offset = dylib->cmdsize;
    check(!ufr_audio_dyld_is_unity_framework(reinterpret_cast<const mach_header*>(mach)),
          "dyld add-image parser rejects an out-of-command name offset");
    dylib->dylib.name.offset = sizeof(dylib_command);
    uint16_t initName[] = {'I','n','I','t',0};
    uint16_t initBankName[] = {'I','N','I','T','.','B','N','K',0};
    uint16_t initBankExtra[] = {'I','n','i','t','.','b','n','k','X',0};
    uint16_t wrongName[] = {'m','a','i','n',0};
    check(ufr_pc_init_bank_name_matches(initName,0,true) &&
          ufr_pc_init_bank_name_matches(initBankName,0,true) &&
          !ufr_pc_init_bank_name_matches(initBankExtra,0,true) &&
          !ufr_pc_init_bank_name_matches(wrongName,0,true) &&
          !ufr_pc_init_bank_name_matches(initName,1,true),
          "name-load wrappers match Init and Init.bnk case-insensitively while preserving type zero");
    bool oldHook = g_audioPCInitBankEarlyHook.load(std::memory_order_acquire);
    bool oldFailed = g_audioPCInitBankEarlyHookFailed.load(std::memory_order_acquire);
    bool oldContent = g_audioPCContentReady.load(std::memory_order_acquire);
    void* oldTargets[3] = {g_audioPCInitEarlyTargets[0], g_audioPCInitEarlyTargets[1], g_audioPCInitEarlyTargets[2]};
    void* oldFileLoads[4] = {g_audioPCFileBankLoad[0], g_audioPCFileBankLoad[1], g_audioPCFileBankLoad[2], g_audioPCFileBankLoad[3]};
    void* oldBankLoads[8] = {g_audioPCBankLoad[0], g_audioPCBankLoad[1], g_audioPCBankLoad[2], g_audioPCBankLoad[3],
                             g_audioPCBankLoad[4], g_audioPCBankLoad[5], g_audioPCBankLoad[6], g_audioPCBankLoad[7]};
    void* oldNameLoads[2] = {g_audioPCInitNameLoad[0], g_audioPCInitNameLoad[1]};
    void* oldNameTargets[2] = {g_audioPCInitNameTargets[0], g_audioPCInitNameTargets[1]};
    g_audioPCInitEarlyTargets[0] = (void*)0x1100;
    g_audioPCInitEarlyTargets[1] = (void*)0x1200;
    g_audioPCInitEarlyTargets[2] = (void*)0x1300;
    g_audioPCInitNameTargets[0] = (void*)0x1400;
    g_audioPCInitNameTargets[1] = (void*)0x1500;
    g_audioPCFileBankLoad[0] = (void*)0x2100;
    g_audioPCFileBankLoad[1] = (void*)0x2200;
    g_audioPCBankLoad[3] = (void*)0x2300;
    g_audioPCInitNameLoad[0] = (void*)0x2400;
    g_audioPCInitNameLoad[1] = (void*)0x2500;
    g_audioPCInitBankEarlyHook.store(true, std::memory_order_release);
    check(ufr_audio_pc_init_early_owned(0, (void*)0x1100) &&
          ufr_audio_pc_init_early_owned(1, (void*)0x1200) &&
          ufr_audio_pc_init_early_owned(2, (void*)0x1300),
          "early Init-bank hook records all three verified targets and trampolines");
    check(ufr_audio_pc_init_name_owned(0, (void*)0x1400) &&
          ufr_audio_pc_init_name_owned(1, (void*)0x1500),
          "early Init-bank hook records both UTF-16 name-load targets and trampolines");
    const uint32_t patchedPrologue[4] = {0x14000000, 0x14000000, 0x14000000, 0x14000000};
    const uint32_t originalPrologue[4] = {0xa9be4ff4, 0xa9017bfd, 0x910043fd, 0xaa0103f3};
    check(ufr_audio_pc_entry_matches((void*)0x1100, originalPrologue, 0) &&
          ufr_audio_pc_entry_matches((void*)0x1200, originalPrologue, 1) &&
          ufr_audio_pc_entry_matches((void*)0x1300, originalPrologue, 2),
          "patched early prologues pass late ABI preflight through the recorded targets");
    check(!ufr_audio_pc_entry_matches(patchedPrologue, originalPrologue, std::size(g_audioPCInitEarlyTargets)),
          "an unrelated patched prologue still fails the fail-fast ABI gate");
    check(!ufr_audio_pc_init_early_owned(0, (void*)0x1108),
          "late installation does not skip a hook when its entry is not the recorded early target");
    g_audioPCInitBankEarlyHook.store(false, std::memory_order_release);
    g_audioPCContentReady.store(false, std::memory_order_release);
    check(!ufr_pc_file_bank_prepare(kUFRPCInitBankId, 0),
          "a partial or failed early hook never sends Init.bnk to a null MemoryCopy trampoline");

    UFRPCFileBankRead oldReader = g_audioPCFileBankRead;
    const bool oldContentForName = g_audioPCContentReady.load(std::memory_order_acquire);
    const bool oldEarlyForName = g_audioPCInitBankEarlyHook.load(std::memory_order_acquire);
    const void* oldMemoryCopy = g_audioPCBankLoad[3];
    const void* oldNameWithType = g_audioPCInitNameLoad[0];
    const void* oldNameDefault = g_audioPCInitNameLoad[1];
    initNameWithTypeOriginalCalls = initNameDefaultOriginalCalls = initNameMemoryCopyCalls = 0;
    g_audioPCFileBankRead = +[](const ufrpcfilebank::Bank& bank, std::vector<uint8_t>& out) {
        const char* configured = std::getenv("UFR_DUALSENSE_INIT_BANK_FIXTURE");
        const char* path = configured && *configured
            ? configured : ".ufr-backups/round2-live.BsSTuM/critical-vfs.chk";
        return ufr_pc_file_bank_read_path(
            path,
            bank, out);
    };
    g_audioPCContentReady.store(false, std::memory_order_release);
    g_audioPCInitBankEarlyHook.store(true, std::memory_order_release);
    g_audioPCBankLoad[3] = (void*)initNameMemoryCopy;
    g_audioPCInitNameLoad[0] = (void*)initNameOriginalWithType;
    g_audioPCInitNameLoad[1] = (void*)initNameOriginalDefault;
    uint32_t loadedId = 0;
    check(ufr_pc_bank_file_name_with_type(initName, &loadedId, 0) == 1 && loadedId == kUFRPCInitBankId &&
          initNameMemoryCopyCalls == 1 && initNameWithTypeOriginalCalls == 0,
          "SWIG_0 Init name load converts Init with type zero and returns the native bank ID");
    loadedId = 0;
    check(ufr_pc_bank_file_name_default(initBankName, &loadedId) == 1 && loadedId == kUFRPCInitBankId &&
          initNameMemoryCopyCalls == 2 && initNameDefaultOriginalCalls == 0,
          "SWIG_1 Init.bnk name load converts the default type-zero overload");
    loadedId = 0;
    check(ufr_pc_bank_file_name_with_type(initBankExtra, &loadedId, 0) == 17 && loadedId == 0x11111111u &&
          initNameWithTypeOriginalCalls == 1 &&
          ufr_pc_bank_file_name_with_type(initName, nullptr, 1) == 17 && initNameWithTypeOriginalCalls == 2,
          "name wrappers preserve non-Init names, suffixes, and nonzero bank types through the original ABI");
    check(ufr_pc_bank_file_name_default(wrongName, &loadedId) == 18 && loadedId == 0x22222222u &&
          initNameDefaultOriginalCalls == 1,
          "SWIG_1 non-Init names retain the original output and result");
    g_audioPCFileBankRead = oldReader;
    g_audioPCContentReady.store(oldContentForName, std::memory_order_release);
    g_audioPCInitBankEarlyHook.store(oldEarlyForName, std::memory_order_release);
    g_audioPCBankLoad[3] = const_cast<void*>(oldMemoryCopy);
    g_audioPCInitNameLoad[0] = const_cast<void*>(oldNameWithType);
    g_audioPCInitNameLoad[1] = const_cast<void*>(oldNameDefault);
    for (unsigned i=0; i<3; ++i) g_audioPCInitEarlyTargets[i] = oldTargets[i];
    for (unsigned i=0; i<4; ++i) g_audioPCFileBankLoad[i] = oldFileLoads[i];
    for (unsigned i=0; i<8; ++i) g_audioPCBankLoad[i] = oldBankLoads[i];
    for (unsigned i=0; i<2; ++i) {
        g_audioPCInitNameLoad[i] = oldNameLoads[i];
        g_audioPCInitNameTargets[i] = oldNameTargets[i];
    }
    g_audioPCInitBankEarlyHook.store(oldHook, std::memory_order_release);
    g_audioPCInitBankEarlyHookFailed.store(oldFailed, std::memory_order_release);
    g_audioPCContentReady.store(oldContent, std::memory_order_release);
}

static void pcFileBankBridgeTests() {
    PortTestConfig config;
    const auto* entry=ufrpcfilebank::find(0x011eedbb);
    const auto* init=ufrpcfilebank::find(0x50c63a23);
    check(entry && init && init->type==0 && init->changes==10 && ufrpcfilebank::kBankCount==1835,
          "all original PC Motion/Speaker banks and the Wwise Init bank include live file-load entries");
    for (const auto& b:ufrpcfilebank::kBanks) {
        uint8_t digest[32];
        check(b.pcOffset<=ufrpcfilebank::kBlobSize && b.pcSize<=ufrpcfilebank::kBlobSize-b.pcOffset &&
              !(uintptr_t(ufr_pc_file_bank_blob+b.pcOffset)&63),"every original PC file bank is aligned and in bounds");
        CC_SHA256(ufr_pc_file_bank_blob+b.pcOffset,b.pcSize,digest);
        check(!memcmp(digest,b.pcSHA,32),"every full original PC file bank matches its audited runtime hash");
        check(ufrpcbank::read32(ufr_pc_file_bank_blob+b.pcOffset+12)==b.id &&
              ufrpcbank::read32(ufr_pc_file_bank_blob+b.pcOffset+28)==b.type,"PC file bank preserves exact ID and bank type");
    }
    if (!ufr_dualsense_fixture_available(
            @"validation/20261018-dualsense-pcm/pc-content/pc-file-bank-manifest.json",
            "PC file bank manifest fixture") ||
        !ufr_dualsense_fixture_available(
            @"validation/20261018-dualsense-pcm/pc-content/banks/ios/main/011eedbb.bnk",
            "original authored bank fixture")) return;
    NSData* manifest=[NSData dataWithContentsOfFile:@"validation/20261018-dualsense-pcm/pc-content/pc-file-bank-manifest.json"];
    NSDictionary* sourceAudit=[NSJSONSerialization JSONObjectWithData:manifest options:0 error:nullptr];
    NSString* sourcePath=nil;
    for (NSDictionary* input in sourceAudit[@"inputs"])
        if ([input[@"platform"] isEqual:@"ios"] && [input[@"group"] isEqual:@"main"]) sourcePath=input[@"path"];
    std::vector<uint8_t> original;
    check(sourcePath && ufr_pc_file_bank_read_path(sourcePath.fileSystemRepresentation,*entry,original) &&
          original.size()==335,"real encrypted VFS is opened read only, full-package SHA verified, and exact bank slice decrypted");
    NSString* copy=[NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-file-package-proof.chk"];
    check([[NSFileManager defaultManager] copyItemAtPath:sourcePath toPath:copy error:nullptr],"create owned package-validation fixture");
    struct stat sourceStat{},copyStat{};stat(sourcePath.fileSystemRepresentation,&sourceStat);stat(copy.fileSystemRepresentation,&copyStat);
    check(sourceStat.st_ino!=copyStat.st_ino && copyStat.st_nlink==1,"validation fixture never shares a writable hard link with game resources");
    check(ufr_pc_file_bank_read_path(copy.fileSystemRepresentation,*entry,original),"independent verified package copy can populate the source-proof cache");
    int fd=open(copy.fileSystemRepresentation,O_RDWR);uint8_t byte=0;
    check(fd>=0 && pread(fd,&byte,1,0)==1,"read owned package fixture header");byte^=1;
    check(pwrite(fd,&byte,1,0)==1 && !close(fd),"mutate owned fixture without touching game VFS");
    check(!ufr_pc_file_bank_read_path(copy.fileSystemRepresentation,*entry,original),
          "source cache invalidates on file changes and rejects a same-size package even if this bank slice is unchanged");
    check(!unlink(copy.fileSystemRepresentation),"remove owned source-proof experiment");
    g_audioPCFileBankRead=+[](const ufrpcfilebank::Bank& bank,std::vector<uint8_t>& out)->bool {
        check(bank.id==0x011eedbb,"only known file bank is read");
        NSData* data=[NSData dataWithContentsOfFile:@"validation/20261018-dualsense-pcm/pc-content/banks/ios/main/011eedbb.bnk"];
        out.assign((const uint8_t*)data.bytes,(const uint8_t*)data.bytes+data.length);
        if (fileBankCorrupt) out.back()^=1;
        return true;
    };
    g_audioPCContentReady=true;g_audioPCMediaReady=true;
    g_audioPCMediaSetOriginal=+[](const ufrpcmedia::SourceSettings* s,uint32_t count)->int {
        for (uint32_t i=0;i<count;++i) {
            const auto* media=ufr_pc_media_find(s[i].sourceID);
            check(media && s[i].pMediaMemory==ufr_pc_media_blob+media->pcOffset && s[i].uMediaSize==media->pcSize,
                  "real bank load preloads complete original PC WEM without synthesis or truncation");
            ++fileBankMediaCalls;
        }
        return 1;
    };
    g_audioPCFileBankLoad[2]=(void*)+[](uint32_t,void*,void*,uint32_t)->int {++fileBankNativeCalls;return 17;};
    g_audioPCBankLoad[7]=(void*)+[](const void* data,uint32_t size,void* callback,void* cookie,uint32_t* bank,uint32_t* type)->int {
        const auto* b=ufrpcfilebank::find(0x011eedbb);++fileBankCopyCalls;
        check(data==ufr_pc_file_bank_blob+b->pcOffset && size==b->pcSize && callback==(void*)0x4455,
              "actual ID load sends the complete original PC bank to native MemoryCopy with callback intact");
        *bank=b->id;*type=b->type;fileBankNativeData=data;fileBankNativeCookie=cookie;return 1;
    };
    g_audioPCBankCallback=+[](uint32_t id,const void* data,int result,void* cookie) {
        check(id==0x011eedbb && !data && result==1 && cookie==(void*)0x7788,
              "file callback retains null file-data identity and the game's original cookie");++fileBankCallbacks;
    };
    check(ufr_pc_bank_file_async(entry->id,(void*)0x4455,(void*)0x7788,entry->type)==1 &&
          fileBankCopyCalls==1 && !fileBankNativeCalls,"known file/ID load reaches original PC memory path");
    check(fileBankMediaCalls==2208,"file loading covers every original PC wave and speaker resource");
    check(ufr_pc_bank_runtime().pending.size()==1,"async file bank remains live until native completion");
    ufr_pc_bank_callback(entry->id,fileBankNativeData,1,fileBankNativeCookie);
    check(fileBankCallbacks==1 && ufr_pc_bank_runtime().pending.empty(),"file completion releases its operation and preserves callback identity");
    fileBankCorrupt=true;
    check(ufr_pc_bank_file_async(entry->id,(void*)0x4455,(void*)0x7788,entry->type)==17 && fileBankNativeCalls==1,
          "updated or corrupted source banks retain the native file path instead of a guessed PC replacement");
    fileBankCorrupt=false;
    check(ufr_pc_bank_file_async(0xdeadbeef,nullptr,nullptr,30)==17 && fileBankNativeCalls==2 &&
          ufr_pc_bank_file_async(entry->id,nullptr,nullptr,31)==17 && fileBankNativeCalls==3,
          "unknown bank IDs and differing bank types preserve the original file API");
    auto converted=g_audioPCFileBanksConverted.load();
    g_audioPCContentReady=false;
    check(ufr_pc_bank_file_async(entry->id,nullptr,nullptr,30)==17 && g_audioPCFileBanksConverted==converted,
          "file replacement remains disabled until every native hook is ready");
    g_audioPCContentReady=true;
    g_audioPCBankLoad[7]=(void*)+[](const void*,uint32_t,void*,void*,uint32_t*,uint32_t*)->int {return 69;};
    check(ufr_pc_bank_file_async(entry->id,nullptr,nullptr,30)==69 && ufr_pc_bank_runtime().pending.empty(),
          "native failure and duplicate results release the file operation without a fabricated callback");
    g_audioPCBankLoad[7]=(void*)+[](const void* data,uint32_t,void*,void* cookie,uint32_t* id,uint32_t* type)->int {
        *id=0x011eedbb;*type=30;ufr_pc_bank_callback(*id,data,1,cookie);return 1;
    };
    check(ufr_pc_bank_file_async(entry->id,(void*)0x4455,(void*)0x7788,30)==1 &&
          fileBankCallbacks==2 && ufr_pc_bank_runtime().pending.empty(),"immediate file-load completion preserves lifetime and callback identity");
    g_audioPCBankLoad[3]=(void*)+[](const void* data,uint32_t size,uint32_t* id,uint32_t* type)->int {
        const auto* bank=ufrpcfilebank::find(0x011eedbb);
        check(data==ufr_pc_file_bank_blob+bank->pcOffset && size==bank->pcSize,"sync ID load uses the same complete PC bank");
        *id=bank->id;*type=bank->type;return 1;
    };
    check(ufr_pc_bank_file_sync(entry->id,30)==1 && ufr_pc_bank_runtime().pending.empty(),"synchronous file bank preserves the native result without async ownership");
    unsigned nativeUnsets=0;
    g_audioPCMediaUnsetOriginal=+[](const ufrpcmedia::SourceSettings*,uint32_t count)->int {return count==1?1:2;};
    for (bool registered:ufr_pc_stream_media().registered) nativeUnsets+=registered;
    check(nativeUnsets==2208 && fileBankMediaCalls==2208,"repeated banks reuse every original PC registration");
    ufr_pc_media_clear();
    for (bool registered:ufr_pc_stream_media().registered) check(!registered,"Clear releases the complete resident PC media set");
    fileBankMediaCalls=0;
    g_audioPCMediaSetOriginal=+[](const ufrpcmedia::SourceSettings*,uint32_t)->int {return ++fileBankMediaCalls==7?52:1;};
    check(!ufr_pc_media_require_all(),"a partial native preload failure prevents an incomplete PC bank from loading");
    g_audioPCMediaSetOriginal=+[](const ufrpcmedia::SourceSettings*,uint32_t count)->int {return count==1?1:2;};
    check(ufr_pc_media_require_all(),"later retry completes only missing original registrations after partial failure");
    ufr_pc_media_clear();
    g_audioPCFileBankRead=ufr_pc_file_bank_read;
    g_audioPCContentReady=false;g_audioPCMediaReady=false;
    g_audioPCMediaSetOriginal=nullptr;g_audioPCMediaUnsetOriginal=nullptr;g_audioPCBankCallback=nullptr;
    std::fill(std::begin(g_audioPCBankLoad),std::end(g_audioPCBankLoad),nullptr);
    std::fill(std::begin(g_audioPCFileBankLoad),std::end(g_audioPCFileBankLoad),nullptr);
}
