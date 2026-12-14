// Runtime bridge that routes selected PC bank payloads.
#pragma once
#include "UFRWwisePCBank.hpp"
#include <memory>
#include <shared_mutex>
#include <type_traits>

struct UFRPCBankData {
    const void* original=nullptr;
    void* data=nullptr;
    uint32_t size=0,bank=0,references=0,inflight=0;
    size_t changes=0;
    bool ownsData=true;
    ~UFRPCBankData() { if (ownsData) free(data); }
};
enum class UFRPCBankOperation { Copy,View,Unload };
struct UFRPCBankPending {
    uint64_t sequence;
    UFRPCBankOperation operation;
    void* cookie;
    std::shared_ptr<UFRPCBankData> bank;
    bool notify=true;
};
struct UFRPCBankRuntime {
    // ClearBanks excludes new native load/unload calls through its ownership
    // update. Fixed native callbacks only take mutex, so queued completions can
    // run while native ClearBanks drains the bank-manager thread.
    std::shared_mutex operations;
    std::mutex mutex;
    std::vector<std::shared_ptr<UFRPCBankData>> views;
    std::vector<std::shared_ptr<UFRPCBankPending>> pending;
    uint64_t sequence=0;
};
static UFRPCBankRuntime& ufr_pc_bank_runtime() {
    static auto* runtime=new UFRPCBankRuntime;
    return *runtime;
}
static void* g_audioPCBankLoad[8]{};
static void* g_audioPCBankUnload[8]{};
static std::atomic<const UFRWwiseBuild*> g_audioPCBankBuild{nullptr};
using UFRPCBankCallback=void(*)(uint32_t,const void*,int,void*);
static UFRPCBankCallback g_audioPCBankCallback=nullptr;
static void (*g_audioPCBankCancel)(void*)=nullptr;
static int (*g_audioPCBankClear)()=nullptr;

static void ufr_pc_bank_collect_locked(UFRPCBankRuntime& runtime) {
    auto& views=runtime.views;
    views.erase(std::remove_if(views.begin(),views.end(),[](const auto& item) {
        return !item->references && !item->inflight;
    }),views.end());
}
static std::shared_ptr<UFRPCBankData> ufr_pc_bank_prepare(const void* input,uint32_t size,bool view) {
    if (!g_audioPCContentReady.load(std::memory_order_acquire) || !cfg_hid_haptics_pcm() ||
        size<16 || size>64u*1024u*1024u || !ufr_audio_readable((void*)input,size)) return {};
    auto result=ufrpcbank::transform(input,size);
    if (!result.valid) {
        // Non-banks and new bank versions retain their native loading path.
        if (input && size>=16 && !memcmp(input,"BKHD",4)) ++g_audioPCBanksRejected;
        return {};
    }
    if (!result.changes) return {};
    // The nineteen authored streaming sources use the same complete original
    // PC WEM through a resident Data0 transport. Register those exact resources
    // before native Wwise parses a bank which refers to them.
    if (!ufr_pc_media_require_bank(result.bankId)) { ++g_audioPCBanksRejected;return {}; }
    auto& runtime=ufr_pc_bank_runtime();
    std::lock_guard<std::mutex> lock(runtime.mutex);
    if (view) for (const auto& item:runtime.views) {
        if (item->original==input && item->bank==result.bankId && item->size==result.bytes.size() &&
            !memcmp(item->data,result.bytes.data(),item->size)) { ++item->inflight;return item; }
    }
    size_t retained=0;
    for (const auto& item:runtime.views) retained+=item->size;
    for (const auto& item:runtime.pending) if (item->operation==UFRPCBankOperation::Copy) retained+=item->bank->size;
    if (retained+result.bytes.size()>64u*1024u*1024u || runtime.views.size()+runtime.pending.size()>=4096) {
        ++g_audioPCBanksRejected;return {};
    }
    auto item=std::make_shared<UFRPCBankData>();
    // No target bank embeds media; 64-byte allocation satisfies the verified
    // native bank alignment while leaving the caller's allocation untouched.
    if (posix_memalign(&item->data,64,result.bytes.size())) return {};
    memcpy(item->data,result.bytes.data(),result.bytes.size());
    item->original=input;item->bank=result.bankId;item->size=uint32_t(result.bytes.size());
    item->changes=result.changes;item->inflight=1;
    if (view) runtime.views.push_back(item);
    ++g_audioPCBanksConverted;g_audioPCObjectsConverted.fetch_add(result.changes,std::memory_order_relaxed);
    ULog("[HID-audio] PC Motion metadata bank=0x%x objects=%zu bytes=%u->%u ownership=%s",
         item->bank,item->changes,size,item->size,view?"view":"copy");
    return item;
}
static void ufr_pc_bank_finish(const std::shared_ptr<UFRPCBankData>& bank,UFRPCBankOperation operation,int result) {
    if (!bank) return;
    auto& runtime=ufr_pc_bank_runtime();std::lock_guard<std::mutex> lock(runtime.mutex);
    if (bank->inflight) --bank->inflight;
    // AK_BankAlreadyLoaded is a failed duplicate load, not a retained view.
    // Wwise releases an explicitly loaded bank after its one successful unload.
    if (operation==UFRPCBankOperation::View && result==1) ++bank->references;
    if (operation==UFRPCBankOperation::Unload && result==1 && bank->references) --bank->references;
    ufr_pc_bank_collect_locked(runtime);
}
static std::shared_ptr<UFRPCBankData> ufr_pc_bank_view(const void* input,uint32_t id=0) {
    if (!input) return {};
    auto& runtime=ufr_pc_bank_runtime();std::lock_guard<std::mutex> lock(runtime.mutex);
    for (auto it=runtime.views.rbegin();it!=runtime.views.rend();++it) {
        const auto& item=*it;
        if (item->original==input && (!id || item->bank==id)) { ++item->inflight;return item; }
    }
    return {};
}
static std::shared_ptr<UFRPCBankPending> ufr_pc_bank_pending(const std::shared_ptr<UFRPCBankData>& bank,UFRPCBankOperation operation,void* cookie) {
    if (!bank) return {};
    auto& runtime=ufr_pc_bank_runtime();std::lock_guard<std::mutex> lock(runtime.mutex);
    auto pending=std::make_shared<UFRPCBankPending>(UFRPCBankPending{++runtime.sequence,operation,cookie,bank,true});
    runtime.pending.push_back(pending);
    return pending;
}
static void ufr_pc_bank_cancel_pending(const std::shared_ptr<UFRPCBankPending>& pending) {
    if (!pending) return;
    std::shared_ptr<UFRPCBankData> bank;
    {
        auto& runtime=ufr_pc_bank_runtime();std::lock_guard<std::mutex> lock(runtime.mutex);
        auto it=std::find(runtime.pending.begin(),runtime.pending.end(),pending);
        if (it==runtime.pending.end()) return;
        bank=(*it)->bank;runtime.pending.erase(it);
    }
    ufr_pc_bank_finish(bank,UFRPCBankOperation::Copy,2);
}
static void ufr_pc_bank_callback(uint32_t id,const void* data,int result,void* cookie) {
    std::shared_ptr<UFRPCBankData> bank;
    UFRPCBankOperation operation=UFRPCBankOperation::Copy;
    const void* original=data;
    bool notify=true;
    {
        auto& runtime=ufr_pc_bank_runtime();std::lock_guard<std::mutex> lock(runtime.mutex);
        for (auto it=runtime.pending.begin();it!=runtime.pending.end();++it) {
            // The opaque native token identifies exactly one operation, even
            // when callers reuse null cookies and enqueue/complete out of order.
            // Never dereference an arbitrary native callback cookie.
            if (it->get()!=cookie) continue;
            bank=(*it)->bank;operation=(*it)->operation;cookie=(*it)->cookie;
            notify=(*it)->notify;runtime.pending.erase(it);break;
        }
        // Preserve the caller's memory-view identity in the managed callback
        // queue. Native Wwise alone sees the aligned replacement allocation.
        if (bank && (!bank->original || data==bank->data)) original=bank->original;
        if (!bank && data) for (const auto& item:runtime.views)
            if (item->data==data && item->bank==id) { original=item->original;break; }
    }
    if (bank) ufr_pc_bank_finish(bank,operation,result);
    // Publish ownership before the original callback enqueues managed work.
    // A callback consumer can immediately request an unload on another thread.
    if (notify) g_audioPCBankCallback(id,original,result,cookie);
}
static void ufr_pc_bank_cancel(void* cookie) {
    {
        auto& runtime=ufr_pc_bank_runtime();std::lock_guard<std::mutex> lock(runtime.mutex);
        for (const auto& pending:runtime.pending) if (pending->cookie==cookie) pending->notify=false;
    }
    // Unconverted operations still use the caller's cookie. Keep internal
    // completion tokens alive so cancelling notification never frees a bank
    // that the native bank-manager thread is still parsing.
    g_audioPCBankCancel(cookie);
}
static int ufr_pc_bank_clear() {
    auto& runtime=ufr_pc_bank_runtime();
    std::unique_lock<std::shared_mutex> operation(runtime.operations);
    int result=g_audioPCBankClear();
    if (result==1) {
        ufr_pc_media_clear();
        std::lock_guard<std::mutex> lock(runtime.mutex);
        for (const auto& bank:runtime.views) bank->references=0;
        ufr_pc_bank_collect_locked(runtime);
    }
    return result;
}
template<unsigned Slot,typename... Args>
static int ufr_pc_bank_load(const void* input,uint32_t size,Args... args) {
    std::shared_lock<std::shared_mutex> operation(ufr_pc_bank_runtime().operations);
    constexpr bool view=Slot==0 || Slot==1 || Slot==4 || Slot==5;
    using Original=int(*)(const void*,uint32_t,Args...);
    auto bank=ufr_pc_bank_prepare(input,size,view);
    int result=((Original)g_audioPCBankLoad[Slot])(bank?bank->data:input,bank?bank->size:size,args...);
    ufr_pc_bank_finish(bank,view?UFRPCBankOperation::View:UFRPCBankOperation::Copy,result);
    return result;
}
template<unsigned Slot,typename... Args>
static int ufr_pc_bank_load_async(const void* input,uint32_t size,void* callback,void* cookie,Args... args) {
    std::shared_lock<std::shared_mutex> operation(ufr_pc_bank_runtime().operations);
    constexpr bool view=Slot==4 || Slot==5;
    using Original=int(*)(const void*,uint32_t,void*,void*,Args...);
    auto bank=ufr_pc_bank_prepare(input,size,view);
    auto pending=ufr_pc_bank_pending(bank,view?UFRPCBankOperation::View:UFRPCBankOperation::Copy,cookie);
    int result=((Original)g_audioPCBankLoad[Slot])(bank?bank->data:input,bank?bank->size:size,callback,pending?pending.get():cookie,args...);
    if (result!=1) ufr_pc_bank_cancel_pending(pending);
    return result;
}
template<unsigned Slot,typename Key,typename... Args>
static int ufr_pc_bank_unload(Key key,const void* input,Args... args) {
    std::shared_lock<std::shared_mutex> operation(ufr_pc_bank_runtime().operations);
    using Original=int(*)(Key,const void*,Args...);
    auto bank=ufr_pc_bank_view(input,[] (Key value)->uint32_t {
        if constexpr (std::is_integral_v<Key>) return uint32_t(value);else return 0;
    }(key));
    int result=((Original)g_audioPCBankUnload[Slot])(key,bank?bank->data:input,args...);
    ufr_pc_bank_finish(bank,UFRPCBankOperation::Unload,result);
    return result;
}
template<unsigned Slot,typename Key,typename... Args>
static int ufr_pc_bank_unload_async(Key key,const void* input,void* callback,void* cookie,Args... args) {
    std::shared_lock<std::shared_mutex> operation(ufr_pc_bank_runtime().operations);
    using Original=int(*)(Key,const void*,void*,void*,Args...);
    auto bank=ufr_pc_bank_view(input,[] (Key value)->uint32_t {
        if constexpr (std::is_integral_v<Key>) return uint32_t(value);else return 0;
    }(key));
    auto pending=ufr_pc_bank_pending(bank,UFRPCBankOperation::Unload,cookie);
    int result=((Original)g_audioPCBankUnload[Slot])(key,bank?bank->data:input,callback,pending?pending.get():cookie,args...);
    if (result!=1) ufr_pc_bank_cancel_pending(pending);
    return result;
}
static bool ufr_audio_pc_init_early_owned(unsigned slot, void* entry);
static bool ufr_audio_pc_entry_matches(const void* entry, const uint32_t expected[4], unsigned earlySlot);
static bool ufr_audio_pc_init_name_owned(unsigned slot, void* entry);

static void* ufr_pc_bank_entry(Il2CppClass* cls,const char* name,int count,uintptr_t offset,bool string=false) {
    const MethodInfo* method=ufr_gamepad_method_named(cls,name,count);
    void* entry=method?*(void**)method:nullptr;
    if (!entry || !ufr_audio_readable(entry,16)) return nullptr;
    Dl_info image{};
    if (!dladdr(entry,&image) || !image.dli_fname || !image.dli_fbase ||
        !strstr(image.dli_fname,"/UnityFramework.framework/UnityFramework")) return nullptr;
    if (string) {
        const uint32_t prologue[]={0x91005008,0xf100001f,0x9a8803e0};
        if (memcmp(entry,prologue,sizeof(prologue))) return nullptr;
        entry=(char*)entry+12;
    }
    for (unsigned i=0;i<8;++i) {
        // The early Init-bank hook intentionally leaves the method pointer at
        // the verified UnityFramework target after patching its prologue. Do
        // not follow our own near branch into the trampoline. Other branches
        // still use the normal wrapper-chain validation below.
        if (ufr_audio_pc_init_early_owned(0, entry) ||
            ufr_audio_pc_init_early_owned(1, entry) ||
            ufr_audio_pc_init_early_owned(2, entry) ||
            ufr_audio_pc_init_name_owned(0, entry) ||
            ufr_audio_pc_init_name_owned(1, entry)) break;
        if (!ufr_audio_readable(entry,4)) return nullptr;
        uint32_t word=*(uint32_t*)entry;
        if ((word&0xfc000000u)!=0x14000000u) break;
        int64_t displacement=int64_t(int32_t(word<<6)>>6)*4;
        entry=(char*)entry+displacement;
    }
    const auto* build = ufr_wwise_build(image.dli_fbase);
    if (!build || entry!=(char*)image.dli_fbase+build->bankRva(offset) || !ufr_audio_readable(entry,16)) return nullptr;
    return entry;
}
#include "UFRWwisePCMediaBridge.hpp"
#include "UFRWwisePCPrepareBridge.hpp"
#include "UFRWwisePCFileBankBridge.hpp"
static bool ufr_audio_pc_init_early_owned(unsigned slot, void* entry)
{
    if (slot >= std::size(g_audioPCInitEarlyTargets) ||
        !g_audioPCInitBankEarlyHook.load(std::memory_order_acquire) ||
        !entry || entry != g_audioPCInitEarlyTargets[slot]) return false;
    void* original = slot < 2 ? g_audioPCFileBankLoad[slot] : g_audioPCBankLoad[3];
    return original != nullptr;
}

static bool ufr_audio_pc_entry_matches(const void* entry, const uint32_t expected[4], unsigned earlySlot)
{
    if (earlySlot < std::size(g_audioPCInitEarlyTargets) &&
        ufr_audio_pc_init_early_owned(earlySlot, const_cast<void*>(entry))) return true;
    return entry && !memcmp(entry, expected, 16);
}

static bool ufr_audio_pc_init_name_owned(unsigned slot, void* entry)
{
    if (slot >= std::size(g_audioPCInitNameTargets) ||
        !g_audioPCInitBankEarlyHook.load(std::memory_order_acquire) ||
        !entry || entry != g_audioPCInitNameTargets[slot]) return false;
    return g_audioPCInitNameLoad[slot] != nullptr;
}

static bool ufr_audio_dyld_is_unity_framework_bytes(const uint8_t* bytes, size_t available)
{
    if (!bytes || available < sizeof(mach_header_64)) return false;
    mach_header_64 image{};
    memcpy(&image, bytes, sizeof(image));
    if (image.magic != MH_MAGIC_64 || image.cputype != CPU_TYPE_ARM64 || image.filetype != MH_DYLIB ||
        image.ncmds > 4096 || image.sizeofcmds > 16u * 1024u * 1024u ||
        image.sizeofcmds > available - sizeof(mach_header_64)) return false;
    const uint8_t* cursor = bytes + sizeof(mach_header_64);
    const uint8_t* end = cursor + image.sizeofcmds;
    if (end < cursor) return false;
    unsigned idCount = 0;
    bool matched = false;
    const char expected[] = "UnityFramework.framework/UnityFramework";
    for (uint32_t index = 0; index < image.ncmds; ++index) {
        if (cursor > end || size_t(end - cursor) < sizeof(load_command)) return false;
        const auto* command = reinterpret_cast<const load_command*>(cursor);
        if (command->cmdsize < sizeof(load_command) || command->cmdsize > size_t(end - cursor)) return false;
        if (command->cmd == LC_ID_DYLIB && command->cmdsize >= sizeof(dylib_command)) {
            ++idCount;
            const auto* dylib = reinterpret_cast<const dylib_command*>(cursor);
            if (dylib->dylib.name.offset < sizeof(dylib_command) || dylib->dylib.name.offset >= command->cmdsize)
                return false;
            const char* name = reinterpret_cast<const char*>(cursor + dylib->dylib.name.offset);
            size_t remaining = command->cmdsize - dylib->dylib.name.offset;
            const void* terminator = memchr(name, '\0', remaining);
            if (!terminator) return false;
            size_t length = (const char*)terminator - name;
            if (length >= sizeof(expected) - 1 &&
                !memcmp(name + length - (sizeof(expected) - 1), expected, sizeof(expected) - 1)) matched = true;
        }
        cursor += command->cmdsize;
    }
    return cursor == end && idCount == 1 && matched;
}

static bool ufr_audio_dyld_is_unity_framework(const struct mach_header* header)
{
    if (!header || header->magic != MH_MAGIC_64) return false;
    const auto* image = reinterpret_cast<const mach_header_64*>(header);
    if (image->sizeofcmds > 16u * 1024u * 1024u) return false;
    return ufr_audio_dyld_is_unity_framework_bytes(reinterpret_cast<const uint8_t*>(header),
        sizeof(mach_header_64) + image->sizeofcmds);
}

static bool ufr_audio_dyld_text_range(const struct mach_header* header, uintptr_t& base, size_t& size)
{
    if (!header || header->magic != MH_MAGIC_64) return false;
    const auto* image = reinterpret_cast<const mach_header_64*>(header);
    const uint8_t* cursor = reinterpret_cast<const uint8_t*>(image) + sizeof(mach_header_64);
    const uint8_t* end = cursor + image->sizeofcmds;
    if (end < cursor || image->ncmds > 4096) return false;
    for (uint32_t index = 0; index < image->ncmds; ++index) {
        if (cursor > end || size_t(end - cursor) < sizeof(load_command)) return false;
        const auto* command = reinterpret_cast<const load_command*>(cursor);
        if (command->cmdsize < sizeof(load_command) || command->cmdsize > size_t(end - cursor)) return false;
        if (command->cmd == LC_SEGMENT_64 && command->cmdsize >= sizeof(segment_command_64)) {
            const auto* segment = reinterpret_cast<const segment_command_64*>(cursor);
            if (!strncmp(segment->segname, "__TEXT", sizeof(segment->segname))) {
                if (segment->fileoff != 0 || segment->vmsize > SIZE_MAX) return false;
                base = reinterpret_cast<uintptr_t>(header);
                size = size_t(segment->vmsize);
                return true;
            }
        }
        cursor += command->cmdsize;
    }
    return false;
}

static bool ufr_audio_install_pc_init_bank_early_at_base(void* base, bool dyldSafe)
{
    if (!base || g_audioPCInitBankEarlyHook.load(std::memory_order_acquire)) return true;
    if (g_audioPCInitBankEarlyHookFailed.load(std::memory_order_acquire)) return false;
    const auto* build = ufr_wwise_build(base);
    if (!build) return false;
    if (build==&kUFRWwise172 &&
        (!ufr_pc_media_image_abi(base,*build) || !ufr_pc_prepare_image_abi(base,*build))) return false;
    const uint32_t syncCode[]{0xa9be4ff4,0xa9017bfd,0x910043fd,0xaa0103f3};
    const uint32_t defaultCode[]{0xa9be4ff4,0xa9017bfd,0x910043fd,0xaa0003f3};
    const uint32_t memoryCopyCode[]{0xa9bd57f6,0xa9014ff4,0xa9027bfd,0x910083fd};
    const uint32_t nameWithTypeCode[]{0xa9bc5ff8,0xa90157f6,0xa9024ff4,0xa9037bfd};
    const uint32_t nameDefaultCode[]{0xa9bd57f6,0xa9014ff4,0xa9027bfd,0x910083fd};
    void* nameWithType = (char*)base + build->bankRva(0x114308bc);
    void* nameDefault = (char*)base + build->bankRva(0x11430a20);
    void* sync = (char*)base + build->bankRva(0x11430b78);
    void* defaultLoad = (char*)base + build->bankRva(0x11430bb8);
    void* memoryCopy = (char*)base + build->bankRva(0x11430cf8);
    auto validTarget = [&](void* target, const uint32_t expected[4]) {
        return target && (!dyldSafe ? ufr_audio_readable(target,16) : true) && !memcmp(target,expected,16);
    };
    if (!validTarget(nameWithType,nameWithTypeCode) || !validTarget(nameDefault,nameDefaultCode) ||
        !validTarget(sync,syncCode) || !validTarget(defaultLoad,defaultCode) ||
        !validTarget(memoryCopy,memoryCopyCode)) return false;
    g_audioPCBankBuild.store(build,std::memory_order_release);
    auto trace = [dyldSafe](void* target, void* replacement, void** original, const uint32_t expected[4], const char* label) {
        if (dyldSafe) return ufr_trace_entry_dyld_safe(target,replacement,original,expected);
        return ufr_trace_entry(target,replacement,original,label);
    };
    // MemoryCopy is installed first because every file and name replacement
    // uses its original trampoline to submit the converted Init payload.
    if (!trace(memoryCopy,(void*)ufr_pc_bank_load<3,uint32_t*,uint32_t*>,&g_audioPCBankLoad[3],memoryCopyCode,
               "Wwise Init bank early CSharp_LoadBankMemoryCopy__SWIG_1")) return false;
    if (!trace(nameWithType,(void*)ufr_pc_bank_file_name_with_type,&g_audioPCInitNameLoad[0],nameWithTypeCode,
               "Wwise Init bank early CSharp_LoadBank__SWIG_0")) {
        g_audioPCInitBankEarlyHookFailed.store(true,std::memory_order_release); return false;
    }
    if (!trace(nameDefault,(void*)ufr_pc_bank_file_name_default,&g_audioPCInitNameLoad[1],nameDefaultCode,
               "Wwise Init bank early CSharp_LoadBank__SWIG_1")) {
        g_audioPCInitBankEarlyHookFailed.store(true,std::memory_order_release); return false;
    }
    if (!trace(sync,(void*)ufr_pc_bank_file_sync,&g_audioPCFileBankLoad[0],syncCode,
               "Wwise Init bank early CSharp_LoadBank__SWIG_4")) {
        g_audioPCInitBankEarlyHookFailed.store(true,std::memory_order_release); return false;
    }
    if (!trace(defaultLoad,(void*)ufr_pc_bank_file_sync_default,&g_audioPCFileBankLoad[1],defaultCode,
               "Wwise Init bank early CSharp_LoadBank__SWIG_5")) {
        g_audioPCInitBankEarlyHookFailed.store(true,std::memory_order_release); return false;
    }
    if (!g_audioPCFileBankLoad[0] || !g_audioPCFileBankLoad[1] || !g_audioPCBankLoad[3] ||
        !g_audioPCInitNameLoad[0] || !g_audioPCInitNameLoad[1]) {
        g_audioPCInitBankEarlyHookFailed.store(true,std::memory_order_release); return false;
    }
    g_audioPCInitEarlyTargets[0] = sync;
    g_audioPCInitEarlyTargets[1] = defaultLoad;
    g_audioPCInitEarlyTargets[2] = memoryCopy;
    g_audioPCInitNameTargets[0] = nameWithType;
    g_audioPCInitNameTargets[1] = nameDefault;
    g_audioPCInitBankEarlyHook.store(true,std::memory_order_release);
    g_audioPCDyldHookState.store(dyldSafe ? 2u : 3u, std::memory_order_release);
    return true;
}

static void ufr_audio_dyld_image_added(const struct mach_header* header, intptr_t)
{
    if (!ufr_audio_dyld_is_unity_framework(header) ||
        g_audioPCInitBankEarlyHook.load(std::memory_order_acquire)) return;
    bool expected = false;
    if (!g_audioPCDyldCallbackInstalling.compare_exchange_strong(expected,true,std::memory_order_acq_rel)) return;
    uintptr_t textBase = 0; size_t textSize = 0;
    const auto* build = ufr_wwise_build(header);
    bool ok = build && ufr_audio_dyld_text_range(header,textBase,textSize) &&
        build->bankRva(0x11430cf8u)+16 <= textSize &&
        ufr_audio_install_pc_init_bank_early_at_base((void*)header,true);
    (void)textBase;
    (void)textSize;
    g_audioPCDyldHookState.store(ok ? 2u : 4u, std::memory_order_release);
    g_audioPCDyldCallbackInstalling.store(false,std::memory_order_release);
}

static bool ufr_audio_install_pc_init_bank_early(void)
{
    if (g_audioPCInitBankEarlyHook.load(std::memory_order_acquire)) return true;
    bool expected = false;
    if (g_audioPCDyldCallbackRegistered.compare_exchange_strong(expected,true,std::memory_order_acq_rel))
        _dyld_register_func_for_add_image(ufr_audio_dyld_image_added);
    if (g_audioPCInitBankEarlyHook.load(std::memory_order_acquire)) {
        ULog("[HID-audio] Init bank early hook installed before IL2CPP bank loading via dyld callback");
        return true;
    }
    for (uint32_t index = 0; index < _dyld_image_count(); ++index) {
        const struct mach_header* header = _dyld_get_image_header(index);
        const char* name = _dyld_get_image_name(index);
        if (!header || !name || !strstr(name,"/UnityFramework.framework/UnityFramework")) continue;
        Dl_info info{};
        if (!dladdr(header,&info) || info.dli_fbase != header) continue;
        if (ufr_audio_install_pc_init_bank_early_at_base((void*)header,false)) {
            ULog("[HID-audio] Init bank early hook installed before IL2CPP bank loading");
            return true;
        }
        ULog("[HID-audio] Init bank early hook skipped: verified prologue or installation mismatch");
        return false;
    }
    ULog("[HID-audio] Init bank early hook armed for the future UnityFramework add-image callback");
    return false;
}
static void ufr_audio_install_pc_content() {
    if (!cfg_hid_haptics_pcm()) return;
    ULog("[HID-audio] Init early final state dyldRegistered=%d hook=%d nameHooks=%d/%d state=%u",
         g_audioPCDyldCallbackRegistered.load(), g_audioPCInitBankEarlyHook.load(),
         g_audioPCInitNameLoad[0] != nullptr, g_audioPCInitNameLoad[1] != nullptr,
         g_audioPCDyldHookState.load());
    if (g_audioPCInitBankEarlyHookFailed.load(std::memory_order_acquire)) {
        ULog("[HID-audio] PC content skipped: early Init-bank hook was partially installed");
        return;
    }
    const char* assembly="?";
    Il2CppClass* cls=ufr_find_loaded_class("","AkSoundEnginePINVOKE",&assembly);
    struct Hook {const char* name;int count;uintptr_t offset;void* replacement;void** original;bool string;};
    const Hook hooks[]={
        {"CSharp_LoadBankMemoryView__SWIG_0",3,0x11430bf4,(void*)ufr_pc_bank_load<0,uint32_t*>,&g_audioPCBankLoad[0],false},
        {"CSharp_LoadBankMemoryView__SWIG_1",4,0x11430c48,(void*)ufr_pc_bank_load<1,uint32_t*,uint32_t*>,&g_audioPCBankLoad[1],false},
        {"CSharp_LoadBankMemoryCopy__SWIG_0",3,0x11430ca4,(void*)ufr_pc_bank_load<2,uint32_t*>,&g_audioPCBankLoad[2],false},
        {"CSharp_LoadBankMemoryCopy__SWIG_1",4,0x11430cf8,(void*)ufr_pc_bank_load<3,uint32_t*,uint32_t*>,&g_audioPCBankLoad[3],false},
        {"CSharp_LoadBankMemoryView__SWIG_2",5,0x114310e0,(void*)ufr_pc_bank_load_async<4,uint32_t*>,&g_audioPCBankLoad[4],false},
        {"CSharp_LoadBankMemoryView__SWIG_3",6,0x11431144,(void*)ufr_pc_bank_load_async<5,uint32_t*,uint32_t*>,&g_audioPCBankLoad[5],false},
        {"CSharp_LoadBankMemoryCopy__SWIG_2",5,0x114311bc,(void*)ufr_pc_bank_load_async<6,uint32_t*>,&g_audioPCBankLoad[6],false},
        {"CSharp_LoadBankMemoryCopy__SWIG_3",6,0x11431220,(void*)ufr_pc_bank_load_async<7,uint32_t*,uint32_t*>,&g_audioPCBankLoad[7],false},
        {"CSharp_UnloadBank__SWIG_0",3,0x11431298,(void*)ufr_pc_bank_unload<0,const uint16_t*,uint32_t>,&g_audioPCBankUnload[0],true},
        {"CSharp_UnloadBank__SWIG_1",2,0x114313fc,(void*)ufr_pc_bank_unload<1,const uint16_t*>,&g_audioPCBankUnload[1],true},
        {"CSharp_UnloadBank__SWIG_4",3,0x11431554,(void*)ufr_pc_bank_unload<2,uint32_t,uint32_t>,&g_audioPCBankUnload[2],false},
        {"CSharp_UnloadBank__SWIG_5",2,0x114315a8,(void*)ufr_pc_bank_unload<3,uint32_t>,&g_audioPCBankUnload[3],false},
        {"CSharp_UnloadBank__SWIG_6",5,0x114315ec,(void*)ufr_pc_bank_unload_async<4,const uint16_t*,uint32_t>,&g_audioPCBankUnload[4],true},
        {"CSharp_UnloadBank__SWIG_7",4,0x11431760,(void*)ufr_pc_bank_unload_async<5,const uint16_t*>,&g_audioPCBankUnload[5],true},
        {"CSharp_UnloadBank__SWIG_10",5,0x114318d0,(void*)ufr_pc_bank_unload_async<6,uint32_t,uint32_t>,&g_audioPCBankUnload[6],false},
        {"CSharp_UnloadBank__SWIG_11",4,0x11431934,(void*)ufr_pc_bank_unload_async<7,uint32_t>,&g_audioPCBankUnload[7],false},
    };
    const Hook fileHooks[]={
        {"CSharp_LoadBank__SWIG_4",2,0x11430b78,(void*)ufr_pc_bank_file_sync,&g_audioPCFileBankLoad[0],false},
        {"CSharp_LoadBank__SWIG_5",1,0x11430bb8,(void*)ufr_pc_bank_file_sync_default,&g_audioPCFileBankLoad[1],false},
        {"CSharp_LoadBank__SWIG_10",4,0x11431038,(void*)ufr_pc_bank_file_async,&g_audioPCFileBankLoad[2],false},
        {"CSharp_LoadBank__SWIG_11",3,0x11431094,(void*)ufr_pc_bank_file_async_default,&g_audioPCFileBankLoad[3],false},
    };
    const uint32_t fileCode[4][4]={
        {0xa9be4ff4,0xa9017bfd,0x910043fd,0xaa0103f3},
        {0xa9be4ff4,0xa9017bfd,0x910043fd,0xaa0003f3},
        {0xa9bd57f6,0xa9014ff4,0xa9027bfd,0x910083fd},
        {0xa9be4ff4,0xa9017bfd,0x910043fd,0xaa0203f3}
    };
    const Hook nameHooks[] = {
        {"CSharp_LoadBank__SWIG_0",3,0x114308bc,(void*)ufr_pc_bank_file_name_with_type,&g_audioPCInitNameLoad[0],true},
        {"CSharp_LoadBank__SWIG_1",2,0x11430a20,(void*)ufr_pc_bank_file_name_default,&g_audioPCInitNameLoad[1],true}
    };
    const uint32_t nameCode[2][4] = {
        {0xa9bc5ff8,0xa90157f6,0xa9024ff4,0xa9037bfd},
        {0xa9bd57f6,0xa9014ff4,0xa9027bfd,0x910083fd}
    };
    void* fileEntries[4]{};
    for (size_t i=0;i<4;++i) {
        const auto& hook=fileHooks[i];fileEntries[i]=ufr_pc_bank_entry(cls,hook.name,hook.count,hook.offset);
        unsigned earlySlot = i < 2 ? unsigned(i) : std::size(g_audioPCInitEarlyTargets);
        if (!fileEntries[i] || !ufr_audio_pc_entry_matches(fileEntries[i],fileCode[i],earlySlot)) {
            ULog("[HID-audio] PC content skipped: native file-bank ABI differs (%s)",hook.name);return;
        }
    }
    void* nameEntries[2]{};
    for (size_t i=0;i<2;++i) {
        const auto& hook=nameHooks[i]; nameEntries[i]=ufr_pc_bank_entry(cls,hook.name,hook.count,hook.offset,hook.string);
        if (!nameEntries[i] || (!ufr_audio_pc_init_name_owned(unsigned(i),nameEntries[i]) &&
                                memcmp(nameEntries[i],nameCode[i],16))) {
            ULog("[HID-audio] PC content skipped: native name-bank ABI differs (%s)",hook.name); return;
        }
    }
    const uint32_t small[]={0xa9bd57f6,0xa9014ff4,0xa9027bfd,0x910083fd};
    const uint32_t large[]={0xa9bc5ff8,0xa90157f6,0xa9024ff4,0xa9037bfd};
    const uint32_t two[]={0xa9be4ff4,0xa9017bfd,0x910043fd,0xaa0103f3};
    void* entries[16]{};
    for (size_t i=0;i<16;++i) {
        const auto& hook=hooks[i];entries[i]=ufr_pc_bank_entry(cls,hook.name,hook.count,hook.offset,hook.string);
        unsigned earlySlot = i == 3 ? 2u : unsigned(std::size(g_audioPCInitEarlyTargets));
        if (!entries[i] || (!ufr_audio_pc_init_early_owned(earlySlot,entries[i]) &&
                            memcmp(entries[i],small,16) && memcmp(entries[i],large,16) && memcmp(entries[i],two,16))) {
            ULog("[HID-audio] PC Motion content skipped: native bank ABI differs (%s)",hook.name);return;
        }
    }
    Dl_info image{};
    if (!dladdr(entries[0],&image)) return;
    const auto* build = ufr_wwise_build(image.dli_fbase);
    if (!build) return;
    void* callback=(char*)image.dli_fbase+build->bankRva(0x11422e30);
    if (!ufr_audio_readable(callback,20) || memcmp(callback,small,16) || ((uint32_t*)callback)[4]!=0xb4000463) {
        ULog("[HID-audio] PC Motion content skipped: native bank callback ABI differs");return;
    }
    void* cancel=ufr_pc_bank_entry(cls,"CSharp_CancelBankCallbackCookie",1,0x11431994);
    void* clear=ufr_pc_bank_entry(cls,"CSharp_ClearBanks",0,0x1143084c);
    const uint32_t cancelCode[]={0xa9be4ff4,0xa9017bfd,0x910043fd,0xaa0003f3};
    const uint32_t clearCode[]={0xa9bf7bfd,0x910003fd,build->clearBanksCall,0x34000060,0xa8c17bfd};
    if (!cancel || memcmp(cancel,cancelCode,16) || !clear || !ufr_audio_readable(clear,sizeof(clearCode)) ||
        memcmp(clear,clearCode,sizeof(clearCode))) {
        ULog("[HID-audio] PC Motion content skipped: bank cancel/clear ABI differs");return;
    }
    if (!ufr_audio_install_pc_media(cls)) return;
    if (!ufr_audio_install_pc_prepare(image.dli_fbase,*build)) return;
    // Unload translation and callback identity must exist before any replacement
    // view can be given to Wwise. Enable conversion only when every hook exists.
    if (!ufr_trace_entry(callback,(void*)ufr_pc_bank_callback,(void**)&g_audioPCBankCallback,"Wwise bank callback identity")) return;
    if (!ufr_trace_entry(cancel,(void*)ufr_pc_bank_cancel,(void**)&g_audioPCBankCancel,"Wwise bank cancel identity")) return;
    // The exact inspected wrapper has a BL/CBZ pair after its stack frame.
    // Its dedicated relay preserves both paths when no near island is free.
    if (!ufr_trace_entry_wwise_clear(clear,(void*)ufr_pc_bank_clear,(void**)&g_audioPCBankClear,build->clearBanksCall)) return;
    for (size_t i=8;i<16;++i) if (!ufr_trace_entry(entries[i],hooks[i].replacement,hooks[i].original,hooks[i].name)) return;
    for (size_t i=0;i<8;++i) {
        if (i == 3 && ufr_audio_pc_init_early_owned(2,entries[i])) continue;
        if (!ufr_trace_entry(entries[i],hooks[i].replacement,hooks[i].original,hooks[i].name)) return;
    }
    for (size_t i=0;i<4;++i) {
        if (i < 2 && ufr_audio_pc_init_early_owned(unsigned(i),fileEntries[i])) continue;
        if (!ufr_trace_entry(fileEntries[i],fileHooks[i].replacement,fileHooks[i].original,fileHooks[i].name)) return;
    }
    for (size_t i=0;i<2;++i) {
        if (ufr_audio_pc_init_name_owned(unsigned(i),nameEntries[i])) continue;
        if (!ufr_trace_entry(nameEntries[i],nameHooks[i].replacement,nameHooks[i].original,nameHooks[i].name)) return;
    }
    g_audioPCBankBuild.store(build,std::memory_order_release);
    g_audioPCContentReady.store(true,std::memory_order_release);
    ULog("[HID-audio] original PC content enabled: %zu exact payload replacements; %zu complete PC file banks",ufrpccontent::kReplacementCount,ufrpcfilebank::kBankCount);
}
