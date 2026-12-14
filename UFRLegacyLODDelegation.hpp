// Hash-gated delegation of the two inspected legacy HG LOD blocks.
#pragma once

// Delegates only the two inspected legacy HG policy blocks. Include this after
// supplying the same ULog used by UFRNativeTrace.hpp. There are no startup installers,
// native/Resolution hooks, configuration changes, or on-disk writes here.
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <dlfcn.h>
#include <libkern/OSCacheControl.h>
#include <mach-o/loader.h>
#include <mach-o/dyld.h>
#include <CommonCrypto/CommonDigest.h>
#include <algorithm>
#include <array>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <vector>
#include "UFRNativeTrace.hpp"

static constexpr size_t kUFRLegacyLODWindowOffset=0x477f0;
static constexpr size_t kUFRLegacyLODWindowBytes=0x479a0-0x477f0; // 432, including both returns.
static constexpr size_t kUFRLegacyLODParentBytes=0x478c4-0x477f0;
static constexpr size_t kUFRLegacyLODTagBytes=0x479a0-0x478c4;
static constexpr size_t kUFRLegacyLODParentSkip=0x47820-0x477f0;
static constexpr size_t kUFRLegacyLODTagSkip=0x478f8-0x477f0;
static constexpr size_t kUFRLegacyLODFileBytes=561152;
static constexpr size_t kUFRLegacyLODReadLimit=1024*1024;
static_assert(kUFRLegacyLODWindowBytes==432 && kUFRLegacyLODParentBytes==212 &&
    kUFRLegacyLODTagBytes==220,"delegation covers both complete inspected wrappers");

static constexpr const char* kUFRLegacyLODFileSHA=
    "1c9843b03550351e7f58adf9ecf55a78d463f288e5c422b2f5f384821e27ca99";
static constexpr const char* kUFRLegacyLODParentSHA=
    "923d8bc8aaac5ae72ab87c28c605db517d82ae4073366daa25ed6ce097000277";
static constexpr const char* kUFRLegacyLODTagSHA=
    "e1d48d460c594b3c58f7b7611edf6d88740428ad9bc15cce5414fc638c82aaf7";
static constexpr const char* kUFRLegacyLODWindowSHA=
    "e430d1be4266df4b682cfb15954ffc73dc393c170eec474198757144d2870cd9";
static constexpr const char* kUFRLegacyLODParentDelegatedSHA=
    "d864ea3deeebc3eb6b8bc89de852fa077fd5205808239a5226594bb7d87bf0c0";
static constexpr const char* kUFRLegacyLODTagDelegatedSHA=
    "d6ffd7387cf37ad8a74d549ec53307f03e5e7e4854c4868e2b7ea9b9ab596a8f";
static constexpr const char* kUFRLegacyLODWindowDelegatedSHA=
    "519339fd63776a99f192dc4b0f7030d7134c7a996dcfacf092135cdfdf4a5f1f";
static constexpr uint8_t kUFRLegacyLODUUID[16]={
    0x2f,0xab,0x25,0x4b,0xe3,0x27,0x38,0x41,0xb9,0xfd,0x44,0xc5,0x6c,0xa2,0xf1,0x06};

static const char* ufr_legacy_lod_installed_path(void)
{
    static const std::string path = []() -> std::string {
        const char* home = std::getenv("HOME");
        if (!home || !*home) {
            std::fputs("[UFR] HOME is unset; cannot locate PlayCover legacy plugin\n", stderr);
            return {};
        }
        return std::string(home) +
            "/Library/Containers/io.playcover.PlayCover/Applications/"
            "com.gryphline.endfield.ios.app/Frameworks/UserPlugins/libUnityFPSResolutionUnlocker.dylib";
    }();
    return path.empty() ? nullptr : path.c_str();
}

// These flags mean both hooks are installed for the lifetime of this process;
// they are not the current native policy's enabled setting. The originals must
// still be live readable/executable entry points. The caller owns their lifetime.
struct UFRLegacyLODNativeReady {
    bool parentInstalled=false;
    bool tagInstalled=false;
    const void* parentOriginal=nullptr;
    const void* tagOriginal=nullptr;
};

enum class UFRLegacyLODResult {
    idle, installed, alreadyInstalled, restored, alreadyOriginal,
    missingImage, invalidDisk, invalidImage, invalidBody, nativeNotReady,
    writeRefused, postcheckFailed
};
struct UFRLegacyLODState {
    bool installed=false; // Both complete delegated hashes were last verified.
    UFRLegacyLODResult result=UFRLegacyLODResult::idle;
    const char* reason="not attempted"; // Stable literals, safe in a copied snapshot.
    uintptr_t imageBase=0;
    uint64_t transactionAttempts=0;
    uint64_t verifiedTransactions=0;
};

class UFRLegacyLODDiskProof;
static bool ufr_legacy_lod_file_proof(const void*,size_t,UFRLegacyLODDiskProof&);
static const std::array<uint8_t,kUFRLegacyLODWindowBytes>*
    ufr_legacy_lod_proof_window(const UFRLegacyLODDiskProof&);
// Only a fully verified disk snapshot can supply the restoration bytes. No
// pathname or version override is accepted by the production entry points.
class UFRLegacyLODDiskProof {
public:
    UFRLegacyLODDiskProof()=default;
private:
    bool verified_=false;
    std::array<uint8_t,kUFRLegacyLODWindowBytes> original_={};
    friend bool ufr_legacy_lod_file_proof(const void*,size_t,UFRLegacyLODDiskProof&);
    friend const std::array<uint8_t,kUFRLegacyLODWindowBytes>*
        ufr_legacy_lod_proof_window(const UFRLegacyLODDiskProof&);
};

static bool ufr_legacy_lod_range(const void* address,size_t bytes,bool executable)
{
    const uintptr_t start=(uintptr_t)address;
    const size_t page=(size_t)getpagesize();
    if(!start || !bytes || !page || (page&(page-1)) ||
        bytes>UINTPTR_MAX-(page-1) || start>UINTPTR_MAX-bytes-(page-1)) return false;
    std::vector<UFRRegion> regions;
    if(!ufr_regions((void*)address,bytes,regions) || regions.empty()) return false;
    for(const auto& region:regions)
        if(!(region.protection&VM_PROT_READ) ||
            (executable && !(region.protection&VM_PROT_EXECUTE))) return false;
    return true;
}

static bool ufr_legacy_lod_sha(const void* data,size_t bytes,const char* expected)
{
    if(!data || !bytes || bytes>kUFRLegacyLODReadLimit) return false;
    unsigned char digest[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(data,(CC_LONG)bytes,digest);
    constexpr char hex[]="0123456789abcdef";
    char actual[CC_SHA256_DIGEST_LENGTH*2+1];
    for(size_t i=0;i<sizeof(digest);++i){actual[i*2]=hex[digest[i]>>4];actual[i*2+1]=hex[digest[i]&15];}
    actual[sizeof(actual)-1]=0;
    return !strcmp(actual,expected);
}

static bool ufr_legacy_lod_fingerprints(const uint8_t* window,bool delegated)
{
    return ufr_legacy_lod_sha(window,kUFRLegacyLODParentBytes,
        delegated?kUFRLegacyLODParentDelegatedSHA:kUFRLegacyLODParentSHA) &&
        ufr_legacy_lod_sha(window+kUFRLegacyLODParentBytes,kUFRLegacyLODTagBytes,
        delegated?kUFRLegacyLODTagDelegatedSHA:kUFRLegacyLODTagSHA) &&
        ufr_legacy_lod_sha(window,kUFRLegacyLODWindowBytes,
        delegated?kUFRLegacyLODWindowDelegatedSHA:kUFRLegacyLODWindowSHA);
}

static bool ufr_legacy_lod_header_shape(const mach_header_64& header)
{
    return header.magic==MH_MAGIC_64 && header.cputype==CPU_TYPE_ARM64 &&
        header.cpusubtype==CPU_SUBTYPE_ARM64_ALL && header.filetype==MH_DYLIB &&
        header.ncmds==22 && header.sizeofcmds==3248;
}

// The full local file hash gates the snapshot. Loaded commands are parsed
// independently with exact bounds before UUID/text/build identity is trusted.
static bool ufr_legacy_lod_identity(const uint8_t* bytes,size_t available)
{
    if(!bytes || available<sizeof(mach_header_64)) return false;
    mach_header_64 header;memcpy(&header,bytes,sizeof(header));
    if(!ufr_legacy_lod_header_shape(header) ||
        available<sizeof(header)+(size_t)header.sizeofcmds) return false;
    size_t offset=sizeof(header),end=offset+header.sizeofcmds;
    bool uuid=false,text=false,catalyst=false;
    for(uint32_t i=0;i<header.ncmds;++i){
        if(end-offset<sizeof(load_command)) return false;
        load_command command;memcpy(&command,bytes+offset,sizeof(command));
        if(command.cmdsize<sizeof(command) || (command.cmdsize&7) || command.cmdsize>end-offset) return false;
        if(command.cmd==LC_UUID){
            if(uuid || command.cmdsize!=sizeof(uuid_command)) return false;
            uuid_command value;memcpy(&value,bytes+offset,sizeof(value));
            if(memcmp(value.uuid,kUFRLegacyLODUUID,sizeof(value.uuid))) return false;
            uuid=true;
        } else if(command.cmd==LC_BUILD_VERSION){
            if(catalyst || command.cmdsize<sizeof(build_version_command)) return false;
            build_version_command value;memcpy(&value,bytes+offset,sizeof(value));
            if(value.platform!=6 || value.ntools>(command.cmdsize-sizeof(value))/sizeof(build_tool_version) ||
                command.cmdsize!=sizeof(value)+(size_t)value.ntools*sizeof(build_tool_version)) return false;
            catalyst=true;
        } else if(command.cmd==LC_SEGMENT_64){
            if(command.cmdsize<sizeof(segment_command_64)) return false;
            segment_command_64 segment;memcpy(&segment,bytes+offset,sizeof(segment));
            if(segment.nsects>(command.cmdsize-sizeof(segment))/sizeof(section_64) ||
                command.cmdsize!=sizeof(segment)+(size_t)segment.nsects*sizeof(section_64)) return false;
            constexpr char textName[16]="__TEXT";
            if(!memcmp(segment.segname,textName,sizeof(textName))){
                if(text || segment.vmaddr || segment.fileoff || segment.vmsize!=0x64000 ||
                    segment.filesize!=0x64000 || segment.initprot!=(VM_PROT_READ|VM_PROT_EXECUTE)) return false;
                text=true;
            }
        }
        offset+=command.cmdsize;
    }
    return offset==end && uuid && text && catalyst;
}

static bool ufr_legacy_lod_file_proof(const void* data,size_t bytes,UFRLegacyLODDiskProof& proof)
{
    proof=UFRLegacyLODDiskProof{};
    if(!data || bytes!=kUFRLegacyLODFileBytes || bytes>kUFRLegacyLODReadLimit ||
        !ufr_legacy_lod_range(data,bytes,false)) return false;
    auto file=(const uint8_t*)data;
    if(!ufr_legacy_lod_identity(file,bytes) || !ufr_legacy_lod_sha(file,bytes,kUFRLegacyLODFileSHA) ||
        !ufr_legacy_lod_fingerprints(file+kUFRLegacyLODWindowOffset,false)) return false;
    memcpy(proof.original_.data(),file+kUFRLegacyLODWindowOffset,proof.original_.size());
    proof.verified_=true;
    return true;
}

static const std::array<uint8_t,kUFRLegacyLODWindowBytes>*
ufr_legacy_lod_proof_window(const UFRLegacyLODDiskProof& proof)
{
    if(!proof.verified_ || !ufr_legacy_lod_fingerprints(proof.original_.data(),false)) return nullptr;
    return &proof.original_;
}

static bool ufr_legacy_lod_read_disk_proof(UFRLegacyLODDiskProof& proof)
{
    proof=UFRLegacyLODDiskProof{};
    struct Descriptor {
        int fd=-1;
        ~Descriptor(){if(fd>=0)close(fd);}
    } input;
    const char* installedPath=ufr_legacy_lod_installed_path();
    if(!installedPath) return false;
    input.fd=open(installedPath,O_RDONLY|O_CLOEXEC|O_NOFOLLOW|O_NONBLOCK);
    if(input.fd<0) return false;
    struct stat before={};
    if(fstat(input.fd,&before) || !S_ISREG(before.st_mode) || (before.st_flags&SF_DATALESS) ||
        before.st_size!=(off_t)kUFRLegacyLODFileBytes || before.st_size>(off_t)kUFRLegacyLODReadLimit) return false;
    std::vector<uint8_t> file((size_t)before.st_size);
    size_t done=0,attempts=0;
    while(done<file.size() && ++attempts<=128){
        ssize_t count=read(input.fd,file.data()+done,file.size()-done);
        if(count<0 && errno==EINTR) continue;
        if(count<=0) return false;
        done+=(size_t)count;
    }
    if(done!=file.size()) return false;
    struct stat after={};
    if(fstat(input.fd,&after) || before.st_dev!=after.st_dev || before.st_ino!=after.st_ino ||
        before.st_mode!=after.st_mode || before.st_size!=after.st_size || before.st_flags!=after.st_flags ||
        before.st_mtimespec.tv_sec!=after.st_mtimespec.tv_sec || before.st_mtimespec.tv_nsec!=after.st_mtimespec.tv_nsec ||
        before.st_ctimespec.tv_sec!=after.st_ctimespec.tv_sec || before.st_ctimespec.tv_nsec!=after.st_ctimespec.tv_nsec)
        return false;
    return ufr_legacy_lod_file_proof(file.data(),file.size(),proof);
}

static bool ufr_legacy_lod_image_identity(const mach_header* image)
{
    if(!ufr_legacy_lod_range(image,sizeof(mach_header_64),false)) return false;
    mach_header_64 header;memcpy(&header,image,sizeof(header));
    if(!ufr_legacy_lod_header_shape(header) || (uintptr_t)image>UINTPTR_MAX-0x64000 ||
        !ufr_legacy_lod_range(image,sizeof(header)+header.sizeofcmds,false)) return false;
    return ufr_legacy_lod_identity((const uint8_t*)image,sizeof(header)+header.sizeofcmds) &&
        ufr_legacy_lod_range((const uint8_t*)image+kUFRLegacyLODWindowOffset,kUFRLegacyLODWindowBytes,true);
}

static bool ufr_legacy_lod_native_ready(const UFRLegacyLODNativeReady& ready,uintptr_t imageBase)
{
    if(!ready.parentInstalled || !ready.tagInstalled) return false;
    for(const void* original:{ready.parentOriginal,ready.tagOriginal}){
        uintptr_t entry=(uintptr_t)original;
        if((entry&3) || (entry>=imageBase+kUFRLegacyLODWindowOffset &&
            entry<imageBase+kUFRLegacyLODWindowOffset+kUFRLegacyLODWindowBytes) ||
            !ufr_legacy_lod_range(original,sizeof(uint32_t),true)) return false;
    }
    return true;
}

static bool ufr_legacy_lod_finish(UFRLegacyLODState& state,UFRLegacyLODResult result,
    const char* reason,bool success,bool installed=false)
{
    state.result=result;state.reason=reason;state.installed=installed;
    return success;
}

static std::mutex& ufr_legacy_lod_transaction_mutex(void)
{
    static std::mutex mutex;
    return mutex;
}

// This bounded core exists for private executable fixtures as well as the
// production path below. Caller-supplied images still require the complete
// UUID/build/RX/body gates and a proof of the exact installed disk snapshot.
// Disabling native policy is deliberately absent from this API: once delegated,
// future requests must remain raw for the native guard's disabled restoration.
static bool ufr_legacy_lod_apply_image(UFRLegacyLODState& state,const mach_header* image,
    const UFRLegacyLODDiskProof& proof,const UFRLegacyLODNativeReady& ready)
{
    std::lock_guard<std::mutex> lock(ufr_legacy_lod_transaction_mutex());
    state.imageBase=(uintptr_t)image;
    const auto* original=ufr_legacy_lod_proof_window(proof);
    if(!original) return ufr_legacy_lod_finish(state,UFRLegacyLODResult::invalidDisk,"exact local disk proof failed",false);
    if(!ufr_legacy_lod_image_identity(image))
        return ufr_legacy_lod_finish(state,UFRLegacyLODResult::invalidImage,"loaded UUID/build/text/RX identity failed",false);
    auto window=(uint8_t*)image+kUFRLegacyLODWindowOffset;
    std::array<uint8_t,kUFRLegacyLODWindowBytes> delegated=*original;
    constexpr uint32_t skip=0x14000018;
    memcpy(delegated.data()+kUFRLegacyLODParentSkip,&skip,sizeof(skip));
    memcpy(delegated.data()+kUFRLegacyLODTagSkip,&skip,sizeof(skip));
    if(!ufr_legacy_lod_fingerprints(delegated.data(),true))
        return ufr_legacy_lod_finish(state,UFRLegacyLODResult::invalidDisk,"derived delegated fingerprints failed",false);
    if(ufr_legacy_lod_fingerprints(window,true) && !memcmp(window,delegated.data(),delegated.size()))
        return ufr_legacy_lod_finish(state,UFRLegacyLODResult::alreadyInstalled,"both complete delegated wrappers reverified",true,true);
    if(!ufr_legacy_lod_fingerprints(window,false) || memcmp(window,original->data(),original->size()))
        return ufr_legacy_lod_finish(state,UFRLegacyLODResult::invalidBody,"complete wrapper mismatch or mixed delegation; untouched",false);
    if(!ufr_legacy_lod_native_ready(ready,(uintptr_t)image))
        return ufr_legacy_lod_finish(state,UFRLegacyLODResult::nativeNotReady,"both live installed native hooks and RX originals required",false);
    ++state.transactionAttempts;
    // Exactly one full-window transaction. The existing writer suspends other
    // threads, restores each original protection, and rolls back a failed write.
    if(!ufr_write_memory(window,delegated.data(),delegated.size(),true)){
        bool unchanged=ufr_legacy_lod_fingerprints(window,false) && !memcmp(window,original->data(),original->size());
        return ufr_legacy_lod_finish(state,unchanged?UFRLegacyLODResult::writeRefused:UFRLegacyLODResult::postcheckFailed,
            unchanged?"whole-window write refused/rolled back; original wrappers verified":"failed transaction has unknown bytes; no second write",false);
    }
    if(!ufr_legacy_lod_range(window,delegated.size(),true) || !ufr_legacy_lod_fingerprints(window,true) ||
        memcmp(window,delegated.data(),delegated.size()))
        return ufr_legacy_lod_finish(state,UFRLegacyLODResult::postcheckFailed,"delegated postcheck failed; not claimed installed",false);
    ++state.verifiedTransactions;
    return ufr_legacy_lod_finish(state,UFRLegacyLODResult::installed,"both wrappers delegated in one verified 432-byte transaction",true,true);
}

// Explicit administrative rollback only. Do not call when native policy is
// merely disabled: restoring these bytes reinstates the obsolete max-8 policy.
static bool ufr_legacy_lod_restore_image(UFRLegacyLODState& state,const mach_header* image,
    const UFRLegacyLODDiskProof& proof)
{
    std::lock_guard<std::mutex> lock(ufr_legacy_lod_transaction_mutex());
    state.imageBase=(uintptr_t)image;
    const auto* original=ufr_legacy_lod_proof_window(proof);
    if(!original) return ufr_legacy_lod_finish(state,UFRLegacyLODResult::invalidDisk,"exact local disk proof failed",false);
    if(!ufr_legacy_lod_image_identity(image))
        return ufr_legacy_lod_finish(state,UFRLegacyLODResult::invalidImage,"loaded UUID/build/text/RX identity failed",false);
    auto window=(uint8_t*)image+kUFRLegacyLODWindowOffset;
    if(ufr_legacy_lod_fingerprints(window,false) && !memcmp(window,original->data(),original->size()))
        return ufr_legacy_lod_finish(state,UFRLegacyLODResult::alreadyOriginal,"both complete original wrappers reverified",true);
    if(!ufr_legacy_lod_fingerprints(window,true))
        return ufr_legacy_lod_finish(state,UFRLegacyLODResult::invalidBody,"rollback refused unknown/mixed wrapper bytes; untouched",false);
    ++state.transactionAttempts;
    if(!ufr_write_memory(window,original->data(),original->size(),true)){
        bool delegated=ufr_legacy_lod_fingerprints(window,true);
        return ufr_legacy_lod_finish(state,delegated?UFRLegacyLODResult::writeRefused:UFRLegacyLODResult::postcheckFailed,
            delegated?"whole-window rollback refused; delegated wrappers reverified":"failed rollback has unknown bytes; no second write",false,delegated);
    }
    if(!ufr_legacy_lod_range(window,original->size(),true) || !ufr_legacy_lod_fingerprints(window,false) ||
        memcmp(window,original->data(),original->size()))
        return ufr_legacy_lod_finish(state,UFRLegacyLODResult::postcheckFailed,"original postcheck failed; rollback not verified",false);
    ++state.verifiedTransactions;
    return ufr_legacy_lod_finish(state,UFRLegacyLODResult::restored,"both wrappers restored in one verified 432-byte transaction",true);
}

static UFRLegacyLODState g_ufrLegacyLODState;
static std::mutex g_ufrLegacyLODStateMutex;

static const mach_header* ufr_legacy_lod_loaded_image(void)
{
    const char* installedPath=ufr_legacy_lod_installed_path();
    if(!installedPath) return nullptr;
    const mach_header* found=nullptr;
    for(uint32_t i=0,count=_dyld_image_count();i<count;++i){
        const char* name=_dyld_get_image_name(i);
        if(!name || strcmp(name,installedPath)) continue;
        const mach_header* image=_dyld_get_image_header(i);
        if(found && found!=image) return nullptr;
        found=image;
    }
    return found;
}

[[maybe_unused]] static bool ufr_legacy_lod_install(const UFRLegacyLODNativeReady& ready)
{
    std::lock_guard<std::mutex> lock(g_ufrLegacyLODStateMutex);
    const mach_header* image=ufr_legacy_lod_loaded_image();
    g_ufrLegacyLODState.imageBase=(uintptr_t)image;
    if(!image) return ufr_legacy_lod_finish(g_ufrLegacyLODState,UFRLegacyLODResult::missingImage,"exact installed legacy image is not loaded",false);
    UFRLegacyLODDiskProof proof;
    if(!ufr_legacy_lod_read_disk_proof(proof))
        return ufr_legacy_lod_finish(g_ufrLegacyLODState,UFRLegacyLODResult::invalidDisk,"exact installed file unavailable/dataless/mismatched",false);
    return ufr_legacy_lod_apply_image(g_ufrLegacyLODState,image,proof,ready);
}

[[maybe_unused]] static bool ufr_legacy_lod_restore(void)
{
    std::lock_guard<std::mutex> lock(g_ufrLegacyLODStateMutex);
    const mach_header* image=ufr_legacy_lod_loaded_image();
    g_ufrLegacyLODState.imageBase=(uintptr_t)image;
    if(!image) return ufr_legacy_lod_finish(g_ufrLegacyLODState,UFRLegacyLODResult::missingImage,"exact installed legacy image is not loaded",false);
    UFRLegacyLODDiskProof proof;
    if(!ufr_legacy_lod_read_disk_proof(proof))
        return ufr_legacy_lod_finish(g_ufrLegacyLODState,UFRLegacyLODResult::invalidDisk,"exact installed file unavailable/dataless/mismatched",false);
    return ufr_legacy_lod_restore_image(g_ufrLegacyLODState,image,proof);
}

[[maybe_unused]] static UFRLegacyLODState ufr_legacy_lod_status(void)
{
    std::lock_guard<std::mutex> lock(g_ufrLegacyLODStateMutex);
    return g_ufrLegacyLODState;
}
