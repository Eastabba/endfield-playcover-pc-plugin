#pragma once
#include "UFRFramePresent.hpp"

namespace UFRGameFGEventCopy {

// The last command before the FI event marks the output valid. A CPU signal
// used to unblock a failed FI command buffer leaves this flag cleared, so an
// already queued present can still read the original backbuffer safely.
inline bool EncodeSuccess(id<MTLCommandBuffer> cb,id<MTLBuffer> validity) {
    if(!cb||!validity||validity.length<sizeof(uint32_t))return false;
    id<MTLBlitCommandEncoder> blit=[cb blitCommandEncoder];
    if(!blit)return false;
    [blit fillBuffer:validity range:NSMakeRange(0,sizeof(uint32_t)) value:1];
    [blit endEncoding];return true;
}

inline id<MTLRenderPipelineState> CreatePipeline(id<MTLDevice> device,NSError** error) {
    NSString* source=[UFRFramePresentV1::Detail::ShaderSource() stringByAppendingString:@R"MSL(
fragment half4 ufr_fi_event_copy(UFRPresentVertex v [[stage_in]],
    texture2d<half,access::read> generated [[texture(0)]],
    texture2d<half,access::read> original [[texture(1)]],
    constant uint& valid [[buffer(0)]]) {
    uint2 p=uint2(v.position.xy);
    if(valid==0) return half4(original.read(p).rgb, half(1.0));
    return half4(generated.read(uint2(p.x,generated.get_height()-1-p.y)).rgb, half(1.0));
}
)MSL"];
    id<MTLLibrary> library=[device newLibraryWithSource:source options:nil error:error];
    if(!library)return nil;
    auto* descriptor=[MTLRenderPipelineDescriptor new];
    descriptor.vertexFunction=[library newFunctionWithName:@"ufr_present_vertex"];
    descriptor.fragmentFunction=[library newFunctionWithName:@"ufr_fi_event_copy"];
    descriptor.colorAttachments[0].pixelFormat=MTLPixelFormatBGRA8Unorm;
    return [device newRenderPipelineStateWithDescriptor:descriptor error:error];
}

inline bool Encode(id<MTLCommandBuffer> cb,id<MTLTexture> target,id<MTLTexture> generated,
    id<MTLTexture> original,id<MTLBuffer> validity,id<MTLRenderPipelineState> pipeline) {
    if(!cb||!target||!generated||!original||!validity||!pipeline||
       target.width!=generated.width||target.height!=generated.height||
       target.width!=original.width||target.height!=original.height)return false;
    auto* pass=[MTLRenderPassDescriptor renderPassDescriptor];
    pass.colorAttachments[0].texture=target;
    pass.colorAttachments[0].loadAction=MTLLoadActionDontCare;
    pass.colorAttachments[0].storeAction=MTLStoreActionStore;
    id<MTLRenderCommandEncoder> encoder=[cb renderCommandEncoderWithDescriptor:pass];
    if(!encoder)return false;
    encoder.label=@"UFR event-guarded generated or native copy";
    [encoder setRenderPipelineState:pipeline];
    [encoder setFragmentTexture:generated atIndex:0];
    [encoder setFragmentTexture:original atIndex:1];
    [encoder setFragmentBuffer:validity offset:0 atIndex:0];
    [encoder setViewport:MTLViewport{0,0,double(target.width),double(target.height),0,1}];
    [encoder setCullMode:MTLCullModeNone];
    [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
    [encoder endEncoding];return true;
}
}
