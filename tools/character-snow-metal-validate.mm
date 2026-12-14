// Offline Endfield CharacterNPR paired-shader PSO validator.
// Usage:
//   xcrun clang++ -std=c++17 -fobjc-arc -fblocks \
//     -framework Foundation -framework Metal \
//     tools/character-snow-metal-validate.mm \
//     -o /tmp/ufr-snow-validation-validate
//   /tmp/ufr-snow-validation-validate variants.tsv
//
// The TSV header is:
//   signature  original_vertex_mtlb  patched_fragment_mtlb
//   expected_texture_slot  expected_sampler_slot
//
// A sampler slot of 65535 means the fragment must use only static samplers.
// Metal does not expose fragment color-output arity through public reflection.
// Both the normal two-target opaque configuration and a two-target WBOIT
// configuration are therefore compiled and submitted explicitly on the GPU.

#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <dispatch/dispatch.h>

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>

static constexpr NSUInteger UFRVertexBufferIndex = 30;
static constexpr NSUInteger UFRStaticSamplerSlot = 65535;
static NSArray<NSString *> *UFRFunctionNames(MTLFunctionType stage)
{
    NSString *patched = stage == MTLFunctionTypeVertex
        ? @"ufr_snow_vertex" : @"ufr_snow_fragment";
    return @[patched, @"xlatMtlMain"];
}

static NSString *OneLine(NSString *value)
{
    if (!value) return @"";
    NSString *result = [value stringByReplacingOccurrencesOfString:@"\r" withString:@" "];
    result = [result stringByReplacingOccurrencesOfString:@"\n" withString:@" "];
    return [result stringByReplacingOccurrencesOfString:@"\t" withString:@" "];
}

static NSString *ErrorText(NSError *error)
{
    if (!error) return @"";
    NSString *domain = error.domain ?: @"";
    return [NSString stringWithFormat:@"%@ (domain=%@ code=%ld)",
            OneLine(error.localizedDescription ?: @"unknown Metal error"),
            domain,
            (long)error.code];
}

static NSUInteger RoundUp(NSUInteger value, NSUInteger alignment)
{
    if (alignment <= 1) return value;
    return ((value + alignment - 1) / alignment) * alignment;
}

static void PrintError(NSUInteger line, NSString *signature, NSString *kind, NSString *message)
{
    fprintf(stderr, "FAIL line=%lu severity=error signature=%s kind=%s message=%s\n",
            (unsigned long)line,
            OneLine(signature).UTF8String,
            OneLine(kind).UTF8String,
            OneLine(message).UTF8String);
}

static void PrintWarning(NSUInteger line, NSString *signature, NSString *kind, NSString *message)
{
    fprintf(stderr, "WARN line=%lu severity=warning signature=%s kind=%s message=%s\n",
            (unsigned long)line,
            OneLine(signature).UTF8String,
            OneLine(kind).UTF8String,
            OneLine(message).UTF8String);
}

static NSString *JoinIndexSet(NSIndexSet *indexes)
{
    if (indexes.count == 0) return @"none";
    NSMutableArray<NSString *> *values = [NSMutableArray array];
    [indexes enumerateIndexesUsingBlock:^(NSUInteger index, BOOL *stop) {
        (void)stop;
        [values addObject:[NSString stringWithFormat:@"%lu", (unsigned long)index]];
    }];
    return [values componentsJoinedByString:@","];
}

static NSString *DataTypeName(MTLDataType type)
{
    switch (type) {
        case MTLDataTypeFloat: return @"float";
        case MTLDataTypeFloat2: return @"float2";
        case MTLDataTypeFloat3: return @"float3";
        case MTLDataTypeFloat4: return @"float4";
        case MTLDataTypeHalf: return @"half";
        case MTLDataTypeHalf2: return @"half2";
        case MTLDataTypeHalf3: return @"half3";
        case MTLDataTypeHalf4: return @"half4";
        case MTLDataTypeInt: return @"int";
        case MTLDataTypeInt2: return @"int2";
        case MTLDataTypeInt3: return @"int3";
        case MTLDataTypeInt4: return @"int4";
        case MTLDataTypeUInt: return @"uint";
        case MTLDataTypeUInt2: return @"uint2";
        case MTLDataTypeUInt3: return @"uint3";
        case MTLDataTypeUInt4: return @"uint4";
        case MTLDataTypeShort: return @"short";
        case MTLDataTypeShort2: return @"short2";
        case MTLDataTypeShort3: return @"short3";
        case MTLDataTypeShort4: return @"short4";
        case MTLDataTypeUShort: return @"ushort";
        case MTLDataTypeUShort2: return @"ushort2";
        case MTLDataTypeUShort3: return @"ushort3";
        case MTLDataTypeUShort4: return @"ushort4";
        case MTLDataTypeChar: return @"char";
        case MTLDataTypeChar2: return @"char2";
        case MTLDataTypeChar3: return @"char3";
        case MTLDataTypeChar4: return @"char4";
        case MTLDataTypeUChar: return @"uchar";
        case MTLDataTypeUChar2: return @"uchar2";
        case MTLDataTypeUChar3: return @"uchar3";
        case MTLDataTypeUChar4: return @"uchar4";
        case MTLDataTypeBool: return @"bool";
        case MTLDataTypeBool2: return @"bool2";
        case MTLDataTypeBool3: return @"bool3";
        case MTLDataTypeBool4: return @"bool4";
        default:
            return [NSString stringWithFormat:@"MTLDataType(%lu)", (unsigned long)type];
    }
}

typedef struct {
    MTLVertexFormat format;
    NSUInteger bytes;
    NSUInteger alignment;
} UFRVertexFormatInfo;

static UFRVertexFormatInfo VertexFormatForDataType(MTLDataType type)
{
    switch (type) {
        case MTLDataTypeFloat: return {MTLVertexFormatFloat, 4, 4};
        case MTLDataTypeFloat2: return {MTLVertexFormatFloat2, 8, 4};
        case MTLDataTypeFloat3: return {MTLVertexFormatFloat3, 12, 4};
        case MTLDataTypeFloat4: return {MTLVertexFormatFloat4, 16, 4};
        case MTLDataTypeHalf: return {MTLVertexFormatHalf, 2, 2};
        case MTLDataTypeHalf2: return {MTLVertexFormatHalf2, 4, 2};
        case MTLDataTypeHalf3: return {MTLVertexFormatHalf3, 6, 2};
        case MTLDataTypeHalf4: return {MTLVertexFormatHalf4, 8, 2};
        case MTLDataTypeInt: return {MTLVertexFormatInt, 4, 4};
        case MTLDataTypeInt2: return {MTLVertexFormatInt2, 8, 4};
        case MTLDataTypeInt3: return {MTLVertexFormatInt3, 12, 4};
        case MTLDataTypeInt4: return {MTLVertexFormatInt4, 16, 4};
        case MTLDataTypeUInt: return {MTLVertexFormatUInt, 4, 4};
        case MTLDataTypeUInt2: return {MTLVertexFormatUInt2, 8, 4};
        case MTLDataTypeUInt3: return {MTLVertexFormatUInt3, 12, 4};
        case MTLDataTypeUInt4: return {MTLVertexFormatUInt4, 16, 4};
        case MTLDataTypeShort: return {MTLVertexFormatShort, 2, 2};
        case MTLDataTypeShort2: return {MTLVertexFormatShort2, 4, 2};
        case MTLDataTypeShort3: return {MTLVertexFormatShort3, 6, 2};
        case MTLDataTypeShort4: return {MTLVertexFormatShort4, 8, 2};
        case MTLDataTypeUShort: return {MTLVertexFormatUShort, 2, 2};
        case MTLDataTypeUShort2: return {MTLVertexFormatUShort2, 4, 2};
        case MTLDataTypeUShort3: return {MTLVertexFormatUShort3, 6, 2};
        case MTLDataTypeUShort4: return {MTLVertexFormatUShort4, 8, 2};
        case MTLDataTypeChar: return {MTLVertexFormatChar, 1, 1};
        case MTLDataTypeChar2: return {MTLVertexFormatChar2, 2, 1};
        case MTLDataTypeChar3: return {MTLVertexFormatChar3, 3, 1};
        case MTLDataTypeChar4: return {MTLVertexFormatChar4, 4, 1};
        case MTLDataTypeUChar: return {MTLVertexFormatUChar, 1, 1};
        case MTLDataTypeUChar2: return {MTLVertexFormatUChar2, 2, 1};
        case MTLDataTypeUChar3: return {MTLVertexFormatUChar3, 3, 1};
        case MTLDataTypeUChar4: return {MTLVertexFormatUChar4, 4, 1};
        default: return {MTLVertexFormatInvalid, 0, 0};
    }
}

@interface UFRValidationRow : NSObject
@property(nonatomic) NSUInteger line;
@property(nonatomic, copy) NSString *signature;
@property(nonatomic, copy) NSString *vertexPath;
@property(nonatomic, copy) NSString *fragmentPath;
@property(nonatomic) NSUInteger expectedTextureSlot;
@property(nonatomic) NSUInteger expectedSamplerSlot;
@end

@implementation UFRValidationRow
@end

@interface UFRFunctionSource : NSObject
@property(nonatomic, strong) id<MTLLibrary> library;
@property(nonatomic, copy) NSString *error;
@property(nonatomic) NSUInteger byteCount;
@end

@implementation UFRFunctionSource
@end

@interface UFRFunctionResolver : NSObject
@property(nonatomic, strong) id<MTLDevice> device;
@property(nonatomic, strong) NSMutableDictionary<NSString *, UFRFunctionSource *> *sources;
@property(nonatomic, strong) NSMutableDictionary<NSString *, id<MTLFunction>> *functions;
@end

@implementation UFRFunctionResolver

- (instancetype)initWithDevice:(id<MTLDevice>)device
{
    self = [super init];
    if (self) {
        _device = device;
        _sources = [NSMutableDictionary dictionary];
        _functions = [NSMutableDictionary dictionary];
    }
    return self;
}

- (UFRFunctionSource *)sourceAtPath:(NSString *)path
{
    UFRFunctionSource *cached = self.sources[path];
    if (cached) return cached;

    UFRFunctionSource *source = [UFRFunctionSource new];
    NSError *error = nil;
    NSData *data = [NSData dataWithContentsOfFile:path options:0 error:&error];
    if (!data) {
        source.error = [NSString stringWithFormat:@"cannot read %@: %@", path, ErrorText(error)];
        self.sources[path] = source;
        return source;
    }

    source.byteCount = data.length;
    if (data.length == 0) {
        source.error = [NSString stringWithFormat:@"empty metallib: %@", path];
        self.sources[path] = source;
        return source;
    }

    dispatch_data_t dispatchData =
        dispatch_data_create(data.bytes, data.length, nullptr, DISPATCH_DATA_DESTRUCTOR_DEFAULT);
    source.library = [self.device newLibraryWithData:dispatchData error:&error];
    if (!source.library) {
        source.error = [NSString stringWithFormat:@"cannot load metallib %@: %@", path, ErrorText(error)];
        self.sources[path] = source;
        return source;
    }

    printf("LOAD path=%s bytes=%lu\n",
           path.UTF8String,
           (unsigned long)source.byteCount);
    self.sources[path] = source;
    return source;
}

- (id<MTLFunction>)functionAtPath:(NSString *)path
                            stage:(MTLFunctionType)expectedType
                            error:(NSString **)error
{
    NSString *cacheKey = [NSString stringWithFormat:@"%lu:%@",
                          (unsigned long)expectedType, path];
    id<MTLFunction> cached = self.functions[cacheKey];
    if (cached) return cached;

    UFRFunctionSource *source = [self sourceAtPath:path];
    if (!source.library) {
        if (error) *error = source.error;
        return nil;
    }

    id<MTLFunction> function = nil;
    NSString *matchedName = nil;
    for (NSString *name in UFRFunctionNames(expectedType)) {
        id<MTLFunction> candidate = [source.library newFunctionWithName:name];
        if (!candidate) continue;
        if (candidate.functionType == expectedType) {
            function = candidate;
            matchedName = name;
            break;
        }
        NSString *actual = candidate.functionType == MTLFunctionTypeVertex ? @"vertex" :
                           candidate.functionType == MTLFunctionTypeFragment ? @"fragment" :
                           candidate.functionType == MTLFunctionTypeKernel ? @"kernel" :
                           [NSString stringWithFormat:@"unknown(%lu)", (unsigned long)candidate.functionType];
        NSString *wanted = expectedType == MTLFunctionTypeVertex ? @"vertex" : @"fragment";
        if (error) {
            *error = [NSString stringWithFormat:@"function %@ in %@ has stage %@, expected %@",
                      name, path, actual, wanted];
        }
        return nil;
    }
    if (!function) {
        if (error) {
            *error = [NSString stringWithFormat:@"no supported function %@ in %@",
                      [UFRFunctionNames(expectedType) componentsJoinedByString:@"/"],
                      path];
        }
        return nil;
    }

    self.functions[cacheKey] = function;
    (void)matchedName;
    return function;
}

@end

@interface UFRPipelineProfile : NSObject
@property(nonatomic, copy) NSString *name;
@property(nonatomic) BOOL weightedOIT;
@end

@implementation UFRPipelineProfile
@end

static NSArray<UFRPipelineProfile *> *PipelineProfiles(void)
{
    UFRPipelineProfile *normal = [UFRPipelineProfile new];
    normal.name = @"normal-dual-mrt-rgba16f";
    normal.weightedOIT = NO;

    UFRPipelineProfile *oit = [UFRPipelineProfile new];
    oit.name = @"oit-two-target-rgba16f";
    oit.weightedOIT = YES;
    return @[normal, oit];
}

static MTLVertexDescriptor *BuildVertexDescriptor(id<MTLFunction> vertexFunction,
                                                  NSUInteger *stride,
                                                  NSMutableArray<NSString *> *warnings,
                                                  NSString **error)
{
    NSArray<MTLAttribute *> *attributes = vertexFunction.stageInputAttributes;
    if (attributes.count == 0) {
        if (warnings) {
            [warnings addObject:@"vertex stageInputAttributes is empty; no vertex descriptor was installed"];
        }
        *stride = 0;
        return nil;
    }

    MTLVertexDescriptor *descriptor = [MTLVertexDescriptor vertexDescriptor];
    NSMutableIndexSet *seen = [NSMutableIndexSet indexSet];
    NSUInteger offset = 0;
    for (MTLAttribute *attribute in attributes) {
        if (attribute.patchControlPointData) {
            if (error) *error = @"patch-control-point vertex input is not supported by this non-tessellated validator";
            return nil;
        }
        if (!attribute.isActive) {
            if (warnings) {
                [warnings addObject:[NSString stringWithFormat:
                    @"inactive vertex attribute index=%lu name=%@ was not installed",
                    (unsigned long)attribute.attributeIndex,
                    attribute.name ?: @"(unnamed)"]];
            }
            continue;
        }
        if (attribute.attributeIndex >= 31) {
            if (error) {
                *error = [NSString stringWithFormat:
                    @"vertex attribute index %lu exceeds Metal's supported attribute range",
                    (unsigned long)attribute.attributeIndex];
            }
            return nil;
        }
        if ([seen containsIndex:attribute.attributeIndex]) {
            if (error) {
                *error = [NSString stringWithFormat:
                    @"duplicate vertex attribute index %lu",
                    (unsigned long)attribute.attributeIndex];
            }
            return nil;
        }
        [seen addIndex:attribute.attributeIndex];

        UFRVertexFormatInfo info = VertexFormatForDataType(attribute.attributeType);
        if (info.format == MTLVertexFormatInvalid) {
            if (error) {
                *error = [NSString stringWithFormat:
                    @"unsupported vertex attribute index=%lu name=%@ type=%@",
                    (unsigned long)attribute.attributeIndex,
                    attribute.name ?: @"(unnamed)",
                    DataTypeName(attribute.attributeType)];
            }
            return nil;
        }

        offset = RoundUp(offset, info.alignment);
        descriptor.attributes[attribute.attributeIndex].format = info.format;
        descriptor.attributes[attribute.attributeIndex].offset = offset;
        descriptor.attributes[attribute.attributeIndex].bufferIndex = UFRVertexBufferIndex;
        offset += info.bytes;
    }

    *stride = RoundUp(offset, 4);
    if (*stride == 0) {
        if (warnings) {
            [warnings addObject:@"all vertex stage inputs were inactive; no vertex descriptor was installed"];
        }
        return nil;
    }

    descriptor.layouts[UFRVertexBufferIndex].stride = *stride;
    descriptor.layouts[UFRVertexBufferIndex].stepFunction = MTLVertexStepFunctionPerVertex;
    descriptor.layouts[UFRVertexBufferIndex].stepRate = 1;
    return descriptor;
}

static void ConfigureColorProfiles(MTLRenderPipelineDescriptor *descriptor,
                                   UFRPipelineProfile *profile)
{
    for (NSUInteger index = 0; index < 2; ++index) {
        descriptor.colorAttachments[index].pixelFormat = MTLPixelFormatRGBA16Float;
        descriptor.colorAttachments[index].writeMask = MTLColorWriteMaskAll;
        descriptor.colorAttachments[index].blendingEnabled = profile.weightedOIT;
    }

    if (!profile.weightedOIT) return;

    MTLRenderPipelineColorAttachmentDescriptor *accumulation = descriptor.colorAttachments[0];
    accumulation.sourceRGBBlendFactor = MTLBlendFactorOne;
    accumulation.destinationRGBBlendFactor = MTLBlendFactorOne;
    accumulation.rgbBlendOperation = MTLBlendOperationAdd;
    accumulation.sourceAlphaBlendFactor = MTLBlendFactorOne;
    accumulation.destinationAlphaBlendFactor = MTLBlendFactorOne;
    accumulation.alphaBlendOperation = MTLBlendOperationAdd;

    MTLRenderPipelineColorAttachmentDescriptor *revealage = descriptor.colorAttachments[1];
    revealage.sourceRGBBlendFactor = MTLBlendFactorZero;
    revealage.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    revealage.rgbBlendOperation = MTLBlendOperationAdd;
    revealage.sourceAlphaBlendFactor = MTLBlendFactorZero;
    revealage.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    revealage.alphaBlendOperation = MTLBlendOperationAdd;
}

static BOOL ValidateFragmentReflection(id<MTLRenderPipelineState> pipeline,
                                       MTLRenderPipelineReflection *reflection,
                                       NSUInteger expectedTextureSlot,
                                       NSUInteger expectedSamplerSlot,
                                       NSIndexSet **textureSlots,
                                       NSIndexSet **samplerSlots,
                                       NSString **error)
{
    (void)pipeline;
    if (!reflection) {
        if (error) *error = @"pipeline reflection is nil despite MTLPipelineOptionBindingInfo";
        return NO;
    }

    NSArray<id<MTLBinding>> *bindings = reflection.fragmentBindings;
    if (!bindings) {
        if (error) *error = @"pipeline reflection has no fragmentBindings array";
        return NO;
    }

    NSMutableIndexSet *usedTextures = [NSMutableIndexSet indexSet];
    NSMutableIndexSet *usedSamplers = [NSMutableIndexSet indexSet];
    for (id<MTLBinding> binding in bindings) {
        if (!binding.used) continue;
        if (binding.type == MTLBindingTypeTexture) {
            [usedTextures addIndex:binding.index];
        } else if (binding.type == MTLBindingTypeSampler) {
            [usedSamplers addIndex:binding.index];
        }
    }

    if (![usedTextures containsIndex:expectedTextureSlot]) {
        if (error) {
            *error = [NSString stringWithFormat:
                @"expected fragment texture slot %lu is not a used reflection binding (used textures: %@)",
                (unsigned long)expectedTextureSlot,
                JoinIndexSet(usedTextures)];
        }
        return NO;
    }

    if (expectedSamplerSlot == UFRStaticSamplerSlot) {
        if (usedSamplers.count != 0) {
            if (error) {
                *error = [NSString stringWithFormat:
                    @"expected a static sampler, but used dynamic sampler slots are %@",
                    JoinIndexSet(usedSamplers)];
            }
            return NO;
        }
    } else if (![usedSamplers containsIndex:expectedSamplerSlot]) {
        if (error) {
            *error = [NSString stringWithFormat:
                @"expected fragment sampler slot %lu is not a used reflection binding (used samplers: %@)",
                (unsigned long)expectedSamplerSlot,
                JoinIndexSet(usedSamplers)];
        }
        return NO;
    }

    if (textureSlots) *textureSlots = usedTextures;
    if (samplerSlots) *samplerSlots = usedSamplers;
    return YES;
}

static MTLPixelFormat TextureFormatForBinding(id<MTLTextureBinding> binding, NSString **error)
{
    if (binding.depthTexture) return MTLPixelFormatDepth32Float;
    switch (binding.textureDataType) {
        case MTLDataTypeFloat: return MTLPixelFormatRGBA32Float;
        case MTLDataTypeHalf: return MTLPixelFormatRGBA16Float;
        case MTLDataTypeInt: return MTLPixelFormatRGBA32Sint;
        case MTLDataTypeUInt: return MTLPixelFormatRGBA32Uint;
        default:
            if (error) {
                *error = [NSString stringWithFormat:
                    @"unsupported reflection texture data type %@ on texture slot %lu",
                    DataTypeName(binding.textureDataType),
                    (unsigned long)binding.index];
            }
            return MTLPixelFormatInvalid;
    }
}

static id<MTLTexture> CreateReflectionTexture(id<MTLDevice> device,
                                              id<MTLTextureBinding> binding,
                                              NSString **error)
{
    MTLTextureDescriptor *descriptor = [MTLTextureDescriptor new];
    descriptor.textureType = binding.textureType;
    descriptor.pixelFormat = TextureFormatForBinding(binding, error);
    if (descriptor.pixelFormat == MTLPixelFormatInvalid) return nil;

    descriptor.width = 1;
    descriptor.height = 1;
    descriptor.depth = 1;
    descriptor.mipmapLevelCount = 1;
    descriptor.sampleCount = 1;
    descriptor.arrayLength = MAX((NSUInteger)1, binding.arrayLength);
    descriptor.usage = MTLTextureUsageShaderRead;

    switch (binding.textureType) {
        case MTLTextureType1D:
        case MTLTextureType1DArray:
            descriptor.height = 1;
            break;
        case MTLTextureType2D:
        case MTLTextureType2DArray:
            descriptor.height = 1;
            break;
        case MTLTextureType2DMultisample:
        case MTLTextureType2DMultisampleArray:
            descriptor.sampleCount = [device supportsTextureSampleCount:4] ? 4 : 2;
            break;
        case MTLTextureTypeCube:
            descriptor.arrayLength = 1;
            break;
        case MTLTextureTypeCubeArray:
            descriptor.arrayLength = MAX((NSUInteger)6, RoundUp(binding.arrayLength, 6));
            break;
        case MTLTextureType3D:
            descriptor.depth = 1;
            break;
        case MTLTextureTypeTextureBuffer:
            if (error) {
                *error = [NSString stringWithFormat:
                    @"texture-buffer binding at slot %lu is not supported by this validator",
                    (unsigned long)binding.index];
            }
            return nil;
        default:
            if (error) {
                *error = [NSString stringWithFormat:
                    @"unsupported texture type %lu at reflection slot %lu",
                    (unsigned long)binding.textureType,
                    (unsigned long)binding.index];
            }
            return nil;
    }

    id<MTLTexture> texture = [device newTextureWithDescriptor:descriptor];
    if (!texture) {
        if (error) {
            *error = [NSString stringWithFormat:
                @"failed to allocate reflection texture slot=%lu type=%lu format=%lu",
                (unsigned long)binding.index,
                (unsigned long)binding.textureType,
                (unsigned long)descriptor.pixelFormat];
        }
    }
    return texture;
}

static id<MTLSamplerState> CreateReflectionSampler(id<MTLDevice> device,
                                                   id<MTLBinding> binding,
                                                   NSString **error)
{
    MTLSamplerDescriptor *descriptor = [MTLSamplerDescriptor new];
    descriptor.minFilter = MTLSamplerMinMagFilterNearest;
    descriptor.magFilter = MTLSamplerMinMagFilterNearest;
    descriptor.mipFilter = MTLSamplerMipFilterNotMipmapped;
    descriptor.sAddressMode = MTLSamplerAddressModeClampToEdge;
    descriptor.tAddressMode = MTLSamplerAddressModeClampToEdge;
    descriptor.rAddressMode = MTLSamplerAddressModeClampToEdge;

    id<MTLSamplerState> sampler = [device newSamplerStateWithDescriptor:descriptor];
    if (!sampler) {
        if (error) {
            *error = [NSString stringWithFormat:
                @"failed to allocate reflection sampler slot=%lu",
                (unsigned long)binding.index];
        }
    }
    return sampler;
}

static BOOL BindReflectionResources(id<MTLRenderCommandEncoder> encoder,
                                    id<MTLDevice> device,
                                    NSArray<id<MTLBinding>> *bindings,
                                    BOOL vertexStage,
                                    NSMutableArray *resources,
                                    NSString **error)
{
    for (id<MTLBinding> binding in bindings) {
        if (!binding.used) continue;

        if (binding.type == MTLBindingTypeBuffer) {
            id<MTLBufferBinding> bufferBinding = (id<MTLBufferBinding>)binding;
            NSUInteger length = MAX((NSUInteger)4, bufferBinding.bufferDataSize);
            length = RoundUp(length, 16);
            id<MTLBuffer> buffer = [device newBufferWithLength:length
                                                       options:MTLResourceStorageModeShared];
            if (!buffer) {
                if (error) {
                    *error = [NSString stringWithFormat:
                        @"failed to allocate %@ buffer slot=%lu bytes=%lu",
                        vertexStage ? @"vertex" : @"fragment",
                        (unsigned long)binding.index,
                        (unsigned long)length];
                }
                return NO;
            }
            memset(buffer.contents, 0, length);
            [resources addObject:buffer];
            if (vertexStage) {
                [encoder setVertexBuffer:buffer offset:0 atIndex:binding.index];
            } else {
                [encoder setFragmentBuffer:buffer offset:0 atIndex:binding.index];
            }
            continue;
        }

        if (binding.type == MTLBindingTypeTexture) {
            id<MTLTexture> texture = CreateReflectionTexture(
                device, (id<MTLTextureBinding>)binding, error);
            if (!texture) return NO;
            [resources addObject:texture];
            if (vertexStage) {
                [encoder setVertexTexture:texture atIndex:binding.index];
            } else {
                [encoder setFragmentTexture:texture atIndex:binding.index];
            }
            continue;
        }

        if (binding.type == MTLBindingTypeSampler) {
            id<MTLSamplerState> sampler = CreateReflectionSampler(device, binding, error);
            if (!sampler) return NO;
            [resources addObject:sampler];
            if (vertexStage) {
                [encoder setVertexSamplerState:sampler atIndex:binding.index];
            } else {
                [encoder setFragmentSamplerState:sampler atIndex:binding.index];
            }
            continue;
        }

        if (error) {
            *error = [NSString stringWithFormat:
                @"active %@ binding slot=%lu type=%ld cannot be bound by this validator",
                vertexStage ? @"vertex" : @"fragment",
                (unsigned long)binding.index,
                (long)binding.type];
        }
        return NO;
    }
    return YES;
}

static BOOL ExecuteOnGPU(id<MTLDevice> device,
                         id<MTLCommandQueue> queue,
                         id<MTLRenderPipelineState> pipeline,
                         MTLRenderPipelineReflection *reflection,
                         UFRPipelineProfile *profile,
                         NSUInteger vertexStride,
                         double *gpuMilliseconds,
                         NSString **error)
{
    NSMutableArray *renderTargets = [NSMutableArray array];
    for (NSUInteger index = 0; index < 2; ++index) {
        MTLTextureDescriptor *descriptor =
            [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA16Float
                                                               width:2
                                                              height:2
                                                            mipmapped:NO];
        descriptor.usage = MTLTextureUsageRenderTarget;
        id<MTLTexture> texture = [device newTextureWithDescriptor:descriptor];
        if (!texture) {
            if (error) {
                *error = [NSString stringWithFormat:
                    @"failed to allocate color attachment %lu", (unsigned long)index];
            }
            return NO;
        }
        [renderTargets addObject:texture];
    }

    MTLRenderPassDescriptor *pass = [MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture = renderTargets[0];
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    pass.colorAttachments[0].clearColor = MTLClearColorMake(0.0, 0.0, 0.0, 0.0);
    pass.colorAttachments[1].texture = renderTargets[1];
    pass.colorAttachments[1].loadAction = MTLLoadActionClear;
    pass.colorAttachments[1].storeAction = MTLStoreActionStore;
    pass.colorAttachments[1].clearColor = profile.weightedOIT
        ? MTLClearColorMake(0.0, 0.0, 0.0, 1.0)
        : MTLClearColorMake(0.0, 0.0, 0.0, 0.0);

    id<MTLCommandBuffer> commandBuffer = [queue commandBuffer];
    commandBuffer.label = [NSString stringWithFormat:@"character-snow-%@", profile.name];
    id<MTLRenderCommandEncoder> encoder = [commandBuffer renderCommandEncoderWithDescriptor:pass];
    [encoder setRenderPipelineState:pipeline];
    [encoder setCullMode:MTLCullModeNone];
    [encoder setFrontFacingWinding:MTLWindingCounterClockwise];
    [encoder setViewport:(MTLViewport){0.0, 0.0, 2.0, 2.0, 0.0, 1.0}];

    NSMutableArray *resources = [NSMutableArray array];
    if (!BindReflectionResources(encoder, device, reflection.vertexBindings, YES, resources, error)) {
        [encoder endEncoding];
        return NO;
    }
    if (!BindReflectionResources(encoder, device, reflection.fragmentBindings, NO, resources, error)) {
        [encoder endEncoding];
        return NO;
    }

    if (vertexStride > 0) {
        NSUInteger length = RoundUp(vertexStride * 3, 16);
        id<MTLBuffer> vertices = [device newBufferWithLength:length
                                                     options:MTLResourceStorageModeShared];
        if (!vertices) {
            if (error) {
                *error = [NSString stringWithFormat:
                    @"failed to allocate vertex staging buffer bytes=%lu",
                    (unsigned long)length];
            }
            [encoder endEncoding];
            return NO;
        }
        memset(vertices.contents, 0, length);
        [resources addObject:vertices];
        [encoder setVertexBuffer:vertices offset:0 atIndex:UFRVertexBufferIndex];
    }

    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [encoder endEncoding];
    [commandBuffer commit];
    [commandBuffer waitUntilCompleted];

    if (commandBuffer.status != MTLCommandBufferStatusCompleted || commandBuffer.error) {
        if (error) {
            *error = [NSString stringWithFormat:
                @"GPU command failed status=%lu error=%@",
                (unsigned long)commandBuffer.status,
                ErrorText(commandBuffer.error)];
        }
        return NO;
    }

    if (gpuMilliseconds) {
        double elapsed = commandBuffer.GPUEndTime - commandBuffer.GPUStartTime;
        *gpuMilliseconds = elapsed > 0.0 ? elapsed * 1000.0 : 0.0;
    }
    return YES;
}

static BOOL ResolveTSVPath(NSString *rawPath,
                           NSString *baseDirectory,
                           NSString **resolvedPath,
                           NSString **error)
{
    if (rawPath.length == 0) {
        if (error) *error = @"path is empty";
        return NO;
    }
    NSString *path = rawPath.stringByExpandingTildeInPath;
    if (!path.isAbsolutePath) {
        path = [baseDirectory stringByAppendingPathComponent:path];
    }
    path = path.stringByStandardizingPath;

    BOOL isDirectory = NO;
    if (![NSFileManager.defaultManager fileExistsAtPath:path isDirectory:&isDirectory]) {
        if (error) *error = [NSString stringWithFormat:@"file does not exist: %@", path];
        return NO;
    }
    if (isDirectory) {
        if (error) *error = [NSString stringWithFormat:@"path is a directory: %@", path];
        return NO;
    }
    if (![NSFileManager.defaultManager isReadableFileAtPath:path]) {
        if (error) *error = [NSString stringWithFormat:@"file is not readable: %@", path];
        return NO;
    }
    *resolvedPath = path;
    return YES;
}

static BOOL ParseSlot(NSString *text, NSUInteger maximum, NSUInteger *value)
{
    const char *utf8 = text.UTF8String;
    if (!utf8 || utf8[0] == '\0') return NO;
    errno = 0;
    char *end = nullptr;
    unsigned long long parsed = strtoull(utf8, &end, 10);
    if (errno != 0 || end == utf8 || *end != '\0' || parsed > maximum) return NO;
    *value = (NSUInteger)parsed;
    return YES;
}

static BOOL LooksLikeTSVHeader(NSArray<NSString *> *columns)
{
    if (columns.count != 5) return NO;
    return [columns[0] isEqualToString:@"signature"] &&
           ([columns[1] isEqualToString:@"patched_vertex_mtlb"] ||
            [columns[1] isEqualToString:@"original_vertex_mtlb"]) &&
           [columns[2] isEqualToString:@"patched_fragment_mtlb"] &&
           [columns[3] isEqualToString:@"expected_texture_slot"] &&
           [columns[4] isEqualToString:@"expected_sampler_slot"];
}

static NSArray<NSString *> *SplitTSVLines(NSString *text)
{
    NSArray<NSString *> *components = [text componentsSeparatedByString:@"\n"];
    NSMutableArray<NSString *> *lines = [NSMutableArray arrayWithCapacity:components.count];
    for (NSString *component in components) {
        NSString *line = [component hasSuffix:@"\r"]
            ? [component substringToIndex:component.length - 1]
            : component;
        [lines addObject:line];
    }
    if (lines.count > 0 && [lines.lastObject length] == 0) {
        [lines removeLastObject];
    }
    return lines;
}

static int RunValidator(NSString *inputPath)
{
    id<MTLDevice> device = MTLCreateSystemDefaultDevice();
    if (!device) {
        PrintError(1, @"(device)", @"environment", @"no default Metal device is available");
        return 69;
    }

    NSString *expectedGPU = NSProcessInfo.processInfo.environment[@"UFR_EXPECTED_GPU"];
    if (expectedGPU.length == 0) expectedGPU = @"Apple M4 Pro";
    NSString *actualGPU = device.name ?: @"";
    printf("DEVICE name=%s registry_id=%llu os=%s expected=%s\n",
           actualGPU.UTF8String,
           (unsigned long long)device.registryID,
           OneLine(NSProcessInfo.processInfo.operatingSystemVersionString).UTF8String,
           expectedGPU.UTF8String);
    if (![actualGPU isEqualToString:expectedGPU]) {
        PrintError(1, @"(device)", @"environment",
                   [NSString stringWithFormat:
                       @"actual Metal device %@ does not match required device %@",
                       actualGPU,
                       expectedGPU]);
        return 69;
    }

    inputPath = inputPath.stringByExpandingTildeInPath.stringByStandardizingPath;
    NSError *readError = nil;
    NSString *text = [NSString stringWithContentsOfFile:inputPath
                                              encoding:NSUTF8StringEncoding
                                                 error:&readError];
    if (!text) {
        PrintError(1, @"(tsv)", @"input",
                   [NSString stringWithFormat:@"cannot read %@: %@",
                    inputPath, ErrorText(readError)]);
        return 65;
    }

    NSArray<NSString *> *lines = SplitTSVLines(text);
    if (lines.count == 0) {
        PrintError(1, @"(tsv)", @"input", @"TSV is empty");
        return 65;
    }

    NSString *headerLine = lines[0];
    if ([headerLine hasPrefix:@"\uFEFF"]) {
        headerLine = [headerLine substringFromIndex:1];
    }
    NSArray<NSString *> *header = [headerLine componentsSeparatedByString:@"\t"];
    if (!LooksLikeTSVHeader(header)) {
        PrintError(1, @"(tsv)", @"header",
                   [NSString stringWithFormat:
                       @"expected exactly: signature<TAB>original_vertex_mtlb<TAB>patched_fragment_mtlb<TAB>expected_texture_slot<TAB>expected_sampler_slot; got %lu columns",
                       (unsigned long)header.count]);
        return 65;
    }

    NSString *baseDirectory = inputPath.stringByDeletingLastPathComponent;
    NSMutableArray<UFRValidationRow *> *rows = [NSMutableArray array];
    NSMutableSet<NSString *> *signatures = [NSMutableSet set];
    NSUInteger parseFailures = 0;

    for (NSUInteger index = 1; index < lines.count; ++index) {
        NSUInteger lineNumber = index + 1;
        NSString *line = lines[index];
        NSArray<NSString *> *columns = [line componentsSeparatedByString:@"\t"];
        if (columns.count != 5) {
            ++parseFailures;
            PrintError(lineNumber, @"(unknown)", @"tsv",
                       [NSString stringWithFormat:
                           @"expected 5 tab-separated columns, got %lu",
                           (unsigned long)columns.count]);
            continue;
        }

        NSString *signature = columns[0];
        if (signature.length == 0) {
            ++parseFailures;
            PrintError(lineNumber, @"(empty)", @"tsv", @"signature is empty");
            continue;
        }
        if ([signatures containsObject:signature]) {
            ++parseFailures;
            PrintError(lineNumber, signature, @"tsv",
                       @"duplicate signature in this TSV");
        } else {
            [signatures addObject:signature];
        }

        NSUInteger textureSlot = 0;
        if (!ParseSlot(columns[3], UFRStaticSamplerSlot - 1, &textureSlot)) {
            ++parseFailures;
            PrintError(lineNumber, signature, @"tsv",
                       [NSString stringWithFormat:
                           @"invalid expected_texture_slot '%@'; expected decimal 0...654? actually 0...65534",
                           columns[3]]);
            continue;
        }
        NSUInteger samplerSlot = 0;
        if (!ParseSlot(columns[4], UFRStaticSamplerSlot, &samplerSlot)) {
            ++parseFailures;
            PrintError(lineNumber, signature, @"tsv",
                       [NSString stringWithFormat:
                           @"invalid expected_sampler_slot '%@'; expected decimal 0...65535",
                           columns[4]]);
            continue;
        }

        NSString *vertexPath = nil;
        NSString *pathError = nil;
        if (!ResolveTSVPath(columns[1], baseDirectory, &vertexPath, &pathError)) {
            ++parseFailures;
            PrintError(lineNumber, signature, @"vertex-path",
                       [NSString stringWithFormat:@"%@; raw='%@'", pathError, columns[1]]);
            continue;
        }
        NSString *fragmentPath = nil;
        if (!ResolveTSVPath(columns[2], baseDirectory, &fragmentPath, &pathError)) {
            ++parseFailures;
            PrintError(lineNumber, signature, @"fragment-path",
                       [NSString stringWithFormat:@"%@; raw='%@'", pathError, columns[2]]);
            continue;
        }

        UFRValidationRow *row = [UFRValidationRow new];
        row.line = lineNumber;
        row.signature = signature;
        row.vertexPath = vertexPath;
        row.fragmentPath = fragmentPath;
        row.expectedTextureSlot = textureSlot;
        row.expectedSamplerSlot = samplerSlot;
        [rows addObject:row];
    }

    if (rows.count == 0) {
        PrintError(2, @"(tsv)", @"input", @"TSV contains no valid data rows");
        fprintf(stderr,
                "SUMMARY rows=0 passed=0 failed=%lu warnings=0 exit=65\n",
                (unsigned long)MAX((NSUInteger)1, parseFailures));
        return 65;
    }

    id<MTLCommandQueue> queue = [device newCommandQueue];
    if (!queue) {
        PrintError(1, @"(device)", @"environment", @"failed to create MTLCommandQueue");
        return 69;
    }

    printf("TSV path=%s data_rows=%lu\n",
           inputPath.UTF8String,
           (unsigned long)rows.count);

    UFRFunctionResolver *resolver = [[UFRFunctionResolver alloc] initWithDevice:device];
    NSArray<UFRPipelineProfile *> *profiles = PipelineProfiles();
    NSUInteger passedRows = 0;
    NSUInteger failedRows = 0;
    NSUInteger warningCount = 0;
    NSUInteger rowErrors = 0;

    for (UFRValidationRow *row in rows) {
        @autoreleasepool {
            NSUInteger rowFailureCount = 0;
            NSMutableArray<NSString *> *warnings = [NSMutableArray array];

            NSString *functionError = nil;
            id<MTLFunction> vertexFunction =
                [resolver functionAtPath:row.vertexPath
                                   stage:MTLFunctionTypeVertex
                                   error:&functionError];
            if (!vertexFunction) {
                ++rowFailureCount;
                PrintError(row.line, row.signature, @"vertex-function", functionError);
            }

            functionError = nil;
            id<MTLFunction> fragmentFunction =
                [resolver functionAtPath:row.fragmentPath
                                   stage:MTLFunctionTypeFragment
                                   error:&functionError];
            if (!fragmentFunction) {
                ++rowFailureCount;
                PrintError(row.line, row.signature, @"fragment-function", functionError);
            }

            NSUInteger vertexStride = 0;
            MTLVertexDescriptor *vertexDescriptor = nil;
            if (vertexFunction) {
                NSString *descriptorError = nil;
                vertexDescriptor = BuildVertexDescriptor(vertexFunction,
                                                         &vertexStride,
                                                         warnings,
                                                         &descriptorError);
                if (!vertexDescriptor && descriptorError.length != 0) {
                    ++rowFailureCount;
                    PrintError(row.line, row.signature, @"vertex-descriptor", descriptorError);
                }
            }

            for (NSString *warning in warnings) {
                ++warningCount;
                PrintWarning(row.line, row.signature, @"vertex-descriptor", warning);
            }

            for (UFRPipelineProfile *profile in profiles) {
                if (rowFailureCount != 0) break;

                @autoreleasepool {
                    MTLRenderPipelineDescriptor *pipelineDescriptor =
                        [MTLRenderPipelineDescriptor new];
                    pipelineDescriptor.label =
                        [NSString stringWithFormat:@"%@-%@", row.signature, profile.name];
                    pipelineDescriptor.vertexFunction = vertexFunction;
                    pipelineDescriptor.fragmentFunction = fragmentFunction;
                    pipelineDescriptor.vertexDescriptor = vertexDescriptor;
                    pipelineDescriptor.rasterSampleCount = 1;
                    pipelineDescriptor.inputPrimitiveTopology =
                        MTLPrimitiveTopologyClassTriangle;
                    pipelineDescriptor.shaderValidation = MTLShaderValidationEnabled;
                    ConfigureColorProfiles(pipelineDescriptor, profile);

                    NSError *pipelineError = nil;
                    MTLRenderPipelineReflection *reflection = nil;
                    id<MTLRenderPipelineState> pipeline =
                        [device newRenderPipelineStateWithDescriptor:pipelineDescriptor
                                                             options:MTLPipelineOptionBindingInfo
                                                          reflection:&reflection
                                                               error:&pipelineError];
                    if (!pipeline) {
                        ++rowFailureCount;
                        PrintError(row.line, row.signature, @"pipeline",
                                   [NSString stringWithFormat:
                                       @"profile=%@ vertex=%@ fragment=%@ error=%@",
                                       profile.name,
                                       row.vertexPath,
                                       row.fragmentPath,
                                       ErrorText(pipelineError)]);
                        continue;
                    }

                    NSIndexSet *textureSlots = nil;
                    NSIndexSet *samplerSlots = nil;
                    NSString *reflectionError = nil;
                    if (!ValidateFragmentReflection(pipeline,
                                                    reflection,
                                                    row.expectedTextureSlot,
                                                    row.expectedSamplerSlot,
                                                    &textureSlots,
                                                    &samplerSlots,
                                                    &reflectionError)) {
                        ++rowFailureCount;
                        PrintError(row.line, row.signature, @"reflection",
                                   [NSString stringWithFormat:
                                       @"profile=%@ fragment=%@ %@",
                                       profile.name,
                                       row.fragmentPath,
                                       reflectionError]);
                        continue;
                    }

                    double gpuMilliseconds = 0.0;
                    NSString *gpuError = nil;
                    if (!ExecuteOnGPU(device,
                                      queue,
                                      pipeline,
                                      reflection,
                                      profile,
                                      vertexStride,
                                      &gpuMilliseconds,
                                      &gpuError)) {
                        ++rowFailureCount;
                        PrintError(row.line, row.signature, @"gpu",
                                   [NSString stringWithFormat:
                                       @"profile=%@ %@",
                                       profile.name,
                                       gpuError]);
                        continue;
                    }

                    printf("PASS line=%lu signature=%s profile=%s pso=OK reflection=OK gpu=OK texture=%lu sampler=%s used_textures=%s used_samplers=%s gpu_ms=%.6f\n",
                           (unsigned long)row.line,
                           OneLine(row.signature).UTF8String,
                           profile.name.UTF8String,
                           (unsigned long)row.expectedTextureSlot,
                           row.expectedSamplerSlot == UFRStaticSamplerSlot
                               ? "static"
                               : [[NSString stringWithFormat:@"%lu",
                                   (unsigned long)row.expectedSamplerSlot] UTF8String],
                           JoinIndexSet(textureSlots).UTF8String,
                           JoinIndexSet(samplerSlots).UTF8String,
                           gpuMilliseconds);
                }
            }

            if (rowFailureCount == 0) {
                ++passedRows;
            } else {
                ++failedRows;
                rowErrors += rowFailureCount;
            }
        }
    }

    NSUInteger totalFailures = parseFailures + failedRows;
    int exitCode = totalFailures == 0 ? 0 : 70;
    printf("SUMMARY rows=%lu passed=%lu failed=%lu parse_failures=%lu row_errors=%lu warnings=%lu exit=%d\n",
           (unsigned long)rows.count,
           (unsigned long)passedRows,
           (unsigned long)failedRows,
           (unsigned long)parseFailures,
           (unsigned long)rowErrors,
           (unsigned long)warningCount,
           exitCode);
    return exitCode;
}

#ifndef UFR_METAL_VALIDATE_NO_MAIN
int main(int argc, const char **argv)
{
    @autoreleasepool {
        if (argc != 2) {
            fprintf(stderr,
                    "usage: %s variants.tsv\n"
                    "required header: signature\\toriginal_vertex_mtlb\\tpatched_fragment_mtlb\\texpected_texture_slot\\texpected_sampler_slot\n"
                    "sampler slot 65535 means static-only; expected GPU defaults to Apple M4 Pro\n",
                    argv[0]);
            return 64;
        }
        @try {
            return RunValidator(@(argv[1]));
        } @catch (NSException *exception) {
            PrintError(1,
                       @"(exception)",
                       @"objective-c",
                       [NSString stringWithFormat:@"%@: %@",
                        exception.name,
                        exception.reason ?: @"(no reason)"]);
            return 70;
        }
    }
}
#endif
