// Opt-in bounded Phase 1 read-only topology probe for C++ OnePassDeferred Temporal Graft.
// Default OFF (UFR_CPP_TEMPORAL_TOPOLOGY_PROBE=0 -> single atomic bool check, zero cost).
// When enabled, captures 3 consecutive real 3D scene command buffers (render + compute
// passes in chronological order, attachment formats/sizes/storeActions, bound input
// textures, draw/dispatch counts, and pipeline/encoder labels) to
// tmp/ufr-cpp-temporal-phase1.json, then disables itself permanently for the process.
#pragma once

#define UFR_CPP_TEMPORAL_TOPOLOGY_PROBE_API 1

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <unordered_map>
#include <vector>

namespace UFRCPPTemporalTopologyProbe {

struct TexInfo {
    uintptr_t ptr = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t format = 0;
    uint32_t usage = 0;
    uint32_t storage = 0;
    uint32_t loadAction = 0;
    uint32_t storeAction = 0;
    int slot = -1;
};

struct PassRecord {
    uint32_t ordinal = 0;
    bool isCompute = false;
    std::string encoderLabel;
    std::string pipelineLabel;
    std::vector<TexInfo> colors;
    TexInfo depth{};
    bool hasDepth = false;
    std::vector<TexInfo> boundTextures;
    uint64_t draws = 0;
    uint64_t indexedDraws = 0;
    uint64_t vertices = 0;
    uint64_t indices = 0;
    uint64_t dispatches = 0;
    uint32_t lastGrid[3] = {0, 0, 0};
    uint32_t lastTg[3] = {0, 0, 0};
    bool ended = false;
};

struct CBRecord {
    uintptr_t cbPtr = 0;
    double startedAt = 0.0;
    std::vector<PassRecord> passes;
};

struct CameraSnapshot {
    int aa = -1;
    int metalfxMode = -1;
    int cppRenderPath = -1;
    float inputScale = 0.0f;
    float globalMipBias = 0.0f;
    std::string sceneRT;
    std::string taauRT;
    std::string finalRT;
};

struct State {
    static constexpr size_t kTargetFrames = 3;
    static constexpr size_t kMaxInFlightCBs = 8;
    static constexpr size_t kMaxPassesPerCB = 96;
    static constexpr size_t kMaxBoundTexPerPass = 24;
    static constexpr double kMinStartSeconds = 20.0;
    static constexpr uint64_t kMinOpenWorldIndexedDraws = 60;

    std::atomic<bool> enabled{false};
    std::atomic<bool> done{false};
    std::mutex mutex;
    std::unordered_map<uintptr_t, CBRecord> inFlightCBs;
    std::unordered_map<uintptr_t, std::pair<uintptr_t, size_t>> encoderToPass;
    std::vector<CBRecord> captured;
    std::set<int> completedAAs;
    int capturingAA = -1;
    CameraSnapshot cam{};
};

static inline State& GetState()
{
    static State* const s = new State();
    return *s;
}

static inline void Configure(bool enable)
{
    auto& st = GetState();
    st.enabled.store(enable, std::memory_order_release);
}

static inline bool Active()
{
    auto& st = GetState();
    return st.enabled.load(std::memory_order_relaxed) &&
           !st.done.load(std::memory_order_relaxed);
}

static inline void UpdateCameraSnapshot(int aa, int metalfxMode, int cppRenderPath,
                                        float inputScale, float globalMipBias,
                                        const std::string& sceneRT,
                                        const std::string& taauRT,
                                        const std::string& finalRT)
{
    if (!Active()) return;
    auto& st = GetState();
    std::lock_guard<std::mutex> lock(st.mutex);
    st.cam.aa = aa;
    st.cam.metalfxMode = metalfxMode;
    st.cam.cppRenderPath = cppRenderPath;
    st.cam.inputScale = inputScale;
    st.cam.globalMipBias = globalMipBias;
    st.cam.sceneRT = sceneRT;
    st.cam.taauRT = taauRT;
    st.cam.finalRT = finalRT;
}

static inline TexInfo DescribeTexture(id<MTLTexture> tex, int slot,
                                      uint32_t loadAction = 0, uint32_t storeAction = 0)
{
    TexInfo info{};
    if (!tex) return info;
    info.ptr = reinterpret_cast<uintptr_t>((__bridge void*)tex);
    info.width = static_cast<uint32_t>(tex.width);
    info.height = static_cast<uint32_t>(tex.height);
    info.format = static_cast<uint32_t>(tex.pixelFormat);
    info.usage = static_cast<uint32_t>(tex.usage);
    info.storage = static_cast<uint32_t>(tex.storageMode);
    info.loadAction = loadAction;
    info.storeAction = storeAction;
    info.slot = slot;
    return info;
}

static inline std::string SafeLabel(id obj)
{
    if (!obj || ![obj respondsToSelector:@selector(label)]) return {};
    NSString* lbl = ((NSString*(*)(id, SEL))objc_msgSend)(obj, @selector(label));
    if (!lbl || !lbl.length) return {};
    const char* utf8 = lbl.UTF8String;
    if (!utf8) return {};
    std::string out(utf8);
    if (out.size() > 96) out.resize(96);
    return out;
}

static inline void RecordBoundTexLocked(PassRecord& pass, id<MTLTexture> tex, NSUInteger slot)
{
    if (!tex || slot >= 32) return;
    const uintptr_t ptr = reinterpret_cast<uintptr_t>((__bridge void*)tex);
    for (auto& existing : pass.boundTextures) {
        if (existing.slot == static_cast<int>(slot)) {
            if (existing.ptr != ptr) existing = DescribeTexture(tex, static_cast<int>(slot));
            return;
        }
    }
    if (pass.boundTextures.size() < State::kMaxBoundTexPerPass) {
        pass.boundTextures.push_back(DescribeTexture(tex, static_cast<int>(slot)));
    }
}

static inline void RenderBegin(id cb, id encoder, MTLRenderPassDescriptor* desc)
{
    if (!Active() || !cb || !encoder || !desc) return;
    const double now = since_start();
    if (!std::isfinite(now) || now < State::kMinStartSeconds) return;
    auto& st = GetState();
    std::lock_guard<std::mutex> lock(st.mutex);
    if (st.done.load(std::memory_order_relaxed)) return;

    const uintptr_t cbPtr = reinterpret_cast<uintptr_t>((__bridge void*)cb);
    auto it = st.inFlightCBs.find(cbPtr);
    if (it == st.inFlightCBs.end()) {
        if (st.inFlightCBs.size() >= State::kMaxInFlightCBs) return;
        CBRecord rec{};
        rec.cbPtr = cbPtr;
        rec.startedAt = now;
        it = st.inFlightCBs.emplace(cbPtr, std::move(rec)).first;
    }
    CBRecord& cbRec = it->second;
    if (cbRec.passes.size() >= State::kMaxPassesPerCB) return;

    PassRecord pass{};
    pass.ordinal = static_cast<uint32_t>(cbRec.passes.size());
    pass.isCompute = false;
    pass.encoderLabel = SafeLabel(encoder);
    for (NSUInteger i = 0; i < 8; ++i) {
        MTLRenderPassColorAttachmentDescriptor* att = desc.colorAttachments[i];
        if (att && att.texture) {
            pass.colors.push_back(DescribeTexture(
                att.texture, static_cast<int>(i),
                static_cast<uint32_t>(att.loadAction),
                static_cast<uint32_t>(att.storeAction)));
        }
    }
    MTLRenderPassDepthAttachmentDescriptor* dAtt = desc.depthAttachment;
    if (dAtt && dAtt.texture) {
        pass.hasDepth = true;
        pass.depth = DescribeTexture(
            dAtt.texture, -1,
            static_cast<uint32_t>(dAtt.loadAction),
            static_cast<uint32_t>(dAtt.storeAction));
    }
    const size_t passIdx = cbRec.passes.size();
    cbRec.passes.push_back(std::move(pass));
    const uintptr_t encPtr = reinterpret_cast<uintptr_t>((__bridge void*)encoder);
    st.encoderToPass[encPtr] = {cbPtr, passIdx};
}

static inline void ComputeBegin(id cb, id encoder)
{
    if (!Active() || !cb || !encoder) return;
    const double now = since_start();
    if (!std::isfinite(now) || now < State::kMinStartSeconds) return;
    auto& st = GetState();
    std::lock_guard<std::mutex> lock(st.mutex);
    if (st.done.load(std::memory_order_relaxed)) return;

    const uintptr_t cbPtr = reinterpret_cast<uintptr_t>((__bridge void*)cb);
    auto it = st.inFlightCBs.find(cbPtr);
    if (it == st.inFlightCBs.end()) {
        if (st.inFlightCBs.size() >= State::kMaxInFlightCBs) return;
        CBRecord rec{};
        rec.cbPtr = cbPtr;
        rec.startedAt = now;
        it = st.inFlightCBs.emplace(cbPtr, std::move(rec)).first;
    }
    CBRecord& cbRec = it->second;
    if (cbRec.passes.size() >= State::kMaxPassesPerCB) return;

    PassRecord pass{};
    pass.ordinal = static_cast<uint32_t>(cbRec.passes.size());
    pass.isCompute = true;
    pass.encoderLabel = SafeLabel(encoder);
    const size_t passIdx = cbRec.passes.size();
    cbRec.passes.push_back(std::move(pass));
    const uintptr_t encPtr = reinterpret_cast<uintptr_t>((__bridge void*)encoder);
    st.encoderToPass[encPtr] = {cbPtr, passIdx};
}

static inline void NotePipeline(id encoder, id pipeline)
{
    if (!Active() || !encoder || !pipeline) return;
    auto& st = GetState();
    std::lock_guard<std::mutex> lock(st.mutex);
    const uintptr_t encPtr = reinterpret_cast<uintptr_t>((__bridge void*)encoder);
    auto mapIt = st.encoderToPass.find(encPtr);
    if (mapIt == st.encoderToPass.end()) return;
    auto cbIt = st.inFlightCBs.find(mapIt->second.first);
    if (cbIt == st.inFlightCBs.end() || mapIt->second.second >= cbIt->second.passes.size()) return;
    auto& pass = cbIt->second.passes[mapIt->second.second];
    if (pass.pipelineLabel.empty()) pass.pipelineLabel = SafeLabel(pipeline);
}

static inline void NoteTexture(id encoder, id<MTLTexture> tex, NSUInteger slot)
{
    if (!Active() || !encoder || !tex) return;
    auto& st = GetState();
    std::lock_guard<std::mutex> lock(st.mutex);
    const uintptr_t encPtr = reinterpret_cast<uintptr_t>((__bridge void*)encoder);
    auto mapIt = st.encoderToPass.find(encPtr);
    if (mapIt == st.encoderToPass.end()) return;
    auto cbIt = st.inFlightCBs.find(mapIt->second.first);
    if (cbIt == st.inFlightCBs.end() || mapIt->second.second >= cbIt->second.passes.size()) return;
    RecordBoundTexLocked(cbIt->second.passes[mapIt->second.second], tex, slot);
}

static inline void NoteTextures(id encoder, const id<MTLTexture> __unsafe_unretained* textures, NSRange range)
{
    if (!Active() || !encoder || !textures || range.length == 0) return;
    auto& st = GetState();
    std::lock_guard<std::mutex> lock(st.mutex);
    const uintptr_t encPtr = reinterpret_cast<uintptr_t>((__bridge void*)encoder);
    auto mapIt = st.encoderToPass.find(encPtr);
    if (mapIt == st.encoderToPass.end()) return;
    auto cbIt = st.inFlightCBs.find(mapIt->second.first);
    if (cbIt == st.inFlightCBs.end() || mapIt->second.second >= cbIt->second.passes.size()) return;
    auto& pass = cbIt->second.passes[mapIt->second.second];
    const NSUInteger count = std::min<NSUInteger>(range.length, 32);
    for (NSUInteger i = 0; i < count; ++i) {
        if (textures[i]) RecordBoundTexLocked(pass, textures[i], range.location + i);
    }
}

static inline void NoteComputeDispatch(id encoder, MTLSize grid, MTLSize tg)
{
    if (!Active() || !encoder) return;
    auto& st = GetState();
    std::lock_guard<std::mutex> lock(st.mutex);
    const uintptr_t encPtr = reinterpret_cast<uintptr_t>((__bridge void*)encoder);
    auto mapIt = st.encoderToPass.find(encPtr);
    if (mapIt == st.encoderToPass.end()) return;
    auto cbIt = st.inFlightCBs.find(mapIt->second.first);
    if (cbIt == st.inFlightCBs.end() || mapIt->second.second >= cbIt->second.passes.size()) return;
    auto& pass = cbIt->second.passes[mapIt->second.second];
    ++pass.dispatches;
    pass.lastGrid[0] = static_cast<uint32_t>(grid.width);
    pass.lastGrid[1] = static_cast<uint32_t>(grid.height);
    pass.lastGrid[2] = static_cast<uint32_t>(grid.depth);
    pass.lastTg[0] = static_cast<uint32_t>(tg.width);
    pass.lastTg[1] = static_cast<uint32_t>(tg.height);
    pass.lastTg[2] = static_cast<uint32_t>(tg.depth);
}

static inline void RenderEnd(id encoder, uint64_t draws, uint64_t indexedDraws,
                             uint64_t vertices, uint64_t indices)
{
    if (!Active() || !encoder) return;
    auto& st = GetState();
    std::lock_guard<std::mutex> lock(st.mutex);
    const uintptr_t encPtr = reinterpret_cast<uintptr_t>((__bridge void*)encoder);
    auto mapIt = st.encoderToPass.find(encPtr);
    if (mapIt == st.encoderToPass.end()) return;
    auto cbIt = st.inFlightCBs.find(mapIt->second.first);
    if (cbIt != st.inFlightCBs.end() && mapIt->second.second < cbIt->second.passes.size()) {
        auto& pass = cbIt->second.passes[mapIt->second.second];
        pass.draws = draws;
        pass.indexedDraws = indexedDraws;
        pass.vertices = vertices;
        pass.indices = indices;
        pass.ended = true;
        if (pass.encoderLabel.empty()) pass.encoderLabel = SafeLabel(encoder);
    }
    st.encoderToPass.erase(mapIt);
}

static inline void AuxEnd(id encoder)
{
    if (!Active() || !encoder) return;
    auto& st = GetState();
    std::lock_guard<std::mutex> lock(st.mutex);
    const uintptr_t encPtr = reinterpret_cast<uintptr_t>((__bridge void*)encoder);
    auto mapIt = st.encoderToPass.find(encPtr);
    if (mapIt == st.encoderToPass.end()) return;
    auto cbIt = st.inFlightCBs.find(mapIt->second.first);
    if (cbIt != st.inFlightCBs.end() && mapIt->second.second < cbIt->second.passes.size()) {
        auto& pass = cbIt->second.passes[mapIt->second.second];
        pass.ended = true;
        if (pass.encoderLabel.empty()) pass.encoderLabel = SafeLabel(encoder);
    }
    st.encoderToPass.erase(mapIt);
}

static inline bool IsReal3DSceneCB(const CBRecord& cb)
{
    if (cb.passes.size() < 8) return false;
    bool hasLargeHDR = false;
    bool hasLargeDepth = false;
    uint64_t totalIndexed = 0;
    for (const auto& p : cb.passes) {
        totalIndexed += p.indexedDraws;
        if (p.hasDepth && p.depth.width >= 1920 && p.depth.format == 260) hasLargeDepth = true;
        for (const auto& c : p.colors) {
            if (c.width >= 1920 && (c.format == 92 || c.format == 115)) hasLargeHDR = true;
        }
    }
    return hasLargeHDR && hasLargeDepth && totalIndexed >= State::kMinOpenWorldIndexedDraws;
}

static inline NSDictionary* TexToDict(const TexInfo& t, bool includeActions)
{
    NSMutableDictionary* d = [@{
        @"ptr": [NSString stringWithFormat:@"0x%llx", (unsigned long long)t.ptr],
        @"w": @(t.width),
        @"h": @(t.height),
        @"fmt": @(t.format),
        @"usage": @(t.usage),
        @"storage": @(t.storage),
    } mutableCopy];
    if (t.slot >= 0) d[@"slot"] = @(t.slot);
    if (includeActions) {
        d[@"load"] = @(t.loadAction);
        d[@"store"] = @(t.storeAction);
    }
    return d;
}

static inline void FlushReportLocked(const State& st)
{
    // Count texture pointer occurrences across captured frames to flag persistent history RTs.
    std::map<uintptr_t, int> writeFrameMask;
    std::map<uintptr_t, int> readFrameMask;
    for (size_t fi = 0; fi < st.captured.size(); ++fi) {
        const int bit = 1 << static_cast<int>(fi);
        for (const auto& p : st.captured[fi].passes) {
            for (const auto& c : p.colors) writeFrameMask[c.ptr] |= bit;
            if (p.hasDepth) writeFrameMask[p.depth.ptr] |= bit;
            for (const auto& b : p.boundTextures) readFrameMask[b.ptr] |= bit;
        }
    }

    NSMutableArray* frameArr = [NSMutableArray arrayWithCapacity:st.captured.size()];
    NSMutableArray* sceneProducers = [NSMutableArray array];
    NSMutableArray* motionProducers = [NSMutableArray array];
    NSMutableArray* taauCandidates = [NSMutableArray array];

    for (size_t fi = 0; fi < st.captured.size(); ++fi) {
        const auto& cb = st.captured[fi];
        NSMutableArray* passArr = [NSMutableArray arrayWithCapacity:cb.passes.size()];
        for (const auto& p : cb.passes) {
            NSMutableArray* colors = [NSMutableArray arrayWithCapacity:p.colors.size()];
            bool writesLargeHDR = false;
            bool writesMotion = false;
            for (const auto& c : p.colors) {
                [colors addObject:TexToDict(c, true)];
                if (c.width >= 1920 && (c.format == 92 || c.format == 115)) writesLargeHDR = true;
                if (c.width >= 1920 && (c.format == 90 || c.format == 65)) writesMotion = true;
            }
            NSMutableArray* bound = [NSMutableArray arrayWithCapacity:p.boundTextures.size()];
            bool readsHDR = false, readsDepth = false, readsMotion = false;
            int largeInputs = 0;
            for (const auto& b : p.boundTextures) {
                [bound addObject:TexToDict(b, false)];
                if (b.width >= 1920) {
                    ++largeInputs;
                    if (b.format == 92 || b.format == 115) readsHDR = true;
                    if (b.format == 260 || b.format == 252) readsDepth = true;
                    if (b.format == 90 || b.format == 65) readsMotion = true;
                }
            }
            if (fi == 0) {
                if (writesLargeHDR && p.hasDepth && p.depth.width >= 1920) {
                    [sceneProducers addObject:@{
                        @"ordinal": @(p.ordinal),
                        @"depthStore": @(p.depth.storeAction),
                        @"depthSize": @[@(p.depth.width), @(p.depth.height)],
                        @"colorCount": @(p.colors.size()),
                        @"colors": colors,
                    }];
                }
                if (writesMotion) {
                    [motionProducers addObject:@{
                        @"ordinal": @(p.ordinal),
                        @"colors": colors,
                        @"hasDepth": @(p.hasDepth),
                        @"depthStore": p.hasDepth ? @(p.depth.storeAction) : (id)[NSNull null],
                    }];
                }
                if (readsHDR && (readsDepth || readsMotion) && largeInputs >= 3) {
                    [taauCandidates addObject:@{
                        @"ordinal": @(p.ordinal),
                        @"kind": p.isCompute ? @"compute" : @"render",
                        @"draws": @(p.draws),
                        @"vertices": @(p.vertices),
                        @"dispatches": @(p.dispatches),
                        @"largeInputs": @(largeInputs),
                        @"colors": colors,
                        @"boundTextures": bound,
                    }];
                }
            }
            NSMutableDictionary* pDict = [@{
                @"ordinal": @(p.ordinal),
                @"kind": p.isCompute ? @"compute" : @"render",
                @"ended": @(p.ended),
                @"colors": colors,
                @"depth": p.hasDepth ? TexToDict(p.depth, true) : (id)[NSNull null],
                @"boundTextures": bound,
            } mutableCopy];
            if (!p.encoderLabel.empty()) pDict[@"encoderLabel"] = [NSString stringWithUTF8String:p.encoderLabel.c_str()];
            if (!p.pipelineLabel.empty()) pDict[@"pipelineLabel"] = [NSString stringWithUTF8String:p.pipelineLabel.c_str()];
            if (p.isCompute) {
                pDict[@"dispatches"] = @(p.dispatches);
                pDict[@"lastGrid"] = @[@(p.lastGrid[0]), @(p.lastGrid[1]), @(p.lastGrid[2])];
                pDict[@"lastTg"] = @[@(p.lastTg[0]), @(p.lastTg[1]), @(p.lastTg[2])];
            } else {
                pDict[@"draws"] = @(p.draws);
                pDict[@"indexedDraws"] = @(p.indexedDraws);
                pDict[@"vertices"] = @(p.vertices);
                pDict[@"indices"] = @(p.indices);
            }
            [passArr addObject:pDict];
        }
        [frameArr addObject:@{
            @"frameIndex": @(fi),
            @"cbPtr": [NSString stringWithFormat:@"0x%llx", (unsigned long long)cb.cbPtr],
            @"atSeconds": @(cb.startedAt),
            @"passCount": @(cb.passes.size()),
            @"passes": passArr,
        }];
    }

    NSMutableArray* persistentTex = [NSMutableArray array];
    for (const auto& kv : writeFrameMask) {
        const int wMask = kv.second;
        const int rMask = readFrameMask[kv.first];
        if (wMask == 0x7 && rMask == 0x7) {
            [persistentTex addObject:[NSString stringWithFormat:@"0x%llx", (unsigned long long)kv.first]];
        }
    }

    NSDictionary* report = @{
        @"schema": @"ufr-cpp-temporal-phase1-v1",
        @"pid": @(getpid()),
        @"camera": @{
            @"aa": @(st.cam.aa),
            @"metalfxMode": @(st.cam.metalfxMode),
            @"cppRenderPath": @(st.cam.cppRenderPath),
            @"inputScale": @(st.cam.inputScale),
            @"globalMipBias": @(st.cam.globalMipBias),
            @"sceneRT": [NSString stringWithUTF8String:st.cam.sceneRT.c_str()],
            @"taauRT": [NSString stringWithUTF8String:st.cam.taauRT.c_str()],
            @"finalRT": [NSString stringWithUTF8String:st.cam.finalRT.c_str()],
        },
        @"summary": @{
            @"capturedCBCount": @(st.captured.size()),
            @"sceneColorDepthProducers": sceneProducers,
            @"motionProducers": motionProducers,
            @"taauResolveCandidates": taauCandidates,
            @"persistentReadWriteTexturesAcrossAll3Frames": persistentTex,
        },
        @"frames": frameArr,
    };

    NSError* err = nil;
    NSData* data = [NSJSONSerialization dataWithJSONObject:report
                                                   options:NSJSONWritingPrettyPrinted | NSJSONWritingSortedKeys
                                                     error:&err];
    if (!data) return;
    NSString* fileName = [NSString stringWithFormat:@"ufr-cpp-temporal-phase1-aa%d.json", st.cam.aa];
    NSString* path = [NSTemporaryDirectory() stringByAppendingPathComponent:fileName];
    (void)[data writeToFile:path options:NSDataWritingAtomic error:&err];
    // Also mirror latest to ufr-cpp-temporal-phase1.json for convenience.
    NSString* latest = [NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-cpp-temporal-phase1.json"];
    (void)[data writeToFile:latest options:NSDataWritingAtomic error:&err];
}

static inline void Commit(id cb)
{
    if (!Active() || !cb) return;
    auto& st = GetState();
    std::lock_guard<std::mutex> lock(st.mutex);
    if (st.done.load(std::memory_order_relaxed)) return;

    const uintptr_t cbPtr = reinterpret_cast<uintptr_t>((__bridge void*)cb);
    auto it = st.inFlightCBs.find(cbPtr);
    if (it == st.inFlightCBs.end()) return;

    CBRecord rec = std::move(it->second);
    st.inFlightCBs.erase(it);
    // Prune any dangling encoder refs belonging to this CB.
    for (auto eit = st.encoderToPass.begin(); eit != st.encoderToPass.end(); ) {
        if (eit->second.first == cbPtr) eit = st.encoderToPass.erase(eit);
        else ++eit;
    }

    const int curAA = st.cam.aa;
    if (curAA < 0 || st.completedAAs.count(curAA)) return;
    if (IsReal3DSceneCB(rec)) {
        if (st.capturingAA != curAA) {
            st.capturingAA = curAA;
            st.captured.clear();
        }
        st.captured.push_back(std::move(rec));
        if (st.captured.size() >= State::kTargetFrames) {
            FlushReportLocked(st);
            const size_t p0 = st.captured[0].passes.size();
            const size_t p1 = st.captured[1].passes.size();
            const size_t p2 = st.captured[2].passes.size();
            st.completedAAs.insert(curAA);
            st.inFlightCBs.clear();
            st.encoderToPass.clear();
            st.captured.clear();
            st.capturingAA = -1;
            if (st.completedAAs.size() >= 2) {
                st.done.store(true, std::memory_order_release);
            }
            ULog("[CPP-TEMPORAL-P1] captured 3 open-world 3D CBs for aa=%d -> ufr-cpp-temporal-phase1-aa%d.json (passes=%zu,%zu,%zu completedAAs=%zu)",
                 curAA, curAA, p0, p1, p2, st.completedAAs.size());
        }
    }
}

} // namespace UFRCPPTemporalTopologyProbe
