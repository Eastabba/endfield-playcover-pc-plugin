#import "../UFRPCTextureGPU.hpp"
#include <cstdio>
static bool CompressedCase(id<MTLDevice> device,MTLPixelFormat pixelFormat,NSUInteger unityFormat,
    bool linear,const char* label,const uint8_t* payload,NSUInteger payloadBytes) {
    @autoreleasepool {
        auto descriptor=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:pixelFormat width:4 height:4 mipmapped:NO];
        descriptor.storageMode=MTLStorageModePrivate;descriptor.usage=MTLTextureUsageShaderRead;
        id<MTLTexture> texture=[device newTextureWithDescriptor:descriptor];
        id<MTLBuffer> staging=[device newBufferWithLength:payloadBytes options:MTLResourceStorageModeShared];
        if(!texture||!staging)return false;
        memcpy(staging.contents,payload,payloadBytes);
        id<MTLCommandQueue> queue=[device newCommandQueue];id<MTLCommandBuffer> cb=[queue commandBuffer];
        id<MTLBlitCommandEncoder> encoder=[cb blitCommandEncoder];
        [encoder copyFromBuffer:staging sourceOffset:0 sourceBytesPerRow:payloadBytes sourceBytesPerImage:payloadBytes
            sourceSize:MTLSizeMake(4,4,1) toTexture:texture destinationSlice:0 destinationLevel:0
            destinationOrigin:MTLOriginMake(0,0,0)];
        [encoder endEncoding];[cb commit];[cb waitUntilCompleted];
        if(cb.status!=MTLCommandBufferStatusCompleted)return false;
        dispatch_semaphore_t sem=dispatch_semaphore_create(0);__block NSDictionary* result=nil;
        NSDictionary* layout=@{ @"width":@4,@"height":@4,@"mip_count":@1,@"format":@(unityFormat),@"linear":@(linear) };
        UFRPCTextureGPUV1::Readback(texture,layout,payload,payloadBytes,^(NSDictionary* r){result=r;dispatch_semaphore_signal(sem);});
        bool waited=dispatch_semaphore_wait(sem,dispatch_time(DISPATCH_TIME_NOW,10*NSEC_PER_SEC))==0;
        bool pass=waited&&[result[@"gpuCompleted"] boolValue]&&[result[@"matched"] boolValue]&&
            [result[@"format"] unsignedIntegerValue]==unityFormat&&
            [result[@"metalPixelFormat"] unsignedIntegerValue]==pixelFormat;
        fprintf(stdout,"GPU exact private %s compressed readback: %s\n",label,pass?"PASS":"FAIL");
        if(!pass&&result)fprintf(stderr,"%s result: %s\n",label,result.description.UTF8String);
        return pass;
    }
}
int main(){@autoreleasepool{
    id<MTLDevice> device=MTLCreateSystemDefaultDevice();if(!device){fprintf(stderr,"No Metal device\n");return 2;}
    const uint8_t pixels[20]={255,0,0,255,0,255,0,255,0,0,255,255,255,255,255,255,30,60,90,255};
    auto descriptor=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA8Unorm width:2 height:2 mipmapped:YES];
    descriptor.storageMode=MTLStorageModePrivate;descriptor.usage=MTLTextureUsageShaderRead;
    id<MTLTexture> texture=[device newTextureWithDescriptor:descriptor];
    id<MTLBuffer> staging=[device newBufferWithLength:768 options:MTLResourceStorageModeShared];
    uint8_t* dst=(uint8_t*)staging.contents;memcpy(dst,pixels,8);memcpy(dst+256,pixels+8,8);memcpy(dst+512,pixels+16,4);
    id<MTLCommandQueue> queue=[device newCommandQueue];id<MTLCommandBuffer> cb=[queue commandBuffer];
    id<MTLBlitCommandEncoder> encoder=[cb blitCommandEncoder];
    [encoder copyFromBuffer:staging sourceOffset:0 sourceBytesPerRow:256 sourceBytesPerImage:512 sourceSize:MTLSizeMake(2,2,1) toTexture:texture destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0,0,0)];
    [encoder copyFromBuffer:staging sourceOffset:512 sourceBytesPerRow:256 sourceBytesPerImage:256 sourceSize:MTLSizeMake(1,1,1) toTexture:texture destinationSlice:0 destinationLevel:1 destinationOrigin:MTLOriginMake(0,0,0)];
    [encoder endEncoding];[cb commit];[cb waitUntilCompleted];
    if(cb.status!=MTLCommandBufferStatusCompleted)return 2;
    dispatch_semaphore_t sem=dispatch_semaphore_create(0);__block NSDictionary* result=nil;
    NSDictionary* layout=@{@"width":@2,@"height":@2,@"mip_count":@2,@"format":@4,@"linear":@YES};
    UFRPCTextureGPUV1::Readback(texture,layout,pixels,20,^(NSDictionary* r){result=r;dispatch_semaphore_signal(sem);});
    bool waited=dispatch_semaphore_wait(sem,dispatch_time(DISPATCH_TIME_NOW,10*NSEC_PER_SEC))==0;
    bool pass=waited&&[result[@"gpuCompleted"] boolValue]&&[result[@"matched"] boolValue]&&[result[@"mips"] count]==2;
    fprintf(stdout,"GPU exact private RGBA mip readback: %s\n",pass?"PASS":"FAIL");
    if(!pass)return 1;
    uint8_t wrong[20];memcpy(wrong,pixels,20);wrong[19]^=1;result=nil;
    UFRPCTextureGPUV1::Readback(texture,layout,wrong,20,^(NSDictionary* r){result=r;dispatch_semaphore_signal(sem);});
    waited=dispatch_semaphore_wait(sem,dispatch_time(DISPATCH_TIME_NOW,10*NSEC_PER_SEC))==0;
    pass=waited&&[result[@"gpuCompleted"] boolValue]&&![result[@"matched"] boolValue];
    fprintf(stdout,"GPU changed last mip detected: %s\n",pass?"PASS":"FAIL");if(!pass)return 1;
    id<MTLCommandBuffer> supplied=[queue commandBuffer];result=nil;
    UFRPCTextureGPUV1::Readback(texture,layout,pixels,20,
        ^(NSDictionary* r){result=r;dispatch_semaphore_signal(sem);},supplied);
    if(supplied.status!=MTLCommandBufferStatusNotEnqueued||result){fprintf(stderr,"FAIL caller commit ownership\n");return 1;}
    [supplied commit];waited=dispatch_semaphore_wait(sem,dispatch_time(DISPATCH_TIME_NOW,10*NSEC_PER_SEC))==0;
    pass=waited&&[result[@"gpuCompleted"] boolValue]&&[result[@"matched"] boolValue];
    fprintf(stdout,"GPU readback uses caller-owned command buffer: %s\n",pass?"PASS":"FAIL");if(!pass)return 1;
    if(!device.supportsBCTextureCompression){fprintf(stdout,"GPU compressed readback: SKIP (device lacks BC support)\n");return 0;}
    const uint8_t bc4[8]={0,1,2,3,4,5,6,7};
    const uint8_t bc5[16]={0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15};
    const uint8_t bc7[16]={15,14,13,12,11,10,9,8,7,6,5,4,3,2,1,0};
    if(!CompressedCase(device,MTLPixelFormatBC4_RUnorm,26,true,"BC4",bc4,sizeof(bc4)))return 1;
    if(!CompressedCase(device,MTLPixelFormatBC5_RGUnorm,27,true,"BC5",bc5,sizeof(bc5)))return 1;
    if(!CompressedCase(device,MTLPixelFormatBC7_RGBAUnorm_sRGB,25,false,"BC7",bc7,sizeof(bc7)))return 1;
    return 0;
}}
