#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <dispatch/dispatch.h>

#include <cstdarg>
#include <cstdio>
#include <thread>

static void ULog(const char *format, ...)
{
    va_list arguments;
    va_start(arguments, format);
    vfprintf(stdout, format, arguments);
    va_end(arguments);
    fputc('\n', stdout);
}

#include "UFRCharacterSnowShadow.hpp"

static void Check(bool condition, const char *message)
{
    if (!condition) {
        fprintf(stderr, "FAIL character snow shadow: %s\n", message);
        std::exit(1);
    }
}

@interface UFRCharacterSnowEncoderFixtureA : NSObject
- (void)setRenderPipelineState:(id<MTLRenderPipelineState>)pipeline;
- (void)setVertexBuffer:(id<MTLBuffer>)buffer offset:(NSUInteger)offset atIndex:(NSUInteger)index;
- (void)setFragmentTexture:(id<MTLTexture>)texture atIndex:(NSUInteger)index;
- (void)setFragmentSamplerState:(id<MTLSamplerState>)sampler atIndex:(NSUInteger)index;
- (void)setFragmentSamplerState:(id<MTLSamplerState>)sampler
                    lodMinClamp:(float)lodMinClamp
                    lodMaxClamp:(float)lodMaxClamp
                        atIndex:(NSUInteger)index;
@end

@interface UFRCharacterSnowEncoderFixtureAChild : UFRCharacterSnowEncoderFixtureA
@end

@interface UFRCharacterSnowEncoderFixtureB : NSObject
- (void)setRenderPipelineState:(id<MTLRenderPipelineState>)pipeline;
- (void)setVertexBuffer:(id<MTLBuffer>)buffer offset:(NSUInteger)offset atIndex:(NSUInteger)index;
- (void)setFragmentTexture:(id<MTLTexture>)texture atIndex:(NSUInteger)index;
- (void)setFragmentSamplerState:(id<MTLSamplerState>)sampler atIndex:(NSUInteger)index;
- (void)setFragmentSamplerState:(id<MTLSamplerState>)sampler
                    lodMinClamp:(float)lodMinClamp
                    lodMaxClamp:(float)lodMaxClamp
                        atIndex:(NSUInteger)index;
@end

@interface UFRCharacterSnowEncoderFixtureC : NSObject
- (void)setRenderPipelineState:(id<MTLRenderPipelineState>)pipeline;
- (void)setVertexBuffer:(id<MTLBuffer>)buffer offset:(NSUInteger)offset atIndex:(NSUInteger)index;
- (void)setFragmentTexture:(id<MTLTexture>)texture atIndex:(NSUInteger)index;
- (void)setFragmentSamplerState:(id<MTLSamplerState>)sampler atIndex:(NSUInteger)index;
@end

static NSMutableArray *g_encoderAPipelineCalls;
static NSMutableArray *g_encoderATextureCalls;
static NSMutableArray *g_encoderASamplerCalls;
static NSMutableArray *g_encoderALODSamplerCalls;
static NSMutableArray *g_encoderBPipelineCalls;
static NSMutableArray *g_encoderBTextureCalls;
static NSMutableArray *g_encoderBSamplerCalls;
static NSMutableArray *g_encoderBLODSamplerCalls;
static NSMutableArray *g_encoderCPipelineCalls;
static NSMutableArray *g_encoderCTextureCalls;
static NSMutableArray *g_encoderCSamplerCalls;
static bool g_revokePublicationDuringTextureBind = false;

@implementation UFRCharacterSnowEncoderFixtureA
- (void)setRenderPipelineState:(id<MTLRenderPipelineState>)pipeline
{
    [g_encoderAPipelineCalls addObject:pipeline ? (id)pipeline : [NSNull null]];
}
- (void)setVertexBuffer:(id<MTLBuffer>)buffer offset:(NSUInteger)offset atIndex:(NSUInteger)index
{
    (void)buffer; (void)offset; (void)index;
}
- (void)setFragmentTexture:(id<MTLTexture>)texture atIndex:(NSUInteger)index
{
    (void)index;
    [g_encoderATextureCalls addObject:texture ? (id)texture : [NSNull null]];
    if (g_revokePublicationDuringTextureBind)
        UFRCharacterSnowShadow::PublishTexture(nil);
}
- (void)setFragmentSamplerState:(id<MTLSamplerState>)sampler atIndex:(NSUInteger)index
{
    (void)index;
    [g_encoderASamplerCalls addObject:sampler ? (id)sampler : [NSNull null]];
}
- (void)setFragmentSamplerState:(id<MTLSamplerState>)sampler
                    lodMinClamp:(float)lodMinClamp
                    lodMaxClamp:(float)lodMaxClamp
                        atIndex:(NSUInteger)index
{
    (void)index;
    [g_encoderALODSamplerCalls addObject:@{
        @"sampler": sampler ? (id)sampler : [NSNull null],
        @"minClamp": @(lodMinClamp),
        @"maxClamp": @(lodMaxClamp)
    }];
}
@end

@implementation UFRCharacterSnowEncoderFixtureAChild
@end

@implementation UFRCharacterSnowEncoderFixtureB
- (void)setRenderPipelineState:(id<MTLRenderPipelineState>)pipeline
{
    [g_encoderBPipelineCalls addObject:pipeline ? (id)pipeline : [NSNull null]];
}
- (void)setVertexBuffer:(id<MTLBuffer>)buffer offset:(NSUInteger)offset atIndex:(NSUInteger)index
{
    (void)buffer; (void)offset; (void)index;
}
- (void)setFragmentTexture:(id<MTLTexture>)texture atIndex:(NSUInteger)index
{
    (void)index;
    [g_encoderBTextureCalls addObject:texture ? (id)texture : [NSNull null]];
    if (g_revokePublicationDuringTextureBind)
        UFRCharacterSnowShadow::PublishTexture(nil);
}
- (void)setFragmentSamplerState:(id<MTLSamplerState>)sampler atIndex:(NSUInteger)index
{
    (void)index;
    [g_encoderBSamplerCalls addObject:sampler ? (id)sampler : [NSNull null]];
}
- (void)setFragmentSamplerState:(id<MTLSamplerState>)sampler
                    lodMinClamp:(float)lodMinClamp
                    lodMaxClamp:(float)lodMaxClamp
                        atIndex:(NSUInteger)index
{
    (void)index;
    [g_encoderBLODSamplerCalls addObject:@{
        @"sampler": sampler ? (id)sampler : [NSNull null],
        @"minClamp": @(lodMinClamp),
        @"maxClamp": @(lodMaxClamp)
    }];
}
@end

@implementation UFRCharacterSnowEncoderFixtureC
- (void)setRenderPipelineState:(id<MTLRenderPipelineState>)pipeline
{
    [g_encoderCPipelineCalls addObject:pipeline ? (id)pipeline : [NSNull null]];
}
- (void)setVertexBuffer:(id<MTLBuffer>)buffer offset:(NSUInteger)offset atIndex:(NSUInteger)index
{
    (void)buffer; (void)offset; (void)index;
}
- (void)setFragmentTexture:(id<MTLTexture>)texture atIndex:(NSUInteger)index
{
    (void)index;
    [g_encoderCTextureCalls addObject:texture ? (id)texture : [NSNull null]];
}
- (void)setFragmentSamplerState:(id<MTLSamplerState>)sampler atIndex:(NSUInteger)index
{
    (void)index;
    [g_encoderCSamplerCalls addObject:sampler ? (id)sampler : [NSNull null]];
}
@end

static id<MTLTexture> NewTexture(id<MTLDevice> device)
{
    MTLTextureDescriptor *descriptor = [MTLTextureDescriptor
        texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                     width:1
                                    height:1
                                 mipmapped:NO];
    descriptor.usage = MTLTextureUsageShaderRead;
    return [device newTextureWithDescriptor:descriptor];
}

static id<MTLSamplerState> NewSampler(id<MTLDevice> device)
{
    MTLSamplerDescriptor *descriptor = [MTLSamplerDescriptor new];
    descriptor.minFilter = MTLSamplerMinMagFilterNearest;
    descriptor.magFilter = MTLSamplerMinMagFilterNearest;
    return [device newSamplerStateWithDescriptor:descriptor];
}

static void CheckEncoderOriginalIMP(
    Class cls,
    IMP expectedPipeline,
    IMP expectedTexture,
    IMP expectedSampler,
    IMP expectedLODSampler,
    const char *message)
{
    Check(UFRCharacterSnowShadow::EncoderPipelineSetter(cls) == expectedPipeline &&
          UFRCharacterSnowShadow::EncoderSetter(cls, false) == expectedTexture &&
          UFRCharacterSnowShadow::EncoderSetter(cls, true) == expectedSampler &&
          UFRCharacterSnowShadow::EncoderLODSamplerSetter(cls) ==
              expectedLODSampler,
          message);
}

static void CheckPrebindRestore(
    id<MTLTexture> previousTexture,
    id<MTLSamplerState> previousSampler,
    id<MTLTexture> publishedTexture,
    id<MTLSamplerState> publishedSampler,
    NSArray *textureCalls,
    NSArray *samplerCalls,
    const char *message)
{
    Check(textureCalls.count == 2 &&
          textureCalls[0] == publishedTexture &&
          textureCalls[1] == previousTexture &&
          samplerCalls.count == 2 &&
          samplerCalls[0] == publishedSampler &&
          samplerCalls[1] == previousSampler,
          message);
}

static void CheckClampedPrebindRestore(
    id<MTLTexture> previousTexture,
    id<MTLSamplerState> previousSampler,
    float previousLODMinClamp,
    float previousLODMaxClamp,
    id<MTLTexture> publishedTexture,
    id<MTLSamplerState> publishedSampler,
    NSArray *textureCalls,
    NSArray *samplerCalls,
    NSArray *lodSamplerCalls,
    const char *message)
{
    Check(textureCalls.count == 2 &&
          textureCalls[0] == publishedTexture &&
          textureCalls[1] == previousTexture &&
          samplerCalls.count == 1 &&
          samplerCalls[0] == publishedSampler &&
          lodSamplerCalls.count == 1,
          message);
    NSDictionary *call = lodSamplerCalls[0];
    Check(call[@"sampler"] == previousSampler &&
          std::fabs([call[@"minClamp"] floatValue] - previousLODMinClamp) <
              0.0001f &&
          std::fabs([call[@"maxClamp"] floatValue] - previousLODMaxClamp) <
              0.0001f,
          "clamped sampler restore lost its sampler or LOD range");
}

static void CheckPipelineRoundTrip(
    NSArray *calls,
    id<MTLRenderPipelineState> snow,
    id<MTLRenderPipelineState> native,
    const char *message)
{
    Check(calls.count == 2 && calls[0] == snow && calls[1] == native,
          message);
}

static bool HasUsedBinding(
    MTLRenderPipelineReflection *reflection,
    MTLBindingType type,
    NSUInteger index)
{
    for (id<MTLBinding> binding in reflection.fragmentBindings)
        if (binding.used && binding.type == type && binding.index == index)
            return true;
    return false;
}

static id<MTLLibrary> LoadLibrary(id<MTLDevice> device,
                                  NSString *path,
                                  dispatch_data_t *input,
                                  NSError **error)
{
    NSData *data = [NSData dataWithContentsOfFile:path
                                          options:0
                                            error:error];
    if (!data) return nil;
    *input = dispatch_data_create(data.bytes, data.length, nullptr,
                                  DISPATCH_DATA_DESTRUCTOR_DEFAULT);
    return [device newLibraryWithData:*input error:error];
}

static MTLVertexDescriptor *VertexDescriptorForFunction(id<MTLFunction> function)
{
    MTLVertexDescriptor *descriptor = [MTLVertexDescriptor vertexDescriptor];
    NSUInteger offset = 0;
    for (MTLAttribute *attribute in function.stageInputAttributes) {
        MTLVertexFormat format = MTLVertexFormatInvalid;
        NSUInteger bytes = 0;
        switch (attribute.attributeType) {
            case MTLDataTypeFloat: format = MTLVertexFormatFloat; bytes = 4; break;
            case MTLDataTypeFloat2: format = MTLVertexFormatFloat2; bytes = 8; break;
            case MTLDataTypeFloat3: format = MTLVertexFormatFloat3; bytes = 12; break;
            case MTLDataTypeFloat4: format = MTLVertexFormatFloat4; bytes = 16; break;
            case MTLDataTypeUInt4: format = MTLVertexFormatUInt4; bytes = 16; break;
            default: break;
        }
        if (format == MTLVertexFormatInvalid) continue;
        descriptor.attributes[attribute.attributeIndex].format = format;
        descriptor.attributes[attribute.attributeIndex].offset = offset;
        descriptor.attributes[attribute.attributeIndex].bufferIndex = 30;
        offset += bytes;
    }
    offset = (offset + 3) & ~3;
    descriptor.layouts[30].stride = offset;
    descriptor.layouts[30].stepFunction = MTLVertexStepFunctionPerVertex;
    descriptor.layouts[30].stepRate = 1;
    return descriptor;
}

int main(int argc, const char **argv)
{
    @autoreleasepool {
        const char *vertexHash = argc > 1
            ? argv[1] : "5a692a5b545eefcf0358c093771393916f5cca410a7c52ff8ac1636901588cc9";
        const char *fragmentHash = argc > 2
            ? argv[2] : "faf27a5f6aa961d2d0bfa83408e2cab5b7837f3ecd7fd478f432741aab5242e3";
        NSString *directory = argc > 3
            ? @(argv[3]) : @"/tmp/ufr-snow-delivery-20261203/original";

        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        Check(device != nil, "Metal device unavailable");
        Check([device.name isEqualToString:@"Apple M4 Pro"],
              "expected Apple M4 Pro");
        Check(UFRCharacterSnowShadow::Initialize(true), "embedded package rejected");

        NSError *error = nil;
        dispatch_data_t vertexInput = nullptr;
        dispatch_data_t fragmentInput = nullptr;
        id<MTLLibrary> vertexLibrary = LoadLibrary(
            device, [directory stringByAppendingPathComponent:
                [NSString stringWithFormat:@"%s.metallib", vertexHash]],
            &vertexInput, &error);
        Check(vertexLibrary != nil, "cannot load original vertex library");
        id<MTLLibrary> fragmentLibrary = LoadLibrary(
            device, [directory stringByAppendingPathComponent:
                [NSString stringWithFormat:@"%s.metallib", fragmentHash]],
            &fragmentInput, &error);
        Check(fragmentLibrary != nil, "cannot load original fragment library");

        UFRCharacterSnowShadow::LibraryCreated(vertexLibrary, device, vertexInput);
        UFRCharacterSnowShadow::LibraryCreated(fragmentLibrary, device, fragmentInput);
        auto *fragmentRecord =
            static_cast<UFRCharacterSnowShadow::LibraryRecord *>(
                UFRCharacterSnowShadow::Associated(
                    fragmentLibrary,
                    &UFRCharacterSnowShadow::g_libraryKey));
        Check(fragmentRecord != nullptr &&
              fragmentRecord->state ==
                  UFRCharacterSnowShadow::LibraryRecord::State::Idle,
              "fragment library did not expose an idle build record");
        const uint64_t shadowLibrariesBefore =
            UFRCharacterSnowShadow::Count(
                UFRCharacterSnowShadow::ShadowLibraries);
        std::atomic<unsigned> loaderReady{0};
        std::atomic<bool> loaderStart{false};
        __unsafe_unretained id<MTLLibrary> concurrentLibraries[2] = {nil, nil};
        auto loadShadow = [&](unsigned index) {
            @autoreleasepool {
                loaderReady.fetch_add(1, std::memory_order_release);
                while (!loaderStart.load(std::memory_order_acquire))
                    std::this_thread::yield();
                concurrentLibraries[index] =
                    UFRCharacterSnowShadow::ShadowLibrary(*fragmentRecord);
            }
        };
        std::thread firstLoader(loadShadow, 0);
        std::thread secondLoader(loadShadow, 1);
        while (loaderReady.load(std::memory_order_acquire) != 2)
            std::this_thread::yield();
        loaderStart.store(true, std::memory_order_release);
        firstLoader.join();
        secondLoader.join();
        Check(concurrentLibraries[0] != nil &&
              concurrentLibraries[0] == concurrentLibraries[1] &&
              concurrentLibraries[0] == fragmentRecord->shadowLibrary &&
              fragmentRecord->state ==
                  UFRCharacterSnowShadow::LibraryRecord::State::Ready,
              "concurrent first-load callers did not share one fragment library");
        Check(UFRCharacterSnowShadow::Count(
                  UFRCharacterSnowShadow::ShadowLibraries) ==
                  shadowLibrariesBefore + 1,
              "concurrent first-load callers compiled the fragment library twice");
        id<MTLFunction> originalVertex =
            [vertexLibrary newFunctionWithName:@"xlatMtlMain"];
        id<MTLFunction> originalFragment =
            [fragmentLibrary newFunctionWithName:@"xlatMtlMain"];
        Check(originalVertex != nil && originalFragment != nil,
              "original functions unavailable");
        UFRCharacterSnowShadow::FunctionCreated(
            originalVertex, vertexLibrary, @"xlatMtlMain");
        UFRCharacterSnowShadow::FunctionCreated(
            originalFragment, fragmentLibrary, @"xlatMtlMain");
        const uint64_t shadowFunctionsBefore =
            UFRCharacterSnowShadow::Count(
                UFRCharacterSnowShadow::ShadowFunctions);
        UFRCharacterSnowShadow::FunctionCreated(
            originalVertex, vertexLibrary, @"xlatMtlMain");
        UFRCharacterSnowShadow::FunctionCreated(
            originalFragment, fragmentLibrary, @"xlatMtlMain");
        Check(
            UFRCharacterSnowShadow::Count(
                UFRCharacterSnowShadow::ShadowFunctions) ==
                shadowFunctionsBefore &&
            UFRCharacterSnowShadow::Count(
                UFRCharacterSnowShadow::FunctionRecordReuses) >= 2,
            "re-entered function creation replaced or leaked a cached record");

        SEL selector = @selector(newRenderPipelineStateWithDescriptor:error:);
        MTLRenderPipelineDescriptor *original =
            [MTLRenderPipelineDescriptor new];
        original.vertexFunction = originalVertex;
        original.fragmentFunction = originalFragment;
        original.vertexDescriptor = VertexDescriptorForFunction(originalVertex);
        original.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA16Float;
        original.colorAttachments[1].pixelFormat = MTLPixelFormatRGBA16Float;

        MTLRenderPipelineReflection *nativeReflection = nil;
        id<MTLRenderPipelineState> nativePipeline =
            [device newRenderPipelineStateWithDescriptor:original
                                                 options:MTLPipelineOptionBindingInfo
                                              reflection:&nativeReflection
                                                   error:&error];
        Check(nativePipeline != nil, "native fallback PSO did not compile");
        Check(nativeReflection != nil &&
              !HasUsedBinding(
                  nativeReflection, MTLBindingTypeTexture, 16),
              "native fragment unexpectedly consumed the Snow texture binding");
        id paired = UFRCharacterSnowShadow::PreparePipelineDescriptor(
            original, selector);
        Check(paired != nil, "verified pair did not reach patch metadata");
        MTLRenderPipelineDescriptor *pairedDescriptor =
            (MTLRenderPipelineDescriptor *)paired;
        Check(pairedDescriptor.vertexFunction != originalVertex &&
              pairedDescriptor.fragmentFunction != originalFragment,
              "paired descriptor did not replace both functions");
        id<MTLRenderPipelineState> patchPipeline =
            [device newRenderPipelineStateWithDescriptor:pairedDescriptor
                                                   error:&error];
        Check(patchPipeline != nil, "paired PSO did not compile");
        UFRCharacterSnowShadow::PipelineCreated(
            patchPipeline, nativePipeline, paired, selector);
        auto* createdOwner = UFRCharacterSnowShadow::PairRecordOwner(nativePipeline);
        auto* createdPair = createdOwner ? createdOwner->record : nullptr;
        Check(createdPair && createdPair->snowPipeline == patchPipeline &&
              createdPair->nativePipeline == nativePipeline &&
              !UFRCharacterSnowShadow::PairRecordOwner(patchPipeline),
              "native/snow PSO ownership did not use native-only pair association");
        createdOwner = nil;

        NSError *unregisteredError = nil;
        id<MTLLibrary> unregisteredLibrary = [device
            newLibraryWithSource:
                @"#include <metal_stdlib>\n"
                 "using namespace metal;\n"
                 "vertex float4 ufr_test_vertex(uint vertexId [[vertex_id]]) {\n"
                 "    return float4(float(vertexId), 0.0, 0.0, 1.0);\n"
                 "}\n"
                 "fragment float4 ufr_test_fragment() { return float4(1.0); }\n"
            options:nil
            error:&unregisteredError];
        Check(unregisteredLibrary != nil, "cannot compile unregistered control library");
        id<MTLFunction> unregisteredVertex =
            [unregisteredLibrary newFunctionWithName:@"ufr_test_vertex"];
        id<MTLFunction> unregisteredFragment =
            [unregisteredLibrary newFunctionWithName:@"ufr_test_fragment"];
        Check(unregisteredVertex != nil && unregisteredFragment != nil,
              "control functions unavailable");

        MTLRenderPipelineDescriptor *oneSided =
            [MTLRenderPipelineDescriptor new];
        oneSided.vertexFunction = originalVertex;
        oneSided.fragmentFunction = unregisteredFragment;
        Check(UFRCharacterSnowShadow::PreparePipelineDescriptor(
                  oneSided, selector) == nil,
              "one-sided pair was not rejected");

        MTLRenderPipelineDescriptor *nonTarget =
            [MTLRenderPipelineDescriptor new];
        nonTarget.vertexFunction = unregisteredVertex;
        nonTarget.fragmentFunction = unregisteredFragment;
        Check(UFRCharacterSnowShadow::PreparePipelineDescriptor(
                  nonTarget, selector) == nil,
              "non-target pair was not rejected");

        SEL pipelineSelector = @selector(setRenderPipelineState:);
        SEL vertexBufferSelector = @selector(setVertexBuffer:offset:atIndex:);
        SEL textureSelector = @selector(setFragmentTexture:atIndex:);
        SEL samplerSelector = @selector(setFragmentSamplerState:atIndex:);
        SEL lodSamplerSelector = @selector(
            setFragmentSamplerState:lodMinClamp:lodMaxClamp:atIndex:);
        SEL batchLODSamplerSelector = @selector(
            setFragmentSamplerStates:lodMinClamps:lodMaxClamps:withRange:);
        Check(batchLODSamplerSelector != nullptr &&
              !std::strcmp(
                  sel_getName(batchLODSamplerSelector),
                  UFRCharacterSnowShadow::FragmentSamplerStatesLODSelector),
              "shared batch LOD selector does not match the Metal SDK");
        Class fixtureA = [UFRCharacterSnowEncoderFixtureA class];
        Class fixtureAChild = [UFRCharacterSnowEncoderFixtureAChild class];
        Class fixtureB = [UFRCharacterSnowEncoderFixtureB class];
        Class fixtureC = [UFRCharacterSnowEncoderFixtureC class];
        IMP fixtureAPipeline =
            class_getMethodImplementation(fixtureA, pipelineSelector);
        IMP fixtureATexture =
            class_getMethodImplementation(fixtureA, textureSelector);
        IMP fixtureASampler =
            class_getMethodImplementation(fixtureA, samplerSelector);
        IMP fixtureALODSampler =
            class_getMethodImplementation(fixtureA, lodSamplerSelector);
        IMP fixtureBPipeline =
            class_getMethodImplementation(fixtureB, pipelineSelector);
        IMP fixtureBTexture =
            class_getMethodImplementation(fixtureB, textureSelector);
        IMP fixtureBSampler =
            class_getMethodImplementation(fixtureB, samplerSelector);
        IMP fixtureBLODSampler =
            class_getMethodImplementation(fixtureB, lodSamplerSelector);

        UFRCharacterSnowShadow::SetEncoderPipelineSetter(
            fixtureA, fixtureAPipeline);
        UFRCharacterSnowShadow::SetEncoderVertexBufferSetter(
            fixtureA, class_getMethodImplementation(fixtureA, vertexBufferSelector));
        UFRCharacterSnowShadow::SetEncoderSetter(
            fixtureA, false, fixtureATexture);
        UFRCharacterSnowShadow::SetEncoderSetter(
            fixtureA, true, fixtureASampler);
        UFRCharacterSnowShadow::SetEncoderLODSamplerSetter(
            fixtureA, fixtureALODSampler);
        UFRCharacterSnowShadow::SetEncoderPipelineSetter(
            fixtureAChild,
            class_getMethodImplementation(fixtureAChild, pipelineSelector));
        UFRCharacterSnowShadow::SetEncoderVertexBufferSetter(
            fixtureAChild,
            class_getMethodImplementation(fixtureAChild, vertexBufferSelector));
        UFRCharacterSnowShadow::SetEncoderSetter(
            fixtureAChild, false,
            class_getMethodImplementation(fixtureAChild, textureSelector));
        UFRCharacterSnowShadow::SetEncoderSetter(
            fixtureAChild, true,
            class_getMethodImplementation(fixtureAChild, samplerSelector));
        UFRCharacterSnowShadow::SetEncoderLODSamplerSetter(
            fixtureAChild,
            class_getMethodImplementation(fixtureAChild, lodSamplerSelector));
        UFRCharacterSnowShadow::SetEncoderPipelineSetter(
            fixtureB, fixtureBPipeline);
        UFRCharacterSnowShadow::SetEncoderVertexBufferSetter(
            fixtureB, class_getMethodImplementation(fixtureB, vertexBufferSelector));
        UFRCharacterSnowShadow::SetEncoderSetter(
            fixtureB, false, fixtureBTexture);
        UFRCharacterSnowShadow::SetEncoderSetter(
            fixtureB, true, fixtureBSampler);
        UFRCharacterSnowShadow::SetEncoderLODSamplerSetter(
            fixtureB, fixtureBLODSampler);
        UFRCharacterSnowShadow::SetEncoderPipelineSetter(
            fixtureC,
            class_getMethodImplementation(fixtureC, pipelineSelector));
        UFRCharacterSnowShadow::SetEncoderVertexBufferSetter(
            fixtureC,
            class_getMethodImplementation(fixtureC, vertexBufferSelector));
        UFRCharacterSnowShadow::SetEncoderSetter(
            fixtureC, false,
            class_getMethodImplementation(fixtureC, textureSelector));
        UFRCharacterSnowShadow::SetEncoderSetter(
            fixtureC, true,
            class_getMethodImplementation(fixtureC, samplerSelector));
        CheckEncoderOriginalIMP(
            fixtureA, fixtureAPipeline, fixtureATexture,
            fixtureASampler, fixtureALODSampler,
            "fixture A lost its original IMP after concrete class registration");
        CheckEncoderOriginalIMP(
            fixtureAChild, fixtureAPipeline, fixtureATexture,
            fixtureASampler,
            fixtureALODSampler,
            "inherited concrete class registration did not retain parent IMPs");
        CheckEncoderOriginalIMP(
            fixtureB, fixtureBPipeline, fixtureBTexture,
            fixtureBSampler, fixtureBLODSampler,
            "fixture B did not retain its own original IMP");
        Check(fixtureAPipeline != fixtureBPipeline &&
              fixtureATexture != fixtureBTexture &&
              fixtureASampler != fixtureBSampler &&
              fixtureALODSampler != fixtureBLODSampler,
              "fixture classes did not provide distinct original IMPs");
        Check(UFRCharacterSnowShadow::EncoderLODSamplerSetter(fixtureC) ==
              nullptr,
              "fixture C unexpectedly retained a LOD sampler original IMP");

        id<MTLTexture> previousTextureA = NewTexture(device);
        id<MTLTexture> previousTextureB = NewTexture(device);
        id<MTLTexture> previousTextureC = NewTexture(device);
        id<MTLTexture> publishedTexture = NewTexture(device);
        id<MTLSamplerState> previousSamplerA = NewSampler(device);
        id<MTLSamplerState> previousSamplerB = NewSampler(device);
        id<MTLSamplerState> previousSamplerC = NewSampler(device);
        id<MTLSamplerState> publishedSampler = nil;
        Check(previousTextureA && previousTextureB && previousTextureC &&
              publishedTexture && previousSamplerA && previousSamplerB &&
              previousSamplerC,
              "cannot allocate prebind/restore fixture resources");
        Check(UFRCharacterSnowShadow::PublishTexture(publishedTexture),
              "valid Metal texture/sampler publication failed");
        Check(!UFRCharacterSnowShadow::PublishTexture(nil),
              "publication clear unexpectedly succeeded");
        NSDictionary *clearedStatus = UFRCharacterSnowShadow::Status();
        Check(![clearedStatus[@"publicationReady"] boolValue],
              "cleared publication left stale texture/sampler readiness");
        Check(UFRCharacterSnowShadow::PublishTexture(publishedTexture),
              "republication after clear failed");
        publishedSampler = UFRCharacterSnowShadow::Current().sampler;
        Check(publishedSampler != nil,
              "published snow sampler was not created");

        NSUInteger unrelatedTextureSlot = NSUIntegerMax;
        const UFRCharacterSnowShadow::EncoderState emptyEncoder;
        Check(emptyEncoder.textures.size() == 0 &&
              emptyEncoder.samplers.size() == 0 &&
              emptyEncoder.textures.capacity() == 0 &&
              emptyEncoder.samplers.capacity() == 0,
              "idle encoder allocated full fragment binding tables");
        for (NSUInteger slot = 0;
             slot < UFRCharacterSnowShadow::TextureSlotCount;
             ++slot) {
            if (!UFRCharacterSnowShadow::SnowTextureSlot(slot)) {
                unrelatedTextureSlot = slot;
                break;
            }
        }
        Check(unrelatedTextureSlot != NSUIntegerMax,
              "cannot find a non-snow fragment texture slot");
        UFRCharacterSnowEncoderFixtureA *unrelatedEncoder =
            [UFRCharacterSnowEncoderFixtureA new];
        UFRCharacterSnowShadow::FragmentTextureBound(
            unrelatedEncoder, previousTextureA, unrelatedTextureSlot);
        Check(UFRCharacterSnowShadow::Encoder(unrelatedEncoder, false) ==
              nullptr,
              "unrelated fragment texture slot allocated snow encoder state");

        const UFRCharacterSnowShadow::Entry &entry =
            *createdPair->fragment->library->entry;
        Check(entry.texture != UFRCharacterSnowShadow::NoBinding &&
              entry.sampler != UFRCharacterSnowShadow::NoBinding,
              "cannot select a fragment snow texture/sampler slot");

        UFRCharacterSnowEncoderFixtureA *encoderA =
            [UFRCharacterSnowEncoderFixtureA new];
        UFRCharacterSnowShadow::FragmentTextureBound(
            encoderA, previousTextureA, entry.texture);
        const id<MTLSamplerState> samplerValuesA[] = {previousSamplerA};
        const float lodMinClampsA[] = {-2.5f};
        const float lodMaxClampsA[] = {6.75f};
        UFRCharacterSnowShadow::FragmentSamplersLODBound(
            encoderA, samplerValuesA, lodMinClampsA, lodMaxClampsA,
            NSMakeRange(entry.sampler, 1));
        UFRCharacterSnowShadow::EncoderState *stateA =
            UFRCharacterSnowShadow::Encoder(encoderA, false);
        const auto *samplerA = stateA
            ? stateA->samplers.Find(entry.sampler) : nullptr;
        Check(stateA != nullptr && stateA->pair == nullptr &&
              stateA->textures.size() == 1 && stateA->samplers.size() == 1 &&
              samplerA && samplerA->bound && samplerA->lodClamped &&
              samplerA->lodMinClamp == -2.5f &&
              samplerA->lodMaxClamp == 6.75f,
              "first pre-pipeline binding did not create encoder state");
        id<MTLBuffer> dummyVertexBuffer =
            [device newBufferWithLength:256 options:MTLResourceStorageModeShared];
        Check(dummyVertexBuffer != nil, "cannot allocate fixture vertex buffer");
        UFRCharacterSnowShadow::VertexBufferBound(
            encoderA, dummyVertexBuffer, 0, 30);
        UFRCharacterSnowShadow::PipelineBound(encoderA, nativePipeline);
        Check(stateA->pair == createdPair &&
              stateA->pairOwner != nil &&
              stateA->requestedNativePipeline == nativePipeline &&
              stateA->boundPipeline == nativePipeline,
              "encoder did not strongly retain the requested native PSO/owner");

        UFRCharacterSnowEncoderFixtureB *encoderB =
            [UFRCharacterSnowEncoderFixtureB new];
        UFRCharacterSnowShadow::FragmentTextureBound(
            encoderB, previousTextureB, entry.texture);
        UFRCharacterSnowShadow::FragmentSamplerBound(
            encoderB, previousSamplerB, entry.sampler);
        UFRCharacterSnowShadow::VertexBufferBound(
            encoderB, dummyVertexBuffer, 0, 30);
        UFRCharacterSnowShadow::PipelineBound(encoderB, nativePipeline);

        UFRCharacterSnowEncoderFixtureC *encoderC =
            [UFRCharacterSnowEncoderFixtureC new];
        UFRCharacterSnowShadow::FragmentTextureBound(
            encoderC, previousTextureC, entry.texture);
        const id<MTLSamplerState> samplerValuesC[] = {previousSamplerC};
        const float lodMinClampsC[] = {-4.0f};
        const float lodMaxClampsC[] = {9.5f};
        UFRCharacterSnowShadow::FragmentSamplersLODBound(
            encoderC, samplerValuesC, lodMinClampsC, lodMaxClampsC,
            NSMakeRange(entry.sampler, 1));
        UFRCharacterSnowShadow::VertexBufferBound(
            encoderC, dummyVertexBuffer, 0, 30);
        UFRCharacterSnowShadow::PipelineBound(encoderC, nativePipeline);

        g_encoderAPipelineCalls = [NSMutableArray array];
        g_encoderATextureCalls = [NSMutableArray array];
        g_encoderASamplerCalls = [NSMutableArray array];
        g_encoderALODSamplerCalls = [NSMutableArray array];
        g_encoderBPipelineCalls = [NSMutableArray array];
        g_encoderBTextureCalls = [NSMutableArray array];
        g_encoderBSamplerCalls = [NSMutableArray array];
        g_encoderBLODSamplerCalls = [NSMutableArray array];
        g_encoderCPipelineCalls = [NSMutableArray array];
        g_encoderCTextureCalls = [NSMutableArray array];
        g_encoderCSamplerCalls = [NSMutableArray array];
        Check(!UFRCharacterSnowShadow::PublishTexture(nil),
              "publication clear unexpectedly succeeded");
        {
            UFRCharacterSnowShadow::DrawScope scope(encoderA);
        }
        Check(g_encoderATextureCalls.count == 0 &&
              g_encoderASamplerCalls.count == 0 &&
              g_encoderALODSamplerCalls.count == 0 &&
              g_encoderAPipelineCalls.count == 0,
              "draw overrode bindings without texture/sampler publication");
        Check(UFRCharacterSnowShadow::PublishTexture(publishedTexture),
              "publication restore before draw failed");
        publishedSampler = UFRCharacterSnowShadow::Current().sampler;
        {
            UFRCharacterSnowShadow::DrawScope scope(encoderA);
        }
        CheckClampedPrebindRestore(
            previousTextureA, previousSamplerA,
            -2.5f, 6.75f,
            publishedTexture, publishedSampler,
            g_encoderATextureCalls, g_encoderASamplerCalls,
            g_encoderALODSamplerCalls,
            "fixture A did not restore the prebound clamped sampler");
        CheckPipelineRoundTrip(
            g_encoderAPipelineCalls, patchPipeline, nativePipeline,
            "fixture A did not restore the requested native PSO after draw");
        {
            UFRCharacterSnowShadow::DrawScope scope(encoderB);
        }
        CheckPrebindRestore(
            previousTextureB, previousSamplerB,
            publishedTexture, publishedSampler,
            g_encoderBTextureCalls, g_encoderBSamplerCalls,
            "fixture B did not use its own original IMPs");
        Check(g_encoderBLODSamplerCalls.count == 0,
              "ordinary sampler restore incorrectly used the LOD setter");
        CheckPipelineRoundTrip(
            g_encoderBPipelineCalls, patchPipeline, nativePipeline,
            "fixture B did not restore the requested native PSO after draw");

        g_encoderBPipelineCalls = [NSMutableArray array];
        g_encoderBTextureCalls = [NSMutableArray array];
        g_encoderBSamplerCalls = [NSMutableArray array];
        g_revokePublicationDuringTextureBind = true;
        {
            UFRCharacterSnowShadow::DrawScope scope(encoderB);
        }
        g_revokePublicationDuringTextureBind = false;
        Check(g_encoderBTextureCalls.count == 2 &&
              g_encoderBTextureCalls[0] == publishedTexture &&
              g_encoderBTextureCalls[1] == previousTextureB &&
              g_encoderBSamplerCalls.count == 2 &&
              g_encoderBSamplerCalls[0] == publishedSampler &&
              g_encoderBSamplerCalls[1] == previousSamplerB,
              "publication revocation during binding skipped or duplicated slot recovery");
        CheckPipelineRoundTrip(
            g_encoderBPipelineCalls, patchPipeline, nativePipeline,
            "publication revocation during binding did not restore native PSO");
        NSDictionary *revokedStatus = UFRCharacterSnowShadow::Status();
        Check(![revokedStatus[@"publicationReady"] boolValue],
              "texture setter did not invalidate the captured publication");
        Check(UFRCharacterSnowShadow::PublishTexture(publishedTexture),
              "publication recovery after revoked binding failed");
        publishedSampler = UFRCharacterSnowShadow::Current().sampler;
        {
            UFRCharacterSnowShadow::DrawScope scope(encoderC);
        }
        UFRCharacterSnowShadow::EncoderState *stateC =
            UFRCharacterSnowShadow::Encoder(encoderC, false);
        const auto *samplerC = stateC
            ? stateC->samplers.Find(entry.sampler) : nullptr;
        Check(stateC != nullptr && g_encoderCTextureCalls.count == 0 &&
              g_encoderCSamplerCalls.count == 0 &&
              samplerC && samplerC->bound && samplerC->lodClamped &&
              samplerC->lodMinClamp == -4.0f &&
              samplerC->lodMaxClamp == 9.5f &&
              g_encoderCPipelineCalls.count == 0 &&
              stateC->boundPipeline == nativePipeline,
              "missing LOD setter overwrote or cleared the old sampler state");

        UFRCharacterSnowEncoderFixtureC *unobservedEncoderC =
            [UFRCharacterSnowEncoderFixtureC new];
        UFRCharacterSnowShadow::VertexBufferBound(
            unobservedEncoderC, dummyVertexBuffer, 0, 30);
        UFRCharacterSnowShadow::PipelineBound(
            unobservedEncoderC, nativePipeline);
        g_encoderCPipelineCalls = [NSMutableArray array];
        g_encoderCTextureCalls = [NSMutableArray array];
        g_encoderCSamplerCalls = [NSMutableArray array];
        {
            UFRCharacterSnowShadow::DrawScope scope(unobservedEncoderC);
        }
        Check(g_encoderCTextureCalls.count == 2 &&
              g_encoderCTextureCalls[0] == publishedTexture &&
              g_encoderCTextureCalls[1] == [NSNull null] &&
              g_encoderCSamplerCalls.count == 2 &&
              g_encoderCSamplerCalls[0] == publishedSampler &&
              g_encoderCSamplerCalls[1] == [NSNull null],
              "unobserved Snow texture/sampler slots were not restored to Metal nil");
        CheckPipelineRoundTrip(
            g_encoderCPipelineCalls, patchPipeline, nativePipeline,
            "unobserved binding recovery did not restore native PSO");

        static char unrelatedAssociationKey;
        id unrelated = [NSObject new];
        objc_setAssociatedObject(
            encoderA, &unrelatedAssociationKey, unrelated,
            OBJC_ASSOCIATION_RETAIN_NONATOMIC);
        UFRCharacterSnowShadow::EndEncoder(encoderA);
        Check(UFRCharacterSnowShadow::Encoder(encoderA, false) == nullptr,
              "endEncoding did not clear the snow encoder association");
        Check(objc_getAssociatedObject(encoderA, &unrelatedAssociationKey) ==
              unrelated,
              "endEncoding cleared an unrelated encoder association");
        UFRCharacterSnowShadow::FragmentTextureBound(
            encoderA, previousTextureA, entry.texture);
        UFRCharacterSnowShadow::FragmentSamplerLODBound(
            encoderA, previousSamplerA, -3.25f, 8.5f, entry.sampler);
        stateA = UFRCharacterSnowShadow::Encoder(encoderA, false);
        const auto *restartedTextureA = stateA
            ? stateA->textures.Find(entry.texture) : nullptr;
        const auto *restartedSamplerA = stateA
            ? stateA->samplers.Find(entry.sampler) : nullptr;
        Check(stateA != nullptr && stateA->pair == nullptr &&
              stateA->textures.size() == 1 && stateA->samplers.size() == 1 &&
              restartedTextureA && restartedTextureA->bound &&
              restartedSamplerA && restartedSamplerA->bound &&
              restartedSamplerA->lodClamped &&
              restartedSamplerA->lodMinClamp == -3.25f &&
              restartedSamplerA->lodMaxClamp == 8.5f,
              "encoder state did not restart cleanly after endEncoding");
        UFRCharacterSnowShadow::EndEncoder(encoderA);
        objc_setAssociatedObject(
            encoderA, &unrelatedAssociationKey, nil, OBJC_ASSOCIATION_ASSIGN);

        NSError *fallbackError =
            [NSError errorWithDomain:@"UFRCharacterSnowShadowTests"
                                code:73
                            userInfo:@{NSLocalizedDescriptionKey:
                                @"synthetic compile failure"}];
        const uint64_t pairReleasesBefore =
            UFRCharacterSnowShadow::Count(
                UFRCharacterSnowShadow::PairRecordReleases);
        @autoreleasepool {
            id fallbackCandidate =
                UFRCharacterSnowShadow::PreparePipelineDescriptor(original, selector);
            Check(fallbackCandidate && UFRCharacterSnowShadow::PairRecordOwner(fallbackCandidate),
                  "fallback candidate did not own pair metadata");
            UFRCharacterSnowShadow::PipelineFallback(
                fallbackCandidate, selector, fallbackError);
            Check(!UFRCharacterSnowShadow::PairRecordOwner(fallbackCandidate),
                  "fallback left metadata attached to the descriptor");
        }
        Check(UFRCharacterSnowShadow::Count(
                  UFRCharacterSnowShadow::PairRecordReleases) >
                  pairReleasesBefore,
              "failed pair metadata survived the autorelease pool");
        NSDictionary *status = UFRCharacterSnowShadow::Status();
        Check([status[@"counters"][@"pairCompileFailures"] unsignedLongLongValue] >= 1,
              "fallback compile failure counter was not updated");
        NSString *event = status[@"lastPipelineEvent"];
        Check([event containsString:@"pipeline fallback reason=shadow-compile-failed"] &&
              [event containsString:@"selector=newRenderPipelineStateWithDescriptor:error:"] &&
              [event containsString:@"errorDomain=UFRCharacterSnowShadowTests"] &&
              [event containsString:@"errorCode=73"],
              "fallback diagnostics omitted selector or NSError evidence");

        printf("PASS character snow shadow: pair %s:%s, "
               "multi/inherited-class texture/sampler/LOD IMPs, "
               "ordinary/clamped prebind restore/lifecycle, one-sided/non-target "
               "rejection, compact binding tables, record cleanup, "
               "native-only PSO association, native-cache Snow promotion, "
               "single-snapshot binding, nil slot recovery, "
               "same-draw/native revocation restore, concurrent library reuse, "
               "unsafe-pipeline fallback, "
               "fallback diagnostics complete\n",
               vertexHash, fragmentHash);
    }
    return 0;
}
