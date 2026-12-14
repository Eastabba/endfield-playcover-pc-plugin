// Embedded PC file-bank lookup and exact package validation.
#pragma once
#include "UFRDualSensePCFileBanks.hpp"
#include "UFRDualSensePCFileBanks172.hpp"
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

using UFRPCFileBankRead=bool(*)(const ufrpcfilebank::Bank&,std::vector<uint8_t>&);
static uint32_t ufr_pc_file_bank_key(uint32_t seed) {
    uint32_t value=((seed&255u)^0x9c5a0b29u)*81861667u;
    for (unsigned shift=8;shift<=24;shift+=8) value=(value^((seed>>shift)&255u))*81861667u;
    return value;
}
struct UFRPCFilePackageProof {
    struct stat status{};
    bool present=false,valid=false;
};
static bool ufr_pc_file_package_verify(int fd,const ufrpcfilebank::Package& package,uint32_t group,
                                       const struct stat& status) {
    static std::mutex mutex;
    static UFRPCFilePackageProof proofs[std::size(ufrpcfilebank::kPackages)+
                                       std::size(ufrpcfilebank172::kPackages)]{};
    std::lock_guard<std::mutex> lock(mutex);
    auto& proof=proofs[group];const auto& old=proof.status;
    if (proof.present && old.st_dev==status.st_dev && old.st_ino==status.st_ino && old.st_size==status.st_size &&
        old.st_mtimespec.tv_sec==status.st_mtimespec.tv_sec && old.st_mtimespec.tv_nsec==status.st_mtimespec.tv_nsec &&
        old.st_ctimespec.tv_sec==status.st_ctimespec.tv_sec && old.st_ctimespec.tv_nsec==status.st_ctimespec.tv_nsec)
        return proof.valid;
    CC_SHA256_CTX context;CC_SHA256_Init(&context);
    uint8_t bytes[65536],digest[CC_SHA256_DIGEST_LENGTH];off_t offset=0;
    while (offset<status.st_size) {
        size_t count=std::min<size_t>(sizeof(bytes),size_t(status.st_size-offset));
        ssize_t got=pread(fd,bytes,count,offset);
        if (got<0 && errno==EINTR) continue;
        if (got<=0) return false;
        CC_SHA256_Update(&context,bytes,CC_LONG(got));offset+=got;
    }
    CC_SHA256_Final(digest,&context);
    proof.status=status;proof.present=true;
    proof.valid=!memcmp(digest,package.sha,sizeof(digest));
    return proof.valid;
}
static bool ufr_pc_file_bank_read_slice(const char* path,const ufrpcfilebank::Package& package,
                                        uint32_t group,uint32_t id,uint32_t offset,uint32_t size,
                                        std::vector<uint8_t>& out) {
    if (!path || !size || size>64u*1024u*1024u || offset>package.size || size>package.size-offset) return false;
    int fd=open(path,O_RDONLY|O_CLOEXEC);if (fd<0) return false;
    struct Close {int fd;~Close(){close(fd);}} closeFile{fd};
    struct stat status{};
    if (fstat(fd,&status) || !S_ISREG(status.st_mode) || status.st_size<0 || uint64_t(status.st_size)!=package.size ||
        !ufr_pc_file_package_verify(fd,package,group,status)) return false;
    out.resize(size);
    size_t pos=0;
    while (pos<out.size()) {
        ssize_t bytes=pread(fd,out.data()+pos,out.size()-pos,off_t(offset)+off_t(pos));
        if (bytes<0 && errno==EINTR) continue;
        if (bytes<=0) {out.clear();return false;}
        pos+=size_t(bytes);
    }
    // The package is verified and opened read only. Decrypt the owned slice.
    for (size_t offset=0;offset<out.size();offset+=4) {
        uint32_t key=ufr_pc_file_bank_key(id+uint32_t(offset/4));
        for (unsigned i=0;i<4 && offset+i<out.size();++i) out[offset+i]^=uint8_t(key>>(8*i));
    }
    return true;
}
static bool ufr_pc_file_bank_read_path(const char* path,const ufrpcfilebank::Bank& bank,std::vector<uint8_t>& out) {
    return bank.group<std::size(ufrpcfilebank::kPackages) &&
        ufr_pc_file_bank_read_slice(path,ufrpcfilebank::kPackages[bank.group],bank.group,
                                    bank.id,bank.iosOffset,bank.iosSize,out);
}
static NSString* ufr_pc_file_package_path(const ufrpcfilebank::Package& package) {
    NSString* base=package.documents?[NSHomeDirectory() stringByAppendingPathComponent:@"Documents/VFS"]:
        [[[NSBundle mainBundle] bundlePath] stringByAppendingPathComponent:@"Data/Raw/VFS"];
    return [base stringByAppendingPathComponent:[NSString stringWithUTF8String:package.relative]];
}
static bool ufr_pc_file_bank_read(const ufrpcfilebank::Bank& bank,std::vector<uint8_t>& out) {
    if (bank.group>=std::size(ufrpcfilebank::kPackages)) return false;
    const auto& package=ufrpcfilebank::kPackages[bank.group];
    @autoreleasepool {
        NSString* path=ufr_pc_file_package_path(package);
        return ufr_pc_file_bank_read_path(path.fileSystemRepresentation,bank,out);
    }
}
static UFRPCFileBankRead g_audioPCFileBankRead=ufr_pc_file_bank_read;
static void* g_audioPCFileBankLoad[4]{};
static constexpr uint32_t kUFRPCInitBankId = 0x50c63a23u;

static bool ufr_pc_file_bank_convert_172(const ufrpcfilebank::Bank& entry,UFRPCBankData& bank) {
    namespace sources=ufrpcfilebank172;
    const bool init=entry.id==kUFRPCInitBankId;
    const auto* slice=std::lower_bound(std::begin(sources::kBanks),std::end(sources::kBanks),entry.id,
        [](const sources::Slice& source,uint32_t id){return source.id<id;});
    if (init) slice=&sources::kInit[0];
    else if (slice==std::end(sources::kBanks) || slice->id!=entry.id) return false;
    const auto& hotfix=sources::kInit[1];
    uint32_t group=slice->group;
    if (group==sources::kInit[0].group) {
        NSString* catalog=[NSHomeDirectory() stringByAppendingPathComponent:@"Documents/VFS/07A1BB91/07A1BB91.blc"];
        // A document InitAudio catalog takes precedence over the bundle.
        if ([[NSFileManager defaultManager] fileExistsAtPath:catalog]) {
            group=hotfix.group;
            if (init) slice=&hotfix;
        }
    }
    const auto& package=sources::kPackages[group];
    std::vector<uint8_t> original;
    if (!ufr_pc_file_bank_read_slice(ufr_pc_file_package_path(package).fileSystemRepresentation,
            package,uint32_t(std::size(ufrpcfilebank::kPackages))+group,
            slice->id,slice->offset,slice->size,original) ||
        original.size()<32 || ufrpcbank::read32(original.data()+28)!=entry.type) return false;
    auto result=init ? ufrpcbank::detail::transform(original.data(),original.size(),
        std::begin(sources::kInitBuses),std::end(sources::kInitBuses)) :
        ufrpcbank::transform(original.data(),original.size());
    if (!result.valid || result.bankId!=entry.id || !result.changes) return false;
    if (!init && !ufr_pc_media_require_all()) return false;
    if (posix_memalign(&bank.data,64,result.bytes.size())) return false;
    memcpy(bank.data,result.bytes.data(),result.bytes.size());
    bank.size=uint32_t(result.bytes.size());
    bank.changes=result.changes;
    return true;
}

static bool ufr_pc_init_bank_name_matches(const uint16_t* name, uint32_t type, bool hasType)
{
    if (!name || (hasType && type != 0)) return false;
    char ascii[9]{};
    unsigned length = 0;
    for (; length < 9 && name[length]; ++length) {
        uint16_t value = name[length];
        if (value > 0x7f) return false;
        char character = (char)value;
        if (character >= 'A' && character <= 'Z') character = char(character - 'A' + 'a');
        ascii[length] = character;
    }
    if (length != 4 && length != 8) return false;
    return !strcmp(ascii, "init") || !strcmp(ascii, "init.bnk");
}

static void ufr_pc_init_bank_rejection(const char* reason)
{
    bool expected = false;
    if (g_audioPCInitDiagnosticLogged.compare_exchange_strong(expected, true, std::memory_order_acq_rel))
        ULog("[HID-audio] Init bank replacement rejected: %s", reason ?: "unknown");
}

static std::shared_ptr<UFRPCBankData> ufr_pc_file_bank_prepare(uint32_t id,uint32_t type) {
    bool initBank = id == kUFRPCInitBankId;
    if ((!g_audioPCContentReady.load(std::memory_order_acquire) && !initBank) ||
        (initBank && !g_audioPCContentReady.load(std::memory_order_acquire) &&
         !g_audioPCInitBankEarlyHook.load(std::memory_order_acquire)) || !cfg_hid_haptics_pcm()) {
        if (initBank) ufr_pc_init_bank_rejection("early hook/content path is not ready");
        return {};
    }
    const auto* entry=ufrpcfilebank::find(id);
    if (!entry) { if (initBank) ufr_pc_init_bank_rejection("manifest entry is missing"); return {}; }
    if (entry->type!=type) { if (initBank) ufr_pc_init_bank_rejection("bank type mismatch"); return {}; }
    auto bank=std::make_shared<UFRPCBankData>();
    if (g_audioPCBankBuild.load(std::memory_order_acquire)==&kUFRWwise172) {
        if (!initBank && !entry->changes) return {};
        if (!ufr_pc_file_bank_convert_172(*entry,*bank)) {
            if (initBank) ufr_pc_init_bank_rejection("1.7.2 source package or Init bus bytes differ");
            ++g_audioPCBanksRejected;++g_audioPCFileBanksRejected;return {};
        }
    } else {
        if (!g_audioPCFileBankRead) { if (initBank) ufr_pc_init_bank_rejection("file reader is unavailable"); return {}; }
        std::vector<uint8_t> original;
        uint8_t digest[CC_SHA256_DIGEST_LENGTH];
        if (!g_audioPCFileBankRead(*entry,original) || original.size()!=entry->iosSize) {
            if (initBank) ufr_pc_init_bank_rejection("iOS bank read failed or size mismatched");
            ++g_audioPCBanksRejected;++g_audioPCFileBanksRejected;return {};
        }
        CC_SHA256(original.data(),CC_LONG(original.size()),digest);
        if (memcmp(digest,entry->iosSHA,sizeof(digest))) {
            if (initBank) ufr_pc_init_bank_rejection("iOS bank SHA-256 mismatch");
            ++g_audioPCBanksRejected;++g_audioPCFileBanksRejected;return {};
        }
        if (!initBank && !ufr_pc_media_require_all()) {++g_audioPCBanksRejected;return {};}
        bank->data=const_cast<uint8_t*>(ufr_pc_file_bank_blob+entry->pcOffset);bank->ownsData=false;
        bank->size=entry->pcSize;bank->changes=entry->changes;
    }
    bank->bank=id;bank->inflight=1;
    ++g_audioPCBanksConverted;
    ++g_audioPCFileBanksConverted;
    g_audioPCObjectsConverted.fetch_add(bank->changes,std::memory_order_relaxed);
    if (initBank) {
        ++g_audioPCInitBankConverted;
        if (g_audioPCInitBankEarlyHook.load(std::memory_order_acquire))
            ++g_audioPCInitBankEarlyHookHits;
    }
    ULog("[HID-audio] complete PC file bank=0x%x type=%u bytes=%u original iOS SHA verified",id,type,bank->size);
    return bank;
}

static int ufr_pc_bank_file_name_load(const uint16_t* name, uint32_t* outBankId,
                                      uint32_t type, bool hasType)
{
    std::shared_lock<std::shared_mutex> operation(ufr_pc_bank_runtime().operations);
    const bool initName = ufr_pc_init_bank_name_matches(name, type, hasType);
    auto originalWithType = reinterpret_cast<int(*)(const uint16_t*,uint32_t*,uint32_t)>(g_audioPCInitNameLoad[0]);
    auto originalDefault = reinterpret_cast<int(*)(const uint16_t*,uint32_t*)>(g_audioPCInitNameLoad[1]);
    if (!initName || (!hasType && !originalDefault) || (hasType && !originalWithType)) {
        if (hasType) return originalWithType ? originalWithType(name,outBankId,type) : 0;
        return originalDefault ? originalDefault(name,outBankId) : 0;
    }
    auto bank = ufr_pc_file_bank_prepare(kUFRPCInitBankId, 0);
    if (!bank || !g_audioPCBankLoad[3]) {
        if (bank) ufr_pc_bank_finish(bank,UFRPCBankOperation::Copy,2);
        return hasType ? originalWithType(name,outBankId,type) : originalDefault(name,outBankId);
    }
    uint32_t nativeId = 0, nativeType = 0;
    int result = reinterpret_cast<int(*)(const void*,uint32_t,uint32_t*,uint32_t*)>(g_audioPCBankLoad[3])
        (bank->data,bank->size,&nativeId,&nativeType);
    if (outBankId) *outBankId = nativeId;
    ufr_pc_bank_finish(bank,UFRPCBankOperation::Copy,result);
    return result;
}
static int ufr_pc_bank_file_name_with_type(const uint16_t* name,uint32_t* outBankId,uint32_t type)
{ return ufr_pc_bank_file_name_load(name,outBankId,type,true); }
static int ufr_pc_bank_file_name_default(const uint16_t* name,uint32_t* outBankId)
{ return ufr_pc_bank_file_name_load(name,outBankId,0,false); }
template<unsigned Slot> static int ufr_pc_bank_file_sync_impl(uint32_t id,uint32_t type) {
    std::shared_lock<std::shared_mutex> operation(ufr_pc_bank_runtime().operations);
    auto bank=ufr_pc_file_bank_prepare(id,type);
    if (!bank) {
        if constexpr (Slot==0) return ((int(*)(uint32_t,uint32_t))g_audioPCFileBankLoad[0])(id,type);
        else return ((int(*)(uint32_t))g_audioPCFileBankLoad[1])(id);
    }
    uint32_t nativeId=0,nativeType=0;
    int result=((int(*)(const void*,uint32_t,uint32_t*,uint32_t*))g_audioPCBankLoad[3])
        (bank->data,bank->size,&nativeId,&nativeType);
    ufr_pc_bank_finish(bank,UFRPCBankOperation::Copy,result);
    return result;
}
static int ufr_pc_bank_file_sync(uint32_t id,uint32_t type) {return ufr_pc_bank_file_sync_impl<0>(id,type);}
static int ufr_pc_bank_file_sync_default(uint32_t id) {return ufr_pc_bank_file_sync_impl<1>(id,0);}
template<unsigned Slot> static int ufr_pc_bank_file_async_impl(uint32_t id,void* callback,void* cookie,uint32_t type) {
    std::shared_lock<std::shared_mutex> operation(ufr_pc_bank_runtime().operations);
    auto bank=ufr_pc_file_bank_prepare(id,type);
    if (!bank) {
        if constexpr (Slot==2) return ((int(*)(uint32_t,void*,void*,uint32_t))g_audioPCFileBankLoad[2])(id,callback,cookie,type);
        else return ((int(*)(uint32_t,void*,void*))g_audioPCFileBankLoad[3])(id,callback,cookie);
    }
    auto pending=ufr_pc_bank_pending(bank,UFRPCBankOperation::Copy,cookie);
    uint32_t nativeId=0,nativeType=0;
    int result=((int(*)(const void*,uint32_t,void*,void*,uint32_t*,uint32_t*))g_audioPCBankLoad[7])
        (bank->data,bank->size,callback,pending.get(),&nativeId,&nativeType);
    if (result!=1) ufr_pc_bank_cancel_pending(pending);
    return result;
}
static int ufr_pc_bank_file_async(uint32_t id,void* callback,void* cookie,uint32_t type) {return ufr_pc_bank_file_async_impl<2>(id,callback,cookie,type);}
static int ufr_pc_bank_file_async_default(uint32_t id,void* callback,void* cookie) {return ufr_pc_bank_file_async_impl<3>(id,callback,cookie,0);}
