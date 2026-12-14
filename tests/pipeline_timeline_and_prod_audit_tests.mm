// Real Metal GPU & core-branch unit tests for:
// - UFRPipelineTimeline (unified same-frame IDs, 2-queue CBs, real vs generated counts, OFF zero-op)
// - UFRRTAudit v2 extensions (compute MTLFunction.name fallback, render debugGroup/format/draws, blit buckets)
// - UFRPCTextureDrawV1 atomic fast-path counts
// - UFRCharacterSnowShadow fast-hook thread-local encoder cache lifecycle
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>
#include <cassert>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

static void ULog(const char*, ...) {}
#include "../UFRPipelineTimeline.hpp"
#include "../UFRRTAudit.hpp"
#include "../UFRPCTextureDraw.hpp"
#include "../UFRCharacterSnowShadow.hpp"
#include "../tools/UFROffscreenPresent.hpp"

static void Check(bool cond, const char* msg) {
    if (!cond) {
        std::fprintf(stderr, "FAIL: %s\n", msg);
        std::exit(1);
    }
}

static void TestPipelineTimeline(id<MTLDevice> device) {
    // 1. Disabled path must be strict no-op.
    UFRPipelineTimeline::Configure(false);
    UFRPipelineTimeline::ResetForTesting();
    Check(!UFRPipelineTimeline::Enabled(), "timeline disabled initially");
    Check(UFRPipelineTimeline::NoteFGAcquireSource(1, 0, 1, 1.0, 1.001, 0.5) == 0, "acquire ignored when off");
    Check(!UFRPipelineTimeline::WriteStatusFile(@"/tmp"), "write returns false when off");

    // 2. Enabled path with 2 real Metal queues & 4 real CBs.
    UFRPipelineTimeline::Configure(true);
    UFRPipelineTimeline::ResetForTesting();
    UFRPipelineTimeline::UpdateLimiterState(60, 0, 60, 2, 2.0, 120, 120.0, 120.0, 120.0, 1);

    id<MTLCommandQueue> qGame = [device newCommandQueue];
    id<MTLCommandQueue> qPresent = [device newCommandQueue];
    Check(qGame != nil && qPresent != nil, "queues created");

    id<MTLBuffer> buf = [device newBufferWithLength:4096 options:MTLResourceStorageModeShared];
    Check(buf != nil, "scratch buffer created");

    const double t0 = CACurrentMediaTime();
    UFRPipelineTimeline::NoteMainThreadTick(t0 - 0.0167);
    UFRPipelineTimeline::NoteMainThreadTick(t0);
    UFRPipelineTimeline::NoteRenderPathStart(t0 + 0.001);
    const uint64_t sid = UFRPipelineTimeline::NoteFGAcquireSource(101, 2, 2, t0 + 0.002, t0 + 0.005, 3.0);
    Check(sid == 1, "sourceFrameId assigned");

    id<MTLCommandBuffer> gameCB = [qGame commandBuffer];
    id<MTLBlitCommandEncoder> b1 = [gameCB blitCommandEncoder];
    [b1 fillBuffer:buf range:NSMakeRange(0, 1024) value:1];
    [b1 endEncoding];
    UFRPipelineTimeline::NoteFGGameCB(101, 500, true, t0 + 0.001, CACurrentMediaTime(), gameCB);
    [gameCB commit];

    id<MTLCommandBuffer> fiCB = [qGame commandBuffer];
    id<MTLBlitCommandEncoder> b2 = [fiCB blitCommandEncoder];
    [b2 fillBuffer:buf range:NSMakeRange(1024, 1024) value:2];
    [b2 endEncoding];
    UFRPipelineTimeline::NoteFGFICB(500, CACurrentMediaTime(), fiCB);
    [fiCB commit];
    UFRPipelineTimeline::NoteFGFIReady(500, CACurrentMediaTime());

    [gameCB waitUntilCompleted];
    [fiCB waitUntilCompleted];

    const double genTarget = CACurrentMediaTime() + 0.008;
    UFRPipelineTimeline::NoteFGPresentSubmit(500, true, genTarget, CACurrentMediaTime(), CACurrentMediaTime(), 0.2, CACurrentMediaTime());
    id<MTLCommandBuffer> genCB = [qPresent commandBuffer];
    id<MTLBlitCommandEncoder> b3 = [genCB blitCommandEncoder];
    [b3 fillBuffer:buf range:NSMakeRange(2048, 512) value:3];
    [b3 endEncoding];
    [genCB commit];
    [genCB waitUntilCompleted];
    UFRPipelineTimeline::NoteFGPresentCopyCompleted(500, true, genCB);
    UFRPipelineTimeline::NoteFGPresented(500, true, genTarget + 0.001);

    const double realTarget = genTarget + 0.008333;
    UFRPipelineTimeline::NoteFGPresentSubmit(500, false, realTarget, CACurrentMediaTime(), CACurrentMediaTime(), 0.3, CACurrentMediaTime());
    id<MTLCommandBuffer> realCB = [qPresent commandBuffer];
    id<MTLBlitCommandEncoder> b4 = [realCB blitCommandEncoder];
    [b4 fillBuffer:buf range:NSMakeRange(2560, 512) value:4];
    [b4 endEncoding];
    [realCB commit];
    [realCB waitUntilCompleted];
    UFRPipelineTimeline::NoteFGPresentCopyCompleted(500, false, realCB);
    UFRPipelineTimeline::NoteFGPresented(500, false, realTarget + 0.001);
    UFRPipelineTimeline::NoteFGSlotLeaseReleased(101);

    NSDictionary* snap = UFRPipelineTimeline::Snapshot(10);
    Check(snap != nil, "timeline snapshot created");
    NSDictionary* counts = snap[@"counts"];
    Check([counts[@"realFramesPresented"] unsignedLongLongValue] == 1, "realFramesPresented == 1");
    Check([counts[@"generatedFramesPresented"] unsignedLongLongValue] == 1, "generatedFramesPresented == 1");
    Check([counts[@"totalFramesPresented"] unsignedLongLongValue] == 2, "totalFramesPresented == 2");

    NSDictionary* limiter = snap[@"limiter"];
    Check([limiter[@"targetFrameRate"] intValue] == 60, "limiter targetFrameRate == 60");
    Check([limiter[@"displaySyncEnabled"] intValue] == 1, "limiter displaySyncEnabled == 1");

    NSArray* recent = snap[@"recentFrames"];
    Check(recent.count == 1, "recentFrames has 1 frame");
    NSDictionary* f0 = recent[0];
    Check([f0[@"sourceFrameId"] unsignedLongLongValue] == 1, "frame sourceFrameId == 1");
    Check([f0[@"resourceGen"][@"slotIndex"] unsignedIntValue] == 2, "slotIndex == 2");
    Check([f0[@"resourceGen"][@"sourceSerial"] unsignedLongLongValue] == 101, "sourceSerial == 101");
    const uint32_t q1 = [f0[@"gameCB"][@"queueId"] unsignedIntValue];
    const uint32_t q1fi = [f0[@"fiCB"][@"queueId"] unsignedIntValue];
    const uint32_t q2g = [f0[@"genPresent"][@"cb"][@"queueId"] unsignedIntValue];
    const uint32_t q2r = [f0[@"realPresent"][@"cb"][@"queueId"] unsignedIntValue];
    Check(q1 != 0 && q1 == q1fi, "gameCB and fiCB share Queue 1");
    Check(q2g != 0 && q2g == q2r && q2g != q1, "genPresentCB and realPresentCB share Queue 2 != Queue 1");
    const uint64_t genPid = [f0[@"genPresent"][@"presentFrameId"] unsignedLongLongValue];
    const uint64_t realPid = [f0[@"realPresent"][@"presentFrameId"] unsignedLongLongValue];
    Check(genPid > 0 && realPid > 0 && genPid != realPid, "distinct presentFrameId for gen vs real");
    Check([f0[@"gameCB"][@"gpuExecMs"] doubleValue] >= 0.0, "gameCB gpuExecMs recorded");
    Check([f0[@"slotLeaseReleasedMs"] doubleValue] > 0.0, "slotLeaseReleasedMs recorded");

    NSString* tmpDir = [NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-timeline-test"];
    [[NSFileManager defaultManager] createDirectoryAtPath:tmpDir withIntermediateDirectories:YES attributes:nil error:nil];
    Check(UFRPipelineTimeline::WriteStatusFile(tmpDir), "WriteStatusFile succeeds");
    NSString* outFile = [tmpDir stringByAppendingPathComponent:@"ufr-pipeline-timeline.json"];
    NSData* raw = [NSData dataWithContentsOfFile:outFile];
    Check(raw.length > 100, "written JSON non-empty");
    UFRPipelineTimeline::Configure(false);
    std::printf("PASS: UFRPipelineTimeline (2 queues, 4 CBs, real vs gen counts, JSON export)\n");
}

static void TestRTAuditExtensions(id<MTLDevice> device) {
    UFRRTAudit::Configure(2, 0.0, 1);
    id<MTLCommandQueue> queue = [device newCommandQueue];
    NSError* err = nil;
    NSString* msl =
        @"#include <metal_stdlib>\n"
         "using namespace metal;\n"
         "kernel void ufr_test_hotspot_kernel(device float* out [[buffer(0)]], uint gid [[thread_position_in_grid]]) {\n"
         "    out[gid] = float(gid) * 2.0f;\n"
         "}\n"
         "vertex float4 ufr_test_vs(uint vid [[vertex_id]]) {\n"
         "    float2 p[3] = {float2(-1,-1), float2(3,-1), float2(-1,3)};\n"
         "    return float4(p[vid], 0, 1);\n"
         "}\n"
         "fragment float4 ufr_test_fs() { return float4(0.25, 0.5, 0.75, 1.0); }\n";
    id<MTLLibrary> lib = [device newLibraryWithSource:msl options:nil error:&err];
    Check(lib != nil, "test MSL compiled");
    id<MTLFunction> cfn = [lib newFunctionWithName:@"ufr_test_hotspot_kernel"];
    id<MTLComputePipelineState> cpso = [device newComputePipelineStateWithFunction:cfn error:&err];
    Check(cpso != nil, "compute PSO created");
    UFRRTAudit::NoteComputePipelineCreated(cpso, cfn);

    MTLRenderPipelineDescriptor* rpd = [MTLRenderPipelineDescriptor new];
    rpd.vertexFunction = [lib newFunctionWithName:@"ufr_test_vs"];
    rpd.fragmentFunction = [lib newFunctionWithName:@"ufr_test_fs"];
    rpd.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA16Float;
    rpd.depthAttachmentPixelFormat = MTLPixelFormatDepth32Float;
    id<MTLRenderPipelineState> rpso = [device newRenderPipelineStateWithDescriptor:rpd error:&err];
    Check(rpso != nil, "render PSO created");

    id<MTLBuffer> buf = [device newBufferWithLength:4096 options:MTLResourceStorageModeShared];
    MTLTextureDescriptor* ctd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA16Float width:64 height:64 mipmapped:NO];
    ctd.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    ctd.storageMode = MTLStorageModePrivate;
    id<MTLTexture> colorTex = [device newTextureWithDescriptor:ctd];
    MTLTextureDescriptor* dtd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float width:64 height:64 mipmapped:NO];
    dtd.usage = MTLTextureUsageRenderTarget;
    dtd.storageMode = MTLStorageModePrivate;
    id<MTLTexture> depthTex = [device newTextureWithDescriptor:dtd];

    id<MTLCommandBuffer> cb = [queue commandBuffer];

    // 1. Compute pass with unlabeled PSO -> must resolve to ufr_test_hotspot_kernel!
    UFRRTAudit::PendingPassSlot cslot;
    MTLComputePassDescriptor* cdesc = UFRRTAudit::PrepareComputePassDescriptor(cb, nil, MTLDispatchTypeSerial, cslot);
    id<MTLComputeCommandEncoder> ce = cdesc ? [cb computeCommandEncoderWithDescriptor:cdesc] : [cb computeCommandEncoder];
    UFRRTAudit::NoteEncoderCreated(cb, ce, 1, cslot);
    [ce setComputePipelineState:cpso];
    UFRRTAudit::NoteComputePipeline(ce, cpso);
    [ce setBuffer:buf offset:0 atIndex:0];
    [ce dispatchThreadgroups:MTLSizeMake(4, 1, 1) threadsPerThreadgroup:MTLSizeMake(32, 1, 1)];
    UFRRTAudit::NoteComputeDispatch(ce, MTLSizeMake(4, 1, 1), MTLSizeMake(32, 1, 1), true);
    [ce endEncoding];

    // 2. Render pass with debug group + RGBA16F + Depth + 3 draws
    MTLRenderPassDescriptor* rdesc = [MTLRenderPassDescriptor renderPassDescriptor];
    rdesc.colorAttachments[0].texture = colorTex;
    rdesc.colorAttachments[0].loadAction = MTLLoadActionClear;
    rdesc.colorAttachments[0].storeAction = MTLStoreActionStore;
    rdesc.depthAttachment.texture = depthTex;
    rdesc.depthAttachment.loadAction = MTLLoadActionClear;
    rdesc.depthAttachment.storeAction = MTLStoreActionDontCare;
    UFRRTAudit::PendingPassSlot rslot;
    MTLRenderPassDescriptor* rdescEff = UFRRTAudit::PrepareRenderPassDescriptor(cb, rdesc, rslot);
    id<MTLRenderCommandEncoder> re = [cb renderCommandEncoderWithDescriptor:rdescEff];
    UFRRTAudit::NoteEncoderCreated(cb, re, 2, rslot, rdesc);
    [re pushDebugGroup:@"TestLightingPass"];
    UFRRTAudit::NoteDebugGroup(re, @"TestLightingPass");
    [re setRenderPipelineState:rpso];
    for (int i = 0; i < 3; ++i) {
        [re drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        UFRRTAudit::NoteRenderDraw(re);
    }
    [re popDebugGroup];
    [re endEncoding];

    // 3. Blit pass with debug group
    UFRRTAudit::PendingPassSlot bslot;
    MTLBlitPassDescriptor* bdesc = UFRRTAudit::PrepareBlitPassDescriptor(cb, nil, bslot);
    id<MTLBlitCommandEncoder> be = bdesc ? [cb blitCommandEncoderWithDescriptor:bdesc] : [cb blitCommandEncoder];
    UFRRTAudit::NoteEncoderCreated(cb, be, 3, bslot);
    [be pushDebugGroup:@"TestDepthCopy"];
    UFRRTAudit::NoteDebugGroup(be, @"TestDepthCopy");
    [be fillBuffer:buf range:NSMakeRange(0, 256) value:7];
    [be popDebugGroup];
    [be endEncoding];

    UFRRTAudit::NoteCommit(cb);
    [cb commit];
    [cb waitUntilCompleted];
    usleep(20000); // allow completion handler to finish

    NSDictionary* snap = UFRRTAudit::SnapshotAndReset(1.0, true);
    NSDictionary* passes = snap[@"gpuTiming"][@"passes"];
    NSArray* topComp = passes[@"topComputePasses"];
    NSArray* topRen = passes[@"topRenderBuckets"];
    NSArray* topBlit = passes[@"topBlitPasses"];

    bool foundComp = false;
    for (NSDictionary* d in topComp) {
        if ([d[@"key"] containsString:@"ufr_test_hotspot_kernel"]) foundComp = true;
    }
    Check(foundComp, "compute pass resolved MTLFunction.name ufr_test_hotspot_kernel");

    bool foundRen = false;
    for (NSDictionary* d in topRen) {
        if ([d[@"bucket"] isEqualToString:@"TestLightingPass|64x64(c1:RGBA16F+D)"] &&
            [d[@"draws"] unsignedLongLongValue] == 3) {
            foundRen = true;
        }
    }
    Check(foundRen, "render bucket captured debugGroup, pixelFormat, and draw count");

    bool foundBlit = false;
    for (NSDictionary* d in topBlit) {
        if ([d[@"key"] isEqualToString:@"TestDepthCopy"]) foundBlit = true;
    }
    Check(foundBlit, "blit bucket captured debugGroup TestDepthCopy");
    UFRRTAudit::Configure(0, 0.0, 4);
    std::printf("PASS: UFRRTAudit v2 (compute fn name, render group+fmt+draws, blit bucket)\n");
}

static void TestPCTextureDrawFastCounts(id<MTLDevice> device) {
    id<MTLCommandQueue> q = [device newCommandQueue];
    MTLTextureDescriptor* td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:16 height:16 mipmapped:NO];
    td.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    id<MTLTexture> tex = [device newTextureWithDescriptor:td];
    MTLRenderPassDescriptor* rpd = [MTLRenderPassDescriptor renderPassDescriptor];
    rpd.colorAttachments[0].texture = tex;
    rpd.colorAttachments[0].loadAction = MTLLoadActionClear;
    rpd.colorAttachments[0].storeAction = MTLStoreActionStore;

    // Inactive path: counts stay 0
    Check(UFRPCTextureDrawV1::ActivePassCount().load() == 0, "pass count starts 0");
    Check(UFRPCTextureDrawV1::ActiveCommandCount().load() == 0, "cmd count starts 0");
    {
        id<MTLCommandBuffer> cb = [q commandBuffer];
        id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:rpd];
        UFRPCTextureDrawV1::Begin(cb, enc, rpd);
        Check(UFRPCTextureDrawV1::ActivePassCount().load() == 0, "unregistered Begin keeps pass count 0");
        [enc endEncoding];
        UFRPCTextureDrawV1::End(enc);
        UFRPCTextureDrawV1::Commit(cb);
        [cb commit];
        [cb waitUntilCompleted];
    }

    // Active registered path: increments & cleans back to 0 across 2 passes on 1 CB!
    auto rec = UFRPCTextureDrawV1::Register(tex, @"test_tex");
    {
        id<MTLCommandBuffer> cb = [q commandBuffer];
        id<MTLRenderCommandEncoder> enc1 = [cb renderCommandEncoderWithDescriptor:rpd];
        UFRPCTextureDrawV1::Begin(cb, enc1, rpd);
        Check(UFRPCTextureDrawV1::ActivePassCount().load() == 1, "pass count == 1");
        Check(UFRPCTextureDrawV1::ActiveCommandCount().load() == 1, "cmd count == 1");
        [enc1 endEncoding];
        UFRPCTextureDrawV1::End(enc1);
        Check(UFRPCTextureDrawV1::ActivePassCount().load() == 0, "pass count back to 0 after enc1");

        id<MTLRenderCommandEncoder> enc2 = [cb renderCommandEncoderWithDescriptor:rpd];
        UFRPCTextureDrawV1::Begin(cb, enc2, rpd);
        Check(UFRPCTextureDrawV1::ActivePassCount().load() == 1, "pass count == 1 on enc2");
        Check(UFRPCTextureDrawV1::ActiveCommandCount().load() == 1, "cmd count still == 1 on same CB");
        [enc2 endEncoding];
        UFRPCTextureDrawV1::End(enc2);
        UFRPCTextureDrawV1::Commit(cb);
        Check(UFRPCTextureDrawV1::ActiveCommandCount().load() == 0, "cmd count back to 0 after Commit");
        [cb commit];
        [cb waitUntilCompleted];
    }
    UFRPCTextureDrawV1::Unregister(rec);
    std::printf("PASS: UFRPCTextureDrawV1 atomic pass/cmd counts\n");
}

static void TestSnowFastHooksCache(id<MTLDevice> device) {
    UFRCharacterSnowShadow::SetFastHooksEnabled(true);
    id<MTLCommandQueue> q = [device newCommandQueue];
    MTLTextureDescriptor* td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:16 height:16 mipmapped:NO];
    td.usage = MTLTextureUsageRenderTarget;
    id<MTLTexture> tex = [device newTextureWithDescriptor:td];
    MTLRenderPassDescriptor* rpd = [MTLRenderPassDescriptor renderPassDescriptor];
    rpd.colorAttachments[0].texture = tex;
    rpd.colorAttachments[0].loadAction = MTLLoadActionClear;
    rpd.colorAttachments[0].storeAction = MTLStoreActionStore;

    id<MTLCommandBuffer> cb = [q commandBuffer];
    id<MTLRenderCommandEncoder> enc = [cb renderCommandEncoderWithDescriptor:rpd];
    UFRCharacterSnowShadow::BeginEncoder(enc);
    Check(UFRCharacterSnowShadow::Encoder(enc, false) == nullptr, "no state before create");
    auto* st1 = UFRCharacterSnowShadow::Encoder(enc, true);
    Check(st1 != nullptr, "state created");
    Check(UFRCharacterSnowShadow::Encoder(enc, false) == st1, "thread-local cache hits exact state");
    [enc endEncoding];
    UFRCharacterSnowShadow::EndEncoder(enc);
    Check(UFRCharacterSnowShadow::Encoder(enc, false) == nullptr, "EndEncoder clears state and cache");
    [cb commit];
    [cb waitUntilCompleted];
    UFRCharacterSnowShadow::SetFastHooksEnabled(false);
    std::printf("PASS: UFRCharacterSnowShadow fast-hook thread-local encoder cache\n");
}

static void TestOffscreenDecoupledProducerCredit(id<MTLDevice> device) {
    // Verify P0-5A invariant: ReleaseProducerCreditLocked releases producerInFlight on gameCB GPU end
    // while SlotLease keeps slot->busy == true and s->borrowed == 1 until SlotLease is destroyed.
    auto s = std::make_shared<UFROffscreenPresentV1::Detail::State>();
    s->device = device;
    s->product = true;
    s->active = true;
    s->productMaxInFlight = 1;
    s->productInFlightMode = 1;
    auto slot0 = std::make_shared<UFROffscreenPresentV1::Detail::Slot>();
    slot0->busy = true;
    s->slots.push_back(slot0);
    s->borrowed = 1;
    s->producerInFlight = 1;

    auto lease = std::make_shared<UFROffscreenPresentV1::Detail::SlotLease>();
    lease->state = s;
    lease->slot = slot0;
    lease->sourceSerial = 42;
    lease->producerActive = true;

    // 1. ProducerTerminal releases producer credit -> producerInFlight drops to 0,
    //    BUT slot0 stays busy and borrowed stays 1 (texture still pinned for realPresentCB!).
    {
        std::lock_guard<std::mutex> lock(s->mutex);
        Check(UFROffscreenPresentV1::Detail::ReleaseProducerCreditLocked(*s, lease.get()), "first release succeeds");
        Check(!UFROffscreenPresentV1::Detail::ReleaseProducerCreditLocked(*s, lease.get()), "second release is idempotent");
        Check(s->producerInFlight == 0, "producerInFlight drops to 0 on gameCB completion");
        Check(s->borrowed == 1 && slot0->busy, "SlotLease STILL pins texture until realPresentCB finishes");
    }

    // 2. Destroying SlotLease after realPresentCB frees slot0 and decrements borrowed without underflowing producerInFlight.
    lease.reset();
    {
        std::lock_guard<std::mutex> lock(s->mutex);
        Check(s->borrowed == 0 && !slot0->busy, "SlotLease release frees slot0");
        Check(s->producerInFlight == 0, "producerInFlight does not underflow");
    }

    // 3. Safety net: abandoning a lease without ProducerTerminal must release BOTH producerInFlight and borrowed.
    slot0->busy = true;
    s->borrowed = 1;
    s->producerInFlight = 1;
    auto lease2 = std::make_shared<UFROffscreenPresentV1::Detail::SlotLease>();
    lease2->state = s;
    lease2->slot = slot0;
    lease2->producerActive = true;
    lease2.reset();
    {
        std::lock_guard<std::mutex> lock(s->mutex);
        Check(s->borrowed == 0 && s->producerInFlight == 0 && !slot0->busy, "abandoned lease releases both credit and slot");
    }
    std::printf("PASS: UFROffscreenPresent P0-5A decoupled producerInFlight vs SlotLease lifetime\n");
}

int main() {
    @autoreleasepool {
        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        Check(device != nil, "Metal device available");
        TestPipelineTimeline(device);
        TestRTAuditExtensions(device);
        TestPCTextureDrawFastCounts(device);
        TestSnowFastHooksCache(device);
        TestOffscreenDecoupledProducerCredit(device);
        std::printf("ALL TESTS PASSED\n");
    }
    return 0;
}
