// Texture draw accounting across command-buffer submission and completion.
#pragma once

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <objc/runtime.h>

#include <cstdint>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>
#include <atomic>

namespace UFRPCTextureDrawV1 {

// Per-texture accounting shared by the command-buffer hooks and status snapshot.
struct Record {
    mutable std::mutex mutex;
    __strong id<MTLTexture> texture = nil;
    __strong NSString *name = nil;
    bool registered = true;
    uint64_t boundDraws = 0;
    uint64_t submittedDraws = 0;
    uint64_t completedDraws = 0;
    uint64_t submittedCommandBuffers = 0;
    uint64_t completedCommandBuffers = 0;
    uint64_t pendingCommandBuffers = 0;
    uint64_t completedIndirectDraws = 0;
    uint64_t declaredResourceDraws = 0, submittedDeclaredResourceDraws = 0, completedDeclaredResourceDraws = 0;
    uint64_t submittedDeclaredResourceCommandBuffers = 0, completedDeclaredResourceCommandBuffers = 0;
    uint64_t completedDeclaredResourceIndirectDraws = 0;
    uint64_t gpuErrors = 0;
    NSUInteger lastCommandBufferStatus = MTLCommandBufferStatusNotEnqueued;
    double gpuStartTime = 0;
    double gpuEndTime = 0;
    NSMutableArray<NSDictionary *> *colorAttachments = [NSMutableArray array];
};

// Command-local usage totals committed when the command buffer is submitted.
struct CommandState {
    std::mutex mutex;
    bool committed = false;
    struct Usage { std::shared_ptr<Record> record; uint64_t draws = 0, indirect = 0, declared = 0, declaredIndirect = 0; };
    std::unordered_map<Record *, Usage> usage;
};

struct PassState {
    __strong id<MTLCommandBuffer> commandBuffer = nil;
    std::shared_ptr<CommandState> command;
    std::unordered_map<NSUInteger, std::shared_ptr<Record>> slots;
    std::unordered_map<NSUInteger, std::shared_ptr<Record>> vertexSlots;
    std::unordered_map<Record*, std::shared_ptr<Record>> declared;
    std::vector<NSDictionary *> attachments;
};

} // namespace UFRPCTextureDrawV1

@interface UFRPCTextureDrawCommandHolder : NSObject {
 @public
    std::shared_ptr<UFRPCTextureDrawV1::CommandState> state;
}
@end

namespace UFRPCTextureDrawV1 {

inline std::mutex &RegistryMutex() { static auto *m = new std::mutex; return *m; }
inline std::unordered_map<uintptr_t, std::weak_ptr<Record>> &Registry() {
    static auto *r = new std::unordered_map<uintptr_t, std::weak_ptr<Record>>; return *r;
}
inline std::mutex &PassMutex() { static auto *m = new std::mutex; return *m; }
inline std::unordered_map<uintptr_t, std::shared_ptr<PassState>> &Passes() {
    static auto *p = new std::unordered_map<uintptr_t, std::shared_ptr<PassState>>; return *p;
}
inline const void *AssociationKey() { static char key; return &key; }
inline std::atomic<bool> &Active() { static auto *a = new std::atomic<bool>{false}; return *a; }
inline std::mutex &CommandCreationMutex() { static auto *m = new std::mutex; return *m; }

inline std::shared_ptr<Record> Lookup(id<MTLTexture> texture) {
    for(unsigned depth=0;texture&&depth<8;++depth) {
        {
            std::lock_guard<std::mutex> lock(RegistryMutex());
            auto it=Registry().find((uintptr_t)(__bridge void*)texture);
            if(it!=Registry().end()) {
                if(auto record=it->second.lock())return record;
                Registry().erase(it);
            }
        }
        id<MTLTexture> parent=texture.parentTexture;
        if(parent==texture)break;
        texture=parent;
    }
    return {};
}

inline bool HasRegistrations() {
    if (!Active().load(std::memory_order_acquire)) return false;
    std::lock_guard<std::mutex> lock(RegistryMutex());
    for (auto it = Registry().begin(); it != Registry().end();) {
        if (it->second.expired()) it = Registry().erase(it);
        else return true;
    }
    Active().store(false, std::memory_order_release); return false;
}

inline std::atomic<uint64_t> &ActiveCommandCount() {
    static std::atomic<uint64_t> count{0};
    return count;
}

inline std::shared_ptr<CommandState> CommandFor(id<MTLCommandBuffer> cb) {
    std::lock_guard<std::mutex> lock(CommandCreationMutex());
    id object = (__bridge id)(__bridge void *)cb;
    auto *holder = (UFRPCTextureDrawCommandHolder *)objc_getAssociatedObject(object, AssociationKey());
    if (!holder) {
        holder = [UFRPCTextureDrawCommandHolder new];
        holder->state = std::make_shared<CommandState>();
        objc_setAssociatedObject(object, AssociationKey(), holder, OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        ActiveCommandCount().fetch_add(1, std::memory_order_release);
    }
    return holder->state;
}

inline NSDictionary *AttachmentInfo(id<MTLTexture> texture) {
    if (!texture) return nil;
    return @{@"width": @(texture.width), @"height": @(texture.height),
             @"pixelFormat": @(texture.pixelFormat)};
}

inline std::shared_ptr<Record> Register(id<MTLTexture> texture, NSString *name) {
    if (!texture) return {};
    auto record = std::make_shared<Record>();
    record->texture = texture;
    record->name = [name copy] ?: @"";
    std::lock_guard<std::mutex> lock(RegistryMutex());
    Registry()[(uintptr_t)(__bridge void *)texture] = record;
    Active().store(true, std::memory_order_release);
    return record;
}

inline void Unregister(const std::shared_ptr<Record> &record) {
    if (!record) return;
    {
        std::lock_guard<std::mutex> lock(record->mutex);
        record->registered = false;
    }
    std::lock_guard<std::mutex> lock(RegistryMutex());
    const uintptr_t key = (uintptr_t)(__bridge void *)record->texture;
    auto it = Registry().find(key);
    if (it != Registry().end() && it->second.lock() == record) Registry().erase(it);
    if (Registry().empty()) Active().store(false, std::memory_order_release);
}

inline NSDictionary *Snapshot(const std::shared_ptr<Record> &record) {
    if (!record) return nil;
    std::lock_guard<std::mutex> lock(record->mutex);
    return @{@"name": record->name ?: @"", @"nativeId": [NSString stringWithFormat:@"%p", (__bridge void *)record->texture],
             @"registered": @(record->registered), @"boundDraws": @(record->boundDraws),
             @"submittedDraws": @(record->submittedDraws), @"completedDraws": @(record->completedDraws),
             @"submittedCommandBuffers": @(record->submittedCommandBuffers),
             @"completedCommandBuffers": @(record->completedCommandBuffers),
             @"pendingCommandBuffers": @(record->pendingCommandBuffers),
             @"completedIndirectDraws": @(record->completedIndirectDraws), @"gpuErrors": @(record->gpuErrors),
             @"declaredResourceDraws":@(record->declaredResourceDraws),
             @"submittedDeclaredResourceDraws":@(record->submittedDeclaredResourceDraws),
             @"completedDeclaredResourceDraws":@(record->completedDeclaredResourceDraws),
             @"submittedDeclaredResourceCommandBuffers":@(record->submittedDeclaredResourceCommandBuffers),
             @"completedDeclaredResourceCommandBuffers":@(record->completedDeclaredResourceCommandBuffers),
             @"completedDeclaredResourceIndirectDraws":@(record->completedDeclaredResourceIndirectDraws),
             @"declarationInterpretation":@"useResource declares possible indirect access/residency only; separate from explicit vertex/fragment bindings and never proof of shader sampling",
             @"lastCommandBufferStatus": @(record->lastCommandBufferStatus),
             @"gpuStartTime": @(record->gpuStartTime), @"gpuEndTime": @(record->gpuEndTime),
             @"colorAttachments": [record->colorAttachments copy],
             @"interpretation": @"A bound-texture draw completion is an observation of command-buffer work; it does not prove shader sampling or rendered improvement.",
             @"shaderSamplingVerified": @NO, @"renderedImprovementVerified": @NO};
}

inline std::atomic<uint64_t> &ActivePassCount() {
    static std::atomic<uint64_t> count{0};
    return count;
}

inline void Begin(id<MTLCommandBuffer> cb, id<MTLRenderCommandEncoder> encoder, MTLRenderPassDescriptor *pass) {
    if (!cb || !encoder || !HasRegistrations()) return;
    auto context = std::make_shared<PassState>();
    context->commandBuffer = cb;
    context->command = CommandFor(cb);
    for (NSUInteger i = 0; i < 8; ++i) {
        id<MTLTexture> texture = pass.colorAttachments[i].texture;
        if (auto info = AttachmentInfo(texture)) context->attachments.push_back(info);
    }
    std::lock_guard<std::mutex> lock(PassMutex());
    auto res = Passes().emplace((uintptr_t)(__bridge void *)encoder, std::move(context));
    if (res.second) ActivePassCount().fetch_add(1, std::memory_order_release);
    else res.first->second = std::move(context);
}

inline void Fragment(id<MTLRenderCommandEncoder> encoder, id<MTLTexture> texture, NSUInteger index) {
    if (!Active().load(std::memory_order_acquire)) return;
    std::shared_ptr<PassState> context;
    { std::lock_guard<std::mutex> lock(PassMutex()); auto it = Passes().find((uintptr_t)(__bridge void *)encoder);
      if (it == Passes().end()) return; context = it->second; }
    if (!texture) context->slots.erase(index);
    else if (auto record = Lookup(texture)) context->slots[index] = std::move(record);
    else context->slots.erase(index);
}

inline void Fragments(id<MTLRenderCommandEncoder> encoder, const id<MTLTexture> __unsafe_unretained *textures, NSRange range) {
    if (!Active().load(std::memory_order_acquire) || !textures || range.length > 128 || range.location > 128 - range.length) return;
    std::shared_ptr<PassState> context;
    { std::lock_guard<std::mutex> lock(PassMutex()); auto it = Passes().find((uintptr_t)(__bridge void *)encoder);
      if (it == Passes().end()) return; context = it->second; }
    for (NSUInteger i = 0; i < range.length; ++i) {
        id<MTLTexture> texture = textures[i];
        if (texture) { if (auto record = Lookup(texture)) context->slots[range.location + i] = std::move(record);
                       else context->slots.erase(range.location + i); }
        else context->slots.erase(range.location + i);
    }
}

inline void Vertex(id<MTLRenderCommandEncoder> encoder,id<MTLTexture> texture,NSUInteger index) {
    if(!Active().load(std::memory_order_acquire)||index>=128)return;
    std::shared_ptr<PassState> context;
    {std::lock_guard<std::mutex> lock(PassMutex());auto it=Passes().find((uintptr_t)(__bridge void*)encoder);
     if(it==Passes().end())return;context=it->second;}
    if(auto record=Lookup(texture))context->vertexSlots[index]=std::move(record);
    else context->vertexSlots.erase(index);
}
inline void Vertices(id<MTLRenderCommandEncoder> encoder,const id<MTLTexture> __unsafe_unretained* textures,NSRange range) {
    if(!Active().load(std::memory_order_acquire)||!textures||range.length>128||range.location>128-range.length)return;
    for(NSUInteger i=0;i<range.length;++i)Vertex(encoder,textures[i],range.location+i);
}
inline void Resource(id<MTLRenderCommandEncoder> encoder,id<MTLResource> resource,MTLResourceUsage usage,MTLRenderStages stages) {
    if(!Active().load(std::memory_order_acquire)||!resource||![(id)resource conformsToProtocol:@protocol(MTLTexture)])return;
    std::shared_ptr<PassState> context;
    {std::lock_guard<std::mutex> lock(PassMutex());auto it=Passes().find((uintptr_t)(__bridge void*)encoder);
     if(it==Passes().end())return;context=it->second;}
    auto record=Lookup((id<MTLTexture>)resource);if(!record)return;
    // Bit 4 is the SDK's deprecated MTLResourceUsageSample. Keep compatibility
    // without a deprecated-symbol warning on the native macOS test target.
    if(stages&&(usage&(MTLResourceUsageRead|MTLResourceUsage(4))))context->declared[record.get()]=std::move(record);
    else context->declared.erase(record.get());
}
inline void Resources(id<MTLRenderCommandEncoder> encoder,const id<MTLResource> __unsafe_unretained* resources,
                      NSUInteger count,MTLResourceUsage usage,MTLRenderStages stages) {
    if(!Active().load(std::memory_order_acquire)||!resources||count>4096)return;
    for(NSUInteger i=0;i<count;++i)Resource(encoder,resources[i],usage,stages);
}

inline void Draw(id<MTLRenderCommandEncoder> encoder, bool hasWork) {
    if (!hasWork || !Active().load(std::memory_order_acquire)) return;
    std::shared_ptr<PassState> context;
    { std::lock_guard<std::mutex> lock(PassMutex()); auto it = Passes().find((uintptr_t)(__bridge void *)encoder);
      if (it == Passes().end()) return; context = it->second; }
    std::unordered_set<Record *> seen;
    for(const auto* slots:{&context->slots,&context->vertexSlots})for(const auto& slot:*slots) {
        auto record = slot.second;
        if (!record || !seen.insert(record.get()).second) continue;
        std::lock_guard<std::mutex> lock(context->command->mutex);
        if (context->command->committed) return;
        { std::lock_guard<std::mutex> recordLock(record->mutex);
          if (!record->registered) continue;
          ++record->boundDraws;
          [record->colorAttachments removeAllObjects];
          for (const auto &attachment : context->attachments) [record->colorAttachments addObject:attachment]; }
        auto &usage = context->command->usage[record.get()];
        usage.record = record;
        ++usage.draws;
    }
    for(const auto& declaration:context->declared) {
        auto record=declaration.second;
        std::lock_guard<std::mutex> lock(context->command->mutex);if(context->command->committed)return;
        {std::lock_guard<std::mutex> recordLock(record->mutex);if(!record->registered)continue;++record->declaredResourceDraws;}
        auto& usage=context->command->usage[record.get()];usage.record=record;++usage.declared;
    }
}

inline void DrawIndirect(id<MTLRenderCommandEncoder> encoder) {
    if (!Active().load(std::memory_order_acquire)) return;
    std::shared_ptr<PassState> context;
    { std::lock_guard<std::mutex> lock(PassMutex()); auto it = Passes().find((uintptr_t)(__bridge void *)encoder);
      if (it == Passes().end()) return; context = it->second; }
    std::unordered_set<Record *> seen;
    for(const auto* slots:{&context->slots,&context->vertexSlots})for(const auto& slot:*slots) {
        auto record = slot.second;
        if (!record || !seen.insert(record.get()).second) continue;
        std::lock_guard<std::mutex> lock(context->command->mutex);
        if (context->command->committed) return;
        { std::lock_guard<std::mutex> recordLock(record->mutex); if (!record->registered) continue; }
        auto &usage = context->command->usage[record.get()]; usage.record = record; ++usage.indirect;
    }
    for(const auto& declaration:context->declared) {
        auto record=declaration.second;
        std::lock_guard<std::mutex> lock(context->command->mutex);if(context->command->committed)return;
        {std::lock_guard<std::mutex> recordLock(record->mutex);if(!record->registered)continue;}
        auto& usage=context->command->usage[record.get()];usage.record=record;++usage.declaredIndirect;
    }
}

inline void End(id<MTLRenderCommandEncoder> encoder) {
    // Must clear existing passes even if the final registration was removed.
    if (ActivePassCount().load(std::memory_order_acquire) == 0) return;
    std::lock_guard<std::mutex> lock(PassMutex());
    if (Passes().erase((uintptr_t)(__bridge void *)encoder) > 0)
        ActivePassCount().fetch_sub(1, std::memory_order_release);
}

inline void Commit(id<MTLCommandBuffer> cb) {
    if (!cb || ActiveCommandCount().load(std::memory_order_acquire) == 0) return;
    auto *holder = (UFRPCTextureDrawCommandHolder *)objc_getAssociatedObject(cb, AssociationKey());
    if (!holder) return;
    auto command = holder->state;
    std::lock_guard<std::mutex> lock(command->mutex);
    if (command->committed) return;
    command->committed = true;
    uint64_t cur = ActiveCommandCount().load(std::memory_order_relaxed);
    while (cur > 0 && !ActiveCommandCount().compare_exchange_weak(cur, cur - 1, std::memory_order_release, std::memory_order_relaxed)) {}
    if (command->usage.empty()) return;
    for (auto &entry : command->usage) {
        auto &usage = entry.second;
        std::lock_guard<std::mutex> recordLock(usage.record->mutex);
        ++usage.record->pendingCommandBuffers;
        if(usage.draws||usage.indirect){usage.record->submittedDraws+=usage.draws;++usage.record->submittedCommandBuffers;}
        if(usage.declared||usage.declaredIndirect){usage.record->submittedDeclaredResourceDraws+=usage.declared;++usage.record->submittedDeclaredResourceCommandBuffers;}
    }
    [cb addCompletedHandler:^(id<MTLCommandBuffer> completed) {
        const auto status = completed.status;
        for (auto &entry : command->usage) {
            auto &usage = entry.second;
            std::lock_guard<std::mutex> recordLock(usage.record->mutex);
            if(usage.record->pendingCommandBuffers)--usage.record->pendingCommandBuffers;
            usage.record->lastCommandBufferStatus = status;
            if (status == MTLCommandBufferStatusCompleted) {
                usage.record->completedDraws += usage.draws;
                usage.record->completedIndirectDraws += usage.indirect;
                if(usage.draws||usage.indirect)++usage.record->completedCommandBuffers;
                usage.record->completedDeclaredResourceDraws+=usage.declared;
                usage.record->completedDeclaredResourceIndirectDraws+=usage.declaredIndirect;
                if(usage.declared||usage.declaredIndirect)++usage.record->completedDeclaredResourceCommandBuffers;
                usage.record->gpuStartTime = completed.GPUStartTime;
                usage.record->gpuEndTime = completed.GPUEndTime;
            } else if (status == MTLCommandBufferStatusError) ++usage.record->gpuErrors;
        }
    }];
}

} // namespace UFRPCTextureDrawV1

@implementation UFRPCTextureDrawCommandHolder
@end
