// One-shot public Metal pixel/orientation test. No game attach or capture.
#include <cstdarg>
#include <cstdio>
static void ULog(const char* format,...) {
    va_list arguments;va_start(arguments,format);
    vfprintf(stderr,format,arguments);fputc('\n',stderr);va_end(arguments);
}
#include "UFROffscreenPresent.hpp"
#include "UFRGameFGEventCopy.hpp"
#include <vector>

int main(){@autoreleasepool{
    id<MTLDevice> device=MTLCreateSystemDefaultDevice();NSError* error=nil;
    if(!device){fprintf(stderr,"No Metal device\n");return 1;}
    id<MTLRenderPipelineState> copy=UFROffscreenPresentV1::CreateCopyPipeline(device,&error);
    id<MTLRenderPipelineState> flip=UFROffscreenPresentV1::CreateFlipPipeline(device,&error);
    id<MTLRenderPipelineState> guarded=UFRGameFGEventCopy::CreatePipeline(device,&error);
    if(!copy||!flip||!guarded){fprintf(stderr,"Pipeline: %s\n",error.localizedDescription.UTF8String);return 1;}
    constexpr unsigned w=32,h=24;
    auto* td=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm width:w height:h mipmapped:NO];
    td.storageMode=MTLStorageModeShared;td.usage=MTLTextureUsageRenderTarget|MTLTextureUsageShaderRead;
    id<MTLTexture> source=[device newTextureWithDescriptor:td],correct=[device newTextureWithDescriptor:td],flipped=[device newTextureWithDescriptor:td];
    if(!source||!correct||!flipped)return 1;
    std::vector<unsigned char> pixels(w*h*4),out(pixels.size()),bad(pixels.size());
    for(unsigned y=0;y<h;y++)for(unsigned x=0;x<w;x++) {
        auto* p=pixels.data()+4*(y*w+x);p[0]=uint8_t(x*7+y);p[1]=uint8_t(y*9+x);p[2]=uint8_t(x*3+y*5);p[3]=uint8_t((x+y)%255);
    }
    [source replaceRegion:MTLRegionMake2D(0,0,w,h) mipmapLevel:0 withBytes:pixels.data() bytesPerRow:w*4];
    id<MTLCommandQueue> queue=[device newCommandQueue];id<MTLCommandBuffer> cb=[queue commandBuffer];
    if(!UFROffscreenPresentV1::EncodeCopy(cb,correct,source,copy)||
       !UFROffscreenPresentV1::EncodeFlipCopy(cb,flipped,source,flip))return 1;
    [cb commit];[cb waitUntilCompleted];
    if(cb.status!=MTLCommandBufferStatusCompleted||cb.error){fprintf(stderr,"GPU: %s\n",cb.error.localizedDescription.UTF8String);return 1;}
    [correct getBytes:out.data() bytesPerRow:w*4 fromRegion:MTLRegionMake2D(0,0,w,h) mipmapLevel:0];
    [flipped getBytes:bad.data() bytesPerRow:w*4 fromRegion:MTLRegionMake2D(0,0,w,h) mipmapLevel:0];
    unsigned mismatches=0,negativeMismatches=0,alphaBad=0;
    for(unsigned i=0;i<w*h;i++) {
        bool mismatch=false,wrong=false;
        for(unsigned c=0;c<3;c++){mismatch|=out[i*4+c]!=pixels[i*4+c];wrong|=bad[i*4+c]!=pixels[i*4+c];}
        mismatches+=mismatch;negativeMismatches+=wrong;alphaBad+=out[i*4+3]!=255;
    }
    id<MTLCommandQueue> display=[device newCommandQueue];
    unsigned eventSuccessMismatch=0,eventRescueMismatch=0;
    for(bool expectedSuccess:{true,false}){
        id<MTLSharedEvent> event=[device newSharedEvent];
        id<MTLBuffer> validity=[device newBufferWithLength:sizeof(uint32_t) options:MTLResourceStorageModeShared];
        id<MTLTexture> target=[device newTextureWithDescriptor:td];
        id<MTLCommandBuffer> pending=[display commandBuffer];
        if(!event||!validity||!target||!pending)return 1;
        *static_cast<uint32_t*>(validity.contents)=0;
        [pending encodeWaitForEvent:event value:1];
        if(!UFRGameFGEventCopy::Encode(pending,target,source,source,validity,guarded))return 1;
        [pending commit];
        if(expectedSuccess){
            id<MTLCommandBuffer> writer=[queue commandBuffer];
            if(!UFRGameFGEventCopy::EncodeSuccess(writer,validity))return 1;
            [writer encodeSignalEvent:event value:1];[writer commit];[writer waitUntilCompleted];
            if(writer.status!=MTLCommandBufferStatusCompleted||writer.error)return 1;
        } else event.signaledValue=1; // terminal FI failed before its GPU signal
        [pending waitUntilCompleted];
        if(pending.status!=MTLCommandBufferStatusCompleted||pending.error)return 1;
        [target getBytes:out.data() bytesPerRow:w*4 fromRegion:MTLRegionMake2D(0,0,w,h) mipmapLevel:0];
        unsigned& mismatched=expectedSuccess?eventSuccessMismatch:eventRescueMismatch;
        for(unsigned y=0;y<h;++y)for(unsigned x=0;x<w;++x){
            const unsigned from=4*((expectedSuccess?h-1-y:y)*w+x),to=4*(y*w+x);
            mismatched+=out[to]!=pixels[from]||out[to+1]!=pixels[from+1]||
                out[to+2]!=pixels[from+2]||out[to+3]!=255;
        }
    }
    CAMetalLayer* layer=[CAMetalLayer layer];layer.device=device;layer.pixelFormat=MTLPixelFormatBGRA8Unorm;
    layer.drawableSize=CGSizeMake(3928,2466);layer.maximumDrawableCount=3;layer.framebufferOnly=NO;layer.allowsNextDrawableTimeout=YES;
    UFRFramePresentV1::Options options;options.maximumSourceFrames=120;options.maximumSeconds=8;
    options.width=3928;options.height=2466;
    auto presenter=UFROffscreenPresentV1::Presenter::Create(device,layer,options,
        ^bool(id<CAMetalDrawable>,id<MTLTexture>,double,bool,id<MTLEvent>,uint64_t,MTLCommandBufferHandler){return false;},&error);
    if(!presenter){fprintf(stderr,"Pool: %s\n",error.localizedDescription.UTF8String);return 1;}
    uint64_t own=[presenter->status()[@"ownAllocatedBytes"] unsignedLongLongValue];
    if(!presenter->arm(CACurrentMediaTime()))return 1;
    @autoreleasepool {
        id<CAMetalDrawable> adapter=presenter->sourceFactory()(layer);
        if(!adapter||adapter.texture.width!=3928||adapter.texture.height!=2466||adapter.presentedTime!=0)return 1;
        if(![adapter isKindOfClass:[UFROffscreenDrawableV1 class]])return 1;
    }
    presenter->stop();uint64_t remaining=[presenter->status()[@"ownAllocatedBytes"] unsignedLongLongValue];
    NSDictionary* result=@{@"device":device.name,@"gpuStatus":@(cb.status),@"gpuError":cb.error.localizedDescription?:(id)[NSNull null],
        @"gpuDurationMs":@((cb.GPUEndTime-cb.GPUStartTime)*1000),@"pixels":@(w*h),@"RGBMismatchPixels":@(mismatches),
        @"alphaNotOpaquePixels":@(alphaBad),@"wrongYFlipControlMismatchPixels":@(negativeMismatches),
        @"eventSuccessMismatchPixels":@(eventSuccessMismatch),@"eventCPURescueMismatchPixels":@(eventRescueMismatch),
        @"actual3928x2466SixTexturePoolBytes":@(own),@"poolOwnLimitBytes":@(UFROffscreenPresentV1::Detail::kOwnLimit),
        @"poolAfterStopBytes":@(remaining),@"scope":@"One-shot real Metal copy and real owned texture allocation; no display/120 claim"};
    NSData* data=[NSJSONSerialization dataWithJSONObject:result options:NSJSONWritingPrettyPrinted error:nullptr];
    fwrite(data.bytes,1,data.length,stdout);puts("");
    return mismatches==0&&alphaBad==0&&negativeMismatches>0&&eventSuccessMismatch==0&&eventRescueMismatch==0&&
        own>0&&own<=UFROffscreenPresentV1::Detail::kOwnLimit&&remaining==0?0:1;
}}
