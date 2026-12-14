#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <TargetConditionals.h>
#include <mach/mach_time.h>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

// A standalone real-device probe. It never attaches to the game or writes
// into its app/container. Record and replay must run as separate processes.
static double Now() {
    static mach_timebase_info_data_t timebase = [] {
        mach_timebase_info_data_t value; mach_timebase_info(&value); return value;
    }();
    return (double)mach_absolute_time() * timebase.numer / timebase.denom / 1e9;
}
static void Require(bool value, const char* message, NSError* error = nil) {
    if (value) return;
    fprintf(stderr, "FAIL %s: %s\n", message, error.localizedDescription.UTF8String ?: "");
    std::exit(1);
}
static NSString* const Source = @"#include <metal_stdlib>\nusing namespace metal;\n"
    "kernel void ufr_archive_compute(device uint* o [[buffer(0)]],uint i [[thread_position_in_grid]]) {o[i]=i+37;}\n"
    "kernel void ufr_archive_unrecorded(device uint* o [[buffer(0)]],uint i [[thread_position_in_grid]]) {o[i]=i+99;}\n"
    "vertex float4 ufr_archive_vertex(uint i [[vertex_id]]) {const float2 p[3]={float2(-1,-1),float2(3,-1),float2(-1,3)};return float4(p[i],0,1);}\n"
    "fragment float4 ufr_archive_fragment() {return float4(0.25,0.5,0.75,1);}\n";

int main(int argc, const char* argv[]) { @autoreleasepool {
    if (argc == 2 && !strcmp(argv[1], "source")) { fputs(Source.UTF8String, stdout); return 0; }
    Require(argc == 3 || argc == 4, "usage: probe record|replay /tmp/ufr-.../archive.metallib [library.metallib]");
    const bool record = !strcmp(argv[1], "record");
    Require(record || !strcmp(argv[1], "replay"), "known mode");
    NSURL* url = [NSURL fileURLWithPath:@(argv[2])];
    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    Require(device != nil, "actual Metal device");
    NSError* error = nil;
    double started = Now();
    id<MTLLibrary> library = argc == 4 ? [device newLibraryWithURL:[NSURL fileURLWithPath:@(argv[3])] error:&error]
        : [device newLibraryWithSource:Source options:nil error:&error];
    double libraryMs = (Now() - started) * 1000;
    Require(library != nil, "MSL library", error);
    auto render = [MTLRenderPipelineDescriptor new];
    render.vertexFunction = [library newFunctionWithName:@"ufr_archive_vertex"];
    render.fragmentFunction = [library newFunctionWithName:@"ufr_archive_fragment"];
    render.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA8Unorm;
    auto compute = [MTLComputePipelineDescriptor new];
    compute.computeFunction = [library newFunctionWithName:@"ufr_archive_compute"];
    auto archiveDescriptor = [MTLBinaryArchiveDescriptor new];
    if (!record) archiveDescriptor.url = url;
    started = Now();
    id<MTLBinaryArchive> archive = [device newBinaryArchiveWithDescriptor:archiveDescriptor error:&error];
    double archiveOpenMs = (Now() - started) * 1000;
    Require(archive != nil, "create or reload archive", error);
    double archivePopulateMs = 0;
    if (record) {
        started = Now();
        Require([archive addRenderPipelineFunctionsWithDescriptor:render error:&error], "archive render functions", error);
        Require([archive addComputePipelineFunctionsWithDescriptor:compute error:&error], "archive compute function", error);
        archivePopulateMs = (Now() - started) * 1000;
    }
    render.binaryArchives = @[archive]; compute.binaryArchives = @[archive];
    started = Now();
    MTLPipelineOption pipelineOptions = record ? MTLPipelineOptionNone : MTLPipelineOptionFailOnBinaryArchiveMiss;
    NSError* renderError = nil;
    auto renderPSO = [device newRenderPipelineStateWithDescriptor:render
        options:pipelineOptions reflection:nil error:&renderError];
    double renderMs = (Now() - started) * 1000;
    started = Now();
    NSError* computeError = nil;
    auto computePSO = [device newComputePipelineStateWithDescriptor:compute
        options:pipelineOptions reflection:nil error:&computeError];
    double computeMs = (Now() - started) * 1000;
    if (!renderPSO || !computePSO) {
        fprintf(stderr,"strict/render=%d compute=%d\n",renderPSO != nil,computePSO != nil);
        Require(renderPSO != nil, record ? "record render PSO" : "render PSO requires archive hit", renderError);
        Require(computePSO != nil, record ? "record compute PSO" : "compute PSO requires archive hit", computeError);
    }
    if (record) Require([archive serializeToURL:url error:&error], "serialize local GPU archive", error);

    // A different function was deliberately not added. This checks the hit
    // requirement, instead of interpreting a short call as a cache hit.
    auto missing = [MTLComputePipelineDescriptor new];
    missing.computeFunction = [library newFunctionWithName:@"ufr_archive_unrecorded"];
    missing.binaryArchives = @[archive];
    NSError* missingError = nil;
    id<MTLComputePipelineState> missingPSO = [device newComputePipelineStateWithDescriptor:missing
        options:MTLPipelineOptionFailOnBinaryArchiveMiss reflection:nil error:&missingError];
    Require(missingPSO == nil && missingError != nil, "unrecorded pipeline rejected");

    auto td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
        width:4 height:4 mipmapped:NO];
    td.storageMode = MTLStorageModeShared; td.usage = MTLTextureUsageRenderTarget;
    id<MTLTexture> output = [device newTextureWithDescriptor:td];
    id<MTLBuffer> values = [device newBufferWithLength:16 * sizeof(uint32_t) options:MTLResourceStorageModeShared];
    Require(output && values, "GPU output allocations");
    auto queue = [device newCommandQueue]; auto cb = [queue commandBuffer];
    auto pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = output;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    auto re = [cb renderCommandEncoderWithDescriptor:pass];
    [re setRenderPipelineState:renderPSO];
    [re drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3]; [re endEncoding];
    auto ce = [cb computeCommandEncoder]; [ce setComputePipelineState:computePSO];
    [ce setBuffer:values offset:0 atIndex:0];
    [ce dispatchThreads:MTLSizeMake(16,1,1) threadsPerThreadgroup:MTLSizeMake(16,1,1)]; [ce endEncoding];
    [cb commit]; [cb waitUntilCompleted];
    Require(cb.status == MTLCommandBufferStatusCompleted, "actual GPU completion", cb.error);
    uint8_t pixels[64] = {};
    [output getBytes:pixels bytesPerRow:16 fromRegion:MTLRegionMake2D(0,0,4,4) mipmapLevel:0];
    const uint8_t expected[4] = {64,128,191,255};
    for (size_t i=0; i<64; ++i) Require(std::abs((int)pixels[i] - expected[i%4]) <= 1, "render pixel equality");
    for (size_t i=0; i<16; ++i) Require(((uint32_t*)values.contents)[i] == i+37, "compute output equality");
    auto attrs = [NSFileManager.defaultManager attributesOfItemAtPath:url.path error:&error];
    Require(attrs != nil, "persisted archive exists", error);
    NSDictionary* result = @{@"schema":@"ufr.metal-binary-archive-probe.v1", @"mode":@(argv[1]),
        @"macCatalyst":@(TARGET_OS_MACCATALYST != 0),
        @"libraryInput":argc == 4 ? @"precompiled-url" : @"runtime-source",
        @"pid":@(NSProcessInfo.processInfo.processIdentifier), @"device":device.name,
        @"registryID":@(device.registryID), @"os":NSProcessInfo.processInfo.operatingSystemVersionString,
        @"archiveBytes":attrs[NSFileSize], @"libraryMs":@(libraryMs), @"archiveOpenMs":@(archiveOpenMs),
        @"archivePopulateMs":@(archivePopulateMs), @"renderPSOMs":@(renderMs), @"computePSOMs":@(computeMs),
        @"requiredArchiveHit":@(!record), @"unrecordedRejected":@YES, @"unrecordedErrorCode":@(missingError.code),
        @"gpuCompleted":@YES, @"renderPixelsMatched":@YES, @"computeValuesMatched":@YES,
        @"scope":@"Standalone API proof on this GPU, not Endfield integration or a cold-cache benchmark"};
    NSData* json = [NSJSONSerialization dataWithJSONObject:result options:NSJSONWritingSortedKeys error:&error];
    Require(json != nil, "JSON result", error);
    fwrite(json.bytes,1,json.length,stdout); fputc('\n',stdout);
    return 0;
} }
