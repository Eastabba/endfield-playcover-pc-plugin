// Offline fixtures execute the inspected legacy wrappers without loading the
// installed dylib. Its file is read only; all code changes affect private mmap.
#import <Foundation/Foundation.h>
#import <CoreGraphics/CoreGraphics.h>
#import <libkern/OSCacheControl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <dlfcn.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <stdexcept>
#include <string>
#include <vector>
#include <CommonCrypto/CommonDigest.h>

static void ULog(const char* format,...)
{
    va_list args;va_start(args,format);vfprintf(stderr,format,args);va_end(args);
    fputc('\n',stderr);
}
#define ufr_write_memory ufr_fixture_actual_write_memory
#include "../UFRNativeTrace.hpp"
#undef ufr_write_memory
struct WriteRecord { void* address; size_t bytes; bool code; };
static std::vector<WriteRecord> writes;
static bool ufr_write_memory(void* address,const void* data,size_t bytes,bool code)
{
    writes.push_back({address,bytes,code});
    return ufr_fixture_actual_write_memory(address,data,bytes,code);
}
#include "../UFRNativeResolutionGuard.hpp"
#include "../UFRNativeLODGuard.hpp"
#if !defined(UFR_TEST_NO_LEGACY_DELEGATION) && __has_include("../UFRLegacyLODDelegation.hpp")
#include "../UFRLegacyLODDelegation.hpp"
#define HAS_LEGACY_DELEGATION 1
#else
#define HAS_LEGACY_DELEGATION 0
#endif

static constexpr const char* installedPath=
    "validation/20261013-quality-final/installed-libUnityFPSResolutionUnlocker.dylib";
static constexpr size_t begin=0x477f0,end=0x479a0,windowBytes=432;
static_assert(end-begin==windowBytes,"the complete adjacent wrapper range is 432 bytes");
static void require(bool ok,const char* message)
{
    if(!ok) throw std::runtime_error(message);
}
static uint32_t bits(float value) { uint32_t result;memcpy(&result,&value,4);return result; }
static float from_bits(uint32_t value) { float result;memcpy(&result,&value,4);return result; }
static std::string sha(const void* data,size_t bytes)
{
    unsigned char digest[CC_SHA256_DIGEST_LENGTH];CC_SHA256(data,(CC_LONG)bytes,digest);
    char text[65];for(size_t i=0;i<sizeof(digest);++i) snprintf(text+2*i,3,"%02x",digest[i]);
    return text;
}
static std::vector<uint8_t> read_installed_fixture(void)
{
    int fd=open(installedPath,O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
    require(fd>=0,"exact local installed fixture opens read only");
    struct stat info={};
    require(!fstat(fd,&info) && S_ISREG(info.st_mode) && info.st_size==561152 &&
        !(info.st_flags&SF_DATALESS),"fixture is the bounded resident regular file");
    std::vector<uint8_t> data((size_t)info.st_size);size_t done=0;
    while(done<data.size()){
        ssize_t count=read(fd,data.data()+done,data.size()-done);
        require(count>0,"bounded fixture read completes");done+=(size_t)count;
    }
    close(fd);
    require(sha(data.data(),data.size())=="1c9843b03550351e7f58adf9ecf55a78d463f288e5c422b2f5f384821e27ca99",
        "fixture SHA256 matches the immutable inspected installed main");
    require(sha(data.data()+begin,212)=="923d8bc8aaac5ae72ab87c28c605db517d82ae4073366daa25ed6ce097000277",
        "complete parent wrapper fixture matches inspected bytes");
    require(sha(data.data()+0x478c4,220)=="e1d48d460c594b3c58f7b7611edf6d88740428ad9bc15cce5414fc638c82aaf7",
        "complete tag wrapper fixture includes its final return");
    return data;
}
#if HAS_LEGACY_DELEGATION
static bool installed_file_equals_fixture(const std::vector<uint8_t>& fixture)
{
    // The client update can remove this file; a source-built main has a
    // different identity. Neither state may pass the legacy disk gate.
    int fd=open(ufr_legacy_lod_installed_path(),O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
    if(fd<0)return false;
    struct stat info={};bool equal=false;
    if(!fstat(fd,&info) && S_ISREG(info.st_mode) && !(info.st_flags&SF_DATALESS) &&
       info.st_size==(off_t)fixture.size()){
        std::vector<uint8_t> actual(fixture.size());size_t done=0;
        while(done<actual.size()){
            ssize_t count=read(fd,actual.data()+done,actual.size()-done);
            if(count<=0)break;
            done+=(size_t)count;
        }
        equal=done==actual.size() && actual==fixture;
    }
    close(fd);return equal;
}
#endif
struct Record { uint32_t valueBits=0,tag=0;const void* method=nullptr;unsigned calls=0; };
static Record parentRecord,tagRecord;
static void parent_record(float value,const void* method)
{
    parentRecord.valueBits=bits(value);parentRecord.method=method;++parentRecord.calls;
}
static void tag_record(uint32_t tag,float value,const void* method)
{
    tagRecord.tag=tag;tagRecord.valueBits=bits(value);tagRecord.method=method;++tagRecord.calls;
}
using ParentWrapper=void(*)(float,const void*);
using TagWrapper=void(*)(uint32_t,float,const void*);
struct Fixture {
    uint8_t* image;
    size_t size=0x2b8000;
    explicit Fixture(const std::vector<uint8_t>& file)
    {
        image=(uint8_t*)mmap(nullptr,size,PROT_READ|PROT_WRITE,MAP_PRIVATE|MAP_ANON,-1,0);
        require(image!=MAP_FAILED,"private virtual legacy image allocated");
        require(!((uintptr_t)image&0xfff),"image base supports unchanged ADRP instructions");
        memcpy(image,file.data(),file.size());
        // The unchanged BLs target the exact cfg_integer offset. MOV w0,w1
        // returns the original default (distance=2, observe-only=0), using the
        // same ABI; the wrappers' config branch and max-8 FP code really run.
        const uint32_t configDefault[]={0x2a0103e0,0xd65f03c0};
        memcpy(image+0x44e4,configDefault,sizeof(configDefault));
        originals((void*)parent_record,(void*)tag_record);
        sys_icache_invalidate(image,0x64000);
        require(!mprotect(image,0x64000,PROT_READ|PROT_EXEC),"legacy fixture text executable");
    }
    ~Fixture(){munmap(image,size);}
    Fixture(const Fixture&)=delete;
    void originals(void* parent,void* tag)
    {
        __atomic_store_n((void**)(image+0x2b4d30),parent,__ATOMIC_RELEASE);
        __atomic_store_n((void**)(image+0x2b4d38),tag,__ATOMIC_RELEASE);
    }
    uint64_t count() const { return __atomic_load_n((uint64_t*)(image+0x2b4d70),__ATOMIC_ACQUIRE); }
    ParentWrapper parent() const {return (ParentWrapper)(image+begin);}
    TagWrapper tag() const {return (TagWrapper)(image+0x478c4);}
    const mach_header* header() const {return (const mach_header*)image;}
    std::array<uint8_t,windowBytes> window() const
    {
        std::array<uint8_t,windowBytes> data;memcpy(data.data(),image+begin,data.size());return data;
    }
    void change_word(size_t offset,uint32_t value)
    {
        size_t page=(size_t)getpagesize();uintptr_t base=(uintptr_t)(image+offset)&~(page-1);
        require(!mprotect((void*)base,page,PROT_READ|PROT_WRITE),"fixture-only mutation enables write");
        memcpy(image+offset,&value,4);sys_icache_invalidate(image+offset,4);
        require(!mprotect((void*)base,page,PROT_READ|PROT_EXEC),"fixture-only mutation restores execute");
    }
};
#if HAS_LEGACY_DELEGATION
static UFRLegacyLODDiskProof disk_proof(const std::vector<uint8_t>& bytes)
{
    UFRLegacyLODDiskProof proof;
    require(ufr_legacy_lod_file_proof(bytes.data(),bytes.size(),proof),"real disk snapshot passes production SHA/UUID gate");
    return proof;
}
static UFRLegacyLODNativeReady ready(void)
{
    return {true,true,(const void*)parent_record,(const void*)tag_record};
}
static void require_single_write(const Fixture& fixture)
{
    require(writes.size()==1 && writes[0].address==fixture.image+begin &&
        writes[0].bytes==432 && writes[0].code,"both wrappers change in one complete code transaction");
}
static void require_rx(const Fixture& fixture)
{
    std::vector<UFRRegion> regions;require(ufr_regions(fixture.image+begin,windowBytes,regions),"fixture code remains readable");
    for(const auto& region:regions)
        require(region.protection==(VM_PROT_READ|VM_PROT_EXECUTE),"original RX page permissions restored");
}
#endif
static void test_original_machine_wrapper_and_tiny_delegation(const std::vector<uint8_t>& file)
{
    // Missing the skip branch must make the second assertion fail, because the
    // baseline genuinely executes max-8 rather than a fake recording wrapper.
    Fixture fixture(file);uint64_t method=0x1234567812345678;const float tiny=1e-7f;
    parentRecord={};tagRecord={};
    fixture.parent()(tiny,&method);fixture.tag()(0xffffffffu,tiny,&method);
    require(parentRecord.valueBits==bits(8.f) && tagRecord.valueBits==bits(8.f),
        "original complete wrappers really raise tiny requests to 8 under config2");
    require(parentRecord.calls==1 && tagRecord.calls==1 && tagRecord.tag==0xffffffffu &&
        parentRecord.method==&method && tagRecord.method==&method && fixture.count()==2,
        "baseline integer tag, MethodInfo, counter and original calls verified");
#if HAS_LEGACY_DELEGATION
    UFRLegacyLODState state;auto proof=disk_proof(file);writes.clear();
    require(ufr_legacy_lod_apply_image(state,fixture.header(),proof,ready()),"verified whole-window delegation installs");
    require(state.installed,"installation status owns both verified branches");
    require_single_write(fixture);require_rx(fixture);
#endif
    fixture.parent()(tiny,&method);fixture.tag()(0xffffffffu,tiny,&method);
    require(parentRecord.valueBits==bits(tiny) && tagRecord.valueBits==bits(tiny),
        "delegated real wrappers preserve tiny 1e-7 raw requests");
    require(parentRecord.calls==2 && tagRecord.calls==2 && tagRecord.tag==0xffffffffu &&
        parentRecord.method==&method && tagRecord.method==&method && fixture.count()==4,
        "delegation preserves tag, MethodInfo, diagnostic and exactly-once originals");
#if HAS_LEGACY_DELEGATION
    auto changed=fixture.window();size_t changedWords=0;
    for(size_t i=0;i<windowBytes;i+=4)
        if(memcmp(changed.data()+i,file.data()+begin+i,4)){
            require(i==0x30 || i==0x108,"no instruction outside the two policy skips changes");
            uint32_t word;memcpy(&word,changed.data()+i,4);require(word==0x14000018,"exact inspected skip branch encoding");++changedWords;
        }
    require(changedWords==2,"two branch words are the only changes");
    require(sha(changed.data(),212)=="d864ea3deeebc3eb6b8bc89de852fa077fd5205808239a5226594bb7d87bf0c0" &&
        sha(changed.data()+212,220)=="d6ffd7387cf37ad8a74d549ec53307f03e5e7e4854c4868e2b7ea9b9ab596a8f",
        "complete patched wrapper hashes match independently derived fingerprints");
    const uint32_t inputs[]={bits(tiny),0x80000000u,0x3fa00000u,0x7fc12345u,0x7f800000u,0xff800000u};
    unsigned calls=parentRecord.calls;uint64_t counter=fixture.count();
    for(size_t i=0;i<std::size(inputs);++i){
        uint64_t token=i+0xf00d;uint32_t tag=0xf0000000u+(uint32_t)i;
        fixture.parent()(from_bits(inputs[i]),&token);fixture.tag()(tag,from_bits(inputs[i]),&token);
        require(parentRecord.valueBits==inputs[i] && tagRecord.valueBits==inputs[i] && tagRecord.tag==tag &&
            parentRecord.method==&token && tagRecord.method==&token,"all raw float bits, full uint32 tag and MethodInfo survive");
    }
    require(parentRecord.calls==calls+std::size(inputs) && tagRecord.calls==calls+std::size(inputs) &&
        fixture.count()==counter+2*std::size(inputs),"each machine wrapper invokes original and increments diagnostic once");
    fixture.originals(nullptr,nullptr);calls=parentRecord.calls;counter=fixture.count();
    fixture.parent()(tiny,&method);fixture.tag()(0xffffffffu,tiny,&method);
    require(parentRecord.calls==calls && tagRecord.calls==calls && fixture.count()==counter,
        "delegation preserves both null-original paths without an extra diagnostic or call");
    fixture.originals((void*)parent_record,(void*)tag_record);
    writes.clear();auto noReady=ready();noReady.parentInstalled=false;noReady.tagInstalled=false;
    require(ufr_legacy_lod_apply_image(state,fixture.header(),proof,noReady) && state.installed && writes.empty(),
        "already-installed bytes reverify without a policy-enabled/readiness gate or another write");
    writes.clear();require(ufr_legacy_lod_restore_image(state,fixture.header(),proof),"explicit rollback restores both wrappers");
    require_single_write(fixture);require_rx(fixture);
    require(!state.installed && !memcmp(fixture.image+begin,file.data()+begin,windowBytes),"explicit rollback restores every original wrapper byte");
    fixture.parent()(tiny,&method);fixture.tag()(6,tiny,&method);
    require(parentRecord.valueBits==bits(8.f) && tagRecord.valueBits==bits(8.f),"rollback really reinstates the old max-8 behavior");
    writes.clear();require(ufr_legacy_lod_restore_image(state,fixture.header(),proof) && writes.empty(),"already-original rollback rechecks without writing");
#endif
    puts("PASS actual complete wrapper baseline, tiny/raw ABI and one-window rollback");
}
#if HAS_LEGACY_DELEGATION
static void test_refusals_and_no_half_install(const std::vector<uint8_t>& file)
{
    auto proof=disk_proof(file);Fixture fixture(file);UFRLegacyLODState state;auto baseline=fixture.window();
    auto native=ready();native.tagInstalled=false;writes.clear();
    require(!ufr_legacy_lod_apply_image(state,fixture.header(),proof,native) && writes.empty(),"one native hook cannot delegate legacy policy");
    native=ready();native.parentOriginal=nullptr;
    require(!ufr_legacy_lod_apply_image(state,fixture.header(),proof,native) && writes.empty(),"null original cannot satisfy live readiness");
    native=ready();native.tagOriginal=fixture.image+0x2b4d70;
    require(!ufr_legacy_lod_apply_image(state,fixture.header(),proof,native) && writes.empty(),"readable data is not an executable original");
    native=ready();native.parentOriginal=(void*)1;
    require(!ufr_legacy_lod_apply_image(state,fixture.header(),proof,native) && writes.empty(),"unmapped original is refused without dereferencing");
    native=ready();native.parentOriginal=fixture.image+begin;
    require(!ufr_legacy_lod_apply_image(state,fixture.header(),proof,native) && writes.empty(),"managed wrapper cannot be mistaken for a native original");
    require(fixture.window()==baseline && !state.installed,"readiness failures leave both complete wrappers untouched");
    std::vector<uint8_t> wrongFile=file;wrongFile.back()^=1;UFRLegacyLODDiskProof badProof=disk_proof(file);
    require(!ufr_legacy_lod_file_proof(wrongFile.data(),wrongFile.size(),badProof),"wrong full-file SHA refused even with original wrapper bytes");
    require(!ufr_legacy_lod_apply_image(state,fixture.header(),badProof,ready()) &&
        !ufr_legacy_lod_restore_image(state,fixture.header(),badProof) && writes.empty(),
        "failed replacement file proof clears earlier validity and cannot install or restore");
    require(!ufr_legacy_lod_file_proof(file.data(),1024*1024+1,badProof) &&
        !ufr_legacy_lod_file_proof(file.data(),file.size()-1,badProof) &&
        !ufr_legacy_lod_file_proof(nullptr,file.size(),badProof),"oversized, truncated and null snapshots rejected before hashing");
    require(!ufr_legacy_lod_apply_image(state,nullptr,proof,ready()) &&
        !ufr_legacy_lod_apply_image(state,(const mach_header*)1,proof,ready()) && writes.empty(),
        "unmapped header ranges are refused before reading load commands");
    uint32_t uuidOffset=0,platformOffset=0;
    auto h=(const mach_header_64*)file.data();const uint8_t* command=(const uint8_t*)(h+1);
    for(uint32_t i=0;i<h->ncmds;i++){
        auto load=(const load_command*)command;
        if(load->cmd==LC_UUID) uuidOffset=(uint32_t)(command-file.data()+offsetof(uuid_command,uuid));
        if(load->cmd==LC_BUILD_VERSION) platformOffset=(uint32_t)(command-file.data()+offsetof(build_version_command,platform));
        command+=load->cmdsize;
    }
    require(uuidOffset,"test finds actual Mach-O UUID command");uint32_t uuidWord;memcpy(&uuidWord,file.data()+uuidOffset,4);
    fixture.change_word(uuidOffset,uuidWord^1);
    require(!ufr_legacy_lod_apply_image(state,fixture.header(),proof,ready()) && writes.empty(),"wrong loaded UUID refuses known disk file");
    fixture.change_word(uuidOffset,uuidWord);
    fixture.change_word(offsetof(mach_header_64,cpusubtype),CPU_SUBTYPE_ARM64E);
    require(!ufr_legacy_lod_apply_image(state,fixture.header(),proof,ready()) && writes.empty(),"uninspected CPU subtype refuses patch");
    fixture.change_word(offsetof(mach_header_64,cpusubtype),CPU_SUBTYPE_ARM64_ALL);
    require(platformOffset,"test finds actual platform command");fixture.change_word(platformOffset,PLATFORM_MACOS);
    require(!ufr_legacy_lod_apply_image(state,fixture.header(),proof,ready()) && writes.empty(),"a non-Catalyst loaded build is refused");
    fixture.change_word(platformOffset,6);
    fixture.change_word(offsetof(mach_header_64,sizeofcmds),UINT32_MAX);
    require(!ufr_legacy_lod_apply_image(state,fixture.header(),proof,ready()) && writes.empty(),"oversized loaded commands are refused before range arithmetic");
    fixture.change_word(offsetof(mach_header_64,sizeofcmds),h->sizeofcmds);
    uint32_t firstCommandSize;size_t firstSizeOffset=sizeof(mach_header_64)+offsetof(load_command,cmdsize);
    memcpy(&firstCommandSize,file.data()+firstSizeOffset,4);fixture.change_word(firstSizeOffset,0);
    require(!ufr_legacy_lod_apply_image(state,fixture.header(),proof,ready()) && writes.empty(),"malformed command walk cannot stall or escape its bound");
    fixture.change_word(firstSizeOffset,firstCommandSize);
    size_t page=(size_t)getpagesize();uintptr_t codePage=(uintptr_t)(fixture.image+begin)&~(page-1);
    require(!mprotect((void*)codePage,page,PROT_READ),"fixture temporarily denies execute");
    require(!ufr_legacy_lod_apply_image(state,fixture.header(),proof,ready()) && writes.empty(),"matching wrapper bytes in a non-executable region are refused");
    require(!mprotect((void*)codePage,page,PROT_READ|PROT_EXEC),"fixture restores RX after refusal");
    uint32_t originalWord;memcpy(&originalWord,file.data()+begin+4,4);
    fixture.change_word(begin+4,0xd503201f);
    require(!ufr_legacy_lod_apply_image(state,fixture.header(),proof,ready()) && writes.empty(),"changed non-site wrapper instruction fails complete hash gate");
    fixture.change_word(begin+4,originalWord);
    fixture.change_word(0x47820,0x14000018);auto mixed=fixture.window();
    require(!ufr_legacy_lod_apply_image(state,fixture.header(),proof,ready()) &&
        !ufr_legacy_lod_restore_image(state,fixture.header(),proof) && writes.empty() && fixture.window()==mixed,
        "mixed single-branch state cannot install or restore the other half");
    puts("PASS full-file/version/live-original gates and no half install");
}
static void test_restore_refuses_modified_delegated_body(const std::vector<uint8_t>& file)
{
    auto proof=disk_proof(file);Fixture fixture(file);UFRLegacyLODState state;writes.clear();
    require(ufr_legacy_lod_apply_image(state,fixture.header(),proof,ready()),"rollback corruption fixture delegates");
    fixture.change_word(begin+4,0xd503201f);auto changed=fixture.window();writes.clear();
    require(!ufr_legacy_lod_apply_image(state,fixture.header(),proof,ready()) &&
        !ufr_legacy_lod_restore_image(state,fixture.header(),proof) && writes.empty() && fixture.window()==changed && !state.installed,
        "modified delegated body cannot be claimed installed or overwritten by administrative rollback");
    uint32_t original;memcpy(&original,file.data()+begin+4,4);fixture.change_word(begin+4,original);
    require(ufr_legacy_lod_restore_image(state,fixture.header(),proof),"rollback accepts the reverified complete delegated body");
    require_single_write(fixture);require_rx(fixture);
    require(!memcmp(fixture.image+begin,file.data()+begin,windowBytes),"restoration uses the full verified original disk snapshot");
    puts("PASS rollback refuses tampered delegated bodies before the only whole-window restore");
}
static void test_kernel_write_refusal_is_atomic(const std::vector<uint8_t>& file)
{
    auto proof=disk_proof(file);Fixture fixture(file);UFRLegacyLODState state;auto baseline=fixture.window();
    size_t page=(size_t)getpagesize();uintptr_t codePage=(uintptr_t)(fixture.image+begin)&~(page-1);
    require(mach_vm_protect(mach_task_self(),codePage,page,true,VM_PROT_READ|VM_PROT_EXECUTE)==KERN_SUCCESS,
        "kernel fixture locks maximum protection to RX");
    writes.clear();require(!ufr_legacy_lod_apply_image(state,fixture.header(),proof,ready()),"real writer refuses a code page without writable maximum permission");
    require_single_write(fixture);require_rx(fixture);
    require(fixture.window()==baseline && !state.installed,"failed whole-window transaction leaves no installed branch");
    puts("PASS actual kernel write failure leaves both wrappers unchanged and RX");
}
static uint8_t* nativeCulling=nullptr;
static std::array<uint32_t,35> nativeTagBits={};
static std::array<unsigned,35> nativeTagCalls={};
static uint32_t nativeParentBits=0;
static unsigned nativeParentCalls=0;
static void native_parent(float value)
{
    nativeParentBits=bits(value);++nativeParentCalls;float squared=value*value;memcpy(nativeCulling+0x178,&squared,4);
}
static void native_tag(uint32_t tag,float value)
{
    if(tag>=35)return;
    nativeTagBits[tag]=bits(value);++nativeTagCalls[tag];float squared=value*value,negative=-std::min(squared,1.f);
    memcpy(nativeCulling+0x17c+tag*4,&squared,4);memcpy(nativeCulling+0x57c+tag*4,&negative,4);
}
static void managed_parent_bridge(float value,const void* method)
{
    parent_record(value,method);ufr_hg_lod_parent_hook(value);
}
static void managed_tag_bridge(uint32_t tag,float value,const void* method)
{
    tag_record(tag,value,method);ufr_hg_lod_tag_hook(tag,value);
}
static void test_disabled_native_restoration_keeps_passthrough(const std::vector<uint8_t>& file)
{
    alignas(8) uint8_t culling[0x1000]={},manager[0xb0]={};float squared=64,negative=-1;
    memcpy(culling+0x178,&squared,4);
    for(unsigned tag=0;tag<35;++tag){memcpy(culling+0x17c+tag*4,&squared,4);memcpy(culling+0x57c+tag*4,&negative,4);}
    nativeCulling=culling;void* managerSlot=manager;memcpy(manager+0xa8,&nativeCulling,8);
    g_hgLODProfile=&kUFRNativeBuildProfiles[0];
    g_hgLODUnityBase=(uintptr_t)&managerSlot-0x1371eea0;g_hgLODCulling=nullptr;
    g_hgLODParentInstalled=true;g_hgLODTagInstalled=true;g_hgLODOriginalParent=(void*)native_parent;g_hgLODOriginalTag=(void*)native_tag;
    for(auto& flag:g_hgLODHasTags)flag.store(false);g_hgLODHasParent.store(false);
    g_hgLODPendingRestore.store(false);g_hgLODEnabled.store(true);g_hgLODQuality.store(2);
    nativeTagBits={};nativeTagCalls={};nativeParentCalls=0;parentRecord={};tagRecord={};
    Fixture fixture(file);fixture.originals((void*)managed_parent_bridge,(void*)managed_tag_bridge);
    UFRLegacyLODState state;auto proof=disk_proof(file);writes.clear();
    require(ufr_legacy_lod_apply_image(state,fixture.header(),proof,{true,true,(void*)native_parent,(void*)native_tag}),
        "both real native originals allow delegation fixture");
    uint64_t method=0xface;float tiny=1e-7f;
    fixture.parent()(tiny,&method);fixture.tag()(6,tiny,&method);
    require(bits(g_hgLODRequestedParent.load())==bits(tiny) && bits(g_hgLODRequestedTags[6].load())==bits(tiny),
        "real native guard observes original tiny requests after managed delegation");
    unsigned parents=nativeParentCalls,tags=nativeTagCalls[6];ufr_hg_lod_tick(false,2);
    require(!g_hgLODEnabled.load() && !g_hgLODPendingRestore.load() && nativeParentBits==bits(tiny) &&
        nativeTagBits[6]==bits(tiny) && nativeParentCalls==parents+1 && nativeTagCalls[6]==tags+1,
        "real disabled native lifecycle restores the exact tiny values through originals");
    writes.clear();require(ufr_legacy_lod_apply_image(state,fixture.header(),proof,{false,false,nullptr,nullptr}) && writes.empty(),
        "disabled policy does not reinstall obsolete max-8 wrapper policy");
    parents=parentRecord.calls;tags=tagRecord.calls;
    fixture.parent()(tiny,&method);fixture.tag()(6,tiny,&method);
    require(parentRecord.valueBits==bits(tiny) && tagRecord.valueBits==bits(tiny) &&
        nativeParentBits==bits(tiny) && nativeTagBits[6]==bits(tiny) && parentRecord.method==&method &&
        tagRecord.method==&method && parentRecord.calls==parents+1 && tagRecord.calls==tags+1,
        "new disabled game requests pass unchanged through both original wrappers and native hooks");
    g_hgLODUnityBase=0;g_hgLODCulling=nullptr;g_hgLODParentInstalled=false;g_hgLODTagInstalled=false;
    nativeCulling=nullptr;
    puts("PASS actual native guard disable/restoration retains managed raw passthrough");
}
#endif
int main(void)
{
    @autoreleasepool {
        try {
            require([NSThread isMainThread],"native lifecycle fixture runs on main thread");
            const auto file=read_installed_fixture();
            test_original_machine_wrapper_and_tiny_delegation(file);
#if HAS_LEGACY_DELEGATION
            test_refusals_and_no_half_install(file);
            test_restore_refuses_modified_delegated_body(file);
            test_kernel_write_refusal_is_atomic(file);
            test_disabled_native_restoration_keeps_passthrough(file);
            UFRLegacyLODDiskProof local;
            require(ufr_legacy_lod_read_disk_proof(local)==installed_file_equals_fixture(file),
                "production reader admits only the exact resident installed legacy file, including after a client update");
            require(!ufr_legacy_lod_install(ready()),"production entry does not patch an unloaded legacy image");
            require(!ufr_legacy_lod_restore() && writes.empty(),"production rollback also refuses an unloaded legacy image");
            require(!ufr_legacy_lod_status().installed,"production status never claims missing-image delegation");
            require(sha(file.data(),file.size())=="1c9843b03550351e7f58adf9ecf55a78d463f288e5c422b2f5f384821e27ca99",
                "source fixture remains immutable");
#endif
            puts("PASS legacy LOD delegation offline arm64 tests");
        } catch(const std::exception& error) {
            fprintf(stderr,"FAIL: %s\n",error.what());return 1;
        }
    }
    return 0;
}
