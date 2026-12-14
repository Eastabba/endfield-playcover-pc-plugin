// GPU texture observation records and bounded readback helpers.
#pragma once
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <CommonCrypto/CommonDigest.h>
#include <algorithm>
#include <cstdint>
#include <vector>
namespace UFRPCTextureGPUV1 {
struct Level {
    NSUInteger width,height,blocksWide,blocksHigh,tightRow,row,offset,source;
};
static inline NSString* Hex(const unsigned char* digest) {
    NSMutableString* text=[NSMutableString stringWithCapacity:64];
    for(unsigned i=0;i<CC_SHA256_DIGEST_LENGTH;++i)[text appendFormat:@"%02x",digest[i]];
    return text;
}
static inline bool SupportedFormat(NSUInteger format) {
    return format==4||format==25||format==26||format==27;
}
static inline NSUInteger BlockBytes(NSUInteger format) {
    return format==26?8:16; // BC4 is one channel; BC5/BC7 are 16 bytes per 4x4 block.
}
static inline NSUInteger MipBytes(NSUInteger format,NSUInteger width,NSUInteger height) {
    if(format==4)return width*height*4;
    return ((width+3)/4)*((height+3)/4)*BlockBytes(format);
}
static inline MTLPixelFormat MetalFormat(NSDictionary* e) {
    const NSUInteger format=[e[@"format"] unsignedIntegerValue];
    const bool linear=[e[@"linear"] boolValue];
    if(format==4)return linear?MTLPixelFormatRGBA8Unorm:MTLPixelFormatRGBA8Unorm_sRGB;
    if(format==25)return linear?MTLPixelFormatBC7_RGBAUnorm:MTLPixelFormatBC7_RGBAUnorm_sRGB;
    if(format==26)return MTLPixelFormatBC4_RUnorm;
    if(format==27)return MTLPixelFormatBC5_RGUnorm;
    return MTLPixelFormatInvalid;
}
template<typename Payload>
static id<MTLTexture> Upload(id<MTLDevice> device, NSDictionary* entry, size_t payloadBytes,
                             Payload payloadAt, NSString* __strong& error) {
    const NSUInteger width = [entry[@"width"] unsignedIntegerValue];
    const NSUInteger height = [entry[@"height"] unsignedIntegerValue];
    const NSUInteger mips = [entry[@"mip_count"] unsignedIntegerValue];
    const NSUInteger format = [entry[@"format"] unsignedIntegerValue];
    const MTLPixelFormat pixelFormat = MetalFormat(entry);
    if (!width || !height || !mips || pixelFormat == MTLPixelFormatInvalid) {
        error = @"invalid-external-texture-layout"; return nil;
    }
    if (!device) { error = @"metal-device-unavailable"; return nil; }
    if (@available(macCatalyst 16.4, macOS 11.0, iOS 16.4, *)) {
        if (format != 4 && !device.supportsBCTextureCompression) {
            error = @"metal-bc-texture-compression-unavailable"; return nil;
        }
    }
    MTLTextureDescriptor* descriptor = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:pixelFormat
        width:width height:height mipmapped:mips > 1];
    if (mips > descriptor.mipmapLevelCount) {
        error = @"invalid-external-mip-count"; return nil;
    }
    descriptor.storageMode = MTLStorageModeShared;
    descriptor.usage = MTLTextureUsageShaderRead;
    id<MTLTexture> texture;
    size_t copied = 0;
    NSUInteger mipWidth = width, mipHeight = height;
    @try {
        texture = [device newTextureWithDescriptor:descriptor];
        if (!texture) { error = @"external-metal-texture-allocation-failed"; return nil; }
        for (NSUInteger level = 0; level < mips; ++level) {
            const size_t bytes = MipBytes(format, mipWidth, mipHeight);
            if (bytes > payloadBytes - copied) { error = @"external-mip-payload-overrun"; return nil; }
            const uint8_t* source = payloadAt(copied, bytes);
            if (!source) { error = @"external-mip-payload-unavailable"; return nil; }
            const NSUInteger row = format == 4 ? mipWidth * 4 : ((mipWidth + 3) / 4) * BlockBytes(format);
            [texture replaceRegion:MTLRegionMake2D(0, 0, mipWidth, mipHeight) mipmapLevel:level
                         withBytes:source bytesPerRow:row];
            copied += bytes;
            mipWidth = std::max(NSUInteger(1), mipWidth / 2);
            mipHeight = std::max(NSUInteger(1), mipHeight / 2);
        }
    } @catch (NSException* exception) {
        error = [NSString stringWithFormat:@"external-metal-upload-exception: %@", exception.reason];
        return nil;
    }
    if (copied != payloadBytes) { error = @"external-mip-payload-size-mismatch"; return nil; }
    error = nil;
    return texture;
}
// The caller must synchronize with the texture's producer before requesting
// this copy. Completion proves GPU bytes, independently of Unity CPU storage.
static inline void Readback(id<MTLTexture> texture,NSDictionary* e,const uint8_t* payload,
    size_t payloadBytes,void (^done)(NSDictionary*),id<MTLCommandBuffer> provided=nil) {
    if(!done)return;
    NSUInteger w=[e[@"width"] unsignedIntegerValue],h=[e[@"height"] unsignedIntegerValue],m=[e[@"mip_count"] unsignedIntegerValue];
    const NSUInteger format=[e[@"format"] unsignedIntegerValue];
    const MTLPixelFormat metalFormat=MetalFormat(e);
    if(!texture||!payload||!w||!h||w>16384||h>16384||!m||m>15||texture.width!=w||texture.height!=h||
       texture.mipmapLevelCount!=m||!SupportedFormat(format)||texture.pixelFormat!=metalFormat||
       texture.textureType!=MTLTextureType2D||texture.sampleCount!=1) {
        done(@{@"gpuCompleted":@NO,@"matched":@NO,@"error":@"native-texture-layout-mismatch"});return;
    }
    std::vector<Level> levels;NSUInteger total=0,source=0;
    for(NSUInteger level=0;level<m;++level) {
        const NSUInteger blocksWide=format==4?w:(w+3)/4;
        const NSUInteger blocksHigh=format==4?h:(h+3)/4;
        const NSUInteger tightRow=format==4?w*4:blocksWide*BlockBytes(format);
        const NSUInteger row=(tightRow+255)&~NSUInteger(255);
        const NSUInteger sourceLevel=MipBytes(format,w,h);
        if(row>SIZE_MAX/blocksHigh||total>SIZE_MAX-row*blocksHigh||
           source>SIZE_MAX-sourceLevel) {
            done(@{@"gpuCompleted":@NO,@"matched":@NO,@"error":@"readback-size-overflow"});return;
        }
        levels.push_back({w,h,blocksWide,blocksHigh,tightRow,row,total,source});
        total+=row*blocksHigh;source+=sourceLevel;
        if(level+1<m&&w==1&&h==1){done(@{@"gpuCompleted":@NO,@"matched":@NO,@"error":@"too-many-mips"});return;}
        w=std::max(NSUInteger(1),w/2);h=std::max(NSUInteger(1),h/2);
    }
    if(source!=payloadBytes||total>4ull*1024*1024*1024) {
        done(@{@"gpuCompleted":@NO,@"matched":@NO,@"error":@"readback-size-bound"});return;
    }
    unsigned char expected[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(payload,(CC_LONG)payloadBytes,expected);
    NSString* expectedHash=Hex(expected);
    id<MTLDevice> device=texture.device;
    id<MTLBuffer> buffer=[device newBufferWithLength:total options:MTLResourceStorageModeShared];
    id<MTLCommandQueue> queue=buffer&&!provided?[device newCommandQueue]:nil;
    id<MTLCommandBuffer> cb=provided?:[queue commandBuffer];
    if(!cb){done(@{@"gpuCompleted":@NO,@"matched":@NO,@"error":@"readback-command-buffer-unavailable"});return;}
    if(!provided)cb.label=@"UFR.PCTexture.GPUReadback";
    id<MTLBlitCommandEncoder> blit=[cb blitCommandEncoder];
    blit.label=@"UFR.PCTexture.GPUReadback";
    if(!blit){done(@{@"gpuCompleted":@NO,@"matched":@NO,@"error":@"readback-allocation-failed"});return;}
    for(NSUInteger level=0;level<levels.size();++level) {
        const Level& v=levels[level];
        // Metal's compressed copy path addresses block rows. For final
        // 1/2/3-pixel mips, request one complete block; Metal clamps to the
        // texture edge as documented.
        const NSUInteger copyWidth=format==4?v.width:std::max(NSUInteger(4),v.width);
        const NSUInteger copyHeight=format==4?v.height:std::max(NSUInteger(4),v.height);
        [blit copyFromTexture:texture sourceSlice:0 sourceLevel:level sourceOrigin:MTLOriginMake(0,0,0)
            sourceSize:MTLSizeMake(copyWidth,copyHeight,1) toBuffer:buffer destinationOffset:v.offset
            destinationBytesPerRow:v.row destinationBytesPerImage:v.row*v.blocksHigh];
    }
    [blit endEncoding];
    [cb addCompletedHandler:^(id<MTLCommandBuffer> finished){@autoreleasepool{
        if(finished.status!=MTLCommandBufferStatusCompleted) {
            done(@{@"gpuCompleted":@NO,@"matched":@NO,@"commandBufferStatus":@(finished.status),
                   @"error":finished.error.localizedDescription?:@"gpu-readback-failed"});return;
        }
        CC_SHA256_CTX all;CC_SHA256_Init(&all);NSMutableArray* mips=[NSMutableArray array];
        for(NSUInteger level=0;level<levels.size();++level) {
            const Level& v=levels[level];CC_SHA256_CTX one;CC_SHA256_Init(&one);
            const NSUInteger logicalRows=v.blocksHigh;
            for(NSUInteger row=0;row<logicalRows;++row) {
                const uint8_t* bytes=(const uint8_t*)buffer.contents+v.offset+row*v.row;
                CC_SHA256_Update(&all,bytes,(CC_LONG)v.tightRow);
                CC_SHA256_Update(&one,bytes,(CC_LONG)v.tightRow);
            }
            unsigned char hash[CC_SHA256_DIGEST_LENGTH];CC_SHA256_Final(hash,&one);
            [mips addObject:@{@"level":@(level),@"width":@(v.width),@"height":@(v.height),@"sha256":Hex(hash)}];
        }
        unsigned char hash[CC_SHA256_DIGEST_LENGTH];CC_SHA256_Final(hash,&all);
        NSString* actual=Hex(hash);
        done(@{@"gpuCompleted":@YES,@"matched":@([actual isEqual:expectedHash]),@"expectedSHA256":expectedHash,
               @"gpuSHA256":actual,@"mips":mips,@"commandBufferStatus":@(finished.status),
               @"gpuStartTime":@(finished.GPUStartTime),@"gpuEndTime":@(finished.GPUEndTime),
               @"readbackBufferBytes":@(total),@"format":@(format),@"metalPixelFormat":@(metalFormat)});
    }}];
    if(!provided)[cb commit];
}
}
