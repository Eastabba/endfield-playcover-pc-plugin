#pragma once

// Explicit, finite API27 split stream. This file installs no hook/initializer,
// and never commits, enqueues, waits, reads back, or presents a command buffer.
//
// Stream::create(device,&error), then arm(sourceBudget,&error,seconds=30):
//   1..1800 real source frames, <=30 native monotonic seconds, once per instance.
// freeze(cb,sceneRGBA8,storedD32FS8,packedRGB10A2,camera,ordinal,time,&ticket,&error)
//   is called AFTER Spatial/producers end and BEFORE the final/UI pass opens.
//   It registers completion first, then owns independent raw-orientation color,
//   decoded RG16Float motion and extracted D32 before game pool reuse.
// finish(theSameCB,ticket,uiOrFinalTexture,uiFlipY,uiTextureComposited,&result,&error)
//   is called AFTER final/UI/recovery encoders end, BEFORE the UI pool is reused.
//   It copies/converts UI or an already composited final color into RGBA8 in
//   raw scene orientation. uiTextureComposited=NO accepts pure premultiplied
//   RGBA8 UI. YES accepts a final RGBA8/BGRA8 or 10-bit RGB(A) texture and does
//   not extract alpha. Set uiFlipY=true for either game final-orientation input.
//
// Both boundaries require ZERO open encoders; Metal exposes no safe query for
// this, so the caller must prove it. The caller supplies exact GPU matrices,
// matching stored source fields, every real source ordinal (also missed frames),
// native monotonic source timestamps and a nonzero continuity ID for scene cuts.
// Accepted source CBs use one serial queue, one source per CB, and the previous
// CB must be enqueued before the next freeze. Ordinals are consecutive, delta
// time is positive and <=.1 seconds, and projection metadata/matrix is stable.
// Camera world-to-view may change. Call reset for a deliberate history break.
//
// Result.kind is Seed / Warmup (first two FI submissions) / Candidate. Every
// successful finish returns a raw-scene-orientation output lease. Seed explicitly
// composites current+UI; warmup/candidate use MetalFX. Candidate is an eligibility
// label, NEVER a numerical/visual quality verdict. Presentation policy remains
// the caller's responsibility. OutputLease::texture() is borrowed: keep the lease
// alive through completion of EVERY GPU consumer, including presentation work.
// Private textures return to a bounded format/size/usage pool only after every
// result, work and lease owner releases them. A pooled texture can be reused only
// after that last ownership release and the source CB's real terminal completion.
//
// reset cancels a pending ticket and clears history while preserving consumed
// source count, original deadline and queue. stop is permanent. Contract errors
// and GPU/encode failures stop the stream. Capacity rejection clears history and
// can recover after completions/lease release within the SAME finite window.
// At most four source CBs can be pending; own live resources are capped at 768 MiB
// (source/game allocations and opaque MetalFX internals excluded). Completion
// owns all input resources, scratch and pipelines until actual CB completion;
// stop/reset/destruction cannot release in-flight work. They invalidate the pool
// generation and drain available entries. In-flight resources from the old
// generation are destroyed on their last release instead of re-entering a new
// pool, so explicit stop/reset reaches zero own bytes once real work and external
// leases are gone. A discarded, never-submitted CB abandons its ticket ONLY when
// its actual completion-handler owner releases the hold; death of a validation
// wrapper does not prove that.
// Until then its resources remain held, without claiming GPU completion. There
// is no strong CB capture or raw `this` capture. A nonterminal teardown callback
// is ignored without consuming the hold; only Completed/Error publishes completion.

#include <cstdint>
#include <cmath>

namespace UFRGameFrameInterpolationStreamV1 {
enum class FrameKind { Seed, Warmup, Candidate };
enum class Reject {
    None, InvalidArm, NotArmed, Stopped, Exhausted, Expired, InvalidSource,
    MissingFinish, WrongTicket, WrongCommandBuffer, QueueChanged,
    Discontinuity, PreviousNotEnqueued
};
namespace Detail {
struct Source {
    uintptr_t commandBuffer = 0, queue = 0;
    uint64_t ordinal = 0;
    double time = 0, now = 0;
    bool previousEnqueued = true, projectionContinuous = true, previousBufferAlive = true;
};
struct Reservation {
    uint64_t token = 0, ordinal = 0, previousOrdinal = 0;
    double time = 0, deltaTime = 0;
    unsigned sourceIndex = 0, fiSubmission = 0;
    FrameKind kind = FrameKind::Seed;
};
// CPU state machine used by the actual split encoder; no Metal stand-in.
class Policy final {
public:
    Reject arm(unsigned sources, double seconds, double now) {
        if (_everArmed || _stopped || sources<1 || sources>1800 || !std::isfinite(seconds) ||
            seconds<=0 || seconds>30 || !std::isfinite(now) || now<=0)
            return Reject::InvalidArm;
        _sourceLimit=sources; _duration=seconds; _armedAt=now; _unbounded=false; _everArmed=true;
        return Reject::None;
    }
    Reject armProduct(double now) {
        if (_everArmed || _stopped || !std::isfinite(now) || now<=0) return Reject::InvalidArm;
        _sourceLimit=UINT32_MAX; _duration=INFINITY; _armedAt=now; _unbounded=true; _everArmed=true;
        return Reject::None;
    }
    Reject freeze(const Source &source, Reservation *out) {
        if (out) *out={};
        if (!_everArmed) return Reject::NotArmed;
        if (_stopped) return Reject::Stopped;
        if (_active.token) return reject(Reject::MissingFinish);
            if (!_unbounded && _sources==_sourceLimit) return Reject::Exhausted;
        if (!inWindow(source.now)) return reject(Reject::Expired);
        if (!out || !source.commandBuffer || !source.queue || !source.ordinal ||
            source.ordinal==UINT64_MAX || !std::isfinite(source.time) || source.time<=0)
            return reject(Reject::InvalidSource);
        if (_queue && source.queue!=_queue) return reject(Reject::QueueChanged);
        if (_sources&&!source.previousEnqueued) return reject(Reject::PreviousNotEnqueued);
        if (_history) {
            // ObjC pointer addresses can recur after a completed CB dies. Only
            // a still-live previous object proves illegal reuse of the same CB.
            if (source.previousBufferAlive&&source.commandBuffer==_previousBuffer)
                return reject(Reject::WrongCommandBuffer);
            // A producer can miss a render ordinal while the source timestamp
            // remains valid. The interpolator already receives deltaTime, so
            // only a non-monotonic ordinal is a history discontinuity; a
            // forward gap is a dropped source frame, not a scene cut.
            if (source.ordinal<=_previousOrdinal || source.time<=_previousTime ||
                source.time-_previousTime>.1 || !source.projectionContinuous)
                return reject(Reject::Discontinuity);
        }
        _active.token=++_serial; _active.ordinal=source.ordinal;
        _active.previousOrdinal=_history?_previousOrdinal:0;
        _active.time=source.time; _active.deltaTime=_history?source.time-_previousTime:0;
        _active.sourceIndex=_sources++; _active.fiSubmission=_issued;
        _active.kind=!_history?FrameKind::Seed:(_issued<2?FrameKind::Warmup:FrameKind::Candidate);
        _activeBuffer=source.commandBuffer; _queue=source.queue; *out=_active;
        return Reject::None;
    }
    Reject finish(uint64_t token, uintptr_t buffer, double now) {
        if (!_everArmed) return Reject::NotArmed;
        if (_stopped) return Reject::Stopped;
        if (!inWindow(now)) return reject(Reject::Expired);
        if (!token || token!=_active.token) return reject(Reject::WrongTicket);
        if (buffer!=_activeBuffer) return reject(Reject::WrongCommandBuffer);
        _history=true; _previousOrdinal=_active.ordinal; _previousTime=_active.time;
        _previousBuffer=_activeBuffer;
        if (_active.kind!=FrameKind::Seed) ++_issued;
        _active={}; _activeBuffer=0;
        return Reject::None;
    }
    // Reset deliberately keeps the original clock and consumed source count.
    void reset() { _active={}; _activeBuffer=0; _history=false; _issued=0; }
    void stop() { reset(); _stopped=true; }
    bool armed() const { return _everArmed&&!_stopped&&(_unbounded||_sources<_sourceLimit); }
    bool exhausted() const { return !_unbounded&&_everArmed&&_sources==_sourceLimit; }
    bool timeAvailable(double now) const { return _everArmed&&inWindow(now); }
private:
    bool inWindow(double now) const {
        return _unbounded || (std::isfinite(now)&&now>=_armedAt&&now-_armedAt<=_duration);
    }
    Reject reject(Reject reason) { stop(); return reason; }
    Reservation _active;
    uintptr_t _activeBuffer=0, _previousBuffer=0, _queue=0;
    uint64_t _serial=0, _previousOrdinal=0;
    double _armedAt=0, _duration=0, _previousTime=0;
    unsigned _sources=0, _sourceLimit=0, _issued=0;
    bool _everArmed=false, _stopped=false, _history=false, _unbounded=false;
};
} // namespace Detail
} // namespace UFRGameFrameInterpolationStreamV1

#include "UFRGameFrameInterpolation.hpp"
#include <time.h>

namespace UFRGameFrameInterpolationStreamV1 {
using CameraSnapshot = UFRGameFrameInterpolationV1::CameraSnapshot;
namespace Existing = UFRGameFrameInterpolationV1::Detail;
constexpr unsigned kMaximumPendingSources = UFRGameFrameInterpolationV1::kMaximumPendingSources;
constexpr uint64_t kMaximumOwnBytes = UFRGameFrameInterpolationV1::kMaximumOwnBytes;
constexpr NSUInteger kColorWidth = UFRGameFrameInterpolationV1::kColorWidth;
constexpr NSUInteger kColorHeight = UFRGameFrameInterpolationV1::kColorHeight;
constexpr NSUInteger kFieldWidth = UFRGameFrameInterpolationV1::kFieldWidth;
constexpr NSUInteger kFieldHeight = UFRGameFrameInterpolationV1::kFieldHeight;

// Only dimensions observed in the 1.6.3 render graph are accepted.  The
// legacy 2016x1260 fixture remains the default for existing callers.
inline bool SupportedFieldDimensions(NSUInteger width, NSUInteger height) {
    return ufr_fg_field_dimensions_supported(width,height);
}

enum class ErrorCode : NSInteger {
    Unsupported=1, Factory=2, Pipeline=3, NotArmed=4, InvalidInput=5,
    Discontinuity=6, Allocation=7, Encoding=8, Exhausted=9, Busy=10,
    WrongPhase=11, Deadline=12
};

namespace Detail {
inline double NativeTime() {
    timespec value{};
    return clock_gettime(CLOCK_MONOTONIC_RAW,&value)==0 ?
        double(value.tv_sec)+double(value.tv_nsec)*1.e-9 : NAN;
}
inline bool Fail(NSError **error, ErrorCode code, NSString *message) {
    if(error)*error=[NSError errorWithDomain:@"UFRGameFrameInterpolationStreamV1"
        code:static_cast<NSInteger>(code) userInfo:@{NSLocalizedDescriptionKey:message}];
    return false;
}
inline NSString *KindName(FrameKind kind) {
    switch(kind) {
        case FrameKind::Seed: return @"seed-current-plus-UI";
        case FrameKind::Warmup: return @"FI-history-warmup";
        case FrameKind::Candidate: return @"FI-candidate-unverified";
    }
}
inline bool SameProjection(const CameraSnapshot &a, const CameraSnapshot &b) {
    if(a.continuityID!=b.continuityID || a.depthReversed!=b.depthReversed ||
        !(std::abs(a.nearPlane-b.nearPlane)<=1.e-5f) ||
        !(std::abs(a.farPlane-b.farPlane)<=1.e-6f*std::max(a.farPlane,b.farPlane)) ||
        !(std::abs(a.aspectRatio-b.aspectRatio)<=1.e-4f) ||
        !(std::abs(a.fieldOfViewDegrees-b.fieldOfViewDegrees)<=3.f) ||
        std::signbit(a.viewToClip.columns[1].y)!=std::signbit(b.viewToClip.columns[1].y) ||
        !Existing::ProjectionMatchesCamera(a) || !Existing::ProjectionMatchesCamera(b))
        return false;
    for(unsigned c=0;c<4;++c)for(unsigned r=0;r<4;++r) {
        if((c==0&&r==0)||(c==1&&r==1))continue;
        if(std::abs(a.viewToClip.columns[c][r]-b.viewToClip.columns[c][r])>1.e-4f)return false;
    }
    return true;
}
inline bool PolicyFailure(NSError **error, Reject reason) {
    ErrorCode code=ErrorCode::WrongPhase; NSString *message=nil;
    switch(reason) {
        case Reject::None: return true;
        case Reject::InvalidArm: code=ErrorCode::InvalidInput; message=@"Arm once with 1..1800 sources and a finite duration in (0,30] seconds"; break;
        case Reject::NotArmed: code=ErrorCode::NotArmed; message=@"Stream has not been armed"; break;
        case Reject::Stopped: code=ErrorCode::NotArmed; message=@"Stream is permanently stopped"; break;
        case Reject::Exhausted: code=ErrorCode::Exhausted; message=@"Finite source budget exhausted"; break;
        case Reject::Expired: code=ErrorCode::Deadline; message=@"Original native monotonic stream deadline expired"; break;
        case Reject::InvalidSource: code=ErrorCode::InvalidInput; message=@"Nonzero source ordinal, finite monotonic time, CB and queue are required"; break;
        case Reject::MissingFinish: message=@"Previous freeze was not finished; ticket discarded and stream stopped"; break;
        case Reject::WrongTicket: message=@"Ticket is stale, foreign, already finished or reset; stream stopped"; break;
        case Reject::WrongCommandBuffer: message=@"finish requires its original unqueued CB; each real source requires a distinct CB"; break;
        case Reject::QueueChanged: code=ErrorCode::Discontinuity; message=@"Serial source command queue changed; stream stopped"; break;
        case Reject::Discontinuity: code=ErrorCode::Discontinuity; message=@"Source ordinal/time/continuity/projection discontinuity; stream stopped"; break;
        case Reject::PreviousNotEnqueued: code=ErrorCode::Discontinuity; message=@"Previous source CB was not enqueued first or did not complete successfully"; break;
    }
    return Fail(error,code,message);
}
inline bool ExactCompositedFinalSource(id<MTLTexture> texture,id<MTLDevice> device,
                                       NSUInteger width,NSUInteger height) {
    if(!texture||texture.device!=device||texture.width!=width||texture.height!=height||
        texture.depth!=1||texture.textureType!=MTLTextureType2D||texture.sampleCount!=1||
        texture.arrayLength!=1||texture.mipmapLevelCount!=1||texture.framebufferOnly||
        !(texture.usage&MTLTextureUsageShaderRead)||
        texture.hazardTrackingMode==MTLHazardTrackingModeUntracked||texture.parentTexture||
        texture.buffer||texture.heap||texture.isAliasable)
        return false;
    const MTLStorageMode storage=texture.storageMode;
    bool managed=false;
#if TARGET_OS_OSX || TARGET_OS_MACCATALYST
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    managed=storage==MTLStorageModeManaged;
#pragma clang diagnostic pop
#endif
    if(storage!=MTLStorageModePrivate&&storage!=MTLStorageModeShared&&!managed)
        return false;
    const MTLPixelFormat format=texture.pixelFormat;
    return format==MTLPixelFormatRGBA8Unorm||format==MTLPixelFormatBGRA8Unorm||
        format==MTLPixelFormatRGB10A2Unorm||format==MTLPixelFormatBGR10A2Unorm;
}
inline bool ExactUISource(id<MTLTexture> texture,id<MTLDevice> device,NSUInteger width,
                          NSUInteger height,bool composited) {
    if(composited)return ExactCompositedFinalSource(texture,device,width,height);
    return Existing::ExactInput(texture,device,MTLPixelFormatRGBA8Unorm,width,height);
}
inline NSString *ShaderSource() {
    return [Existing::ShaderSource() stringByAppendingString:@R"UFRSTREAM(
kernel void ufr_stream_ui_copy(texture2d<float,access::read> source [[texture(0)]],
    texture2d<float,access::write> target [[texture(1)]],
    constant uint &flipY [[buffer(0)]],uint2 p [[thread_position_in_grid]]) {
    if(p.x>=target.get_width() || p.y>=target.get_height())return;
    uint2 q=uint2(p.x,flipY?target.get_height()-1-p.y:p.y);
    target.write(source.read(q),p);
}
fragment float4 ufr_stream_ui_copy_fragment(float4 pos [[position]],
    texture2d<float,access::read> source [[texture(0)]],
    constant uint &flipY [[buffer(0)]]) {
    uint2 p=uint2(pos.xy);
    uint h=source.get_height();
    uint2 q=uint2(min(p.x,source.get_width()-1),flipY?(h-1-min(p.y,h-1)):min(p.y,h-1));
    return source.read(q);
}
kernel void ufr_stream_seed_composite(texture2d<float,access::read> scene [[texture(0)]],
    texture2d<float,access::read> ui [[texture(1)]],
    texture2d<float,access::write> target [[texture(2)]],uint2 p [[thread_position_in_grid]]) {
    if(p.x>=target.get_width() || p.y>=target.get_height())return;
    float4 c=scene.read(p),u=ui.read(p);
    target.write(u+c*(1-u.a),p);
}
)UFRSTREAM"];
}
} // namespace Detail

// Read the non-atomic completion fields only after completed.load(acquire),
// which publishes only a terminal Completed/Error command-buffer status.
// abandoned means no real completion was observed; it never authorizes reads.
struct Completion final {
    std::atomic<bool> completed{false}, abandoned{false};
    bool gpuSucceeded=false, freezeEncoded=false, finishEncoded=false, cancelled=false;
    MTLCommandBufferStatus status=MTLCommandBufferStatusNotEnqueued;
    __strong NSString *error=nil;
    double gpuStartTime=0, gpuEndTime=0;
    uint64_t liveOwnBytesAfterCompletion=0;
};

class OutputLease final {
public:
    id<MTLTexture> texture() const { return _texture ? _texture->value : nil; }
    std::shared_ptr<const Completion> completion() const { return _completion; }
private:
    std::shared_ptr<Existing::OwnedTexture> _texture;
    std::shared_ptr<Completion> _completion;
    friend class Stream;
};

struct Ticket final {
    FrameKind kind=FrameKind::Seed;
    uint64_t sceneOrdinal=0;
    __strong NSDictionary *metadata=nil;
    std::shared_ptr<Completion> completion;
private:
    uint64_t _token=0;
    std::weak_ptr<void> _owner;
    friend class Stream;
};
struct Result final {
    FrameKind kind=FrameKind::Seed;
    uint64_t sceneOrdinal=0;
    __strong NSDictionary *metadata=nil;
    std::shared_ptr<Completion> completion;
    // Product mode carries the owned FI inputs past the game-CB finish. The
    // bridge uses this opaque payload only after the game CB is terminal and
    // encodes MetalFX into a fresh CB on the same command queue.
    std::shared_ptr<void> independentContext;
    std::shared_ptr<Completion> independentCompletion;
    std::shared_ptr<OutputLease> output;
    bool interpolationCandidate() const { return kind==FrameKind::Candidate; }
};

class API_AVAILABLE(macos(27.0),ios(27.0),macCatalyst(27.0)) Stream final {
    struct ProductContext;
public:
    static std::unique_ptr<Stream> create(id<MTLDevice> device,NSError **error) {
        return createInternal(device,kColorWidth,kColorHeight,kFieldWidth,kFieldHeight,true,error);
    }
    // Legacy field-only entry retains the original 3024x1890 color/output.
    static std::unique_ptr<Stream> create(id<MTLDevice> device,NSError **error,
                                          NSUInteger fieldWidth,NSUInteger fieldHeight) {
        return createInternal(device,kColorWidth,kColorHeight,fieldWidth,fieldHeight,true,error);
    }
    static std::unique_ptr<Stream> create(id<MTLDevice> device,NSUInteger colorWidth,
                                          NSUInteger colorHeight,NSUInteger fieldWidth,
                                          NSUInteger fieldHeight,NSError **error,
                                          id linkedScaler=nil) {
        return createInternal(device,colorWidth,colorHeight,fieldWidth,fieldHeight,true,error,linkedScaler);
    }
private:
    static std::unique_ptr<Stream> createInternal(id<MTLDevice> device,NSUInteger colorWidth,
        NSUInteger colorHeight,NSUInteger fieldWidth,NSUInteger fieldHeight,
        bool requiresPrevColorTexture,NSError **error,id linkedScaler=nil) {
        if(error)*error=nil;
        if(!device){Detail::Fail(error,ErrorCode::Unsupported,@"A real Metal device is required");return {};}
        if(!ufr_fg_dynamic_dimensions_supported(colorWidth,colorHeight,fieldWidth,fieldHeight)) {
            Detail::Fail(error,ErrorCode::Unsupported,@"Unsupported dynamic FI color/field geometry");return {};
        }
        @try {
            try {
                if(![MTLFXFrameInterpolatorDescriptor supportsDevice:device]) {
                    Detail::Fail(error,ErrorCode::Unsupported,@"Device has no MetalFX FI support");return {};
                }
                auto stream=std::unique_ptr<Stream>(new Stream());
                auto s=std::make_shared<State>(); stream->_state=s;
                s->device=device; s->budget=std::make_shared<Existing::Budget>();
                s->budget->setTexturePoolEnabled(true);
                s->colorWidth=colorWidth; s->colorHeight=colorHeight;
                s->fieldWidth=fieldWidth; s->fieldHeight=fieldHeight;
                s->requiresPrevColorTexture=requiresPrevColorTexture;
                auto *descriptor=[MTLFXFrameInterpolatorDescriptor new];
                descriptor.colorTextureFormat=MTLPixelFormatRGBA8Unorm;
                descriptor.outputTextureFormat=MTLPixelFormatRGBA8Unorm;
                descriptor.uiTextureFormat=MTLPixelFormatRGBA8Unorm;
                descriptor.depthTextureFormat=MTLPixelFormatDepth32Float;
                descriptor.motionTextureFormat=MTLPixelFormatRG16Float;
                descriptor.inputWidth=fieldWidth; descriptor.inputHeight=fieldHeight;
                descriptor.outputWidth=colorWidth; descriptor.outputHeight=colorHeight;
                descriptor.requiresPrevColorTexture=requiresPrevColorTexture;
                descriptor.distortionTextureEnabled=NO;
                if(linkedScaler && [linkedScaler conformsToProtocol:@protocol(MTLFXFrameInterpolatableScaler)]) {
                    descriptor.scaler=(id<MTLFXFrameInterpolatableScaler>)linkedScaler;
                    s->linkedScalerActive=true;
                } else {
                    descriptor.scaler=nil;
                    s->linkedScalerActive=false;
                }
                s->fi=[descriptor newFrameInterpolatorWithDevice:device];
                id<MTLFXFrameInterpolator> fi=s->fi;
                const bool validDepthFmt = fi &&
                    (fi.depthTextureFormat==MTLPixelFormatDepth32Float ||
                     (s->linkedScalerActive && fi.depthTextureFormat==MTLPixelFormatDepth32Float_Stencil8));
                if(!fi || fi.colorTextureFormat!=MTLPixelFormatRGBA8Unorm ||
                    fi.outputTextureFormat!=MTLPixelFormatRGBA8Unorm ||
                    fi.uiTextureFormat!=MTLPixelFormatRGBA8Unorm ||
                    !validDepthFmt ||
                    fi.motionTextureFormat!=MTLPixelFormatRG16Float ||
                    fi.inputWidth!=fieldWidth || fi.inputHeight!=fieldHeight ||
                    fi.outputWidth!=colorWidth || fi.outputHeight!=colorHeight) {
                    Detail::Fail(error,ErrorCode::Factory,@"Exact mixed-size RGBA8 UI/color/output, D32 and RG16 factory was nil or mismatched");return {};
                }
                s->depthFormat=fi.depthTextureFormat;
                NSError *pipelineError=nil;
                id<MTLLibrary> library=[device newLibraryWithSource:Detail::ShaderSource() options:nil error:&pipelineError];
                const auto compute=[&](NSString *name)->id<MTLComputePipelineState> {
                    id<MTLFunction> function=[library newFunctionWithName:name];
                    return function?[device newComputePipelineStateWithFunction:function error:&pipelineError]:nil;
                };
                s->unpack=compute(@"ufr_fi_v1_unpack");
                s->uiCopy=compute(@"ufr_stream_ui_copy");
                s->seedComposite=compute(@"ufr_stream_seed_composite");
                auto *uiRenderDesc=[MTLRenderPipelineDescriptor new];
                uiRenderDesc.vertexFunction=[library newFunctionWithName:@"ufr_fi_v1_depth_vertex"];
                uiRenderDesc.fragmentFunction=[library newFunctionWithName:@"ufr_stream_ui_copy_fragment"];
                uiRenderDesc.colorAttachments[0].pixelFormat=MTLPixelFormatRGBA8Unorm;
                if(uiRenderDesc.vertexFunction && uiRenderDesc.fragmentFunction &&
                   (s->fi.uiTextureUsage & MTLTextureUsageShaderWrite)==0) {
                    s->uiCopyRender=[device newRenderPipelineStateWithDescriptor:uiRenderDesc error:&pipelineError];
                }
                auto *depth=[MTLRenderPipelineDescriptor new];
                depth.vertexFunction=[library newFunctionWithName:@"ufr_fi_v1_depth_vertex"];
                depth.fragmentFunction=[library newFunctionWithName:@"ufr_fi_v1_depth_fragment"];
                depth.depthAttachmentPixelFormat=MTLPixelFormatDepth32Float;
                if(depth.vertexFunction&&depth.fragmentFunction)
                    s->depthCopy=[device newRenderPipelineStateWithDescriptor:depth error:&pipelineError];
                auto *ds=[MTLDepthStencilDescriptor new];
                ds.depthCompareFunction=MTLCompareFunctionAlways; ds.depthWriteEnabled=YES;
                s->depthState=[device newDepthStencilStateWithDescriptor:ds];
                if(!s->unpack||!s->uiCopy||!s->seedComposite||!s->depthCopy||!s->depthState) {
                    Detail::Fail(error,ErrorCode::Pipeline,pipelineError.localizedDescription?:@"Split conversion pipeline factory failed");return {};
                }
                return stream;
            } catch(const std::bad_alloc &) {
                Detail::Fail(error,ErrorCode::Allocation,@"CPU allocation failed while creating split stream");return {};
            }
        } @catch(NSException *exception) {
            Detail::Fail(error,ErrorCode::Factory,exception.reason?:@"MetalFX split stream factory exception");return {};
        }
    }

public:
    ~Stream() { if(_state)stop(); }
    Stream(const Stream &)=delete;
    Stream &operator=(const Stream &)=delete;

    bool arm(unsigned sourceFrameBudget,NSError **error,double maximumDurationSeconds=30.0) {
        if(error)*error=nil;
        auto s=_state; std::lock_guard<std::mutex> lock(s->mutex);
        const Reject reason=s->policy.arm(sourceFrameBudget,maximumDurationSeconds,Detail::NativeTime());
        s->budget->armed.store(s->policy.armed()&&!s->budget->failed.load(std::memory_order_acquire),std::memory_order_release);
        return Detail::PolicyFailure(error,reason);
    }
    bool armProduct(NSError **error) {
        if(error)*error=nil;
        auto s=_state; std::lock_guard<std::mutex> lock(s->mutex);
        const Reject reason=s->policy.armProduct(Detail::NativeTime());
        s->budget->armed.store(s->policy.armed()&&!s->budget->failed.load(std::memory_order_acquire),std::memory_order_release);
        return Detail::PolicyFailure(error,reason);
    }
    void reset() {
        auto s=_state; std::lock_guard<std::mutex> lock(s->mutex);
        s->clearHistory(s->budget->failed.load(std::memory_order_acquire));
    }
    void stop() {
        auto s=_state; std::lock_guard<std::mutex> lock(s->mutex);s->clearHistory(true);
    }
    bool armed() const {
        auto s=_state;std::lock_guard<std::mutex> lock(s->mutex);
        return s->policy.armed()&&s->policy.timeAvailable(Detail::NativeTime())&&
            !s->budget->failed.load(std::memory_order_acquire);
    }
    uint64_t liveOwnAllocatedBytes() const { return _state->budget->allocated.load(std::memory_order_relaxed); }
    uint64_t peakOwnAllocatedBytes() const { return _state->budget->peakAllocated.load(std::memory_order_relaxed); }
    uint64_t totalOwnAllocatedBytes() const { return _state->budget->totalAllocated.load(std::memory_order_relaxed); }
    uint64_t texturePoolHits() const { return _state->budget->texturePoolHits.load(std::memory_order_relaxed); }
    uint64_t texturePoolMisses() const { return _state->budget->texturePoolMisses.load(std::memory_order_relaxed); }
    uint64_t texturePoolReturns() const { return _state->budget->texturePoolReturns.load(std::memory_order_relaxed); }
    uint64_t texturePoolDiscards() const { return _state->budget->texturePoolDiscards.load(std::memory_order_relaxed); }
    uint64_t texturePoolPeakEntries() const { return _state->budget->texturePoolPeakEntries.load(std::memory_order_relaxed); }
    uint64_t texturePoolCapacityRejects() const { return _state->budget->texturePoolCapacityRejects.load(std::memory_order_relaxed); }
    uint64_t texturePoolStaleRejects() const { return _state->budget->texturePoolStaleRejects.load(std::memory_order_relaxed); }
    uint64_t texturePoolBudgetEvictions() const { return _state->budget->texturePoolBudgetEvictions.load(std::memory_order_relaxed); }
    uint64_t texturePoolBudgetRecoveries() const { return _state->budget->texturePoolBudgetRecoveries.load(std::memory_order_relaxed); }
    uint64_t texturePoolBudgetFailures() const { return _state->budget->texturePoolBudgetFailures.load(std::memory_order_relaxed); }
    size_t pooledTextureCount() const { return _state->budget->pooledTextureCount(); }
    unsigned pendingFrames() const { return _state->budget->pending.load(std::memory_order_acquire); }
    bool linkedScalerActive() const { return _state && _state->linkedScalerActive; }

    bool freeze(id<MTLCommandBuffer> cb,id<MTLTexture> color,id<MTLTexture> depth,
        id<MTLTexture> packedMotion,const CameraSnapshot &camera,uint64_t ordinal,double time,
        std::shared_ptr<Ticket> *outTicket,NSError **error,
        std::shared_ptr<void> colorLease={},id<MTLTexture> preDecodedMotion=nil,
        std::shared_ptr<void> motionLease={}) {
        if(error)*error=nil;if(outTicket)outTicket->reset();
        auto s=_state;std::lock_guard<std::mutex> lock(s->mutex);
        if(s->budget->failed.load(std::memory_order_acquire)) {
            s->clearHistory(true);return Detail::Fail(error,ErrorCode::Encoding,@"An earlier GPU/encode/abandoned-CB failure stopped this stream");
        }
        @try {
            try {
                if(!outTicket||!cb||cb.device!=s->device||!cb.commandQueue||
                    cb.status!=MTLCommandBufferStatusNotEnqueued||
                    !Existing::ExactInput(color,s->device,MTLPixelFormatRGBA8Unorm,s->colorWidth,s->colorHeight)||
                    !Existing::ExactInput(depth,s->device,MTLPixelFormatDepth32Float_Stencil8,s->fieldWidth,s->fieldHeight)||
                    !Existing::ExactInput(packedMotion,s->device,MTLPixelFormatRGB10A2Unorm,s->fieldWidth,s->fieldHeight)||
                    !Existing::SaneCamera(camera,s->colorWidth,s->colorHeight)||
                    !Existing::ProjectionMatchesCamera(camera)) {
                    s->clearHistory(true);return Detail::Fail(error,ErrorCode::InvalidInput,@"freeze requires exact private tracked heap-free stored game fields, sane camera, output ticket and an unqueued CB");
                }
                id<MTLCommandBuffer> lastSeen=s->lastSeenCB;
                if(lastSeen&&lastSeen==cb) {
                    s->clearHistory(true);return Detail::PolicyFailure(error,Reject::WrongCommandBuffer);
                }
                Detail::Source source;
                source.commandBuffer=identity(cb);source.queue=identity(cb.commandQueue);
                source.ordinal=ordinal;source.time=time;source.now=Detail::NativeTime();
                source.previousEnqueued=s->previousEnqueued(cb);
                source.previousBufferAlive=s->lastSeenCB!=nil;
                source.projectionContinuous=!s->lastCompletion||Detail::SameProjection(s->lastCamera,camera);
                Detail::Reservation reservation;
                const Reject reason=s->policy.freeze(source,&reservation);
                if(reason!=Reject::None) {
                    s->clearHistory(reason!=Reject::Exhausted);
                    return Detail::PolicyFailure(error,reason);
                }
                if(s->budget->pending.load(std::memory_order_acquire)>=kMaximumPendingSources) {
                    s->clearHistory(false);
                    return Detail::Fail(error,ErrorCode::Busy,@"Four source CBs are still pending; history cleared, retry a later real source within the original budget/window");
                }
                auto work=std::make_shared<Work>();
                work->reservation=reservation;work->camera=camera;
                work->colorWidth=s->colorWidth;work->colorHeight=s->colorHeight;
                work->fieldWidth=s->fieldWidth;work->fieldHeight=s->fieldHeight;
                work->ticket=std::make_shared<Ticket>();work->ticket->completion=std::make_shared<Completion>();
                work->ticket->kind=reservation.kind;work->ticket->sceneOrdinal=ordinal;
                work->ticket->_token=reservation.token;work->ticket->_owner=s;
                work->cb=cb;work->sourceColor=color;work->sourceDepth=depth;work->sourceMotion=packedMotion;
                work->fi=s->fi;work->unpack=s->unpack;work->uiCopy=s->uiCopy;work->uiCopyRender=s->uiCopyRender;
                work->seedComposite=s->seedComposite;work->depthCopy=s->depthCopy;work->depthState=s->depthState;
                work->previous=s->history;
                const MTLTextureUsage needColorUsage=s->fi.colorTextureUsage|MTLTextureUsageShaderRead;
                if(colorLease && (color.usage&needColorUsage)==needColorUsage) {
                    auto leased=std::make_shared<Existing::OwnedTexture>();
                    leased->value=color;
                    leased->externalHold=std::move(colorLease);
                    work->current=std::move(leased);
                    work->skipColorBlit=true;
                } else {
                    work->current=Existing::NewTexture(s->device,s->budget,MTLPixelFormatRGBA8Unorm,s->colorWidth,s->colorHeight,
                        needColorUsage,@"UFR stream owned pre-final raw scene");
                }
                const MTLTextureUsage needMotionUsage=s->fi.motionTextureUsage|MTLTextureUsageShaderRead;
                if(preDecodedMotion && motionLease &&
                   Existing::ExactInput(preDecodedMotion,s->device,MTLPixelFormatRG16Float,s->fieldWidth,s->fieldHeight) &&
                   (preDecodedMotion.usage&needMotionUsage)==needMotionUsage) {
                    auto leased=std::make_shared<Existing::OwnedTexture>();
                    leased->value=preDecodedMotion;
                    leased->externalHold=std::move(motionLease);
                    work->motion=std::move(leased);
                    work->skipMotionUnpack=true;
                } else {
                    work->motion=Existing::NewTexture(s->device,s->budget,MTLPixelFormatRG16Float,s->fieldWidth,s->fieldHeight,
                        s->fi.motionTextureUsage|MTLTextureUsageShaderRead|MTLTextureUsageShaderWrite,@"UFR stream frozen input-render-pixel motion");
                }
                const MTLTextureUsage depthUsage=s->fi.depthTextureUsage|MTLTextureUsageShaderRead|
                    (s->depthFormat==MTLPixelFormatDepth32Float?MTLTextureUsageRenderTarget:MTLTextureUsageUnknown);
                work->depthFormat=s->depthFormat;
                work->depth=Existing::NewTexture(s->device,s->budget,s->depthFormat,s->fieldWidth,s->fieldHeight,
                    depthUsage,s->depthFormat==MTLPixelFormatDepth32Float_Stencil8
                        ?@"UFR stream frozen D32FS8 depth":@"UFR stream frozen D32 depth");
                if(!work->current||!work->motion||!work->depth) {
                    s->clearHistory(false);return Detail::Fail(error,ErrorCode::Allocation,@"Freeze allocation failed or 768-MiB live own-resource ceiling reached; history cleared before new GPU encoding");
                }
                work->ticket->metadata=@{@"schema":@"ufr.fi-split-stream.freeze.v1",
                    @"colorWidth":@(s->colorWidth),@"colorHeight":@(s->colorHeight),
                    @"fieldWidth":@(s->fieldWidth),@"fieldHeight":@(s->fieldHeight),
                    @"kind":Detail::KindName(reservation.kind),@"sceneOrdinal":@(ordinal),
                    @"sourceIndex":@(reservation.sourceIndex),@"previousSceneOrdinal":@(reservation.previousOrdinal),
                    @"monotonicSeconds":@(time),@"deltaTimeSeconds":@(reservation.deltaTime),
                    @"fiSubmissionIndex":@(reservation.fiSubmission),@"camera":Existing::CameraInfo(camera),
                    @"sourceColor":Existing::TextureInfo(color),@"sourceDepth":Existing::TextureInfo(depth),
                    @"sourcePackedMotion":Existing::TextureInfo(packedMotion),
                    @"frozenColor":Existing::TextureInfo(work->current->value),
                    @"frozenDepth":Existing::TextureInfo(work->depth->value),
                    @"frozenMotion":Existing::TextureInfo(work->motion->value),
                    @"commandBuffer":Existing::Pointer(cb),@"commandQueue":Existing::Pointer(cb.commandQueue),
                    @"motionCoordinateSpace":@"input-render-pixels",@"signedDecodeScale":@[@(-0.5*double(s->fieldWidth)),@(-0.5*double(s->fieldHeight))],
                    @"apiMotionScale":@[@1,@1],@"rawSceneOrientation":@YES,@"qualityVerified":@NO,
                    @"texturePoolHits":@(texturePoolHits()),@"texturePoolMisses":@(texturePoolMisses()),
                    @"texturePoolCapacityRejects":@(texturePoolCapacityRejects()),
                    @"texturePoolStaleRejects":@(texturePoolStaleRejects()),
                    @"texturePoolBudgetEvictions":@(texturePoolBudgetEvictions()),
                    @"texturePoolBudgetRecoveries":@(texturePoolBudgetRecoveries()),
                    @"texturePoolBudgetFailures":@(texturePoolBudgetFailures()),
                    @"pooledTextureCount":@(pooledTextureCount()),
                    @"ownByteLimit":@(kMaximumOwnBytes),@"liveOwnBytes":@(liveOwnAllocatedBytes())};
                // Registration precedes our FIRST command. The holder has no
                // strong CB reference. Its block storage is emptied on callback.
                [cb addCompletedHandler:Pending::handler(s,work)];
                s->active=work;s->queue=cb.commandQueue;s->lastSeenCB=cb;
                s->lastSeenCompletion=work->ticket->completion;
                *outTicket=work->ticket;
                s->budget->armed.store(s->policy.armed(),std::memory_order_release);
                return encodeFreeze(s,work,cb,error);
            } catch(const std::bad_alloc &) {
                s->clearHistory(true);return Detail::Fail(error,ErrorCode::Allocation,@"CPU allocation failed during freeze; completion holds any encoded work");
            }
        } @catch(NSException *exception) {
            s->budget->failed.store(true,std::memory_order_release);s->clearHistory(true);
            return Detail::Fail(error,ErrorCode::Encoding,exception.reason?:@"freeze exception; completion holds any encoded work");
        }
    }

    bool finish(id<MTLCommandBuffer> cb,const std::shared_ptr<Ticket> &ticket,
        id<MTLTexture> pureUI,bool uiFlipY,std::shared_ptr<Result> *outResult,NSError **error) {
        return finishInternal(cb,ticket,pureUI,uiFlipY,false,outResult,error,false);
    }
    bool finish(id<MTLCommandBuffer> cb,const std::shared_ptr<Ticket> &ticket,
        id<MTLTexture> uiSource,bool uiFlipY,bool uiTextureComposited,
        std::shared_ptr<Result> *outResult,NSError **error) {
        return finishInternal(cb,ticket,uiSource,uiFlipY,uiTextureComposited,outResult,error,false);
    }
    bool finishProduct(id<MTLCommandBuffer> cb,const std::shared_ptr<Ticket> &ticket,
        id<MTLTexture> pureUI,bool uiFlipY,std::shared_ptr<Result> *outResult,NSError **error) {
        return finishInternal(cb,ticket,pureUI,uiFlipY,false,outResult,error,true);
    }
    bool finishProduct(id<MTLCommandBuffer> cb,const std::shared_ptr<Ticket> &ticket,
        id<MTLTexture> uiSource,bool uiFlipY,bool uiTextureComposited,
        std::shared_ptr<Result> *outResult,NSError **error) {
        return finishInternal(cb,ticket,uiSource,uiFlipY,uiTextureComposited,outResult,error,true);
    }
    bool encodeIndependentFI(const std::shared_ptr<Result> &result,id<MTLCommandBuffer> cb,NSError **error) {
        if(error)*error=nil;
        if(!result||!cb||cb.device!=_state->device||cb.status!=MTLCommandBufferStatusNotEnqueued)
            return Detail::Fail(error,ErrorCode::InvalidInput, @"Product FI CB must be a fresh CB on the stream device");
        auto payload=std::static_pointer_cast<ProductContext>(result->independentContext);
        if(!payload||cb.commandQueue!=payload->queue)
            return Detail::Fail(error,ErrorCode::Discontinuity, @"Product FI CB must use the game's original command queue");
        if(result->kind==FrameKind::Seed)return true;
        NSString* failure=nil;
        @try {
            id<MTLFXFrameInterpolator> fi=payload->fi;
            if(!fi)failure=@"Product FI object was released before independent CB";
            else {
                fi.colorTexture=payload->current->value;
                fi.prevColorTexture=payload->previous?payload->previous->value:nil;
                fi.depthTexture=payload->depth->value;fi.motionTexture=payload->motion->value;
                fi.outputTexture=payload->output->value;fi.uiTexture=payload->ui->value;
                fi.uiTextureComposited=payload->uiTextureComposited;
                fi.distortionTexture=nil;fi.fence=nil;fi.contentWidth=payload->fieldWidth;fi.contentHeight=payload->fieldHeight;
                fi.depthContentOffsetX=0;fi.depthContentOffsetY=0;fi.motionContentOffsetX=0;fi.motionContentOffsetY=0;
                fi.outputOffsetX=0;fi.outputOffsetY=0;fi.distortionOffsetX=0;fi.distortionOffsetY=0;
                fi.distortionWidth=0;fi.distortionHeight=0;fi.motionVectorScaleX=1;fi.motionVectorScaleY=1;
                fi.deltaTime=static_cast<float>(payload->reservation.deltaTime);fi.nearPlane=payload->camera.nearPlane;
                fi.farPlane=payload->camera.farPlane;fi.fieldOfView=payload->camera.fieldOfViewDegrees;
                fi.aspectRatio=payload->camera.aspectRatio;fi.jitterOffsetX=payload->camera.jitterPixelsX;
                fi.jitterOffsetY=payload->camera.jitterPixelsY;fi.depthReversed=payload->camera.depthReversed;
                fi.worldToViewMatrix=payload->camera.worldToView;fi.viewToClipMatrix=payload->camera.viewToClip;
                fi.shouldResetHistory=payload->reservation.fiSubmission==0;[fi encodeToCommandBuffer:cb];
            }
        } @catch(NSException* exception) { failure=exception.reason?:@"Exception in independent product FI encode"; }
        @try { clearBindings(payload->fi); } @catch(NSException* exception) { if(!failure)failure=exception.reason; }
        if(failure)return Detail::Fail(error,ErrorCode::Encoding,failure);
        return true;
    }

private:
    bool finishInternal(id<MTLCommandBuffer> cb,const std::shared_ptr<Ticket> &ticket,
        id<MTLTexture> uiSource,bool uiFlipY,bool uiTextureComposited,
        std::shared_ptr<Result> *outResult,NSError **error,bool independent) {
        if(error)*error=nil;if(outResult)outResult->reset();
        auto s=_state;std::lock_guard<std::mutex> lock(s->mutex);
        if(s->budget->failed.load(std::memory_order_acquire)) {
            s->clearHistory(true);return Detail::Fail(error,ErrorCode::Encoding,@"An earlier failure stopped this stream before finish");
        }
        @try {
            try {
                auto owner=ticket?ticket->_owner.lock():std::shared_ptr<void>{};
                auto work=s->active.lock();
                if(!outResult||!ticket||owner.get()!=s.get()||!work||work->ticket!=ticket) {
                    s->clearHistory(true);return Detail::PolicyFailure(error,Reject::WrongTicket);
                }
                if(!cb||cb!=work->cb||cb.device!=s->device||cb.commandQueue!=s->queue||
                    cb.status!=MTLCommandBufferStatusNotEnqueued) {
                    s->clearHistory(true);return Detail::PolicyFailure(error,Reject::WrongCommandBuffer);
                }
                if(!work->freezeEncoded||!Detail::ExactUISource(uiSource,s->device,
                    s->colorWidth,s->colorHeight,uiTextureComposited)) {
                    s->clearHistory(true);return Detail::Fail(error,ErrorCode::InvalidInput,
                        @"finish requires a successful freeze and exact private tracked heap-free RGBA8 pure UI, or an admitted final RGB(A) source when uiTextureComposited=YES");
                }
                const Reject reason=s->policy.finish(ticket->_token,identity(cb),Detail::NativeTime());
                if(reason!=Reject::None) {
                    s->clearHistory(true);return Detail::PolicyFailure(error,reason);
                }
                work->sourceUI=uiSource;work->uiTextureComposited=uiTextureComposited;
                const MTLTextureUsage uiUsage = work->uiCopyRender
                    ? (s->fi.uiTextureUsage | MTLTextureUsageShaderRead | MTLTextureUsageRenderTarget)
                    : (s->fi.uiTextureUsage | MTLTextureUsageShaderRead | MTLTextureUsageShaderWrite);
                work->ui=Existing::NewTexture(s->device,s->budget,MTLPixelFormatRGBA8Unorm,s->colorWidth,s->colorHeight,
                    uiUsage,@"UFR stream owned pure UI in raw scene orientation");
                work->output=Existing::NewTexture(s->device,s->budget,MTLPixelFormatRGBA8Unorm,s->colorWidth,s->colorHeight,
                    s->fi.outputTextureUsage|MTLTextureUsageShaderRead|MTLTextureUsageShaderWrite,@"UFR stream leased immutable output");
                if(!work->ui||!work->output) {
                    s->clearHistory(false);return Detail::Fail(error,ErrorCode::Allocation,@"Finish allocation failed or 768-MiB live ceiling reached; frozen work remains completion-held and history is cleared");
                }
                work->result=std::make_shared<Result>();
                work->result->kind=work->reservation.kind;work->result->sceneOrdinal=ticket->sceneOrdinal;
                work->result->completion=ticket->completion;
                work->result->output=std::make_shared<OutputLease>();
                work->result->output->_texture=work->output;
                work->result->output->_completion=ticket->completion;
                NSMutableDictionary *metadata=[ticket->metadata mutableCopy];
                metadata[@"schema"]=@"ufr.fi-split-stream.finish.v1";
                metadata[@"uiSource"]=Existing::TextureInfo(uiSource);metadata[@"uiFlipY"]=@(uiFlipY);
                metadata[@"ownedUI"]=Existing::TextureInfo(work->ui->value);
                metadata[@"output"]=Existing::TextureInfo(work->output->value);
                metadata[@"uiTextureComposited"]=@(uiTextureComposited);
                metadata[@"requiresPrevColorTexture"]=@(s->requiresPrevColorTexture);
                metadata[@"externalPreviousColorBound"]=@(bool(work->previous));
                metadata[@"texturePoolHits"]=@(texturePoolHits());
                metadata[@"texturePoolMisses"]=@(texturePoolMisses());
                metadata[@"texturePoolCapacityRejects"]=@(texturePoolCapacityRejects());
                metadata[@"texturePoolStaleRejects"]=@(texturePoolStaleRejects());
                metadata[@"texturePoolBudgetEvictions"]=@(texturePoolBudgetEvictions());
                metadata[@"texturePoolBudgetRecoveries"]=@(texturePoolBudgetRecoveries());
                metadata[@"texturePoolBudgetFailures"]=@(texturePoolBudgetFailures());
                metadata[@"pooledTextureCount"]=@(pooledTextureCount());
                metadata[@"shouldResetHistory"]=@(work->reservation.kind!=FrameKind::Seed&&work->reservation.fiSubmission==0);
                metadata[@"liveOwnBytes"]=@(liveOwnAllocatedBytes());
                metadata[@"peakOwnBytes"]=@(peakOwnAllocatedBytes());
                metadata[@"numericalOrVisualAcceptance"]=@"unverified; caller owns presentation policy";
                work->result->metadata=[metadata copy];
                if(independent) {
                    auto payload=std::make_shared<ProductContext>();payload->current=work->current;
                    payload->previous=work->previous;payload->motion=work->motion;payload->depth=work->depth;
                    payload->ui=work->ui;payload->output=work->output;payload->fi=work->fi;
                    payload->camera=work->camera;payload->reservation=work->reservation;payload->queue=cb.commandQueue;
                    payload->uiTextureComposited=uiTextureComposited;
                    payload->colorWidth=work->colorWidth;payload->colorHeight=work->colorHeight;
                    payload->fieldWidth=work->fieldWidth;payload->fieldHeight=work->fieldHeight;
                    work->result->independentContext=payload;work->result->independentCompletion=std::make_shared<Completion>();
                    metadata[@"schema"]=@"ufr.fi-product-independent.v1";
                    metadata[@"fiCommandBuffer"]=@"created-after-game-CB-terminal-on-same-queue";
                    work->result->metadata=[metadata copy];
                }
                *outResult=work->result;
                if(!encodeFinish(s,work,cb,uiFlipY,uiTextureComposited,error,!independent))return false;
                if(s->requiresPrevColorTexture)s->history=work->current;
                s->lastCamera=work->camera;
                s->lastCB=cb;s->lastCompletion=ticket->completion;s->active.reset();
                if(s->policy.exhausted()) {
                    s->history.reset();s->lastCB=nil;s->lastCompletion.reset();
                    s->budget->resetTexturePool(true);
                }
                s->budget->armed.store(s->policy.armed(),std::memory_order_release);
                return true;
            } catch(const std::bad_alloc &) {
                s->clearHistory(true);return Detail::Fail(error,ErrorCode::Allocation,@"CPU allocation failed during finish; frozen resources remain completion-held");
            }
        } @catch(NSException *exception) {
            s->budget->failed.store(true,std::memory_order_release);s->clearHistory(true);
            return Detail::Fail(error,ErrorCode::Encoding,exception.reason?:@"finish exception; all resources remain completion-held");
        }
    }

private:
    // The owned fixture defines its access adapter outside production code.
    // This grants observation only; it adds no runtime path, state or readback.
    friend struct StreamFixtureAccess;
    void setTexturePoolEnabledForFixture(bool enabled) {
        auto s=_state;std::lock_guard<std::mutex> lock(s->mutex);
        s->budget->setTexturePoolEnabled(enabled);
    }
    struct ProductContext {
        std::shared_ptr<Existing::OwnedTexture> current,previous,motion,depth,ui,output;
        __strong id<MTLFXFrameInterpolator> fi=nil;
        __strong id<MTLCommandQueue> queue=nil;
        CameraSnapshot camera{};Detail::Reservation reservation{};
        NSUInteger colorWidth=kColorWidth,colorHeight=kColorHeight;
        NSUInteger fieldWidth=kFieldWidth,fieldHeight=kFieldHeight;
        bool uiTextureComposited=false;
    };
    struct Work {
        Detail::Reservation reservation;
        CameraSnapshot camera;
        NSUInteger colorWidth=kColorWidth, colorHeight=kColorHeight;
        NSUInteger fieldWidth=kFieldWidth, fieldHeight=kFieldHeight;
        std::shared_ptr<Ticket> ticket;
        std::shared_ptr<Result> result;
        std::shared_ptr<Existing::OwnedTexture> current,previous,motion,depth,ui,output;
        __weak id<MTLCommandBuffer> cb=nil;
        __strong id<MTLTexture> sourceColor=nil,sourceDepth=nil,sourceMotion=nil,sourceUI=nil;
        __strong id<MTLFXFrameInterpolator> fi=nil;
        __strong id<MTLComputePipelineState> unpack=nil,uiCopy=nil,seedComposite=nil;
        __strong id<MTLRenderPipelineState> depthCopy=nil,uiCopyRender=nil;
        __strong id<MTLDepthStencilState> depthState=nil;
        std::atomic<bool> cancelled{false};
        bool uiTextureComposited=false;
        bool skipColorBlit=false,skipMotionUnpack=false;
        MTLPixelFormat depthFormat=MTLPixelFormatDepth32Float;
        bool freezeEncoded=false,finishEncoded=false;
    };
    struct State {
        std::mutex mutex;
        Detail::Policy policy;
        std::shared_ptr<Existing::Budget> budget;
        std::weak_ptr<Work> active;
        std::shared_ptr<Existing::OwnedTexture> history;
        std::shared_ptr<Completion> lastCompletion;
        std::shared_ptr<Completion> lastSeenCompletion;
        CameraSnapshot lastCamera;
        __strong id<MTLDevice> device=nil;
        __strong id<MTLCommandQueue> queue=nil;
        __weak id<MTLCommandBuffer> lastCB=nil,lastSeenCB=nil;
        __strong id<MTLFXFrameInterpolator> fi=nil;
        __strong id<MTLComputePipelineState> unpack=nil,uiCopy=nil,seedComposite=nil;
        __strong id<MTLRenderPipelineState> depthCopy=nil,uiCopyRender=nil;
        __strong id<MTLDepthStencilState> depthState=nil;
        NSUInteger colorWidth=kColorWidth, colorHeight=kColorHeight;
        NSUInteger fieldWidth=kFieldWidth, fieldHeight=kFieldHeight;
        bool requiresPrevColorTexture=true;
        bool linkedScalerActive=false;
        MTLPixelFormat depthFormat=MTLPixelFormatDepth32Float;
        void clearHistory(bool permanent) {
            if(budget)budget->resetTexturePool(permanent);
            if(auto work=active.lock())work->cancelled.store(true,std::memory_order_release);
            active.reset();history.reset();lastCompletion.reset();lastCB=nil;
            if(permanent)policy.stop();else policy.reset();
            if(budget)budget->armed.store(policy.armed()&&!budget->failed.load(std::memory_order_acquire),std::memory_order_release);
        }
        bool previousEnqueued(id<MTLCommandBuffer> current) const {
            id<MTLCommandBuffer> previous=lastSeenCB;
            if(previous)return previous!=current&&previous.status>=MTLCommandBufferStatusEnqueued&&previous.status!=MTLCommandBufferStatusError;
            if(!lastSeenCompletion)return true;
            // An intentionally cancelled, unsubmitted CB can die after reset.
            // Unexpected abandonment sets failed before publishing abandoned.
            if(lastSeenCompletion->abandoned.load(std::memory_order_acquire))return true;
            return lastSeenCompletion->completed.load(std::memory_order_acquire)&&
                lastSeenCompletion->status==MTLCommandBufferStatusCompleted&&!lastSeenCompletion->error;
        }
    };
    struct Pending {
        std::shared_ptr<State> state;
        std::shared_ptr<Work> work;
        bool resolved=false;
        Pending(std::shared_ptr<State> s,std::shared_ptr<Work> w):state(std::move(s)),work(std::move(w)) {
            state->budget->pending.fetch_add(1,std::memory_order_relaxed);
        }
        static MTLCommandBufferHandler handler(const std::shared_ptr<State> &s,const std::shared_ptr<Work> &w) {
            __block std::shared_ptr<Pending> completionHold=std::make_shared<Pending>(s,w);
            return ^(id<MTLCommandBuffer> done) {
                // Metal can invoke this block with NotEnqueued during teardown
                // of an unsubmitted CB. Invocation is not terminal execution.
                // Preserve the hold until a real terminal callback OR actual
                // block-storage destruction; a retained block still owns work.
                if(!done)return;
                const MTLCommandBufferStatus status=done.status;
                if(status!=MTLCommandBufferStatusCompleted&&status!=MTLCommandBufferStatusError)return;
                std::shared_ptr<Pending> finished=std::move(completionHold);
                if(finished)finished->complete(done);
            };
        }
        ~Pending() {
            if(!resolved) {
                if(!work->cancelled.load(std::memory_order_acquire)) {
                    state->budget->failed.store(true,std::memory_order_release);
                    state->budget->armed.store(false,std::memory_order_release);
                    state->budget->resetTexturePool(true);
                }
                work->ticket->completion->abandoned.store(true,std::memory_order_release);
                state->budget->pending.fetch_sub(1,std::memory_order_release);
            }
        }
        void complete(id<MTLCommandBuffer> done) {
            auto s=state;auto completion=work->ticket->completion;
            std::lock_guard<std::mutex> lock(s->mutex);
            completion->status=done.status;completion->error=[done.error.localizedDescription copy];
            completion->gpuStartTime=done.GPUStartTime;completion->gpuEndTime=done.GPUEndTime;
            completion->freezeEncoded=work->freezeEncoded;completion->finishEncoded=work->finishEncoded;
            completion->cancelled=work->cancelled.load(std::memory_order_acquire);
            completion->gpuSucceeded=done.status==MTLCommandBufferStatusCompleted&&!done.error&&
                work->freezeEncoded&&work->finishEncoded&&!completion->cancelled;
            const bool gpuFailed=done.status!=MTLCommandBufferStatusCompleted||done.error;
            const bool incomplete=!work->finishEncoded&&!completion->cancelled;
            if(gpuFailed||incomplete) {
                s->budget->failed.store(true,std::memory_order_release);s->clearHistory(true);
                if(!completion->error)completion->error=incomplete?@"Source CB completed without finish":@"Source CB failed";
            }
            if(auto active=s->active.lock();active==work)s->active.reset();
            work.reset(); // Release scratch/source references only after real completion.
            resolved=true;s->budget->pending.fetch_sub(1,std::memory_order_release);
            completion->liveOwnBytesAfterCompletion=s->budget->allocated.load(std::memory_order_relaxed);
            completion->completed.store(true,std::memory_order_release);
        }
    };

    Stream()=default;
    static uintptr_t identity(id object) { return reinterpret_cast<uintptr_t>((__bridge void *)object); }
    static void dispatch(id<MTLComputeCommandEncoder> e,NSUInteger w,NSUInteger h) {
        [e dispatchThreads:MTLSizeMake(w,h,1) threadsPerThreadgroup:MTLSizeMake(16,16,1)];
    }
    static void clearBindings(id<MTLFXFrameInterpolator> fi) {
        fi.colorTexture=nil;fi.prevColorTexture=nil;fi.depthTexture=nil;fi.motionTexture=nil;
        fi.outputTexture=nil;fi.uiTexture=nil;fi.uiTextureComposited=NO;
        fi.distortionTexture=nil;fi.fence=nil;
    }
    static bool encodeFreeze(const std::shared_ptr<State> &s,const std::shared_ptr<Work> &w,
        id<MTLCommandBuffer> cb,NSError **error) {
        id<MTLBlitCommandEncoder> blit=nil;id<MTLComputeCommandEncoder> compute=nil;id<MTLRenderCommandEncoder> render=nil;
        NSString *failure=nil;
        @try {
            const bool blitDepth=(w->depthFormat==MTLPixelFormatDepth32Float_Stencil8);
            if(!w->skipColorBlit || blitDepth) {
                blit=[cb blitCommandEncoder];
                if(!blit)failure=@"Pre-final owned scene/depth copy encoder was nil";
                else {
                    blit.label=@"UFR stream freeze raw scene/depth BEFORE final/UI and game pool reuse";
                    if(!w->skipColorBlit) {
                        [blit copyFromTexture:w->sourceColor sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0,0,0)
                            sourceSize:MTLSizeMake(w->colorWidth,w->colorHeight,1) toTexture:w->current->value
                            destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0,0,0)];
                    }
                    if(blitDepth) {
                        [blit copyFromTexture:w->sourceDepth sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0,0,0)
                            sourceSize:MTLSizeMake(w->fieldWidth,w->fieldHeight,1) toTexture:w->depth->value
                            destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0,0,0)];
                    }
                    [blit endEncoding];blit=nil;
                }
            }
            if(!failure && !w->skipMotionUnpack) {
                compute=[cb computeCommandEncoder];
                if(!compute)failure=@"Pre-final motion decode encoder was nil";
                else {
                    const simd_float2 scale{-0.5f*float(w->fieldWidth),-0.5f*float(w->fieldHeight)};
                    compute.label=@"UFR stream freeze decoded input-render-pixel MV BEFORE pool reuse";
                    [compute setComputePipelineState:w->unpack];[compute setTexture:w->sourceMotion atIndex:0];
                    [compute setTexture:w->motion->value atIndex:1];[compute setBytes:&scale length:sizeof(scale) atIndex:0];
                    dispatch(compute,w->fieldWidth,w->fieldHeight);[compute endEncoding];compute=nil;
                }
            }
            if(!failure && !blitDepth) {
                auto *pass=[MTLRenderPassDescriptor renderPassDescriptor];
                pass.depthAttachment.texture=w->depth->value;pass.depthAttachment.loadAction=MTLLoadActionDontCare;
                pass.depthAttachment.storeAction=MTLStoreActionStore;
                render=[cb renderCommandEncoderWithDescriptor:pass];
                if(!render)failure=@"Pre-final depth extraction encoder was nil";
                else {
                    render.label=@"UFR stream freeze D32FS8 to owned D32 BEFORE pool reuse";
                    [render setRenderPipelineState:w->depthCopy];[render setDepthStencilState:w->depthState];
                    [render setCullMode:MTLCullModeNone];[render setViewport:MTLViewport{0,0,double(w->fieldWidth),double(w->fieldHeight),0,1}];
                    [render setScissorRect:MTLScissorRect{0,0,w->fieldWidth,w->fieldHeight}];
                    [render setFragmentTexture:w->sourceDepth atIndex:0];
                    [render drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];[render endEncoding];render=nil;
                }
            }
        } @catch(NSException *exception) { failure=exception.reason?:@"Exception in pre-final freeze"; }
        @finally {
            @try{if(blit)[blit endEncoding];}@catch(NSException *e){if(!failure)failure=e.reason?:@"Color encoder cleanup failed";}
            @try{if(compute)[compute endEncoding];}@catch(NSException *e){if(!failure)failure=e.reason?:@"Motion encoder cleanup failed";}
            @try{if(render)[render endEncoding];}@catch(NSException *e){if(!failure)failure=e.reason?:@"Depth encoder cleanup failed";}
        }
        if(failure) {
            s->budget->failed.store(true,std::memory_order_release);s->clearHistory(true);
            return Detail::Fail(error,ErrorCode::Encoding,failure);
        }
        w->freezeEncoded=true;return true;
    }
    static bool encodeFinish(const std::shared_ptr<State> &s,const std::shared_ptr<Work> &w,
        id<MTLCommandBuffer> cb,bool flipY,bool uiTextureComposited,NSError **error,
        bool encodeFI=true) {
        id<MTLComputeCommandEncoder> compute=nil;id<MTLRenderCommandEncoder> uiRender=nil;NSString *failure=nil;
        @try {
            const uint32_t flip=flipY?1:0;
            if(w->uiCopyRender) {
                auto *rp=[MTLRenderPassDescriptor renderPassDescriptor];
                rp.colorAttachments[0].texture=w->ui->value;
                rp.colorAttachments[0].loadAction=MTLLoadActionDontCare;
                rp.colorAttachments[0].storeAction=MTLStoreActionStore;
                uiRender=[cb renderCommandEncoderWithDescriptor:rp];
                if(!uiRender)failure=@"Post-final owned UI render conversion encoder was nil";
                else {
                    uiRender.label=@"UFR stream own pure premultiplied UI (fragment lossless compressed)";
                    [uiRender setRenderPipelineState:w->uiCopyRender];
                    [uiRender setCullMode:MTLCullModeNone];
                    [uiRender setViewport:MTLViewport{0,0,double(w->colorWidth),double(w->colorHeight),0,1}];
                    [uiRender setScissorRect:MTLScissorRect{0,0,w->colorWidth,w->colorHeight}];
                    [uiRender setFragmentTexture:w->sourceUI atIndex:0];
                    [uiRender setFragmentBytes:&flip length:sizeof(flip) atIndex:0];
                    [uiRender drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
                    [uiRender endEncoding];uiRender=nil;
                }
            } else {
                compute=[cb computeCommandEncoder];
                if(!compute)failure=@"Post-final owned UI conversion encoder was nil";
                else {
                    compute.label=@"UFR stream own pure premultiplied UI and convert final orientation to raw scene";
                    [compute setComputePipelineState:w->uiCopy];[compute setTexture:w->sourceUI atIndex:0];
                    [compute setTexture:w->ui->value atIndex:1];[compute setBytes:&flip length:sizeof(flip) atIndex:0];
                    dispatch(compute,w->colorWidth,w->colorHeight);
                    [compute endEncoding];compute=nil;
                }
            }
            if(!failure && w->reservation.kind==FrameKind::Seed) {
                compute=[cb computeCommandEncoder];
                if(!compute)failure=@"Post-final seed composite encoder was nil";
                else {
                    if(uiTextureComposited) {
                        const uint32_t noFlip=0;
                        [compute setComputePipelineState:w->uiCopy];[compute setTexture:w->ui->value atIndex:0];
                        [compute setTexture:w->output->value atIndex:1];[compute setBytes:&noFlip length:sizeof(noFlip) atIndex:0];
                        dispatch(compute,w->colorWidth,w->colorHeight);
                    } else {
                        [compute setComputePipelineState:w->seedComposite];
                        [compute setTexture:w->current->value atIndex:0];[compute setTexture:w->ui->value atIndex:1];
                        [compute setTexture:w->output->value atIndex:2];dispatch(compute,w->colorWidth,w->colorHeight);
                    }
                    [compute endEncoding];compute=nil;
                }
            }
            if(!failure&&encodeFI&&w->reservation.kind!=FrameKind::Seed) {
                id<MTLFXFrameInterpolator> fi=w->fi;
                fi.colorTexture=w->current->value;fi.prevColorTexture=w->previous?w->previous->value:nil;
                fi.depthTexture=w->depth->value;fi.motionTexture=w->motion->value;
                fi.outputTexture=w->output->value;fi.uiTexture=w->ui->value;
                fi.uiTextureComposited=uiTextureComposited;
                fi.distortionTexture=nil;fi.fence=nil;
                fi.contentWidth=w->fieldWidth;fi.contentHeight=w->fieldHeight;
                fi.depthContentOffsetX=0;fi.depthContentOffsetY=0;fi.motionContentOffsetX=0;fi.motionContentOffsetY=0;
                fi.outputOffsetX=0;fi.outputOffsetY=0;fi.distortionOffsetX=0;fi.distortionOffsetY=0;
                fi.distortionWidth=0;fi.distortionHeight=0;
                fi.motionVectorScaleX=1;fi.motionVectorScaleY=1;
                fi.deltaTime=static_cast<float>(w->reservation.deltaTime);
                fi.nearPlane=w->camera.nearPlane;fi.farPlane=w->camera.farPlane;
                fi.fieldOfView=w->camera.fieldOfViewDegrees;fi.aspectRatio=w->camera.aspectRatio;
                fi.jitterOffsetX=w->camera.jitterPixelsX;fi.jitterOffsetY=w->camera.jitterPixelsY;
                fi.depthReversed=w->camera.depthReversed;fi.worldToViewMatrix=w->camera.worldToView;
                fi.viewToClipMatrix=w->camera.viewToClip;fi.shouldResetHistory=w->reservation.fiSubmission==0;
                [fi encodeToCommandBuffer:cb];
            }
        } @catch(NSException *exception) { failure=exception.reason?:@"Exception in post-final UI/FI encode"; }
        @finally {
            @try{if(uiRender)[uiRender endEncoding];}@catch(NSException *e){if(!failure)failure=e.reason?:@"UI render encoder cleanup failed";}
            @try{if(compute)[compute endEncoding];}@catch(NSException *e){if(!failure)failure=e.reason?:@"UI encoder cleanup failed";}
            @try{clearBindings(w->fi);}@catch(NSException *exception){if(!failure)failure=exception.reason?:@"FI binding clear failed";}
        }
        if(failure) {
            s->budget->failed.store(true,std::memory_order_release);s->clearHistory(true);
            return Detail::Fail(error,ErrorCode::Encoding,failure);
        }
        w->finishEncoded=true;return true;
    }
    std::shared_ptr<State> _state;
};
} // namespace UFRGameFrameInterpolationStreamV1
