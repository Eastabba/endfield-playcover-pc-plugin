// Explicit CPU policy tests and an owned synthetic split-order GPU fixture.
// --cpu-policy never creates a Metal device or submits GPU work.
#include "UFRGameFrameInterpolationStream.hpp"
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cmath>
#include <initializer_list>
#include <array>

namespace StreamFI = UFRGameFrameInterpolationStreamV1;

namespace UFRGameFrameInterpolationStreamV1 {
// Test utility, never included in the production bridge. Its lease observes the
// actual resources used by this core, rather than testing a second encoder.
struct API_AVAILABLE(macos(27.0),macCatalyst(27.0)) StreamFixtureAccess final {
    struct Probe {
        std::shared_ptr<Stream::Work> work;
        explicit operator bool() const {return bool(work);}
        id<MTLTexture> color() const {return work->current->value;}
        id<MTLTexture> depth() const {return work->depth->value;}
        id<MTLTexture> motion() const {return work->motion->value;}
        id<MTLTexture> ui() const {return work->ui?work->ui->value:nil;}
    };
    static Probe hold(Stream &stream,const std::shared_ptr<Ticket> &ticket) {
        auto state=stream._state;std::lock_guard<std::mutex> lock(state->mutex);
        auto work=state->active.lock();
        if(!work||work->ticket!=ticket)return {};
        return {std::move(work)};
    }
    static void setTexturePool(Stream &stream,bool enabled) {
        stream.setTexturePoolEnabledForFixture(enabled);
    }
    static std::unique_ptr<Stream> createWithPrevColorRequirement(id<MTLDevice> device,
        NSUInteger colorWidth,NSUInteger colorHeight,NSUInteger fieldWidth,NSUInteger fieldHeight,
        bool requiresPrevColorTexture,NSError **error) {
        return Stream::createInternal(device,colorWidth,colorHeight,fieldWidth,fieldHeight,
            requiresPrevColorTexture,error);
    }
};
} // namespace UFRGameFrameInterpolationStreamV1

#define REQUIRE(expression) do { if (!(expression)) { \
    std::fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#expression); return false; \
} } while (0)

static StreamFI::Detail::Source CPUFrame(uintptr_t cb, uint64_t ordinal, double time) {
    StreamFI::Detail::Source source;
    source.commandBuffer=cb; source.queue=101; source.ordinal=ordinal;
    source.time=time; source.now=100.1; return source;
}

static StreamFI::CameraSnapshot PerspectiveCamera(float fieldOfViewDegrees,float aspectRatio,
    bool negativeY=true) {
    StreamFI::CameraSnapshot camera;
    camera.worldToView=matrix_identity_float4x4;
    camera.nearPlane=.1f;camera.farPlane=10000;
    camera.fieldOfViewDegrees=fieldOfViewDegrees;camera.aspectRatio=aspectRatio;
    camera.jitterPixelsX=camera.jitterPixelsY=0;
    camera.depthReversed=true;camera.continuityID=1;
    const float range=camera.farPlane-camera.nearPlane;
    const float y=1.f/std::tan(fieldOfViewDegrees*float(M_PI)/360.f);
    camera.viewToClip={
        simd_float4{y/aspectRatio,0,0,0},
        simd_float4{0,negativeY?-y:y,0,0},
        simd_float4{0,0,camera.nearPlane/range,-1},
        simd_float4{0,0,camera.nearPlane*camera.farPlane/range,0}};
    return camera;
}

static StreamFI::CameraSnapshot UltimateCamera() {
    const float aspectRatio=float(2662)/float(1664);
    StreamFI::CameraSnapshot camera=PerspectiveCamera(56.75f,aspectRatio);
    camera.nearPlane=.01f;camera.farPlane=5000;
    camera.continuityID=123;
    camera.viewToClip={
        simd_float4{1.62061727f,0,0,0},
        simd_float4{0,-2.59259796f,0,0},
        simd_float4{0,0,2.e-6f,-1},
        simd_float4{0,0,static_cast<float>(0.010000019334256649),0}};
    camera.fieldOfViewDegrees=StreamFI::Existing::LiveGPUVerticalFOV(
        camera.viewToClip,camera.aspectRatio);
    return camera;
}

static bool CPUKindsAndExhaustion() {
    using namespace StreamFI;
    Detail::Policy policy;
    REQUIRE(policy.arm(4,30,100)==Reject::None);
    const FrameKind expected[]={FrameKind::Seed,FrameKind::Warmup,FrameKind::Warmup,FrameKind::Candidate};
    for(unsigned i=0;i<4;++i) {
        Detail::Reservation r;
        REQUIRE(policy.freeze(CPUFrame(201+i,1+i,10+i*.015625),&r)==Reject::None);
        REQUIRE(r.kind==expected[i]);
        REQUIRE(r.previousOrdinal==(i?i:0));
        REQUIRE(policy.finish(r.token,201+i,100.2)==Reject::None);
    }
    Detail::Reservation r;
    REQUIRE(policy.freeze(CPUFrame(205,5,10.0625),&r)==Reject::Exhausted);
    REQUIRE(!policy.armed());
    return true;
}

static bool CPUBoundsAndDeadline() {
    using namespace StreamFI;
    for(unsigned budget : {0u,1801u}) {
        Detail::Policy p; REQUIRE(p.arm(budget,30,100)==Reject::InvalidArm);
    }
    for(double duration : {0.,30.01,double(NAN),double(INFINITY)}) {
        Detail::Policy p; REQUIRE(p.arm(4,duration,100)==Reject::InvalidArm);
    }
    Detail::Policy maximum; REQUIRE(maximum.arm(1800,30,100)==Reject::None);
    Detail::Reservation r;
    auto late=CPUFrame(1,1,5);late.now=130.001;
    REQUIRE(maximum.freeze(late,&r)==Reject::Expired);
    REQUIRE(!maximum.armed());
    Detail::Policy finishLate; REQUIRE(finishLate.arm(1,30,100)==Reject::None);
    REQUIRE(finishLate.freeze(CPUFrame(1,1,5),&r)==Reject::None);
    REQUIRE(finishLate.finish(r.token,1,130.001)==Reject::Expired);
    REQUIRE(finishLate.arm(1,30,200)==Reject::InvalidArm);
    return true;
}

static bool CPUMissingFinishAndWrongCB() {
    using namespace StreamFI;
    Detail::Policy missing; REQUIRE(missing.arm(4,30,100)==Reject::None);
    Detail::Reservation first,second;
    REQUIRE(missing.freeze(CPUFrame(1,1,5),&first)==Reject::None);
    REQUIRE(missing.freeze(CPUFrame(2,2,5.015625),&second)==Reject::MissingFinish);
    REQUIRE(missing.finish(first.token,1,100.2)==Reject::Stopped);
    Detail::Policy wrong; REQUIRE(wrong.arm(4,30,100)==Reject::None);
    REQUIRE(wrong.freeze(CPUFrame(1,1,5),&first)==Reject::None);
    REQUIRE(wrong.finish(first.token,2,100.2)==Reject::WrongCommandBuffer);
    REQUIRE(!wrong.armed());
    return true;
}

static bool CPUPairingFailures() {
    using namespace StreamFI;
    for(unsigned variant=0;variant<7;++variant) {
        Detail::Policy p; REQUIRE(p.arm(4,30,100)==Reject::None);
        Detail::Reservation r;
        REQUIRE(p.freeze(CPUFrame(1,7,5),&r)==Reject::None);
        REQUIRE(p.finish(r.token,1,100.2)==Reject::None);
        auto next=CPUFrame(2,8,5.015625); Reject expected=Reject::Discontinuity;
        switch(variant) {
            case 0: next.ordinal=6; break; // Regression rejects; a forward gap is an allowed dropped source.
            case 1: next.time=5; break;
            case 2: next.time=5.101; break;
            case 3: next.projectionContinuous=false; break;
            case 4: next.previousEnqueued=false; expected=Reject::PreviousNotEnqueued; break;
            case 5: next.commandBuffer=1; expected=Reject::WrongCommandBuffer; break;
            case 6: next.queue=102; expected=Reject::QueueChanged; break;
        }
        const Reject actual=p.freeze(next,&r);
        if(actual!=expected)std::fprintf(stderr,"pairing variant %u expected %u actual %u\n",
            variant,static_cast<unsigned>(expected),static_cast<unsigned>(actual));
        REQUIRE(actual==expected);
        REQUIRE(!p.armed());
    }
    return true;
}

static bool CPUResetAndStop() {
    using namespace StreamFI;
    Detail::Policy p; REQUIRE(p.arm(2,30,100)==Reject::None);
    Detail::Reservation abandoned,fresh;
    REQUIRE(p.freeze(CPUFrame(1,7,5),&abandoned)==Reject::None);
    p.reset();
    REQUIRE(p.armed());
    REQUIRE(p.freeze(CPUFrame(2,99,8),&fresh)==Reject::None);
    REQUIRE(fresh.kind==FrameKind::Seed);
    REQUIRE(fresh.token!=abandoned.token);
    REQUIRE(p.finish(fresh.token,2,100.2)==Reject::None);
    REQUIRE(p.freeze(CPUFrame(3,100,8.015625),&fresh)==Reject::Exhausted);
    Detail::Policy stopped; REQUIRE(stopped.arm(4,30,100)==Reject::None);
    REQUIRE(stopped.freeze(CPUFrame(1,1,5),&abandoned)==Reject::None);
    stopped.stop(); stopped.reset();
    REQUIRE(!stopped.armed());
    REQUIRE(stopped.finish(abandoned.token,1,100.2)==Reject::Stopped);
    Detail::Policy neverArmed;neverArmed.stop();
    REQUIRE(neverArmed.arm(4,30,100)==Reject::InvalidArm);
    return true;
}

static bool CPUProjectionAndInvalidSources() {
    using namespace StreamFI;
    CameraSnapshot a=PerspectiveCamera(58,1.6f);
    REQUIRE(Existing::SaneCamera(a));
    REQUIRE(Existing::ProjectionMatchesCamera(a));
    REQUIRE(Detail::SameProjection(a,a));
    CameraSnapshot b=a;b.worldToView.columns[3].x=2;
    REQUIRE(Detail::SameProjection(a,b)); // Moving camera is a valid pair.
    b.viewToClip.columns[0].x=2;
    REQUIRE(!Detail::SameProjection(a,b)); // Same FOV metadata cannot hide changed GPU projection.
    b=a;b.continuityID=2;REQUIRE(!Detail::SameProjection(a,b));
    b=a;b.depthReversed=false;REQUIRE(!Detail::SameProjection(a,b));
    b=a;b.viewToClip.columns[2].x=.001f;REQUIRE(!Detail::SameProjection(a,b));
    for(unsigned variant=0;variant<6;++variant) {
        Detail::Policy p;REQUIRE(p.arm(4,30,100)==Reject::None);
        auto source=CPUFrame(1,1,5);
        switch(variant) {
            case 0: source.ordinal=0; break;
            case 1: source.ordinal=UINT64_MAX; break;
            case 2: source.time=NAN; break;
            case 3: source.time=0; break;
            case 4: source.commandBuffer=0; break;
            case 5: source.queue=0; break;
        }
        Detail::Reservation r;
        REQUIRE(p.freeze(source,&r)==Reject::InvalidSource);
        REQUIRE(!p.armed());
    }
    return true;
}

static bool CPUCBAddressReuse() {
    using namespace StreamFI;
    Detail::Policy p;REQUIRE(p.arm(4,30,100)==Reject::None);
    Detail::Reservation r;
    REQUIRE(p.freeze(CPUFrame(1,1,5),&r)==Reject::None);
    REQUIRE(p.finish(r.token,1,100.2)==Reject::None);
    auto reusedAddress=CPUFrame(1,2,5.015625);
    reusedAddress.previousBufferAlive=false; // Previous ObjC object died after successful completion.
    REQUIRE(p.freeze(reusedAddress,&r)==Reject::None);
    return true;
}

static bool CPUResetPreservesQueueOrder() {
    using namespace StreamFI;
    Detail::Policy p;REQUIRE(p.arm(4,30,100)==Reject::None);Detail::Reservation r;
    REQUIRE(p.freeze(CPUFrame(1,1,5),&r)==Reject::None);
    REQUIRE(p.finish(r.token,1,100.2)==Reject::None);p.reset();
    auto early=CPUFrame(2,99,8);early.previousEnqueued=false;
    REQUIRE(p.freeze(early,&r)==Reject::PreviousNotEnqueued);
    return true;
}

static bool CPUDynamicContract() {
    using namespace StreamFI;
    const float aspect=float(2662)/float(1664);
    CameraSnapshot camera=PerspectiveCamera(56.75f,aspect);
    REQUIRE(Detail::SameProjection(camera,camera));
    REQUIRE(Existing::SaneCamera(camera,3550,2220));
    CameraSnapshot previous=camera;
    for(unsigned frame=1;frame<10;++frame) {
        const float fov=56.75f+.3f*float(frame);
        CameraSnapshot current=PerspectiveCamera(fov,aspect);
        REQUIRE(Detail::SameProjection(previous,current));
        previous=current;
    }
    REQUIRE(Detail::SameProjection(camera,PerspectiveCamera(59.75f,aspect)));
    REQUIRE(!Detail::SameProjection(camera,PerspectiveCamera(59.751f,aspect)));
    REQUIRE(!Detail::SameProjection(camera,PerspectiveCamera(66.75f,aspect)));
    CameraSnapshot tampered=camera;
    tampered.viewToClip.columns[0].x*=1.1f;
    REQUIRE(!Detail::SameProjection(camera,tampered));

    const CameraSnapshot negative5=PerspectiveCamera(5,aspect,true);
    const CameraSnapshot positive5=PerspectiveCamera(5,aspect,false);
    const CameraSnapshot negative170=PerspectiveCamera(170,aspect,true);
    const CameraSnapshot positive170=PerspectiveCamera(170,aspect,false);
    for(const CameraSnapshot &candidate : {negative5,negative170}) {
        REQUIRE(Existing::SaneCamera(candidate,3550,2220));
        REQUIRE(Existing::ProjectionMatchesCamera(candidate));
        REQUIRE(Detail::SameProjection(candidate,candidate));
    }
    for(const CameraSnapshot &candidate : {positive5,positive170}) {
        REQUIRE(Existing::SaneCamera(candidate,3550,2220));
        REQUIRE(!Existing::ProjectionMatchesCamera(candidate));
        REQUIRE(!Detail::SameProjection(candidate,candidate));
    }
    REQUIRE(Detail::SameProjection(negative5,PerspectiveCamera(5.3f,aspect,true)));
    REQUIRE(!Detail::SameProjection(positive5,PerspectiveCamera(5.3f,aspect,false)));
    REQUIRE(!Detail::SameProjection(negative5,positive5));
    REQUIRE(!Detail::SameProjection(PerspectiveCamera(4.999f,aspect),
        PerspectiveCamera(4.999f,aspect)));
    REQUIRE(!Detail::SameProjection(PerspectiveCamera(170.001f,aspect),
        PerspectiveCamera(170.001f,aspect)));
    REQUIRE(std::isfinite(Existing::LiveGPUVerticalFOV(
        PerspectiveCamera(56.75f,aspect,true).viewToClip,aspect)));
    REQUIRE(std::isnan(Existing::LiveGPUVerticalFOV(
        PerspectiveCamera(56.75f,aspect,false).viewToClip,aspect)));
    REQUIRE(Existing::SaneSampleRegion({0,0,3550,2220},3550,2220));
    REQUIRE(!Existing::SaneSampleRegion({3549,2219,2,1},3550,2220));
    const CameraSnapshot ultimate=UltimateCamera();
    float ultimateNear=NAN,ultimateFar=NAN;
    REQUIRE(Existing::LiveGPUReversedZPlanes(ultimate.viewToClip,5000,
        &ultimateNear,&ultimateFar));
    REQUIRE(std::abs(ultimateNear-.01f)<1.e-6f);
    REQUIRE(std::abs(ultimateFar-5000.0097f)<.02f);
    REQUIRE(Existing::ProjectionMatchesCamera(ultimate));
    CameraSnapshot staleNear=ultimate;staleNear.nearPlane=.1f;
    REQUIRE(!Existing::ProjectionMatchesCamera(staleNear));
    const uint64_t colorPixels=UINT64_C(3928)*2466;
    const uint64_t fieldPixels=UINT64_C(2946)*1850;
    REQUIRE(kMaximumPendingSources==4);
    const uint64_t worstPending=(3*kMaximumPendingSources+1)*colorPixels*4+
        2*kMaximumPendingSources*fieldPixels*4;
    REQUIRE(kMaximumOwnBytes==UINT64_C(768)*1024*1024);
    REQUIRE(worstPending<kMaximumOwnBytes);
    return true;
}

static int CPUPolicy() {
    const bool ok=CPUKindsAndExhaustion()&&CPUBoundsAndDeadline()&&CPUMissingFinishAndWrongCB()&&
        CPUPairingFailures()&&CPUResetAndStop()&&CPUProjectionAndInvalidSources()&&CPUCBAddressReuse()&&
        CPUResetPreservesQueueOrder()&&CPUDynamicContract();
    if(ok)std::puts("PASS split-stream CPU policy: kinds, finite bounds, deadline, pairing, reset/stop, dynamic camera, ultimate near-plane, and four-pending 3928x2466 budget");
    return ok?0:1;
}

namespace {
struct PixelStats { uint32_t count,bad,maxDelta,changed; };
static_assert(sizeof(PixelStats)==16,"MSL statistics layout");
struct ExactStats { uint32_t count,bad,oneMismatchPixelPlusOne,reserved; };
static_assert(sizeof(ExactStats)==16,"MSL exact-copy statistics layout");
static constexpr NSUInteger SampleBytes=126*79*sizeof(simd_float4);
static id<MTLTexture> Texture(id<MTLDevice> device,MTLPixelFormat format,NSUInteger width,
    NSUInteger height,MTLTextureUsage usage,
    MTLStorageMode storage=MTLStorageModePrivate) {
    auto *d=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:format width:width height:height mipmapped:NO];
    d.storageMode=storage;d.hazardTrackingMode=MTLHazardTrackingModeTracked;d.usage=usage;
    return [device newTextureWithDescriptor:d];
}
static void Dispatch(id<MTLComputeCommandEncoder> e,NSUInteger width,NSUInteger height) {
    [e dispatchThreads:MTLSizeMake(width,height,1) threadsPerThreadgroup:MTLSizeMake(16,16,1)];
}
static bool Wait(id<MTLCommandBuffer> cb) {
    dispatch_semaphore_t sem=dispatch_semaphore_create(0);
    [cb addCompletedHandler:^(__unused id<MTLCommandBuffer> done){dispatch_semaphore_signal(sem);}];
    [cb enqueue];[cb commit];
    if(dispatch_semaphore_wait(sem,dispatch_time(DISPATCH_TIME_NOW,15*NSEC_PER_SEC))) {
        std::fputs("fixture GPU deadline exceeded; no in-flight readback\n",stderr);return false;
    }
    if(cb.status!=MTLCommandBufferStatusCompleted||cb.error) {
        std::fprintf(stderr,"fixture CB failed: %s\n",cb.error.localizedDescription.UTF8String);return false;
    }
    return true;
}
static NSString *FixtureShader() {return @R"MSL(
#include <metal_stdlib>
using namespace metal;
constant uint CW=3024,CH=1890,FW=2016,FH=1260;
bool foreground(uint2 p,uint n) {return p.x>=650+n*32&&p.x<1650+n*32&&p.y>=550&&p.y<1360;}
float4 scene(uint2 p,uint n) {
    if(foreground(p,n)) {
        float2 q=float2(int(p.x)-int(n*32),p.y)/float2(CW,CH);
        return float4(.76f+.1f*sin(q.x*93.f+q.y*71.f),.07f+.035f*cos(q.x*43.f-q.y*57.f),.035f,1);
    }
    return float4(.025f+float(p.x)*.06f/CW,.10f+float(p.y)*.12f/CH,.17f+.05f*sin(float(p.x+p.y)*.013f),1);
}
// Analytic UI lives in FINAL orientation, independently of the scene's raw Y.
float4 pureUI(uint2 p,uint n) {
    float4 u=0;
    if(p.x>=100+n*23&&p.x<1000+n*23&&p.y>=180&&p.y<410) {
        float a=.15f+.55f*float(p.x-100-n*23)/900.f;
        u=float4(float3(.06f,.85f,.35f)*a,a);
    }
    if(p.x>=600+n*11&&p.x<1150+n*11&&p.y>=300&&p.y<490) {
        float a=.27f;u=float4(float3(.9f,.3f,.12f)*a,a)+u*(1-a);
    }
    if(p.x>=1700&&p.x<2350&&p.y>=90&&p.y<210)u=float4(.82f,.12f,.67f,1);
    return u;
}
kernel void fixture_scene(texture2d<float,access::write> t [[texture(0)]],constant uint &n [[buffer(0)]],uint2 p [[thread_position_in_grid]]) {
    if(p.x<CW&&p.y<CH)t.write(n==999?float4(.01f,.99f,.01f,1):scene(p,n),p);
}
kernel void fixture_packed(texture2d<float,access::write> t [[texture(0)]],constant uint &n [[buffer(0)]],uint2 p [[thread_position_in_grid]]) {
    if(p.x>=FW||p.y>=FH)return;uint2 q=uint2((2*p+1)*uint2(CW,CH)/uint2(2*FW,2*FH));
    float2 displacement=foreground(q,n)?float2(32.f/1.5f,0):float2(0);
    float2 s=sqrt(displacement/float2(1008,630)*.5f);
    t.write(n==999?float4(.99f,.01f,0,1):float4(.5f+.5f*s,0,1),p);
}
kernel void fixture_ui(texture2d<float,access::write> t [[texture(0)]],constant uint2 &spec [[buffer(0)]],uint2 p [[thread_position_in_grid]]) {
    if(p.x>=CW||p.y>=CH)return;
    uint2 q=uint2(p.x,spec.y?CH-1-p.y:p.y);
    t.write(spec.x==999?float4(1,0,1,1):pureUI(q,spec.x),p);
}
struct V {float4 p [[position]];};
vertex V fixture_vertex(uint n [[vertex_id]]) {
    const float2 p[3]={float2(-1,-1),float2(3,-1),float2(-1,3)};return {float4(p[n],0,1)};
}
struct D {float z [[depth(any)]];};
fragment D fixture_depth(V in [[stage_in]],constant uint &n [[buffer(0)]]) {
    return {foreground(uint2(in.p.xy*1.5f),n)?(.1f/3.f):(.1f/10.f)};
}
kernel void fixture_samples(texture2d<float,access::read> t [[texture(0)]],device float4 *out [[buffer(0)]],uint2 p [[thread_position_in_grid]]) {
    if(p.x>=126||p.y>=79)return;uint2 q=(2*p+1)*uint2(CW,CH)/uint2(252,158);out[p.y*126+p.x]=t.read(q);
}
struct Stats {atomic_uint count,bad,maxDelta,changed;};
struct ExactStats {atomic_uint count,bad,oneMismatchPixelPlusOne,reserved;};
void exactRecord(device ExactStats &s,uint index,bool bad) {
    atomic_fetch_add_explicit(&s.count,1,memory_order_relaxed);
    if(bad) {
        atomic_fetch_add_explicit(&s.bad,1,memory_order_relaxed);
        atomic_fetch_max_explicit(&s.oneMismatchPixelPlusOne,index+1,memory_order_relaxed);
    }
}
// Snapshot original, STORED fields before core freeze or any pool overwrite.
// Keep original packed values rather than duplicating the core's unpack kernel.
kernel void fixture_original_fields(texture2d<float,access::read> packed [[texture(0)]],
    depth2d<float,access::sample> depth [[texture(1)]],device float4 *original [[buffer(0)]],uint2 p [[thread_position_in_grid]]) {
    if(p.x>=FW||p.y>=FH)return;original[p.y*FW+p.x]=float4(packed.read(p).xy,depth.read(p),0);
}
kernel void fixture_exact_color(texture2d<float,access::read> expected [[texture(0)]],
    texture2d<float,access::read> actual [[texture(1)]],device ExactStats *s [[buffer(0)]],
    constant uint2 &spec [[buffer(1)]],uint2 p [[thread_position_in_grid]]) {
    if(p.x>=CW||p.y>=CH)return;
    uint2 q=uint2(p.x,spec.y?CH-1-p.y:p.y);
    exactRecord(s[spec.x],p.y*CW+p.x,any(as_type<uint4>(expected.read(q))!=as_type<uint4>(actual.read(p))));
}
kernel void fixture_exact_fields(texture2d<float,access::read> motion [[texture(0)]],
    depth2d<float,access::sample> depth [[texture(1)]],device const float4 *original [[buffer(0)]],
    device ExactStats *s [[buffer(1)]],uint2 p [[thread_position_in_grid]]) {
    if(p.x>=FW||p.y>=FH)return;uint i=p.y*FW+p.x;float4 f=original[i];
    // Algebraic oracle from the captured packed values: -8*halfRenderExtent*d*abs(d),
    // d=packed-.5. Half conversion matches the RG16Float storage contract.
    float2 d=f.xy-.5f;
    float2 expected=float2(half2((d*abs(d))*(-float2(8064,5040))));
    exactRecord(s[1],i,as_type<uint>(f.z)!=as_type<uint>(depth.read(p)));
    exactRecord(s[2],i,any(as_type<uint2>(expected)!=as_type<uint2>(motion.read(p).xy)));
}
kernel void fixture_compare(texture2d<float,access::read> a [[texture(0)]],texture2d<float,access::read> b [[texture(1)]],
    device Stats &stats [[buffer(0)]],constant uint2 &spec [[buffer(1)]],uint2 p [[thread_position_in_grid]]) {
    if(p.x>=CW||p.y>=CH)return;
    float4 expected=a.read(p);
    if(spec.y==1) {float4 u=pureUI(uint2(p.x,CH-1-p.y),spec.x);expected=u+scene(p,spec.x)*(1-u.a);}
    uint4 x=uint4(round(clamp(expected,0.f,1.f)*255.f)),y=uint4(round(clamp(b.read(p),0.f,1.f)*255.f));
    uint4 d=uint4(abs(int4(x)-int4(y)));uint m=max(max(d.x,d.y),max(d.z,d.w));
    atomic_fetch_add_explicit(&stats.count,1,memory_order_relaxed);
    atomic_fetch_add_explicit(&stats.bad,uint(m>2),memory_order_relaxed);
    atomic_fetch_max_explicit(&stats.maxDelta,m,memory_order_relaxed);
    float4 u=pureUI(uint2(p.x,CH-1-p.y),spec.x);
    uint3 current=uint3(round(clamp(scene(p,spec.x).rgb,0.f,1.f)*255.f));
    uint3 actual=uint3(round(clamp(b.read(p).rgb,0.f,1.f)*255.f));
    atomic_fetch_add_explicit(&stats.changed,uint(u.a==0&&any(abs(int3(current)-int3(actual))>int3(3))),memory_order_relaxed);
}
)MSL";}

struct GPUFixture {
    __strong id<MTLDevice> device=nil;
    __strong id<MTLCommandQueue> queue=nil;
    __strong id<MTLComputePipelineState> scene=nil,packed=nil,ui=nil,samples=nil,compare=nil,
        originalFields=nil,exactColor=nil,exactFields=nil;
    __strong id<MTLRenderPipelineState> depth=nil;
    __strong id<MTLDepthStencilState> depthState=nil;
    __strong id<MTLTexture> color=nil,motion=nil,sourceDepth=nil,pureUI=nil;
    __strong id<MTLBuffer> seedBefore=nil,seedAfter=nil,statistics=nil;
    __strong id<MTLTexture> oracleColor=nil,oracleUI=nil;
    __strong id<MTLBuffer> oracleFields=nil,exactStatistics=nil;
    bool create() {
        device=MTLCreateSystemDefaultDevice();queue=[device newCommandQueue];NSError *error=nil;
        id<MTLLibrary> lib=[device newLibraryWithSource:FixtureShader() options:nil error:&error];
        const auto pipeline=[&](NSString *name){return [device newComputePipelineStateWithFunction:[lib newFunctionWithName:name] error:&error];};
        scene=pipeline(@"fixture_scene");packed=pipeline(@"fixture_packed");ui=pipeline(@"fixture_ui");
        samples=pipeline(@"fixture_samples");compare=pipeline(@"fixture_compare");
        originalFields=pipeline(@"fixture_original_fields");exactColor=pipeline(@"fixture_exact_color");exactFields=pipeline(@"fixture_exact_fields");
        auto *pd=[MTLRenderPipelineDescriptor new];pd.vertexFunction=[lib newFunctionWithName:@"fixture_vertex"];
        pd.fragmentFunction=[lib newFunctionWithName:@"fixture_depth"];
        pd.depthAttachmentPixelFormat=MTLPixelFormatDepth32Float_Stencil8;
        pd.stencilAttachmentPixelFormat=MTLPixelFormatDepth32Float_Stencil8;
        depth=[device newRenderPipelineStateWithDescriptor:pd error:&error];
        auto *dd=[MTLDepthStencilDescriptor new];dd.depthCompareFunction=MTLCompareFunctionAlways;dd.depthWriteEnabled=YES;
        depthState=[device newDepthStencilStateWithDescriptor:dd];
        constexpr auto rw=MTLTextureUsageShaderRead|MTLTextureUsageShaderWrite;
        color=Texture(device,MTLPixelFormatRGBA8Unorm,3024,1890,rw);
        motion=Texture(device,MTLPixelFormatRGB10A2Unorm,2016,1260,rw);
        sourceDepth=Texture(device,MTLPixelFormatDepth32Float_Stencil8,2016,1260,MTLTextureUsageShaderRead|MTLTextureUsageRenderTarget);
        pureUI=Texture(device,MTLPixelFormatRGBA8Unorm,3024,1890,rw);
        const auto options=MTLResourceStorageModeShared|MTLResourceHazardTrackingModeTracked;
        seedBefore=[device newBufferWithLength:SampleBytes options:options];
        seedAfter=[device newBufferWithLength:SampleBytes options:options];
        statistics=[device newBufferWithLength:sizeof(PixelStats) options:options];
        oracleColor=Texture(device,MTLPixelFormatRGBA8Unorm,3024,1890,MTLTextureUsageShaderRead);
        oracleUI=Texture(device,MTLPixelFormatRGBA8Unorm,3024,1890,MTLTextureUsageShaderRead);
        oracleFields=[device newBufferWithLength:2016*1260*sizeof(simd_float4) options:MTLResourceStorageModePrivate|MTLResourceHazardTrackingModeTracked];
        exactStatistics=[device newBufferWithLength:4*sizeof(ExactStats) options:options];
        if(!scene||!packed||!ui||!samples||!compare||!originalFields||!exactColor||!exactFields||!depth||!depthState||!color||!motion||!sourceDepth||!pureUI||!seedBefore||!seedAfter||!statistics||!oracleColor||!oracleUI||!oracleFields||!exactStatistics) {
            std::fprintf(stderr,"GPU fixture creation failed: %s\n",error.localizedDescription.UTF8String);return false;
        }
        return true;
    }
    void snapshotOriginalInputs(id<MTLCommandBuffer> cb) const {
        id<MTLBlitCommandEncoder> b=[cb blitCommandEncoder];
        [b fillBuffer:exactStatistics range:NSMakeRange(0,exactStatistics.length) value:0];
        copy(b,color,oracleColor);[b endEncoding];
        id<MTLComputeCommandEncoder> e=[cb computeCommandEncoder];[e setComputePipelineState:originalFields];
        [e setTexture:motion atIndex:0];[e setTexture:sourceDepth atIndex:1];
        [e setBuffer:oracleFields offset:0 atIndex:0];Dispatch(e,2016,1260);[e endEncoding];
    }
    void snapshotOriginalUI(id<MTLCommandBuffer> cb) const {
        id<MTLBlitCommandEncoder> b=[cb blitCommandEncoder];copy(b,pureUI,oracleUI);[b endEncoding];
    }
    API_AVAILABLE(macos(27.0),macCatalyst(27.0))
    void checkFrozenInputs(id<MTLCommandBuffer> cb,const StreamFI::StreamFixtureAccess::Probe &probe) const {
        id<MTLComputeCommandEncoder> e=[cb computeCommandEncoder];const simd_uint2 spec{0,0};
        [e setComputePipelineState:exactColor];[e setTexture:oracleColor atIndex:0];[e setTexture:probe.color() atIndex:1];
        [e setBuffer:exactStatistics offset:0 atIndex:0];[e setBytes:&spec length:sizeof(spec) atIndex:1];Dispatch(e,3024,1890);
        [e setComputePipelineState:exactFields];[e setTexture:probe.motion() atIndex:0];[e setTexture:probe.depth() atIndex:1];
        [e setBuffer:oracleFields offset:0 atIndex:0];[e setBuffer:exactStatistics offset:0 atIndex:1];
        Dispatch(e,2016,1260);[e endEncoding];
    }
    API_AVAILABLE(macos(27.0),macCatalyst(27.0))
    void checkFrozenUI(id<MTLCommandBuffer> cb,const StreamFI::StreamFixtureAccess::Probe &probe,bool flip) const {
        id<MTLComputeCommandEncoder> e=[cb computeCommandEncoder];const simd_uint2 spec{3,flip?1u:0u};
        [e setComputePipelineState:exactColor];[e setTexture:oracleUI atIndex:0];[e setTexture:probe.ui() atIndex:1];
        [e setBuffer:exactStatistics offset:0 atIndex:0];[e setBytes:&spec length:sizeof(spec) atIndex:1];
        Dispatch(e,3024,1890);[e endEncoding];
    }
    static void copy(id<MTLBlitCommandEncoder> b,id<MTLTexture> from,id<MTLTexture> to) {
        [b copyFromTexture:from sourceSlice:0 sourceLevel:0 sourceOrigin:MTLOriginMake(0,0,0)
            sourceSize:MTLSizeMake(3024,1890,1) toTexture:to destinationSlice:0 destinationLevel:0 destinationOrigin:MTLOriginMake(0,0,0)];
    }
    static StreamFI::CameraSnapshot camera() {
        return PerspectiveCamera(58,1.6f);
    }
    void fields(id<MTLCommandBuffer> cb,unsigned n) const {
        id<MTLComputeCommandEncoder> e=[cb computeCommandEncoder];
        [e setComputePipelineState:scene];[e setTexture:color atIndex:0];[e setBytes:&n length:sizeof(n) atIndex:0];Dispatch(e,3024,1890);
        [e setComputePipelineState:packed];[e setTexture:motion atIndex:0];Dispatch(e,2016,1260);[e endEncoding];
        auto *pass=[MTLRenderPassDescriptor renderPassDescriptor];
        pass.depthAttachment.texture=sourceDepth;pass.depthAttachment.loadAction=MTLLoadActionClear;
        pass.depthAttachment.storeAction=MTLStoreActionStore;pass.depthAttachment.clearDepth=0;
        pass.stencilAttachment.texture=sourceDepth;pass.stencilAttachment.loadAction=MTLLoadActionClear;
        pass.stencilAttachment.storeAction=MTLStoreActionDontCare;
        id<MTLRenderCommandEncoder> r=[cb renderCommandEncoderWithDescriptor:pass];
        if(n!=999) {
            [r setRenderPipelineState:depth];[r setDepthStencilState:depthState];[r setCullMode:MTLCullModeNone];
            [r setFragmentBytes:&n length:sizeof(n) atIndex:0];[r drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
        }
        [r endEncoding];
    }
    void UI(id<MTLCommandBuffer> cb,unsigned n,bool raw) const {
        const simd_uint2 spec{n,raw?1u:0u};id<MTLComputeCommandEncoder> e=[cb computeCommandEncoder];
        [e setComputePipelineState:ui];[e setTexture:pureUI atIndex:0];[e setBytes:&spec length:sizeof(spec) atIndex:0];
        Dispatch(e,3024,1890);[e endEncoding];
    }
    void sample(id<MTLCommandBuffer> cb,id<MTLTexture> t,id<MTLBuffer> buffer) const {
        id<MTLComputeCommandEncoder> e=[cb computeCommandEncoder];[e setComputePipelineState:samples];
        [e setTexture:t atIndex:0];[e setBuffer:buffer offset:0 atIndex:0];Dispatch(e,126,79);[e endEncoding];
    }
    PixelStats compareTextures(id<MTLTexture> a,id<MTLTexture> b,unsigned n,bool analyticSeed) const {
        id<MTLCommandBuffer> cb=[queue commandBuffer];id<MTLBlitCommandEncoder> blit=[cb blitCommandEncoder];
        [blit fillBuffer:statistics range:NSMakeRange(0,sizeof(PixelStats)) value:0];[blit endEncoding];
        const simd_uint2 spec{n,analyticSeed?1u:0u};id<MTLComputeCommandEncoder> e=[cb computeCommandEncoder];
        [e setComputePipelineState:compare];[e setTexture:a atIndex:0];[e setTexture:b atIndex:1];
        [e setBuffer:statistics offset:0 atIndex:0];[e setBytes:&spec length:sizeof(spec) atIndex:1];
        Dispatch(e,3024,1890);[e endEncoding];
        if(!Wait(cb))return {0,UINT32_MAX,UINT32_MAX,0};
        return *static_cast<const PixelStats *>(statistics.contents);
    }
};

struct DynamicFlipStats { uint32_t count,bad,maxDelta,nonzero; };
static_assert(sizeof(DynamicFlipStats)==16,"dynamic flip statistics layout");
struct DynamicCompareStats { uint32_t count,bad,maxDelta,changed; };
static_assert(sizeof(DynamicCompareStats)==16,"dynamic compare statistics layout");

static NSString *DynamicFixtureShader() {return @R"MSL(
#include <metal_stdlib>
using namespace metal;
constant uint CW=3550,CH=2220,FW=2662,FH=1664;
float4 scene(uint2 p,uint n) {
    float2 q=float2(p)/float2(CW,CH);
    return float4(.04f+.75f*q.x,.08f+.55f*q.y,.20f+.35f*sin(q.x*17.f+q.y*9.f+n*.13f),1);
}
float4 finalColor(uint2 p,uint n) {
    float2 q=float2(p)/float2(CW,CH);
    bool bar=p.y>120+n*41&&p.y<700+n*41&&p.x>180&&p.x<2600;
    float a=p.x>2800?0.55f:1;
    return bar?float4(.12f,.86f+.08f*q.x,.28f,a):float4(.07f+.31f*q.x,.48f*q.y,.82f-.22f*q.y,a);
}
kernel void dynamic_scene(texture2d<float,access::write> t [[texture(0)]],
    constant uint &n [[buffer(0)]],uint2 p [[thread_position_in_grid]]) {
    if(p.x<CW&&p.y<CH)t.write(scene(p,n),p);
}
kernel void dynamic_motion(texture2d<float,access::write> t [[texture(0)]],
    constant uint &n [[buffer(0)]],uint2 p [[thread_position_in_grid]]) {
    if(p.x>=FW||p.y>=FH)return;
    float2 d=(float2(p)/float2(FW,FH)-.5f)*.02f;
    t.write(float4(.5f+.5f*d,0,1),p);
}
kernel void dynamic_final(texture2d<float,access::write> t [[texture(0)]],
    constant uint &n [[buffer(0)]],uint2 p [[thread_position_in_grid]]) {
    if(p.x<CW&&p.y<CH)t.write(finalColor(p,n),p);
}
kernel void dynamic_flip_compare(texture2d<float,access::read> source [[texture(0)]],
    texture2d<float,access::read> actual [[texture(1)]],
    device atomic_uint *stats [[buffer(0)]],uint2 p [[thread_position_in_grid]]) {
    if(p.x>=CW||p.y>=CH)return;
    uint4 expected=uint4(round(clamp(source.read(uint2(p.x,CH-1-p.y)),0.f,1.f)*255.f));
    uint4 observed=uint4(round(clamp(actual.read(p),0.f,1.f)*255.f));
    uint4 d=uint4(abs(int4(expected)-int4(observed)));
    uint m=max(max(d.x,d.y),max(d.z,d.w));
    atomic_fetch_add_explicit(&stats[0],1,memory_order_relaxed);
    atomic_fetch_add_explicit(&stats[1],uint(m!=0),memory_order_relaxed);
    atomic_fetch_max_explicit(&stats[2],m,memory_order_relaxed);
    atomic_fetch_add_explicit(&stats[3],uint(any(observed.rgb!=uint3(0))),memory_order_relaxed);
}
kernel void dynamic_compare(texture2d<float,access::read> expectedTexture [[texture(0)]],
    texture2d<float,access::read> actualTexture [[texture(1)]],
    device atomic_uint *stats [[buffer(0)]],uint2 p [[thread_position_in_grid]]) {
    if(p.x>=CW||p.y>=CH)return;
    uint4 expected=uint4(round(clamp(expectedTexture.read(p),0.f,1.f)*255.f));
    uint4 actual=uint4(round(clamp(actualTexture.read(p),0.f,1.f)*255.f));
    uint4 d=uint4(abs(int4(expected)-int4(actual)));
    uint m=max(max(d.x,d.y),max(d.z,d.w));
    atomic_fetch_add_explicit(&stats[0],1,memory_order_relaxed);
    atomic_fetch_add_explicit(&stats[1],uint(m>2),memory_order_relaxed);
    atomic_fetch_max_explicit(&stats[2],m,memory_order_relaxed);
    atomic_fetch_add_explicit(&stats[3],uint(m!=0),memory_order_relaxed);
}
)MSL";}

struct DynamicGPUFixture {
    static constexpr NSUInteger colorWidth=3550,colorHeight=2220;
    static constexpr NSUInteger fieldWidth=2662,fieldHeight=1664;
    __strong id<MTLDevice> device=nil;
    __strong id<MTLCommandQueue> queue=nil;
    __strong id<MTLComputePipelineState> scene=nil,motion=nil,final=nil,flipCompare=nil,compare=nil;
    __strong id<MTLTexture> color=nil,motionTexture=nil,sourceDepth=nil,finalTexture=nil;
    __strong id<MTLBuffer> flipStatistics=nil;
    bool create() {
        device=MTLCreateSystemDefaultDevice();
        if(!device)return false;
        queue=[device newCommandQueue];
        NSError *error=nil;
        id<MTLLibrary> library=[device newLibraryWithSource:DynamicFixtureShader() options:nil error:&error];
        const auto pipeline=[&](NSString *name){return [device newComputePipelineStateWithFunction:[library newFunctionWithName:name] error:&error];};
        scene=pipeline(@"dynamic_scene");motion=pipeline(@"dynamic_motion");
        final=pipeline(@"dynamic_final");flipCompare=pipeline(@"dynamic_flip_compare");
        compare=pipeline(@"dynamic_compare");
        constexpr auto readWrite=MTLTextureUsageShaderRead|MTLTextureUsageShaderWrite;
        color=Texture(device,MTLPixelFormatRGBA8Unorm,colorWidth,colorHeight,readWrite);
        motionTexture=Texture(device,MTLPixelFormatRGB10A2Unorm,fieldWidth,fieldHeight,readWrite);
        sourceDepth=Texture(device,MTLPixelFormatDepth32Float_Stencil8,fieldWidth,fieldHeight,
            MTLTextureUsageShaderRead|MTLTextureUsageRenderTarget);
        finalTexture=Texture(device,MTLPixelFormatBGRA8Unorm,colorWidth,colorHeight,readWrite,
            MTLStorageModeShared);
        flipStatistics=[device newBufferWithLength:sizeof(DynamicFlipStats)
            options:MTLResourceStorageModeShared|MTLResourceHazardTrackingModeTracked];
        if(!queue||!scene||!motion||!final||!flipCompare||!compare||!color||!motionTexture||
           !sourceDepth||!finalTexture||!flipStatistics||finalTexture.storageMode!=MTLStorageModeShared||
           finalTexture.pixelFormat!=MTLPixelFormatBGRA8Unorm||finalTexture.heap||
           finalTexture.isAliasable||finalTexture.framebufferOnly) {
            std::fprintf(stderr,"dynamic GPU fixture creation failed: %s\n",
                error.localizedDescription.UTF8String);return false;
        }
        return true;
    }
    static StreamFI::CameraSnapshot camera(float fieldOfViewDegrees=58,bool negativeY=true,
        NSUInteger width=fieldWidth,NSUInteger height=fieldHeight) {
        return PerspectiveCamera(fieldOfViewDegrees,float(width)/float(height),negativeY);
    }
    void fields(id<MTLCommandBuffer> cb,unsigned n) const {
        id<MTLComputeCommandEncoder> e=[cb computeCommandEncoder];
        [e setComputePipelineState:scene];[e setTexture:color atIndex:0];
        [e setBytes:&n length:sizeof(n) atIndex:0];Dispatch(e,colorWidth,colorHeight);
        [e setComputePipelineState:motion];[e setTexture:motionTexture atIndex:0];
        [e setBytes:&n length:sizeof(n) atIndex:0];Dispatch(e,fieldWidth,fieldHeight);
        [e setComputePipelineState:final];[e setTexture:finalTexture atIndex:0];
        [e setBytes:&n length:sizeof(n) atIndex:0];Dispatch(e,colorWidth,colorHeight);
        [e endEncoding];
        auto *pass=[MTLRenderPassDescriptor renderPassDescriptor];
        pass.depthAttachment.texture=sourceDepth;pass.depthAttachment.loadAction=MTLLoadActionClear;
        pass.depthAttachment.storeAction=MTLStoreActionStore;pass.depthAttachment.clearDepth=.4;
        pass.stencilAttachment.texture=sourceDepth;pass.stencilAttachment.loadAction=MTLLoadActionClear;
        pass.stencilAttachment.storeAction=MTLStoreActionDontCare;
        id<MTLRenderCommandEncoder> r=[cb renderCommandEncoderWithDescriptor:pass];[r endEncoding];
    }
    DynamicFlipStats compareFinalFlip(id<MTLTexture> output) const {
        id<MTLCommandBuffer> cb=[queue commandBuffer];
        id<MTLBlitCommandEncoder> blit=[cb blitCommandEncoder];
        [blit fillBuffer:flipStatistics range:NSMakeRange(0,sizeof(DynamicFlipStats)) value:0];
        [blit endEncoding];
        id<MTLComputeCommandEncoder> e=[cb computeCommandEncoder];
        [e setComputePipelineState:flipCompare];[e setTexture:finalTexture atIndex:0];
        [e setTexture:output atIndex:1];[e setBuffer:flipStatistics offset:0 atIndex:0];
        Dispatch(e,colorWidth,colorHeight);[e endEncoding];
        if(!Wait(cb))return {};
        return *static_cast<const DynamicFlipStats *>(flipStatistics.contents);
    }
    DynamicCompareStats compareOutputs(id<MTLTexture> expected,id<MTLTexture> actual) const {
        id<MTLCommandBuffer> cb=[queue commandBuffer];
        id<MTLBlitCommandEncoder> blit=[cb blitCommandEncoder];
        [blit fillBuffer:flipStatistics range:NSMakeRange(0,sizeof(DynamicCompareStats)) value:0];
        [blit endEncoding];
        id<MTLComputeCommandEncoder> e=[cb computeCommandEncoder];
        [e setComputePipelineState:compare];[e setTexture:expected atIndex:0];
        [e setTexture:actual atIndex:1];[e setBuffer:flipStatistics offset:0 atIndex:0];
        Dispatch(e,colorWidth,colorHeight);[e endEncoding];
        if(!Wait(cb))return {};
        return *static_cast<const DynamicCompareStats *>(flipStatistics.contents);
    }
};

API_AVAILABLE(macos(27.0),macCatalyst(27.0))
static bool TexturePoolBudgetSequence(DynamicGPUFixture &f,NSMutableDictionary *report) {
    using namespace StreamFI;
    auto budget=std::make_shared<Existing::Budget>();
    budget->setTexturePoolEnabled(true);
    constexpr auto usage=MTLTextureUsageShaderRead|MTLTextureUsageShaderWrite;
    const auto idleTexture=[&](NSUInteger width,NSUInteger height,NSString *label) {
        auto texture=Existing::NewTexture(f.device,budget,MTLPixelFormatRGBA8Unorm,
            width,height,usage,label);
        REQUIRE(texture&&texture->value&&texture->reservedBytes);
        texture.reset();
        return true;
    };

    REQUIRE(UFRGameFrameInterpolationV1::kMaximumPooledTextures==12);
    for(NSUInteger index=0;index<UFRGameFrameInterpolationV1::kMaximumPooledTextures;++index)
        REQUIRE(idleTexture(64+index,64,[NSString stringWithFormat:@"UFREvictionIdle%lu",(unsigned long)index]));
    REQUIRE(budget->pooledTextureCount()==UFRGameFrameInterpolationV1::kMaximumPooledTextures);
    const uint64_t fullPoolAllocated=budget->allocated.load(std::memory_order_relaxed);
    auto thirteenth=Existing::NewTexture(f.device,budget,MTLPixelFormatRGBA8Unorm,76,64,usage,
        @"UFREvictionThirteenth");
    REQUIRE(thirteenth&&thirteenth->value);
    thirteenth.reset();
    REQUIRE(budget->texturePoolCapacityRejects.load(std::memory_order_relaxed)==1);
    REQUIRE(budget->texturePoolReturns.load(std::memory_order_relaxed)==
        UFRGameFrameInterpolationV1::kMaximumPooledTextures);
    REQUIRE(budget->pooledTextureCount()==UFRGameFrameInterpolationV1::kMaximumPooledTextures);
    REQUIRE(budget->allocated.load(std::memory_order_relaxed)==fullPoolAllocated);

    auto staleLease=Existing::NewTexture(f.device,budget,MTLPixelFormatRGBA8Unorm,64,64,usage,
        @"UFREvictionStaleLease");
    REQUIRE(staleLease&&staleLease->value);
    REQUIRE(budget->pooledTextureCount()==UFRGameFrameInterpolationV1::kMaximumPooledTextures-1);
    budget->resetTexturePool(false);
    REQUIRE(budget->pooledTextureCount()==0);
    REQUIRE(budget->allocated.load(std::memory_order_relaxed)==staleLease->allocatedBytes);
    staleLease.reset();
    REQUIRE(budget->texturePoolStaleRejects.load(std::memory_order_relaxed)==1);
    REQUIRE(budget->allocated.load(std::memory_order_relaxed)==0);
    REQUIRE(budget->reserved.load(std::memory_order_relaxed)==0);

    REQUIRE(idleTexture(128,96,@"UFREvictionKeyBase"));
    const uint64_t hitsBeforeKeyChecks=
        budget->texturePoolHits.load(std::memory_order_relaxed);
    const uint64_t missesBeforeKeyChecks=
        budget->texturePoolMisses.load(std::memory_order_relaxed);
    auto differentUsage=Existing::NewTexture(f.device,budget,MTLPixelFormatRGBA8Unorm,128,96,
        MTLTextureUsageShaderRead|MTLTextureUsageRenderTarget,@"UFREvictionDifferentUsage");
    REQUIRE(differentUsage&&differentUsage->value);
    differentUsage.reset();
    auto differentFormat=Existing::NewTexture(f.device,budget,MTLPixelFormatRGBA16Float,128,96,
        usage,@"UFREvictionDifferentFormat");
    REQUIRE(differentFormat&&differentFormat->value);
    differentFormat.reset();
    auto differentWidth=Existing::NewTexture(f.device,budget,MTLPixelFormatRGBA8Unorm,129,96,
        usage,@"UFREvictionDifferentWidth");
    REQUIRE(differentWidth&&differentWidth->value);
    differentWidth.reset();
    auto differentHeight=Existing::NewTexture(f.device,budget,MTLPixelFormatRGBA8Unorm,128,97,
        usage,@"UFREvictionDifferentHeight");
    REQUIRE(differentHeight&&differentHeight->value);
    differentHeight.reset();
    REQUIRE(budget->texturePoolHits.load(std::memory_order_relaxed)==hitsBeforeKeyChecks);
    REQUIRE(budget->texturePoolMisses.load(std::memory_order_relaxed)==
        missesBeforeKeyChecks+4);
    REQUIRE(budget->pooledTextureCount()==5);
    budget->resetTexturePool(false);
    REQUIRE(budget->allocated.load(std::memory_order_relaxed)==0);
    REQUIRE(budget->reserved.load(std::memory_order_relaxed)==0);

    REQUIRE(idleTexture(100,100,@"UFREvictionSmallA"));
    REQUIRE(idleTexture(101,100,@"UFREvictionSmallB"));
    const uint64_t evictionCount=budget->texturePoolBudgetEvictions.load(std::memory_order_relaxed);
    const uint64_t recoveryCount=budget->texturePoolBudgetRecoveries.load(std::memory_order_relaxed);
    const uint64_t heldToLimit=StreamFI::kMaximumOwnBytes-
        budget->reserved.load(std::memory_order_relaxed);
    REQUIRE(budget->reserve(heldToLimit));
    REQUIRE(budget->reservePreferTexturePoolEviction(1));
    REQUIRE(budget->texturePoolBudgetEvictions.load(std::memory_order_relaxed)==evictionCount+1);
    REQUIRE(budget->texturePoolBudgetRecoveries.load(std::memory_order_relaxed)==recoveryCount+1);
    REQUIRE(budget->pooledTextureCount()==1);
    budget->release(0,heldToLimit);
    budget->release(0,1);

    const size_t idleBeforeImpossible=budget->pooledTextureCount();
    const uint64_t evictionsBeforeImpossible=
        budget->texturePoolBudgetEvictions.load(std::memory_order_relaxed);
    const uint64_t failuresBeforeImpossible=
        budget->texturePoolBudgetFailures.load(std::memory_order_relaxed);
    REQUIRE(!budget->reservePreferTexturePoolEviction(StreamFI::kMaximumOwnBytes+1));
    REQUIRE(budget->pooledTextureCount()==idleBeforeImpossible);
    REQUIRE(budget->texturePoolBudgetEvictions.load(std::memory_order_relaxed)==
        evictionsBeforeImpossible);
    REQUIRE(budget->texturePoolBudgetFailures.load(std::memory_order_relaxed)==
        failuresBeforeImpossible+1);

    REQUIRE(idleTexture(102,100,@"UFREvictionSmallC"));
    const uint64_t idleReservationAfterThird=
        budget->reserved.load(std::memory_order_relaxed);
    const uint64_t heldAfterIdle=StreamFI::kMaximumOwnBytes-
        idleReservationAfterThird;
    REQUIRE(budget->reserve(heldAfterIdle));
    const size_t idleBeforeFailure=budget->pooledTextureCount();
    REQUIRE(idleBeforeFailure==2);
    const uint64_t recoveriesBeforeFailure=
        budget->texturePoolBudgetRecoveries.load(std::memory_order_relaxed);
    const uint64_t failuresBeforeFailure=
        budget->texturePoolBudgetFailures.load(std::memory_order_relaxed);
    REQUIRE(!budget->reservePreferTexturePoolEviction(idleReservationAfterThird+1));
    REQUIRE(budget->pooledTextureCount()==0);
    REQUIRE(budget->texturePoolBudgetEvictions.load(std::memory_order_relaxed)==
        evictionsBeforeImpossible+idleBeforeFailure);
    REQUIRE(budget->texturePoolBudgetRecoveries.load(std::memory_order_relaxed)==
        recoveriesBeforeFailure);
    REQUIRE(budget->texturePoolBudgetFailures.load(std::memory_order_relaxed)==
        failuresBeforeFailure+1);
    budget->release(0,heldAfterIdle);
    REQUIRE(budget->allocated.load(std::memory_order_relaxed)==0);
    REQUIRE(budget->reserved.load(std::memory_order_relaxed)==0);

    report[@"capacityBoundEntries"]=@(UFRGameFrameInterpolationV1::kMaximumPooledTextures);
    report[@"thirteenthRecycleRejectedAndReleased"]=@YES;
    report[@"staleGenerationRejectedAndReleased"]=@YES;
    report[@"formatWidthHeightUsageKeyChecked"]=@YES;
    report[@"budgetEvictionRetryRecovered"]=@YES;
    report[@"oversizeRejectedWithoutEviction"]=@YES;
    report[@"idleExhaustionFailedFast"]=@YES;
    report[@"capacityRejects"]=@(budget->texturePoolCapacityRejects.load(std::memory_order_relaxed));
    report[@"staleRejects"]=@(budget->texturePoolStaleRejects.load(std::memory_order_relaxed));
    report[@"budgetEvictions"]=@(budget->texturePoolBudgetEvictions.load(std::memory_order_relaxed));
    report[@"budgetRecoveries"]=@(budget->texturePoolBudgetRecoveries.load(std::memory_order_relaxed));
    report[@"budgetFailures"]=@(budget->texturePoolBudgetFailures.load(std::memory_order_relaxed));
    report[@"finalPooledTextures"]=@(budget->pooledTextureCount());
    report[@"finalLiveOwnBytes"]=@(budget->allocated.load(std::memory_order_relaxed));
    report[@"finalReservedOwnBytes"]=@(budget->reserved.load(std::memory_order_relaxed));
    return true;
}

API_AVAILABLE(macos(27.0),macCatalyst(27.0))
static bool CompositedFinalAdmission(DynamicGPUFixture &f,NSMutableDictionary *report) {
    using namespace StreamFI;
    constexpr NSUInteger width=64,height=32;
    const auto descriptor=[] {
        auto *value=[MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
            width:width height:height mipmapped:NO];
        value.usage=MTLTextureUsageShaderRead;
        value.storageMode=MTLStorageModeShared;
        value.hazardTrackingMode=MTLHazardTrackingModeTracked;
        return value;
    };

    id<MTLTexture> shared=[f.device newTextureWithDescriptor:descriptor()];
    REQUIRE(shared);
    REQUIRE(Detail::ExactCompositedFinalSource(shared,f.device,width,height));

    __strong id<MTLTexture> managed=nil;
#if TARGET_OS_OSX || TARGET_OS_MACCATALYST
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
    auto *managedDescriptor=descriptor();
    managedDescriptor.storageMode=MTLStorageModeManaged;
    managed=[f.device newTextureWithDescriptor:managedDescriptor];
#pragma clang diagnostic pop
    if(managed)REQUIRE(Detail::ExactCompositedFinalSource(managed,f.device,width,height));
#endif

    auto *wrongFormat=descriptor();
    wrongFormat.pixelFormat=MTLPixelFormatRGBA16Float;
    id<MTLTexture> wrongFormatTexture=[f.device newTextureWithDescriptor:wrongFormat];
    REQUIRE(wrongFormatTexture&&
        !Detail::ExactCompositedFinalSource(wrongFormatTexture,f.device,width,height));

    auto *wrongSize=descriptor();
    id<MTLTexture> wrongSizeTexture=[f.device newTextureWithDescriptor:wrongSize];
    REQUIRE(wrongSizeTexture&&
        !Detail::ExactCompositedFinalSource(wrongSizeTexture,f.device,width+1,height));

    auto *arrayDescriptor=descriptor();
    arrayDescriptor.textureType=MTLTextureType2DArray;
    arrayDescriptor.arrayLength=2;
    id<MTLTexture> arrayTexture=[f.device newTextureWithDescriptor:arrayDescriptor];
    REQUIRE(arrayTexture&&
        !Detail::ExactCompositedFinalSource(arrayTexture,f.device,width,height));

    auto *mipDescriptor=descriptor();
    mipDescriptor.mipmapLevelCount=2;
    id<MTLTexture> mipTexture=[f.device newTextureWithDescriptor:mipDescriptor];
    REQUIRE(mipTexture&&!Detail::ExactCompositedFinalSource(mipTexture,f.device,width,height));

    auto *multisampleDescriptor=descriptor();
    multisampleDescriptor.textureType=MTLTextureType2DMultisample;
    multisampleDescriptor.sampleCount=4;
    multisampleDescriptor.usage=MTLTextureUsageRenderTarget;
    id<MTLTexture> multisampleTexture=[f.device newTextureWithDescriptor:multisampleDescriptor];
    REQUIRE(multisampleTexture&&
        !Detail::ExactCompositedFinalSource(multisampleTexture,f.device,width,height));

    auto *noShaderReadDescriptor=descriptor();
    noShaderReadDescriptor.usage=MTLTextureUsageRenderTarget;
    id<MTLTexture> noShaderReadTexture=[f.device newTextureWithDescriptor:noShaderReadDescriptor];
    REQUIRE(noShaderReadTexture&&
        !Detail::ExactCompositedFinalSource(noShaderReadTexture,f.device,width,height));

    auto *untrackedDescriptor=descriptor();
    untrackedDescriptor.hazardTrackingMode=MTLHazardTrackingModeUntracked;
    id<MTLTexture> untrackedTexture=[f.device newTextureWithDescriptor:untrackedDescriptor];
    REQUIRE(untrackedTexture&&
        !Detail::ExactCompositedFinalSource(untrackedTexture,f.device,width,height));

    auto *privateDescriptor=descriptor();
    privateDescriptor.storageMode=MTLStorageModePrivate;
    auto alignment=[f.device heapTextureSizeAndAlignWithDescriptor:privateDescriptor];
    MTLHeapDescriptor *heapDescriptor=[MTLHeapDescriptor new];
    heapDescriptor.size=alignment.size;
    heapDescriptor.type=MTLHeapTypePlacement;
    heapDescriptor.hazardTrackingMode=MTLHazardTrackingModeTracked;
    id<MTLHeap> heap=alignment.size?[f.device newHeapWithDescriptor:heapDescriptor]:nil;
    id<MTLTexture> heapTexture=heap?[heap newTextureWithDescriptor:privateDescriptor offset:0]:nil;
    if(heapTexture) {
        REQUIRE(heapTexture.heap);
        REQUIRE(!Detail::ExactCompositedFinalSource(heapTexture,f.device,width,height));
    }

    report[@"sharedBGRA8Accepted"]=@YES;
    report[@"managedBGRA8Created"]=@(managed!=nil);
    report[@"managedBGRA8AcceptedWhenSupported"]=@(managed!=nil);
    report[@"exactFormatSize2DSamplesMipsShaderReadTrackedHeapGates"]=@YES;
    report[@"heapAliasCreated"]=@(heapTexture!=nil);
    return true;
}

static NSDictionary *ExactJSON(ExactStats s,unsigned width) {
    const uint32_t index=s.oneMismatchPixelPlusOne?s.oneMismatchPixelPlusOne-1:0;
    return @{ @"pixels":@(s.count),@"bitwiseMismatches":@(s.bad),
        @"oneMismatchX":s.bad?@(index%width):(id)NSNull.null,
        @"oneMismatchY":s.bad?@(index/width):(id)NSNull.null };
}

API_AVAILABLE(macos(27.0),macCatalyst(27.0))
static bool SplitSequence(GPUFixture &f,bool overwrite,bool uiInRaw,bool flip,
    std::shared_ptr<StreamFI::OutputLease> *out,NSMutableDictionary *report) {
    NSError *error=nil;auto stream=StreamFI::Stream::create(f.device,&error);
    if(stream&&std::getenv("UFR_FI_TEST_DISABLE_TEXTURE_POOL"))
        StreamFI::StreamFixtureAccess::setTexturePool(*stream,false);
    if(!stream||!stream->arm(4,&error)) {
        std::fprintf(stderr,"stream create/arm: %s\n",error.localizedDescription.UTF8String);return false;
    }
    const auto camera=GPUFixture::camera();const double start=StreamFI::Detail::NativeTime();
    std::shared_ptr<StreamFI::OutputLease> seedLease;
    NSMutableArray *kinds=[NSMutableArray array],*exactRows=[NSMutableArray array];PixelStats seedStats{};
    bool exactInputsMatched=true;
    for(unsigned n=0;n<4;++n) {@autoreleasepool {
        id<MTLCommandBuffer> cb=[f.queue commandBuffer];f.fields(cb,n);
        f.snapshotOriginalInputs(cb);
        std::shared_ptr<StreamFI::Ticket> ticket;
        REQUIRE(stream->freeze(cb,f.color,f.sourceDepth,f.motion,camera,n+1,start+n/60.,&ticket,&error));
        REQUIRE(ticket&&ticket->metadata&&!ticket->completion->completed.load(std::memory_order_acquire));
        auto probe=StreamFI::StreamFixtureAccess::hold(*stream,ticket);REQUIRE(probe);
        if(overwrite)f.fields(cb,999); // Game source pool is reused BEFORE finish.
        f.checkFrozenInputs(cb,probe); // Read actual owned inputs before any FI encode.
        f.UI(cb,n,uiInRaw);
        f.snapshotOriginalUI(cb);
        std::shared_ptr<StreamFI::Result> result;
        REQUIRE(stream->finish(cb,ticket,f.pureUI,flip,&result,&error));
        REQUIRE(result&&result->output&&result->output->texture());
        [kinds addObject:StreamFI::Detail::KindName(result->kind)];
        if(n==0) {seedLease=result->output;f.sample(cb,seedLease->texture(),f.seedBefore);}
        else REQUIRE(result->output->texture()!=seedLease->texture());
        if(overwrite)f.UI(cb,999,false); // Caller UI pool is reused AFTER finish.
        f.checkFrozenUI(cb,probe,flip);
        REQUIRE(Wait(cb));
        REQUIRE(result->completion->completed.load(std::memory_order_acquire)&&result->completion->gpuSucceeded);
        const ExactStats *exact=static_cast<const ExactStats *>(f.exactStatistics.contents);
        const bool exactPass=exact[0].count==5715360&&exact[1].count==2540160&&
            exact[2].count==2540160&&exact[3].count==5715360&&
            !exact[0].bad&&!exact[1].bad&&!exact[2].bad&&!exact[3].bad;
        exactInputsMatched=exactInputsMatched&&exactPass;
        [exactRows addObject:@{@"sourceOrdinal":@(n+1),@"passed":@(exactPass),
            @"color":ExactJSON(exact[0],3024),@"depth":ExactJSON(exact[1],2016),
            @"decodedMotion":ExactJSON(exact[2],2016),@"pureUIInRawOrientation":ExactJSON(exact[3],3024)}];
        probe={}; // Test observation must not extend production resource lifetimes.
        REQUIRE(stream->pendingFrames()==0&&stream->liveOwnAllocatedBytes()<=StreamFI::kMaximumOwnBytes);
        if(n==0&&!(!uiInRaw&&!flip)) {
            seedStats=f.compareTextures(seedLease->texture(),seedLease->texture(),0,true);
            REQUIRE(seedStats.count==5715360&&seedStats.bad==0);
        }
        if(n==3) {REQUIRE(result->interpolationCandidate());*out=result->output;}
    }}
    id<MTLCommandBuffer> sampleCB=[f.queue commandBuffer];f.sample(sampleCB,seedLease->texture(),f.seedAfter);
    REQUIRE(Wait(sampleCB));
    REQUIRE(std::memcmp(f.seedBefore.contents,f.seedAfter.contents,SampleBytes)==0);
    const uint64_t peak=stream->peakOwnAllocatedBytes();stream->stop();seedLease.reset();
    REQUIRE(stream->liveOwnAllocatedBytes()==(*out)->texture().allocatedSize);
    report[@"kinds"]=kinds;report[@"peakOwnBytes"]=@(peak);
    report[@"leasedOutputWasNotReused"]=@YES;report[@"allCompletionsSucceeded"]=@YES;
    report[@"seedAnalyticPixels"]=@(seedStats.count);report[@"seedAnalyticOver2UNORM"]=@(seedStats.bad);
    report[@"sourceOverwrittenBetweenFreezeAndFinish"]=@(overwrite);
    report[@"uiOverwrittenAfterFinish"]=@(overwrite);report[@"uiFlipY"]=@(flip);
    report[@"exactFrozenInputsMatched"]=@(exactInputsMatched);report[@"perSourceFrozenInputChecks"]=exactRows;
    return true;
}

API_AVAILABLE(macos(27.0),macCatalyst(27.0))
static bool LifetimeAndRejection(GPUFixture &f,NSMutableDictionary *report) {
    const auto camera=GPUFixture::camera();NSError *error=nil;
    for(unsigned variant=0;variant<2;++variant) {@autoreleasepool {
        auto stream=StreamFI::Stream::create(f.device,&error);REQUIRE(stream&&stream->arm(4,&error));
        id<MTLCommandBuffer> cb=[f.queue commandBuffer];f.fields(cb,0);
        std::shared_ptr<StreamFI::Ticket> ticket;REQUIRE(stream->freeze(cb,f.color,f.sourceDepth,f.motion,camera,1,StreamFI::Detail::NativeTime(),&ticket,&error));
        id<MTLCommandBuffer> wrong=[f.queue commandBuffer];
        if(variant==0) {
            std::shared_ptr<StreamFI::Ticket> rejected;
            REQUIRE(!stream->freeze(wrong,f.color,f.sourceDepth,f.motion,camera,2,StreamFI::Detail::NativeTime(),&rejected,&error));
        } else {
            std::shared_ptr<StreamFI::Result> rejected;
            REQUIRE(!stream->finish(wrong,ticket,f.pureUI,true,&rejected,&error));
        }
        REQUIRE(!stream->armed());stream->stop();
        REQUIRE(stream->pendingFrames()==1&&stream->liveOwnAllocatedBytes()>40000000);
        REQUIRE(Wait(cb));
        REQUIRE(ticket->completion->completed.load(std::memory_order_acquire)&&!ticket->completion->gpuSucceeded);
        REQUIRE(stream->pendingFrames()==0&&stream->liveOwnAllocatedBytes()==0);
    }}
    auto stream=StreamFI::Stream::create(f.device,&error);REQUIRE(stream&&stream->arm(4,&error));
    id<MTLCommandBuffer> cancelled=[f.queue commandBuffer];f.fields(cancelled,0);
    std::shared_ptr<StreamFI::Ticket> old;
    REQUIRE(stream->freeze(cancelled,f.color,f.sourceDepth,f.motion,camera,7,StreamFI::Detail::NativeTime(),&old,&error));
    stream->reset();REQUIRE(stream->armed()&&stream->liveOwnAllocatedBytes()>40000000);
    REQUIRE(Wait(cancelled));REQUIRE(old->completion->completed.load(std::memory_order_acquire)&&old->completion->cancelled);
    REQUIRE(stream->liveOwnAllocatedBytes()==0&&stream->pendingFrames()==0);
    id<MTLCommandBuffer> cb=[f.queue commandBuffer];f.fields(cb,0);
    std::shared_ptr<StreamFI::Ticket> ticket;
    REQUIRE(stream->freeze(cb,f.color,f.sourceDepth,f.motion,camera,99,StreamFI::Detail::NativeTime(),&ticket,&error));
    f.UI(cb,0,false);std::shared_ptr<StreamFI::Result> result;
    REQUIRE(stream->finish(cb,ticket,f.pureUI,true,&result,&error));REQUIRE(result->kind==StreamFI::FrameKind::Seed);
    auto lease=result->output;const uint64_t bytes=lease->texture().allocatedSize;
    stream->stop();REQUIRE(stream->pendingFrames()==1&&stream->liveOwnAllocatedBytes()>bytes);
    REQUIRE(Wait(cb));REQUIRE(result->completion->completed.load(std::memory_order_acquire)&&result->completion->gpuSucceeded);
    REQUIRE(stream->pendingFrames()==0&&stream->liveOwnAllocatedBytes()==bytes);
    result.reset();ticket.reset();REQUIRE(stream->liveOwnAllocatedBytes()==bytes);
    lease.reset();REQUIRE(stream->liveOwnAllocatedBytes()==0);
    // Destruction after finish also leaves source/UI/FI/output resources owned
    // by the callback. Only the borrowed output lease survives the Stream.
    auto doomed=StreamFI::Stream::create(f.device,&error);REQUIRE(doomed&&doomed->arm(1,&error));
    cb=[f.queue commandBuffer];f.fields(cb,0);f.UI(cb,0,false);
    REQUIRE(doomed->freeze(cb,f.color,f.sourceDepth,f.motion,camera,1,StreamFI::Detail::NativeTime(),&ticket,&error));
    REQUIRE(doomed->finish(cb,ticket,f.pureUI,true,&result,&error));
    doomed.reset();REQUIRE(Wait(cb));
    REQUIRE(result->completion->completed.load(std::memory_order_acquire)&&result->completion->gpuSucceeded);
    PixelStats analytic=f.compareTextures(result->output->texture(),result->output->texture(),0,true);
    REQUIRE(analytic.count==5715360&&analytic.bad==0);
    report[@"missingFinishRejected"]=@YES;report[@"wrongCBRejected"]=@YES;
    report[@"resetCancelledPendingThenReseeded"]=@YES;
    report[@"stopRetainedUntilCompletion"]=@YES;report[@"leaseReleaseRecoveredOwnBudget"]=@YES;
    report[@"destroyedStreamBeforeCommitSucceeded"]=@YES;
    return true;
}

API_AVAILABLE(macos(27.0),macCatalyst(27.0))
static bool PendingBoundAndRecovery(GPUFixture &f,NSMutableDictionary *report) {
    NSError *error=nil;auto stream=StreamFI::Stream::create(f.device,&error);
    REQUIRE(stream&&stream->arm(StreamFI::kMaximumPendingSources+2,&error));
    id<MTLSharedEvent> event=[f.device newSharedEvent];REQUIRE(event);
    struct SignalAtExit {
        __strong id<MTLSharedEvent> event;
        ~SignalAtExit(){event.signaledValue=1;}
    } signal{event};
    std::array<std::shared_ptr<StreamFI::Result>,4> results;
    std::array<std::shared_ptr<StreamFI::Ticket>,4> tickets;
    std::array<__strong id<MTLCommandBuffer>,4> commands;
    dispatch_group_t group=dispatch_group_create();
    const double start=StreamFI::Detail::NativeTime();const auto camera=GPUFixture::camera();
    for(unsigned n=0;n<4;++n) {
        id<MTLCommandBuffer> cb=[f.queue commandBuffer];commands[n]=cb;
        [cb encodeWaitForEvent:event value:1];
        f.fields(cb,n);
        const bool froze=stream->freeze(cb,f.color,f.sourceDepth,f.motion,camera,n+1,
            start+n/60.,&tickets[n],&error);
        if(!froze)
            std::fprintf(stderr,"pending-bound freeze %u failed: code=%ld error=%s\n",
                n+1,(long)error.code,error.localizedDescription.UTF8String);
        REQUIRE(froze);
        f.UI(cb,n,false);REQUIRE(stream->finish(cb,tickets[n],f.pureUI,true,&results[n],&error));
        dispatch_group_enter(group);
        [cb addCompletedHandler:^(__unused id<MTLCommandBuffer> done){dispatch_group_leave(group);}];
        [cb enqueue];[cb commit];
    }
    REQUIRE(stream->pendingFrames()==4);
    for(id<MTLCommandBuffer> cb : commands)
        REQUIRE(cb.status!=MTLCommandBufferStatusCompleted&&cb.status!=MTLCommandBufferStatusError);
    const uint64_t peak=stream->peakOwnAllocatedBytes();
    REQUIRE(peak<=StreamFI::kMaximumOwnBytes);
    id<MTLCommandBuffer> rejected=[f.queue commandBuffer];std::shared_ptr<StreamFI::Ticket> rejection;
    REQUIRE(!stream->freeze(rejected,f.color,f.sourceDepth,f.motion,camera,5,start+4/60.,&rejection,&error));
    if(error.code!=static_cast<NSInteger>(StreamFI::ErrorCode::Busy)||rejection)
        std::fprintf(stderr,"expected fifth pending source Busy; code=%ld ticket=%d error=%s\n",
            (long)error.code,int(bool(rejection)),error.localizedDescription.UTF8String);
    REQUIRE(error.code==static_cast<NSInteger>(StreamFI::ErrorCode::Busy)&&!rejection);
    REQUIRE(stream->pendingFrames()==4&&stream->armed());
    event.signaledValue=1;
    REQUIRE(dispatch_group_wait(group,dispatch_time(DISPATCH_TIME_NOW,15*NSEC_PER_SEC))==0);
    for(unsigned n=0;n<4;++n) {
        REQUIRE(commands[n].status==MTLCommandBufferStatusCompleted&&!commands[n].error);
        REQUIRE(results[n]->completion->completed.load(std::memory_order_acquire)&&results[n]->completion->gpuSucceeded);
        results[n].reset();tickets[n].reset();
    }
    REQUIRE(stream->pendingFrames()==0&&stream->liveOwnAllocatedBytes()==0);
    id<MTLCommandBuffer> fresh=[f.queue commandBuffer];f.fields(fresh,0);f.UI(fresh,0,false);
    std::shared_ptr<StreamFI::Ticket> ticket;std::shared_ptr<StreamFI::Result> result;
    REQUIRE(stream->freeze(fresh,f.color,f.sourceDepth,f.motion,camera,90,StreamFI::Detail::NativeTime(),&ticket,&error));
    REQUIRE(stream->finish(fresh,ticket,f.pureUI,true,&result,&error));
    REQUIRE(result->kind==StreamFI::FrameKind::Seed);stream->stop();REQUIRE(Wait(fresh));
    result.reset();ticket.reset();REQUIRE(stream->liveOwnAllocatedBytes()==0);
    report[@"maximumPendingSources"]=@4;report[@"fifthPendingSourceRejected"]=@YES;
    report[@"pendingPeakOwnBytes"]=@(peak);report[@"pendingDrainLiveOwnBytes"]=@0;
    report[@"completedAndReleasedThenReseeded"]=@YES;
    return true;
}

API_AVAILABLE(macos(27.0),macCatalyst(27.0))
static bool AbandonedCB(GPUFixture &f,NSMutableDictionary *report) {
    NSError *error=nil;auto stream=StreamFI::Stream::create(f.device,&error);REQUIRE(stream&&stream->arm(4,&error));
    std::shared_ptr<StreamFI::Ticket> ticket;
    __weak id<MTLCommandBuffer> observed=nil;
    @autoreleasepool {
        id<MTLCommandBuffer> discarded=[f.queue commandBuffer];f.fields(discarded,0);
        observed=discarded;
        REQUIRE(stream->freeze(discarded,f.color,f.sourceDepth,f.motion,GPUFixture::camera(),1,StreamFI::Detail::NativeTime(),&ticket,&error));
        REQUIRE(stream->pendingFrames()==1&&stream->liveOwnAllocatedBytes()>40000000);
        discarded=nil; // No enqueue/commit; release OUR reference and the pool.
    }
    // Wrapper lifetime and completion-handler storage lifetime are distinct.
    // Only destruction of the actual Pending hold proves abandonment. In
    // particular, a nil weak validation wrapper is insufficient evidence.
    id<MTLCommandBuffer> stillLive=observed;
    report[@"unsubmittedWrapperObservedDeallocated"]=@(stillLive==nil);
    const bool abandoned=ticket->completion->abandoned.load(std::memory_order_acquire);
    const bool completed=ticket->completion->completed.load(std::memory_order_acquire);
    report[@"unsubmittedPublishedCompleted"]=@(completed);
    report[@"unsubmittedPublishedAbandoned"]=@(abandoned);
    report[@"unsubmittedPendingFrames"]=@(stream->pendingFrames());
    report[@"unsubmittedLiveOwnBytes"]=@(stream->liveOwnAllocatedBytes());
    if(completed) {
        // Capture the callback's actual terminal data before failing. A handler
        // invocation alone must not silently become evidence of GPU execution.
        const auto &c=*ticket->completion;
        report[@"unsubmittedCallbackData"]=@{@"status":@(c.status),@"error":c.error?:NSNull.null,
            @"gpuStartTime":@(c.gpuStartTime),@"gpuEndTime":@(c.gpuEndTime),
            @"freezeEncoded":@(c.freezeEncoded),@"finishEncoded":@(c.finishEncoded),
            @"cancelled":@(c.cancelled),@"gpuSucceeded":@(c.gpuSucceeded)};
        std::fprintf(stderr,"unsubmitted CB published completion: %s\n",[report[@"unsubmittedCallbackData"] description].UTF8String);
    }
    REQUIRE(!completed);
    if(abandoned) {
        REQUIRE(!stillLive);
        report[@"unsubmittedCBOutcome"]=@"actual handler hold released; genuine abandonment without GPU completion";
        report[@"unsubmittedAbandonmentReleaseVerified"]=@YES;
        report[@"unsubmittedLiveCBRealCompletionCleanup"]=@NO;
    } else if(stillLive) {
        REQUIRE(stillLive.status==MTLCommandBufferStatusNotEnqueued);
        REQUIRE(stream->pendingFrames()==1&&stream->liveOwnAllocatedBytes()>40000000);
        report[@"unsubmittedLiveCBRetainedOwnBytes"]=@(stream->liveOwnAllocatedBytes());
        stream->stop();
        REQUIRE(stream->pendingFrames()==1&&stream->liveOwnAllocatedBytes()>40000000);
        REQUIRE(!ticket->completion->completed.load(std::memory_order_acquire));
        // Fixture-only cleanup executes the observed live CB. This branch
        // explicitly does not claim that a never-submitted CB was destroyed.
        REQUIRE(Wait(stillLive));
        REQUIRE(ticket->completion->completed.load(std::memory_order_acquire));
        REQUIRE(ticket->completion->cancelled&&!ticket->completion->gpuSucceeded);
        REQUIRE(!ticket->completion->abandoned.load(std::memory_order_acquire));
        report[@"unsubmittedCBOutcome"]=@"still live after pool; held through stop; real CB completion used for cleanup";
        report[@"unsubmittedAbandonmentReleaseVerified"]=@NO;
        report[@"unsubmittedLiveCBRealCompletionCleanup"]=@YES;
    } else {
        // Root observed this on Metal validation: wrapper gone, Pending alive.
        // Preserve the failure and resources. Never mark a still-owned hold as
        // completed/abandoned or release encoded resources on wrapper death.
        REQUIRE(stream->pendingFrames()==1&&stream->liveOwnAllocatedBytes()>40000000);
        stream->stop();
        REQUIRE(stream->pendingFrames()==1&&stream->liveOwnAllocatedBytes()>40000000);
        REQUIRE(!ticket->completion->completed.load(std::memory_order_acquire));
        REQUIRE(!ticket->completion->abandoned.load(std::memory_order_acquire));
        report[@"unsubmittedCBOutcome"]=@"wrapper deallocated but actual handler hold retained; cleanup not verified";
        report[@"unsubmittedAbandonmentReleaseVerified"]=@NO;
        report[@"unsubmittedLiveCBRealCompletionCleanup"]=@NO;
        report[@"unsubmittedDidNotPublishFakeCompletion"]=@YES;
        report[@"unsubmittedRetainedOwnBytes"]=@(stream->liveOwnAllocatedBytes());
        std::fputs("unsubmitted CB wrapper died while handler hold remains; abandonment release UNVERIFIED\n",stderr);
        return false;
    }
    REQUIRE(stream->pendingFrames()==0&&stream->liveOwnAllocatedBytes()==0&&!stream->armed());
    report[@"unsubmittedDidNotPublishFakeCompletion"]=@YES;
    report[@"unsubmittedOwnBytesAfterCleanup"]=@(stream->liveOwnAllocatedBytes());
    return true;
}

API_AVAILABLE(macos(27.0),macCatalyst(27.0))
static bool DynamicProductionSequence(DynamicGPUFixture &f,NSMutableDictionary *report) {
    NSError *error=nil;
    auto stream=StreamFI::Stream::create(f.device,DynamicGPUFixture::colorWidth,
        DynamicGPUFixture::colorHeight,DynamicGPUFixture::fieldWidth,
        DynamicGPUFixture::fieldHeight,&error);
    REQUIRE(stream&&stream->arm(4,&error));
    const auto camera=DynamicGPUFixture::camera();const double start=StreamFI::Detail::NativeTime();
    std::shared_ptr<StreamFI::OutputLease> finalLease;
    DynamicFlipStats flip{};
    NSMutableArray *kinds=[NSMutableArray array];
    for(unsigned n=0;n<4;++n) {@autoreleasepool {
        id<MTLCommandBuffer> cb=[f.queue commandBuffer];f.fields(cb,n);
        std::shared_ptr<StreamFI::Ticket> ticket;std::shared_ptr<StreamFI::Result> result;
        REQUIRE(stream->freeze(cb,f.color,f.sourceDepth,f.motionTexture,camera,n+1,
            start+n/60.,&ticket,&error));
        REQUIRE(stream->finishProduct(cb,ticket,f.finalTexture,true,true,&result,&error));
        REQUIRE(result&&result->output&&[result->metadata[@"uiTextureComposited"] boolValue]);
        REQUIRE([result->metadata[@"colorWidth"] unsignedIntegerValue]==DynamicGPUFixture::colorWidth);
        REQUIRE([result->metadata[@"fieldHeight"] unsignedIntegerValue]==DynamicGPUFixture::fieldHeight);
        REQUIRE(Wait(cb));
        if(n) {
            id<MTLCommandBuffer> fiCB=[f.queue commandBuffer];
            REQUIRE(stream->encodeIndependentFI(result,fiCB,&error));
            REQUIRE(Wait(fiCB));
        }
        REQUIRE(result->completion->completed.load(std::memory_order_acquire));
        REQUIRE(result->completion->gpuSucceeded);
        REQUIRE(result->output->texture().width==DynamicGPUFixture::colorWidth);
        REQUIRE(result->output->texture().height==DynamicGPUFixture::colorHeight);
        [kinds addObject:StreamFI::Detail::KindName(result->kind)];
        if(n==0)flip=f.compareFinalFlip(result->output->texture());
        if(n==3) {
            REQUIRE(result->interpolationCandidate());
            finalLease=result->output;
        }
        result.reset();ticket.reset();
        REQUIRE(stream->pendingFrames()==0);
    }}
    const uint64_t peak=stream->peakOwnAllocatedBytes();
    REQUIRE(peak<=StreamFI::kMaximumOwnBytes);
    REQUIRE(flip.count==DynamicGPUFixture::colorWidth*DynamicGPUFixture::colorHeight);
    REQUIRE(flip.bad==0&&flip.maxDelta==0);
    stream->stop();finalLease.reset();
    REQUIRE(stream->liveOwnAllocatedBytes()==0);
    auto experiment=UFRGameFrameInterpolationV1::Experiment::create(f.device,
        DynamicGPUFixture::colorWidth,DynamicGPUFixture::colorHeight,
        DynamicGPUFixture::fieldWidth,DynamicGPUFixture::fieldHeight,&error);
    REQUIRE(experiment&&experiment->arm(
        -.5f*float(DynamicGPUFixture::fieldWidth),
        -.5f*float(DynamicGPUFixture::fieldHeight),4,&error,
        UFRFGMotionCoordinateSpace::InputRenderPixels));
    for(unsigned n=0;n<4;++n) {@autoreleasepool {
        id<MTLCommandBuffer> cb=[f.queue commandBuffer];f.fields(cb,n);
        std::shared_ptr<UFRGameFrameInterpolationV1::FrameRecord> record;
        REQUIRE(experiment->encode(cb,f.color,f.sourceDepth,f.motionTexture,camera,n+1,
            start+n/60.,&record,&error));
        REQUIRE(record&&Wait(cb));
        REQUIRE(record->completed.load(std::memory_order_acquire)&&record->gpuSucceeded);
        REQUIRE([record->metadata[@"colorWidth"] unsignedIntegerValue]==DynamicGPUFixture::colorWidth);
        REQUIRE([record->metadata[@"fieldWidth"] unsignedIntegerValue]==DynamicGPUFixture::fieldWidth);
        if(n)REQUIRE(record->samples()!=nullptr);
    }}
    const uint64_t experimentPeak=experiment->peakOwnAllocatedBytes();
    REQUIRE(experimentPeak<=StreamFI::kMaximumOwnBytes);
    experiment->reset();
    REQUIRE(experiment->liveOwnAllocatedBytes()==0);
    report[@"kinds"]=kinds;report[@"peakOwnBytes"]=@(peak);
    report[@"experimentPeakOwnBytes"]=@(experimentPeak);
    report[@"dynamicExperimentCandidate"]=@YES;
    report[@"finalFlipPixels"]=@(flip.count);report[@"finalFlipMismatches"]=@(flip.bad);
    report[@"finalFlipMaxDelta"]=@(flip.maxDelta);
    report[@"uiTextureComposited"]=@YES;report[@"alphaExtraction"]=@NO;
    report[@"compositedFinalStorage"]=@(f.finalTexture.storageMode);
    report[@"compositedFinalFormat"]=@(f.finalTexture.pixelFormat);
    report[@"compositedFinalSharedBGRA8"]=@(f.finalTexture.storageMode==MTLStorageModeShared&&
        f.finalTexture.pixelFormat==MTLPixelFormatBGRA8Unorm);
    report[@"productionFinishPath"]=@YES;report[@"independentFICB"]=@YES;
    return true;
}

API_AVAILABLE(macos(27.0),macCatalyst(27.0))
static bool DynamicFOVSequence(DynamicGPUFixture &f,NSMutableDictionary *report) {
    constexpr unsigned frameCount=10;
    const float fieldAspect=float(DynamicGPUFixture::fieldWidth)/
        float(DynamicGPUFixture::fieldHeight);
    const StreamFI::CameraSnapshot ultimate=UltimateCamera();
    float ultimateNear=NAN,ultimateFar=NAN;
    REQUIRE(StreamFI::Existing::SaneCamera(ultimate,DynamicGPUFixture::colorWidth,
        DynamicGPUFixture::colorHeight));
    REQUIRE(StreamFI::Existing::LiveGPUReversedZPlanes(ultimate.viewToClip,5000,
        &ultimateNear,&ultimateFar));
    REQUIRE(std::abs(ultimateNear-.01f)<1.e-6f);
    REQUIRE(std::abs(ultimateFar-5000.0097f)<.02f);
    REQUIRE(StreamFI::Existing::ProjectionMatchesCamera(ultimate));
    const StreamFI::CameraSnapshot projectionBase=
        PerspectiveCamera(56.75f,fieldAspect,true);
    REQUIRE(!StreamFI::Detail::SameProjection(projectionBase,
        PerspectiveCamera(66.75f,fieldAspect,true)));
    StreamFI::CameraSnapshot projectionTamper=projectionBase;
    projectionTamper.viewToClip.columns[0].x*=1.1f;
    REQUIRE(!StreamFI::Detail::SameProjection(projectionBase,projectionTamper));
    REQUIRE(std::isfinite(StreamFI::Existing::LiveGPUVerticalFOV(
        projectionBase.viewToClip,fieldAspect)));
    REQUIRE(std::isnan(StreamFI::Existing::LiveGPUVerticalFOV(
        PerspectiveCamera(56.75f,fieldAspect,false).viewToClip,fieldAspect)));
    NSError *error=nil;
    auto stream=StreamFI::Stream::create(f.device,DynamicGPUFixture::colorWidth,
        DynamicGPUFixture::colorHeight,DynamicGPUFixture::fieldWidth,
        DynamicGPUFixture::fieldHeight,&error);
    REQUIRE(stream&&stream->arm(frameCount+1,&error));
    const double start=StreamFI::Detail::NativeTime();
    std::shared_ptr<StreamFI::OutputLease> finalLease;
    NSMutableArray *fovs=[NSMutableArray array];
    NSMutableArray *kinds=[NSMutableArray array];
    unsigned seedCount=0,warmupCount=0,candidateCount=0,initialResetCount=0;
    uint64_t minimumNonzeroPixels=UINT64_MAX,maximumNonzeroPixels=0;
    for(unsigned n=0;n<frameCount;++n) {@autoreleasepool {
        const float fov=56.75f+.3f*float(n);
        auto camera=DynamicGPUFixture::camera(fov);
        camera.fieldOfViewDegrees=StreamFI::Existing::LiveGPUVerticalFOV(camera.viewToClip,fieldAspect);
        REQUIRE(std::abs(camera.fieldOfViewDegrees-fov)<=1.e-4f);
        id<MTLCommandBuffer> cb=[f.queue commandBuffer];
        f.fields(cb,n);
        std::shared_ptr<StreamFI::Ticket> ticket;
        std::shared_ptr<StreamFI::Result> result;
        REQUIRE(stream->freeze(cb,f.color,f.sourceDepth,f.motionTexture,camera,n+1,
            start+n/60.,&ticket,&error));
        REQUIRE(stream->finishProduct(cb,ticket,f.finalTexture,true,true,&result,&error));
        REQUIRE(result&&result->output);
        REQUIRE(std::abs([result->metadata[@"camera"][@"verticalFOVDegrees"] doubleValue]-fov)<=1.e-4);
        const NSUInteger expectedSubmissionIndex=n?n-1:0;
        REQUIRE([result->metadata[@"fiSubmissionIndex"] unsignedIntegerValue]==
            expectedSubmissionIndex);
        const bool initialReset=result->kind==StreamFI::FrameKind::Warmup&&
            expectedSubmissionIndex==0;
        REQUIRE([result->metadata[@"shouldResetHistory"] boolValue]==initialReset);
        if(initialReset)++initialResetCount;
        REQUIRE(Wait(cb));
        REQUIRE(cb.status==MTLCommandBufferStatusCompleted&&!cb.error);
        if(n) {
            id<MTLCommandBuffer> fiCB=[f.queue commandBuffer];
            REQUIRE(stream->encodeIndependentFI(result,fiCB,&error));
            REQUIRE(Wait(fiCB));
            REQUIRE(fiCB.status==MTLCommandBufferStatusCompleted&&!fiCB.error);
        }
        REQUIRE(result->completion->completed.load(std::memory_order_acquire));
        REQUIRE(result->completion->status==MTLCommandBufferStatusCompleted);
        REQUIRE(!result->completion->error);
        REQUIRE(result->completion->gpuSucceeded);
        REQUIRE(std::isfinite(result->completion->gpuStartTime));
        REQUIRE(std::isfinite(result->completion->gpuEndTime));
        REQUIRE(result->completion->gpuEndTime>=result->completion->gpuStartTime);

        const DynamicFlipStats pixels=f.compareFinalFlip(result->output->texture());
        REQUIRE(pixels.count==DynamicGPUFixture::colorWidth*DynamicGPUFixture::colorHeight);
        REQUIRE(pixels.nonzero>0);
        if(result->kind==StreamFI::FrameKind::Seed) {
            ++seedCount;
            REQUIRE(pixels.bad==0&&pixels.maxDelta==0);
        } else if(result->kind==StreamFI::FrameKind::Warmup) {
            ++warmupCount;
        } else {
            REQUIRE(result->kind==StreamFI::FrameKind::Candidate);
            ++candidateCount;
        }
        minimumNonzeroPixels=std::min<uint64_t>(minimumNonzeroPixels,pixels.nonzero);
        maximumNonzeroPixels=std::max<uint64_t>(maximumNonzeroPixels,pixels.nonzero);
        [fovs addObject:@(fov)];
        [kinds addObject:StreamFI::Detail::KindName(result->kind)];
        if(n+1==frameCount)finalLease=result->output;
        result.reset();ticket.reset();
        REQUIRE(stream->pendingFrames()==0);
    }}
    REQUIRE(seedCount==1);
    REQUIRE(warmupCount==2);
    REQUIRE(candidateCount==7);
    REQUIRE(initialResetCount==1);
    REQUIRE(minimumNonzeroPixels>0);
    REQUIRE([fovs.firstObject floatValue]==56.75f);
    REQUIRE(std::abs([fovs.lastObject floatValue]-59.45f)<=1.e-4f);
    std::shared_ptr<StreamFI::Ticket> rejected;
    const auto jumped=DynamicGPUFixture::camera(69.45f);
    REQUIRE(!stream->freeze([f.queue commandBuffer],f.color,f.sourceDepth,f.motionTexture,
        jumped,frameCount+1,start+frameCount/60.,&rejected,&error));
    REQUIRE(!rejected&&error.code==NSInteger(StreamFI::ErrorCode::Discontinuity));
    stream->stop();finalLease.reset();
    REQUIRE(stream->liveOwnAllocatedBytes()==0);
    auto invalidStream=StreamFI::Stream::create(f.device,DynamicGPUFixture::colorWidth,
        DynamicGPUFixture::colorHeight,DynamicGPUFixture::fieldWidth,DynamicGPUFixture::fieldHeight,&error);
    REQUIRE(invalidStream&&invalidStream->arm(1,&error));
    REQUIRE(!invalidStream->freeze([f.queue commandBuffer],f.color,f.sourceDepth,f.motionTexture,
        projectionTamper,1,StreamFI::Detail::NativeTime(),&rejected,&error));
    REQUIRE(!rejected&&error.code==NSInteger(StreamFI::ErrorCode::InvalidInput));
    report[@"fovDegrees"]=fovs;
    report[@"frameKinds"]=kinds;
    report[@"seedCount"]=@(seedCount);
    report[@"warmupCount"]=@(warmupCount);
    report[@"candidateCount"]=@(candidateCount);
    report[@"minimumNonzeroOutputPixels"]=@(minimumNonzeroPixels);
    report[@"maximumNonzeroOutputPixels"]=@(maximumNonzeroPixels);
    report[@"allGPUCommandBuffersTerminal"]=@YES;
    report[@"allGPUCompletionsSucceeded"]=@YES;
    report[@"fiSubmissionIndicesAdvancedWithoutReset"]=@YES;
    report[@"metalFXInitialResetCount"]=@(initialResetCount);
    report[@"postInitialHistoryResetCount"]=@0;
    report[@"manualHistoryReset"]=@NO;
    report[@"tenDegreeJumpRejectedByCPU"]=@YES;
    report[@"sameFOVProjectionTamperRejectedByCPU"]=@YES;
    report[@"tenDegreeJumpAndTamperRejectedAtFreeze"]=@YES;
    report[@"nonzeroPixelsMeasureRGB"]=@YES;
    report[@"liveGPUGateRequiresNegativeY"]=@YES;
    report[@"ultimateRecordedNearPlane"]=@(.01);
    report[@"ultimateLiveNearPlane"]=@(ultimateNear);
    report[@"ultimateLiveFarPlane"]=@(ultimateFar);
    report[@"ultimateLiveGPUReversedZPlanes"]=@YES;
    report[@"ultimateProjectionMatchesCamera"]=@YES;
    return true;
}

API_AVAILABLE(macos(27.0),macCatalyst(27.0))
static bool TexturePoolOwnershipSequence(DynamicGPUFixture &f,NSMutableDictionary *report) {
    NSError *error=nil;
    auto stream=StreamFI::Stream::create(f.device,DynamicGPUFixture::colorWidth,
        DynamicGPUFixture::colorHeight,DynamicGPUFixture::fieldWidth,
        DynamicGPUFixture::fieldHeight,&error);
    REQUIRE(stream&&stream->arm(5,&error));
    const auto camera=DynamicGPUFixture::camera();
    const double start=StreamFI::Detail::NativeTime();
    std::shared_ptr<StreamFI::OutputLease> first,second,third,fourth;
    __strong id<MTLTexture> firstTexture=nil,secondTexture=nil;
    for(unsigned n=0;n<4;++n) {@autoreleasepool {
        id<MTLCommandBuffer> cb=[f.queue commandBuffer];f.fields(cb,n);
        std::shared_ptr<StreamFI::Ticket> ticket;std::shared_ptr<StreamFI::Result> result;
        REQUIRE(stream->freeze(cb,f.color,f.sourceDepth,f.motionTexture,camera,n+1,
            start+n/60.,&ticket,&error));
        REQUIRE(stream->finish(cb,ticket,f.finalTexture,true,true,&result,&error));
        REQUIRE(Wait(cb));
        REQUIRE(result->completion->completed.load(std::memory_order_acquire));
        REQUIRE(result->completion->gpuSucceeded);
        if(n==0) {
            first=result->output;firstTexture=first->texture();
            REQUIRE(firstTexture);
        } else if(n==1) {
            second=result->output;secondTexture=second->texture();
            REQUIRE(secondTexture&&secondTexture!=firstTexture);
            first.reset();
        } else if(n==2) {
            third=result->output;
            REQUIRE(third->texture()==firstTexture);
            second.reset();
        } else {
            fourth=result->output;
            REQUIRE(fourth->texture()==secondTexture);
            third.reset();
        }
        result.reset();ticket.reset();
        REQUIRE(stream->pendingFrames()==0);
        REQUIRE(stream->texturePoolHits()>=n);
    }}
    REQUIRE(stream->pooledTextureCount()>0);
    firstTexture=nil;secondTexture=nil;
    stream->stop();
    REQUIRE(stream->pooledTextureCount()==0);
    REQUIRE(stream->liveOwnAllocatedBytes()==fourth->texture().allocatedSize);
    fourth.reset();
    REQUIRE(stream->liveOwnAllocatedBytes()==0);
    report[@"noReuseWhileLeaseHeld"]=@YES;
    report[@"reusedAfterLastLeaseRelease"]=@YES;
    report[@"stopDrainedPoolBeforeLeaseRelease"]=@YES;
    report[@"finalLiveOwnBytes"]=@(stream->liveOwnAllocatedBytes());
    return true;
}

struct API_AVAILABLE(macos(27.0),macCatalyst(27.0)) BenchmarkSession {
    std::unique_ptr<StreamFI::Stream> stream;
    std::shared_ptr<StreamFI::OutputLease> output;
    bool passed=false;
    double wallMs=0,gpuMs=0;
    uint64_t totalPhysicalBytes=0,peakLiveBytes=0,heldBytesAfterStopBeforeReadback=0;
    uint64_t liveAfterLeaseRelease=0;
    uint64_t poolHits=0,poolMisses=0,poolReturns=0,poolDiscards=0,poolPeakEntries=0;
    uint64_t poolCapacityRejects=0,poolStaleRejects=0,poolBudgetEvictions=0;
    uint64_t poolBudgetRecoveries=0,poolBudgetFailures=0;
    size_t pooledAfterStop=0;
    unsigned frames=0;
    bool poolEnabled=false;
    bool requiresPrevColorTexture=true;
};

API_AVAILABLE(macos(27.0),macCatalyst(27.0))
static bool RunProductionBenchmark(DynamicGPUFixture &f,bool poolEnabled,
    bool requiresPrevColorTexture,unsigned frames,BenchmarkSession &sample) {
    sample={};
    sample.poolEnabled=poolEnabled;sample.requiresPrevColorTexture=requiresPrevColorTexture;
    sample.frames=frames;
    NSError *error=nil;
    auto stream=StreamFI::StreamFixtureAccess::createWithPrevColorRequirement(f.device,
        DynamicGPUFixture::colorWidth,DynamicGPUFixture::colorHeight,
        DynamicGPUFixture::fieldWidth,DynamicGPUFixture::fieldHeight,
        requiresPrevColorTexture,&error);
    REQUIRE(stream);
    StreamFI::StreamFixtureAccess::setTexturePool(*stream,poolEnabled);
    REQUIRE(stream->arm(frames+1,&error));
    const auto camera=DynamicGPUFixture::camera();
    const double start=StreamFI::Detail::NativeTime();
    double gpuSeconds=0;
    for(unsigned n=0;n<frames;++n) {@autoreleasepool {
        id<MTLCommandBuffer> cb=[f.queue commandBuffer];
        f.fields(cb,n);
        std::shared_ptr<StreamFI::Ticket> ticket;
        std::shared_ptr<StreamFI::Result> result;
        REQUIRE(stream->freeze(cb,f.color,f.sourceDepth,f.motionTexture,camera,n+1,
            start+n/60.,&ticket,&error));
        REQUIRE(stream->finishProduct(cb,ticket,f.finalTexture,true,true,&result,&error));
        REQUIRE([result->metadata[@"requiresPrevColorTexture"] boolValue]==requiresPrevColorTexture);
        REQUIRE([result->metadata[@"externalPreviousColorBound"] boolValue]==(n>0&&requiresPrevColorTexture));
        REQUIRE(Wait(cb));
        gpuSeconds+=cb.GPUEndTime-cb.GPUStartTime;
        if(n) {
            id<MTLCommandBuffer> fiCB=[f.queue commandBuffer];
            REQUIRE(stream->encodeIndependentFI(result,fiCB,&error));
            REQUIRE(Wait(fiCB));
            gpuSeconds+=fiCB.GPUEndTime-fiCB.GPUStartTime;
        }
        REQUIRE(result->completion->completed.load(std::memory_order_acquire));
        REQUIRE(result->completion->gpuSucceeded);
        if(n+1==frames)sample.output=result->output;
        result.reset();ticket.reset();
        REQUIRE(stream->pendingFrames()==0);
    }}
    sample.wallMs=(StreamFI::Detail::NativeTime()-start)*1000;
    sample.gpuMs=gpuSeconds*1000;
    sample.totalPhysicalBytes=stream->totalOwnAllocatedBytes();
    sample.peakLiveBytes=stream->peakOwnAllocatedBytes();
    sample.poolHits=stream->texturePoolHits();sample.poolMisses=stream->texturePoolMisses();
    sample.poolReturns=stream->texturePoolReturns();
    sample.poolPeakEntries=stream->texturePoolPeakEntries();
    sample.poolCapacityRejects=stream->texturePoolCapacityRejects();
    sample.poolStaleRejects=stream->texturePoolStaleRejects();
    sample.poolBudgetEvictions=stream->texturePoolBudgetEvictions();
    sample.poolBudgetRecoveries=stream->texturePoolBudgetRecoveries();
    sample.poolBudgetFailures=stream->texturePoolBudgetFailures();
    stream->stop();
    sample.poolDiscards=stream->texturePoolDiscards();
    sample.heldBytesAfterStopBeforeReadback=stream->liveOwnAllocatedBytes();
    sample.pooledAfterStop=stream->pooledTextureCount();
    sample.stream=std::move(stream);
    sample.passed=true;
    return true;
}

API_AVAILABLE(macos(27.0),macCatalyst(27.0))
static NSDictionary *BenchmarkJSON(const BenchmarkSession &sample) {
    return @{@"poolEnabled":@(sample.poolEnabled),@"requiresPrevColorTexture":@(sample.requiresPrevColorTexture),
        @"frames":@(sample.frames),@"wallMilliseconds":@(sample.wallMs),@"gpuMilliseconds":@(sample.gpuMs),
        @"totalPhysicalAllocationBytes":@(sample.totalPhysicalBytes),@"peakLiveOwnBytes":@(sample.peakLiveBytes),
        @"heldBytesAfterStopBeforeReadback":@(sample.heldBytesAfterStopBeforeReadback),
        @"liveOwnBytesAfterLeaseRelease":@(sample.liveAfterLeaseRelease),
        @"fullyDrainedAfterLeaseRelease":@(sample.liveAfterLeaseRelease==0),
        @"pooledTexturesAfterStop":@(sample.pooledAfterStop),
        @"poolHits":@(sample.poolHits),@"poolMisses":@(sample.poolMisses),@"poolReturns":@(sample.poolReturns),
        @"poolDiscards":@(sample.poolDiscards),@"poolPeakEntries":@(sample.poolPeakEntries),
        @"poolCapacityRejects":@(sample.poolCapacityRejects),@"poolStaleRejects":@(sample.poolStaleRejects),
        @"poolBudgetEvictions":@(sample.poolBudgetEvictions),
        @"poolBudgetRecoveries":@(sample.poolBudgetRecoveries),
        @"poolBudgetFailures":@(sample.poolBudgetFailures),
        @"scope":@"real production freeze/finishProduct/independent FI; stream creation excluded"};
}

API_AVAILABLE(macos(27.0),macCatalyst(27.0))
static bool PoolAndPrevColorEvaluation(DynamicGPUFixture &f,NSMutableDictionary *report) {
    constexpr unsigned benchmarkFrames=16, prevFrames=12;
    BenchmarkSession baselineA,pooledA,pooledB,baselineB,prevYes,prevNo;
    REQUIRE(RunProductionBenchmark(f,false,true,benchmarkFrames,baselineA));
    REQUIRE(RunProductionBenchmark(f,true,true,benchmarkFrames,pooledA));
    REQUIRE(RunProductionBenchmark(f,true,true,benchmarkFrames,pooledB));
    REQUIRE(RunProductionBenchmark(f,false,true,benchmarkFrames,baselineB));
    REQUIRE(RunProductionBenchmark(f,true,true,prevFrames,prevYes));
    REQUIRE(RunProductionBenchmark(f,true,false,prevFrames,prevNo));

    const DynamicCompareStats poolDelta=f.compareOutputs(baselineA.output->texture(),pooledA.output->texture());
    const DynamicCompareStats prevDelta=f.compareOutputs(prevYes.output->texture(),prevNo.output->texture());
    const bool poolNumericallyMatched=poolDelta.count==DynamicGPUFixture::colorWidth*DynamicGPUFixture::colorHeight&&
        poolDelta.bad==0;
    const bool prevNumericallyMatched=prevDelta.count==DynamicGPUFixture::colorWidth*DynamicGPUFixture::colorHeight&&
        prevDelta.bad==0;
    const double baselineWall=(baselineA.wallMs+baselineB.wallMs)/2;
    const double pooledWall=(pooledA.wallMs+pooledB.wallMs)/2;
    const double baselineGpu=(baselineA.gpuMs+baselineB.gpuMs)/2;
    const double pooledGpu=(pooledA.gpuMs+pooledB.gpuMs)/2;
    const double baselineBytes=double(baselineA.totalPhysicalBytes+baselineB.totalPhysicalBytes)/2;
    const double pooledBytes=double(pooledA.totalPhysicalBytes+pooledB.totalPhysicalBytes)/2;
    const double wallReduction=(baselineWall-pooledWall)/baselineWall*100;
    const double gpuReduction=(baselineGpu-pooledGpu)/baselineGpu*100;
    const double allocationReduction=(baselineBytes-pooledBytes)/baselineBytes*100;
    const bool poolAllocationBenefit=pooledBytes<baselineBytes&&
        pooledA.poolHits>0&&pooledB.poolHits>0&&poolNumericallyMatched;
    const double prevWallReduction=(prevYes.wallMs-prevNo.wallMs)/prevYes.wallMs*100;
    const bool prevPerformanceBenefit=prevWallReduction>2.0;

    for(BenchmarkSession *sample : {&baselineA,&pooledA,&pooledB,&baselineB,&prevYes,&prevNo}) {
        sample->output.reset();
        if(sample->stream)sample->liveAfterLeaseRelease=sample->stream->liveOwnAllocatedBytes();
        REQUIRE(sample->liveAfterLeaseRelease==0);
    }
    REQUIRE(pooledA.heldBytesAfterStopBeforeReadback>0&&
        pooledB.heldBytesAfterStopBeforeReadback>0);
    REQUIRE(pooledA.pooledAfterStop==0&&pooledB.pooledAfterStop==0);

    report[@"baselineA"]=BenchmarkJSON(baselineA);report[@"pooledA"]=BenchmarkJSON(pooledA);
    report[@"pooledB"]=BenchmarkJSON(pooledB);report[@"baselineB"]=BenchmarkJSON(baselineB);
    report[@"meanBaselineWallMilliseconds"]=@(baselineWall);report[@"meanPooledWallMilliseconds"]=@(pooledWall);
    report[@"meanBaselineGpuMilliseconds"]=@(baselineGpu);report[@"meanPooledGpuMilliseconds"]=@(pooledGpu);
    report[@"meanBaselinePhysicalAllocationBytes"]=@(baselineBytes);
    report[@"meanPooledPhysicalAllocationBytes"]=@(pooledBytes);
    report[@"wallReductionPercent"]=@(wallReduction);report[@"gpuReductionPercent"]=@(gpuReduction);
    report[@"allocationReductionPercent"]=@(allocationReduction);
    report[@"poolAllocationBenefit"]=@(poolAllocationBenefit);
    report[@"poolNumericalCompare"]=@{@"pixels":@(poolDelta.count),@"over2UNORMPixels":@(poolDelta.bad),
        @"maxUNORMDifference":@(poolDelta.maxDelta),@"changedPixels":@(poolDelta.changed)};
    report[@"prevYes"]=BenchmarkJSON(prevYes);report[@"prevNo"]=BenchmarkJSON(prevNo);
    report[@"prevNoWallReductionPercent"]=@(prevWallReduction);
    report[@"prevNoNumericalCompare"]=@{@"pixels":@(prevDelta.count),@"over2UNORMPixels":@(prevDelta.bad),
        @"maxUNORMDifference":@(prevDelta.maxDelta),@"changedPixels":@(prevDelta.changed)};
    report[@"prevNoPerformanceBenefit"]=@(prevPerformanceBenefit);
    report[@"prevNoNumericallyMatched"]=@(prevNumericallyMatched);
    report[@"prevNoUsesInternalHistoryWithNilPreviousColor"]=@YES;
    report[@"adoptRequiresPrevColorTextureNO"]=@NO;
    report[@"selectedRequiresPrevColorTexture"]=@YES;
    return poolAllocationBenefit&&pooledA.liveAfterLeaseRelease==0&&pooledB.liveAfterLeaseRelease==0;
}

API_AVAILABLE(macos(27.0),macCatalyst(27.0))
static bool DynamicMaximumPending(DynamicGPUFixture &f,NSMutableDictionary *report) {
    constexpr NSUInteger colorWidth=3928,colorHeight=2466;
    constexpr NSUInteger fieldWidth=2946,fieldHeight=1850;
    NSError *error=nil;
    auto stream=StreamFI::Stream::create(f.device,colorWidth,colorHeight,fieldWidth,fieldHeight,&error);
    REQUIRE(stream&&stream->arm(StreamFI::kMaximumPendingSources+2,&error));
    constexpr auto readWrite=MTLTextureUsageShaderRead|MTLTextureUsageShaderWrite;
    id<MTLTexture> color=Texture(f.device,MTLPixelFormatRGBA8Unorm,colorWidth,colorHeight,readWrite);
    id<MTLTexture> motion=Texture(f.device,MTLPixelFormatRGB10A2Unorm,fieldWidth,fieldHeight,readWrite);
    id<MTLTexture> depth=Texture(f.device,MTLPixelFormatDepth32Float_Stencil8,fieldWidth,fieldHeight,
        MTLTextureUsageShaderRead|MTLTextureUsageRenderTarget);
    id<MTLTexture> final=Texture(f.device,MTLPixelFormatBGRA8Unorm,colorWidth,colorHeight,readWrite);
    REQUIRE(color&&motion&&depth&&final);
    StreamFI::CameraSnapshot camera=f.camera(58,true,fieldWidth,fieldHeight);
    const double start=StreamFI::Detail::NativeTime();
    std::shared_ptr<StreamFI::Ticket> ticket;std::shared_ptr<StreamFI::Result> result;
    id<MTLCommandBuffer> seed=[f.queue commandBuffer];
    REQUIRE(stream->freeze(seed,color,depth,motion,camera,1,start,&ticket,&error));
    REQUIRE(stream->finish(seed,ticket,final,true,true,&result,&error));
    REQUIRE(Wait(seed));
    result.reset();ticket.reset();
    REQUIRE(stream->pendingFrames()==0);

    id<MTLSharedEvent> event=[f.device newSharedEvent];REQUIRE(event);
    struct SignalAtExit {
        __strong id<MTLSharedEvent> event;
        ~SignalAtExit(){event.signaledValue=1;}
    } signal{event};
    std::array<std::shared_ptr<StreamFI::Ticket>,4> tickets;
    std::array<std::shared_ptr<StreamFI::Result>,4> results;
    std::array<__strong id<MTLCommandBuffer>,4> commands;
    dispatch_group_t group=dispatch_group_create();
    for(unsigned n=0;n<4;++n) {
        id<MTLCommandBuffer> cb=[f.queue commandBuffer];commands[n]=cb;
        [cb encodeWaitForEvent:event value:1];
        REQUIRE(stream->freeze(cb,color,depth,motion,camera,n+2,start+(n+1)/60.,
            &tickets[n],&error));
        REQUIRE(stream->finish(cb,tickets[n],final,true,true,&results[n],&error));
        dispatch_group_enter(group);
        [cb addCompletedHandler:^(__unused id<MTLCommandBuffer> done){dispatch_group_leave(group);}];
        [cb enqueue];[cb commit];
    }
    const uint64_t peak=stream->peakOwnAllocatedBytes();
    REQUIRE(stream->pendingFrames()==4);
    for(id<MTLCommandBuffer> cb : commands)
        REQUIRE(cb.status!=MTLCommandBufferStatusCompleted&&cb.status!=MTLCommandBufferStatusError);
    REQUIRE(peak<=StreamFI::kMaximumOwnBytes);
    REQUIRE(stream->liveOwnAllocatedBytes()<=StreamFI::kMaximumOwnBytes);
    id<MTLCommandBuffer> rejected=[f.queue commandBuffer];
    std::shared_ptr<StreamFI::Ticket> rejection;
    REQUIRE(!stream->freeze(rejected,color,depth,motion,camera,6,start+5/60.,
        &rejection,&error));
    if(error.code!=static_cast<NSInteger>(StreamFI::ErrorCode::Busy)||rejection)
        std::fprintf(stderr,"expected maximum-geometry fifth source Busy; code=%ld ticket=%d error=%s\n",
            (long)error.code,int(bool(rejection)),error.localizedDescription.UTF8String);
    REQUIRE(error.code==static_cast<NSInteger>(StreamFI::ErrorCode::Busy)&&!rejection);
    REQUIRE(stream->pendingFrames()==4);
    event.signaledValue=1;
    REQUIRE(dispatch_group_wait(group,dispatch_time(DISPATCH_TIME_NOW,30*NSEC_PER_SEC))==0);
    for(unsigned n=0;n<4;++n) {
        REQUIRE(commands[n].status==MTLCommandBufferStatusCompleted&&!commands[n].error);
        REQUIRE(results[n]->completion->completed.load(std::memory_order_acquire));
        REQUIRE(results[n]->completion->gpuSucceeded);
        results[n].reset();tickets[n].reset();
    }
    REQUIRE(stream->pendingFrames()==0&&stream->liveOwnAllocatedBytes()==0);
    stream->stop();
    REQUIRE(stream->liveOwnAllocatedBytes()==0);
    report[@"maximumGeometry"]=@[@(colorWidth),@(colorHeight),@(fieldWidth),@(fieldHeight)];
    report[@"maximumGeometryFourPending"]=@YES;
    report[@"fifthPendingSourceRejected"]=@YES;
    report[@"pendingDrainLiveOwnBytes"]=@0;
    report[@"maximumGeometryPeakOwnBytes"]=@(peak);
    report[@"boundOwnBytes"]=@(StreamFI::kMaximumOwnBytes);
    return true;
}

static NSDictionary *StatsJSON(PixelStats s) {
    return @{@"pixels":@(s.count),@"pixelsOver2UNORM":@(s.bad),@"maxUNORMDelta":@(s.maxDelta),
        @"sceneOnlyPixelsDifferentFromCurrentByOver3UNORM":@(s.changed)};
}
API_AVAILABLE(macos(27.0),macCatalyst(27.0)) static int GPU(NSString *directory,bool lifetimesOnly=false) {
    GPUFixture fixture;if(!fixture.create())return 3;
    NSMutableDictionary *baseline=[NSMutableDictionary dictionary],*overwritten=[NSMutableDictionary dictionary],
        *repeat=[NSMutableDictionary dictionary],*negative=[NSMutableDictionary dictionary],*lifetimes=[NSMutableDictionary dictionary];
    NSMutableDictionary *summary=[@{@"schema":@"ufr.fi-split-stream-fixture.v2",@"device":fixture.device.name?:@"",
        @"baselineRawUI":baseline,@"repeatBaselineRawUI":repeat,@"overwrittenSourceAndFlippedFinalUI":overwritten,
        @"negativeWrongUIOrientation":negative,@"lifetimes":lifetimes,
        @"gameAcceptance":@NO,@"qualityVerified":@NO,@"presentedFrames":@0,
        @"scope":@"fixture-only exact frozen-input observation and cross-run FI comparison; no game hooks or display"} mutableCopy];
    const auto save=[&](int code) {
        summary[@"exitCode"]=@(code);
        NSError *error=nil;NSData *json=[NSJSONSerialization dataWithJSONObject:summary options:NSJSONWritingPrettyPrinted error:&error];
        if(!json||![NSFileManager.defaultManager createDirectoryAtPath:directory withIntermediateDirectories:YES attributes:nil error:&error]||
            ![json writeToFile:[directory stringByAppendingPathComponent:@"summary.json"] options:NSDataWritingAtomic error:&error])return 7;
        std::printf("%s\n",summary.description.UTF8String);return code;
    };
    if(lifetimesOnly) {
        summary[@"scope"]=@"fixture-only lifetime checks; numerical gates not rerun; no game hooks or display";
        const bool passed=LifetimeAndRejection(fixture,lifetimes)&&PendingBoundAndRecovery(fixture,lifetimes)&&AbandonedCB(fixture,lifetimes);
        summary[@"lifetimeGatesPassed"]=@(passed);
        return save(passed?0:6);
    }
    std::shared_ptr<StreamFI::OutputLease> base,changed,repeated,wrongOrientation;
    if(!SplitSequence(fixture,false,true,false,&base,baseline))return save(4);
    if(!SplitSequence(fixture,false,true,false,&repeated,repeat))return save(4);
    PixelStats repeatStats=fixture.compareTextures(base->texture(),repeated->texture(),3,false);
    summary[@"fullFrameRepeatBaseline"]=StatsJSON(repeatStats);repeated.reset();
    if(!SplitSequence(fixture,true,false,true,&changed,overwritten))return save(4);
    PixelStats freeze=fixture.compareTextures(base->texture(),changed->texture(),3,false);
    const bool frozenOutputPass=freeze.count==5715360&&freeze.bad==0&&freeze.changed>=1000;
    summary[@"fullFrameFrozenVsBaseline"]=StatsJSON(freeze);summary[@"frozenOutputWithin2UNORM"]=@(frozenOutputPass);
    if(!frozenOutputPass)std::fprintf(stderr,"freeze/finish output mismatch or vacuous FI candidate: %s\n",StatsJSON(freeze).description.UTF8String);
    changed.reset();
    if(!SplitSequence(fixture,false,false,false,&wrongOrientation,negative))return save(4);
    PixelStats orientation=fixture.compareTextures(base->texture(),wrongOrientation->texture(),3,false);
    const bool repeatPass=repeatStats.count==5715360&&repeatStats.bad==0;
    const bool orientationPass=orientation.count==5715360&&orientation.bad>=10000;
    const bool inputsPass=[baseline[@"exactFrozenInputsMatched"] boolValue]&&[repeat[@"exactFrozenInputsMatched"] boolValue]&&
        [overwritten[@"exactFrozenInputsMatched"] boolValue]&&[negative[@"exactFrozenInputsMatched"] boolValue];
    summary[@"repeatBaselineWithin2UNORM"]=@(repeatPass);summary[@"fullFrameWrongUIOrientation"]=StatsJSON(orientation);
    summary[@"wrongOrientationNegativeControlPassed"]=@(orientationPass);summary[@"allExactFrozenInputsMatched"]=@(inputsPass);
    summary[@"numericGatesPassed"]=@(frozenOutputPass&&repeatPass&&orientationPass&&inputsPass);
    base.reset();wrongOrientation.reset();
    const bool lifetimePass=LifetimeAndRejection(fixture,lifetimes)&&PendingBoundAndRecovery(fixture,lifetimes)&&AbandonedCB(fixture,lifetimes);
    summary[@"lifetimeGatesPassed"]=@(lifetimePass);
    // Keep the original zero-pixels-over-2 gate. A repeat control diagnoses
    // variance; it never excuses a baseline-vs-overwrite mismatch.
    return save(!(frozenOutputPass&&repeatPass&&orientationPass&&inputsPass)?5:(!lifetimePass?6:0));
}

API_AVAILABLE(macos(27.0),macCatalyst(27.0))
static int DynamicGPU(NSString *directory) {
    DynamicGPUFixture fixture;
    if(!fixture.create())return 3;
    NSMutableDictionary *sequence=[NSMutableDictionary dictionary],*maximum=[NSMutableDictionary dictionary],
        *evaluation=[NSMutableDictionary dictionary],*poolOwnership=[NSMutableDictionary dictionary],
        *poolBudget=[NSMutableDictionary dictionary],*finalAdmission=[NSMutableDictionary dictionary],
        *dynamicFov=[NSMutableDictionary dictionary];
    NSMutableDictionary *summary=[@{@"schema":@"ufr.fi-split-stream-dynamic-fixture.v1",
        @"device":fixture.device.name?:@"",@"colorSize":@[@(DynamicGPUFixture::colorWidth),@(DynamicGPUFixture::colorHeight)],
        @"fieldSize":@[@(DynamicGPUFixture::fieldWidth),@(DynamicGPUFixture::fieldHeight)],
        @"sequence":sequence,@"maximum":maximum,@"poolOwnership":poolOwnership,
        @"poolBudget":poolBudget,@"finalAdmission":finalAdmission,@"dynamicFOV":dynamicFov,
        @"evaluation":evaluation,
        @"gameAcceptance":@NO,@"qualityVerified":@NO,
        @"scope":@"real MetalFX dynamic geometry, Shared BGRA8 composited final, bounded texture pool and prev-color A/B"}
        mutableCopy];
    const bool passed=DynamicFOVSequence(fixture,dynamicFov)&&
        CompositedFinalAdmission(fixture,finalAdmission)&&
        TexturePoolBudgetSequence(fixture,poolBudget)&&
        DynamicProductionSequence(fixture,sequence)&&
        TexturePoolOwnershipSequence(fixture,poolOwnership)&&DynamicMaximumPending(fixture,maximum)&&
        PoolAndPrevColorEvaluation(fixture,evaluation);
    summary[@"exitCode"]=@(passed?0:4);
    NSError *error=nil;
    NSData *json=[NSJSONSerialization dataWithJSONObject:summary options:NSJSONWritingPrettyPrinted error:&error];
    if(!json||![NSFileManager.defaultManager createDirectoryAtPath:directory withIntermediateDirectories:YES
        attributes:nil error:&error]||
       ![json writeToFile:[directory stringByAppendingPathComponent:@"summary.json"]
        options:NSDataWritingAtomic error:&error])return 7;
    std::printf("%s\n",summary.description.UTF8String);
    return passed?0:4;
}
} // namespace

int main(int argc,const char *argv[]) {
    @autoreleasepool {
        if(argc==2&&!std::strcmp(argv[1],"--cpu-policy"))return CPUPolicy();
        if(argc==3&&(!std::strcmp(argv[1],"--gpu")||!std::strcmp(argv[1],"--gpu-lifetimes"))) {
            if(@available(macOS 27.0,macCatalyst 27.0,*))return GPU([NSString stringWithUTF8String:argv[2]],!std::strcmp(argv[1],"--gpu-lifetimes"));
            std::fputs("MetalFX FI API27 required\n",stderr);return 2;
        }
        if(argc==3&&!std::strcmp(argv[1],"--gpu-dynamic")) {
            if(@available(macOS 27.0,macCatalyst 27.0,*))return DynamicGPU([NSString stringWithUTF8String:argv[2]]);
            std::fputs("MetalFX FI API27 required\n",stderr);return 2;
        }
        std::fprintf(stderr,"usage: game-fi-stream-fixture --cpu-policy | --gpu OUTPUT_DIRECTORY | --gpu-lifetimes OUTPUT_DIRECTORY | --gpu-dynamic OUTPUT_DIRECTORY\n");return 2;
    }
}
