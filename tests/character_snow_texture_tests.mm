#define UFR_TESTING 1
#include "../UnityFPSResolutionUnlocker.mm"

static void Check(bool condition, const char* message)
{
    if (!condition) { fprintf(stderr, "FAIL %s\n", message); exit(1); }
}

int main()
{
    @autoreleasepool {
        using namespace UFRCharacterSnowTexture;
        Check(EmbeddedBytes() == 5592432, "embedded BC7 byte count");
        unsigned char digest[CC_SHA256_DIGEST_LENGTH];
        CC_SHA256(ufr_pc_character_snow_tex_begin, (CC_LONG)EmbeddedBytes(), digest);
        NSString* hash = @"389ef9f4eeebc938ac692ac90c4df7561b85c96932d153602673543f9c2a39e7";
        Check([UFRPCTextureGPUV1::Hex(digest) isEqualToString:hash], "embedded BC7 SHA-256");

        constexpr size_t mipSizes[] = {4194304, 1048576, 262144, 65536, 16384, 4096, 1024, 256, 64, 16, 16, 16};
        size_t bytes = 0;
        for (unsigned level = 0; level < std::size(mipSizes); ++level) {
            int32_t side = 2048 >> level;
            size_t mipBytes = UFRPCTextureGPUV1::MipBytes(25, side, side);
            Check(mipBytes == mipSizes[level], "BC7 mip block layout");
            bytes += mipBytes;
        }
        Check(bytes == EmbeddedBytes() && std::size(mipSizes) == 12, "complete BC7 mip chain");
        Check(UFRPCTextureGPUV1::MetalFormat(Layout()) == MTLPixelFormatBC7_RGBAUnorm, "linear Metal BC7 mapping");

        id<MTLDevice> device = MTLCreateSystemDefaultDevice();
        Check(device != nil, "local Metal device unavailable");
        NSString* error = nil;
        id<MTLTexture> texture = Upload(device, error);
        Check(texture != nil, error.UTF8String);
        Check(texture.width == 2048 && texture.height == 2048 && texture.mipmapLevelCount == 12 &&
              texture.pixelFormat == MTLPixelFormatBC7_RGBAUnorm, "Metal upload dimensions, mip levels and pixel format");
        Check(NativeLayout(
                  UFRCharacterSnowTexture::Size, UFRCharacterSnowTexture::Size,
                  (__bridge void*)texture),
              "native 2048 Metal layout was not admitted");
        Check(!NativeLayout(
                  UFRCharacterSnowTexture::Size - 1,
                  UFRCharacterSnowTexture::Size,
                  (__bridge void*)texture) &&
              !NativeLayout(
                  UFRCharacterSnowTexture::Size, UFRCharacterSnowTexture::Size,
                  nullptr),
              "native 2048 admission accepted an incomplete Metal layout");
        MTLTextureDescriptor* nativeDescriptor = [MTLTextureDescriptor
            texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm
                                         width:UFRCharacterSnowTexture::Size
                                        height:UFRCharacterSnowTexture::Size
                                     mipmapped:NO];
        nativeDescriptor.usage = MTLTextureUsageShaderRead;
        id<MTLTexture> rgbaNative = [device newTextureWithDescriptor:nativeDescriptor];
        Check(rgbaNative != nil && NativeLayout(
                  UFRCharacterSnowTexture::Size,
                  UFRCharacterSnowTexture::Size,
                  (__bridge void*)rgbaNative),
              "native 2048 admission incorrectly required BC7");
        MTLTextureDescriptor* srgbDescriptor = [MTLTextureDescriptor
            texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm_sRGB
                                         width:UFRCharacterSnowTexture::Size
                                        height:UFRCharacterSnowTexture::Size
                                     mipmapped:NO];
        srgbDescriptor.usage = MTLTextureUsageShaderRead;
        id<MTLTexture> srgbNative =
            [device newTextureWithDescriptor:srgbDescriptor];
        Check(srgbNative != nil && !NativeLayout(
                  UFRCharacterSnowTexture::Size,
                  UFRCharacterSnowTexture::Size,
                  (__bridge void*)srgbNative),
              "native 2048 admission accepted an sRGB texture");
        Check(UFRCharacterSnowShadow::PublishTexture(texture),
              "native 2048 texture publication failed");
        NSDictionary* published = UFRCharacterSnowShadow::Status();
        Check([published[@"publicationReady"] boolValue] &&
              [published[@"textureReady"] boolValue] &&
              [published[@"samplerReady"] boolValue],
              "native 2048 publication did not synchronize texture/sampler readiness");
        Check(!UFRCharacterSnowShadow::PublishTexture(nil),
              "publication clear unexpectedly succeeded");
        NSDictionary* cleared = UFRCharacterSnowShadow::Status();
        Check(![cleared[@"publicationReady"] boolValue] &&
              ![cleared[@"textureReady"] boolValue] &&
              ![cleared[@"samplerReady"] boolValue],
              "publication clear left stale Metal readiness");
        auto& textureState = Current();
        constexpr uint32_t syntheticExternalRoot = 0x5a17u;
        Il2CppObject* syntheticOriginal =
            reinterpret_cast<Il2CppObject*>(static_cast<uintptr_t>(0x7319));
        textureState.externalMetal = texture;
        textureState.externalRoot = syntheticExternalRoot;
        textureState.creationAttempted.store(true, std::memory_order_release);
        NSString* nativeReason = nil;
        Check(PublishNativeTexture(
                  textureState, syntheticOriginal,
                  UFRCharacterSnowTexture::Size,
                  UFRCharacterSnowTexture::Size, texture, nativeReason),
              nativeReason.UTF8String ?: "native publication helper failed");
        Check(textureState.externalRoot == syntheticExternalRoot &&
              textureState.externalMetal == texture &&
              textureState.boundOriginal == syntheticOriginal &&
              textureState.ready.load() &&
              textureState.nativePublished.load() &&
              textureState.creationAttempted.load(),
              "native publication overwrote the retained external Texture2D");
        Unpublish(textureState);
        Check(!textureState.ready.load() &&
              !textureState.nativePublished.load() &&
              textureState.externalRoot == syntheticExternalRoot &&
              textureState.externalMetal == texture &&
              textureState.creationAttempted.load(),
              "unpublish released process-lifetime external backing or stale readiness");
        dispatch_semaphore_t complete = dispatch_semaphore_create(0);
        __block NSDictionary* readback;
        UFRPCTextureGPUV1::Readback(texture, Layout(), ufr_pc_character_snow_tex_begin, EmbeddedBytes(),
            ^(NSDictionary* result) { readback = result; dispatch_semaphore_signal(complete); });
        Check(dispatch_semaphore_wait(complete, dispatch_time(DISPATCH_TIME_NOW, 10 * NSEC_PER_SEC)) == 0,
              "Metal readback timed out");
        Check([readback[@"matched"] boolValue] && [readback[@"gpuSHA256"] isEqualToString:hash] &&
              [readback[@"mips"] count] == 12, readback.description.UTF8String);

        setenv("UFR_CHAR_SNOW_PROBE", "0", 1);
        setenv("UFR_OBSERVE_ONLY", "0", 1);
        setenv("UFR_PC_CHAR_SNOW_TEX", "1", 1);
        NSString* name = @"T_actor_common_snow_01_M";
        Check(Admit(Enabled(), name, 32, 32) == Admission::Replace, "admit the iOS texture with the probe disabled");
        Check(Admit(Enabled(), name, 2048, 2048) == Admission::AlreadyFullSize, "skip full-size texture idempotently");
        Check(Admit(Enabled(), @"snowflake", 32, 32) == Admission::Skip &&
              Admit(Enabled(), nil, 32, 32) == Admission::Skip &&
              Admit(Enabled(), name, 64, 65) == Admission::Skip, "reject absent, foreign and oversized textures");
        setenv("UFR_PC_CHAR_SNOW_TEX", "0", 1);
        Check(Admit(Enabled(), name, 32, 32) == Admission::Skip, "feature toggle blocks replacement");
        setenv("UFR_PC_CHAR_SNOW_TEX", "1", 1);
        setenv("UFR_OBSERVE_ONLY", "1", 1);
        Check(Admit(Enabled(), name, 32, 32) == Admission::Skip, "observe-only blocks replacement");
        printf("PASS character snow texture: %zu bytes, GPU readback SHA-256 %s, "
               "native/publication layout synchronization, 2048x2048 linear BC7, 12 mips\n",
               EmbeddedBytes(), hash.UTF8String);
    }
}
