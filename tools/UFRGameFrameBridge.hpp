#pragma once
// Finite, PID/mtime-gated real-game experiment. Off until an explicit request.
// Included after UI alpha, before Metal hooks. No Frida, reflection of GPU
// kernels, game resource replay, global preferences, or implicit presentation.
#import <QuartzCore/CAMetalLayer.h>
#include "UFRGameFrameInterpolationStream.hpp"
#include "UFRFramePresent.hpp"
#include "UFRCompletionPresent.hpp"
#include "UFROffscreenPresent.hpp"
#include "UFRGameFGReport.hpp"
#include "UFRGameFGEventCopy.hpp"
#include "UFRGameFGRenderTailPolicy.hpp"
#include "UFRGameUIShaderAdmission.hpp"
#include "UFRFrameGenController.hpp"
#include "../UFRFrameCameraPolicy.hpp"
#include <array>
#include <algorithm>
#include <cmath>
#include <deque>
#include <vector>
#include <unordered_map>

#define UFR_GAME_FG_BRIDGE_API 1
#define UFRFG_AVAILABLE API_AVAILABLE(macos(27.0),ios(27.0),macCatalyst(27.0))

namespace UFRGameFrameBridgeV1 {
namespace FI=UFRGameFrameInterpolationStreamV1;
namespace Alpha=UFRUIAlphaV1;
namespace FG=UFRFrameGenControllerV1;
using AlphaFailure=UFRUIAlphaPolicy::FailureClass;
static constexpr unsigned kMaximumUISlots=4;
static std::atomic<bool> collecting{false}, presenting{false};
struct Source {
    float view[380]{},other[20]{};
    uint32_t frame=0;
    uint32_t fieldWidth=0,fieldHeight=0;
    uint64_t path=0;
    double time=0;
    bool reset=false,valid=false;
};
struct UFRFG_AVAILABLE Frame {
    id<MTLTexture> motion=nil,depth=nil,pendingMotion=nil,pendingDepth=nil;
    NSData* basic=nil;NSData* global=nil;
    Source source{};
    bool matched=false,pendingMatched=false,frozen=false,presentConsumed=false;
    bool fiCommitAttempted=false;
    bool nativeSampleRegistered=false;
    bool uiNeedsGPUValidation=false;
    uint64_t historyEpisode=0;
    uintptr_t matchedFinalTexture=0;
    id<MTLTexture> finalBackbuffer=nil;
    unsigned slot=0;
    std::shared_ptr<FI::Ticket> ticket;
    std::shared_ptr<FI::Result> result;
    std::shared_ptr<std::atomic<bool>> fiReady;
    std::shared_ptr<UFROffscreenPresentV1::FITiming> fiTiming;
    id<MTLBuffer> evidence=nil;
};
}
UFRFG_AVAILABLE @interface UFRGameFrameBridgeBoxV1 : NSObject {
@public std::shared_ptr<UFRGameFrameBridgeV1::Frame> value;
}
@end
@implementation UFRGameFrameBridgeBoxV1
@end

namespace UFRGameFrameBridgeV1 {
enum class Phase {Idle,CapWait,Scan,Active,Draining,Finished};
struct UFRFG_AVAILABLE State {
    std::mutex mutex;
    Phase phase=Phase::Idle;
    __weak CAMetalLayer* layer=nil;
    id<MTLDevice> device=nil;
    Class presentClass=Nil;
    UFRFramePresentV1::PresentAtTime presentAtTime=nil;
    std::unordered_map<Class,UFRFramePresentV1::PresentAtTime> factories;
    std::unique_ptr<FI::Stream> stream;
    std::unique_ptr<UFRFramePresentV1::Scheduler> scheduler;
    std::unique_ptr<UFRCompletionPresentV1::Presenter> completionPresenter;
    std::unique_ptr<UFROffscreenPresentV1::Presenter> offscreenPresenter;
    UFROffscreenPresentV1::SourceFactory offscreenSourceFactory=nil;
    std::array<Source,64> inputs;
    unsigned ring=0;
    NSArray* templates=nil;
    bool busy[kMaximumUISlots]{},display=false,checks=true;
    bool capture=false,captured=false;
    unsigned producerFPS=60;
    unsigned readinessLeadSourceIntervals=2;
    bool completionQueue=false;
    bool offscreenQueue=false;
    id<MTLComputePipelineState> evidencePipeline=nil;
    id<MTLBuffer> evidenceBuffer=nil;
    NSString* evidencePath=nil;
    unsigned limit=0,selected=0,completed=0,rejected=0,matches=0;
    uint64_t sourceGPUTimed=0;
    uint64_t owner=0;
    double capReady=0,deadline=0,seconds=0;
    float nearPlane=NAN,farPlane=NAN,fov=NAN,aspect=NAN;
    uint64_t cameraID=0;
    NSString* tag=nil;NSString* failure=nil;
    FI::CameraSnapshot lastFrozenCamera{};
    uint64_t lastFrozenOrdinal=0,lastFrozenPath=0,lastFinishedOrdinal=0;
    double lastFrozenTime=0,maximumResetSourceGapSeconds=0;
    unsigned historyResetCount=0;
    NSDictionary* lastHistoryReset=nil;
    unsigned uiSlotSkips=0,consecutiveUISlotSkips=0,maximumConsecutiveUISlotSkips=0;
    bool pendingUISlotSkip=false;
    uint64_t firstUISlotSkipOrdinal=0,lastUISlotSkipOrdinal=0;
    NSDictionary* lastUISlotSkip=nil;
    FG::OverloadGuard overloadGuard;
    uint64_t fiAttempted=0,fiSeedEncoded=0,fiWarmupEncoded=0,fiCandidateEncoded=0;
    uint64_t fiGPUCompleted=0,fiGPUFailed=0,fiOverloadPausedFrames=0;
    uint64_t historyResetsByUISkip=0,historyResetsBySceneCut=0,historyResetsByTimeGap=0;
    NSDictionary* freezeRejection=nil;
    NSDictionary* projectionGateRejection=nil;
    NSMutableArray* observations=nil;
    NSMutableArray* drawableAcquisitions=nil;
    uint64_t drawableAcquisitionCount=0,drawableDiscoveryCount=0;
    double maxDrawableWaitMs=0;
    NSUInteger fieldWidth=FI::kFieldWidth,fieldHeight=FI::kFieldHeight;
    NSUInteger colorWidth=FI::kColorWidth,colorHeight=FI::kColorHeight;
    bool fieldDimensionsObserved=false;
    NSDictionary* inputShapeRejection=nil;
    const void* spatialKey=nullptr;
    NSDictionary* terminalPresentation=nil;
    // Product state is independent from the finite request experiment. It is
    // CPU-admission state; the Metal resources below are only created after
    // the controller reaches Arming with a matching live scene.
    FG::Controller productController;
    bool productMode=false;
    bool productConfigStopping=false;
    bool productNativeSampling=false;
    bool productInWarmup=true;
    bool productPreviousProjectionInvalid=false;
    uint64_t productSession=0,productHistoryEpisode=0,productCandidateSourceCount=0;
    uint64_t productRealPresentedCount=0;
    double productLastSourceCompletedAt=0;
    double productLastRealPresentedAt=0;
    unsigned productDisplayHz=0;
    std::vector<double> productNativeGPUEnds;
    std::vector<double> productGeneratedPresents,productPresents;
    std::deque<double> productFIMilliseconds;
    UFRFramePacerV1::FixedTimingWindow productFICommitEntryToGPUStartMs;
    UFRFramePacerV1::FixedTimingWindow productFIGPUEndToCompletionCallbackMs;
    UFRFramePacerV1::FixedTimingWindow productFICompletionCallbackToReadyMs;
    uint64_t productFITimed=0,productFIMissingTime=0;
    NSUInteger productPresentationCursor=0;
    uint64_t productRepeatOrMissedVsyncs=0;
    double productLastPresentedTime=0,productLastStatusWrite=0;
    NSDictionary* productStatusCache=nil;
    double productStatusCacheTime=0;
    unsigned productHistoryDiscontinuities=0,productWarmups=0;
    // Keep product presentation on the native path until a live frame has
    // passed the real GPU UI/orientation checks during startup warmup.
    bool productUIReady=false;
    bool productComposited=false;
    NSString* productUIMode=@"none";
    NSString* productUIFallbackReason=nil;
    NSString* productRearmReason=nil;
    NSString* scanTag=nil;
    uint64_t scanSequence=0;
    unsigned productOrientationRejects=0;
    unsigned productTransientUIRejects=0;
    unsigned productRescanCount=0;
    bool productRescanRequested=false;
    double productCapDeadline=0;
    bool productWaitingForDrawableSize=false;
    CGSize observedDrawableSize{};
    __weak CAMetalLayer* replacementDrawableLayer=nil;
    CGSize replacementDrawableSize{};
    double drawableObservedAt=0;
    bool layerPropertiesLogged=false;
    bool productFIEventAvailable=false;
    uint64_t productFIEventSignals=0;
    unsigned productFIPending=0;
    unsigned productTransientPresentationRearms=0,productStableSourceFrames=0;
    unsigned productHealthyPresents=0,productHealthyGeneratedPresents=0;
    bool productEverPresentedVisible=false;
    bool productAwaitingVisiblePresent=false;
    bool productVisibleProbePending=false;
    double productVisibleProbeAt=0;
    uint64_t beforeFinalNoFrame=0,beforeFinalUnmatched=0,beforeFinalNoSpatial=0;
    uint64_t beforeFinalPendingMismatch=0,beforeFinalOpenEncoders=0,beforeFinalPassed=0;
    bool linkedTemporalScalerActive=false;
    uint64_t linkedTemporalScalerGen=0;
    uint64_t zeroCopyColorFrames=0,sharedMotionFrames=0;
};
static constexpr unsigned kMaximumTransientPresentationRearms=3;
static UFRFG_AVAILABLE State& Shared(){static auto* p=new State;return *p;}
static char frameKey,encoderKey;
static void* originalRender=nullptr;
static std::atomic<bool> renderHookInstalled{false};
static NSString* renderHookGate=@"not-requested";
static double Now(){return CACurrentMediaTime();}
static bool ProductDrawableSizeSupported(CGSize size) {
    return UFRFramePresentV1::ProductDrawableSizeSupported(size);
}
static bool AwaitingSupportedDrawable(CGSize size, double time, double deadline) {
    return !ProductDrawableSizeSupported(size) && time < deadline;
}
static bool ProductActivityRecent(double timestamp, double now) {
    return std::isfinite(timestamp)&&std::isfinite(now)&&timestamp>0&&now>=timestamp&&now-timestamp<=.25;
}
static unsigned UISlotCapacity(bool composited, size_t templateCount) {
    return composited?kMaximumUISlots:
        static_cast<unsigned>(std::min(templateCount,static_cast<size_t>(kMaximumUISlots)));
}
static bool AnyUISlotBusy(const bool (&busy)[kMaximumUISlots]) {
    for(bool inFlight:busy)if(inFlight)return true;
    return false;
}
static void ClearUISlots(bool (&busy)[kMaximumUISlots]) {
    for(bool& inFlight:busy)inFlight=false;
}
enum class ProductCapWaitAction { Ready, Retry, Fail };
static ProductCapWaitAction ProductCapWaitActionFor(bool productMode,bool hookReady,bool cameraReady,
                                                     double now,double deadline) {
    if(hookReady&&cameraReady)return ProductCapWaitAction::Ready;
    if(!productMode)return ProductCapWaitAction::Fail;
    if(!hookReady&&now>=deadline)return ProductCapWaitAction::Fail;
    return ProductCapWaitAction::Retry;
}
static bool ShouldStopForProductDrawable(Phase phase, bool sizeMatches) {
    return !sizeMatches && (phase == Phase::Scan || phase == Phase::Active);
}
static bool AcceptProductDrawableLayer(Phase phase, bool hasLayer, bool sameLayer) {
    return !hasLayer || sameLayer || (phase != Phase::Scan && phase != Phase::Active && phase != Phase::Draining);
}
static UFRFG_AVAILABLE void ClearDrawableObservationLocked(State& s) {
    s.layer=nil;
    s.device=nil;
    s.observedDrawableSize={};
    s.drawableObservedAt=0;
    s.productAwaitingVisiblePresent=false;
    s.productVisibleProbePending=false;
    s.productVisibleProbeAt=0;
}
static UFRFG_AVAILABLE bool SetFieldDimensionsLocked(State& s,NSUInteger width,NSUInteger height) {
    if(!ufr_fg_dynamic_dimensions_supported(s.colorWidth,s.colorHeight,width,height))return false;
    if(!s.fieldDimensionsObserved) {
        s.fieldWidth=width;s.fieldHeight=height;s.fieldDimensionsObserved=true;return true;
    }
    return s.fieldWidth==width&&s.fieldHeight==height;
}
static UFRFG_AVAILABLE std::shared_ptr<Frame> GetFrame(id object,const void* key) {
    auto* box=(UFRGameFrameBridgeBoxV1*)objc_getAssociatedObject(object,key);
    return box?box->value:std::shared_ptr<Frame>{};
}
static UFRFG_AVAILABLE void SetFrame(id object,const void* key,std::shared_ptr<Frame> value) {
    auto* box=[UFRGameFrameBridgeBoxV1 new];box->value=std::move(value);
    objc_setAssociatedObject(object,key,box,OBJC_ASSOCIATION_RETAIN_NONATOMIC);
}
static UFRFG_AVAILABLE FG::FailureReason ProductFailureReason(NSString* reason) {
    if ([reason isEqual:@"presentation:presentation-timing"] ||
        [reason isEqual:@"presentation:within-pair-presentation-timing"] ||
        [reason isEqual:@"presentation:within-pair-actual-presentation-timing"])
        return FG::FailureReason::PresentationTiming;
    if(!reason)return FG::FailureReason::Unknown;
    // The offscreen presenter uses this terminal label only after repeated
    // callbacks report a zero or non-finite drawable.presentedTime.
    if([reason containsString:@"presented-time-zero"]||[reason containsString:@"presented-time-non-finite"]||
       [reason containsString:@"presented-time-nonfinite"]||[reason containsString:@"actual-drawable-not-presented"])
        return FG::FailureReason::PresentedTimeZero;
    if([reason containsString:@"discontinuity"]||[reason containsString:@"projection"])
        return FG::FailureReason::HistoryDiscontinuity;
    if([reason containsString:@"gpu"]||[reason containsString:@"GPU"]||[reason containsString:@"finish:"]||
       [reason containsString:@"freeze:"]||[reason containsString:@"fi-encode"])return FG::FailureReason::GPUError;
    if([reason containsString:@"input"]||[reason containsString:@"shape"]||
       [reason isEqual:@"render-abi-mismatch"]||[reason hasPrefix:@"render-field-size-"]||
       [reason isEqual:@"render-final-size-unsupported"])return FG::FailureReason::InputShape;
    if([reason containsString:@"alloc"]||[reason containsString:@"budget"])return FG::FailureReason::MemoryBudget;
    if([reason containsString:@"layer-changed"]||[reason containsString:@"drawable-size"]||
       [reason containsString:@"invalid-acquired-drawable"]||[reason containsString:@"drawable-acquisition-failed"])
        return FG::FailureReason::DrawableSize;
    return FG::FailureReason::Unknown;
}
static UFRFG_AVAILABLE void StopLocked(State& s,NSString* reason) {
    if(s.phase==Phase::Active&&s.productMode&&s.offscreenPresenter) {
        NSDictionary* pres=s.offscreenPresenter->status(false);
        const uint64_t ivCount=[pres[@"actualIntervalCount"] unsignedLongLongValue];
        if(ivCount>=20) {
            NSDictionary* lat=pres[@"sameFrameLatency"];
            const auto c2g=s.productFICommitEntryToGPUStartMs.summary();
            const double p50=[lat[@"sourceToActualPresentedMs"][@"p50"] doubleValue];
            const double acq=[lat[@"acquireEnterToActualPresentedMs"][@"p50"] doubleValue];
            const double com=[lat[@"commitToActualPresentedMs"][@"p50"] doubleValue];
            const double p2t=[lat[@"prodEndToTargetMs"][@"p50"] doubleValue];
            const double t2a=[lat[@"targetToActualMs"][@"p50"] doubleValue];
            const double bpw=[lat[@"backpressureWaitMs"][@"p50"] doubleValue];
            ULog("[GAME-FG] session summary reason=%s input=%lux%lu->%lux%lu win=%.1fs frames=%llu hz=%.2f p95iv=%.2fms miss=%llu "
                 "commit2gpuP50=%.2fms src2actP50=%.2fms acq2actP50=%.2fms commit2actP50=%.2fms "
                 "prod2tgtP50=%.2fms tgt2actP50=%.2fms bpWaitP50=%.2fms bpWaits=%llu pacerQ=%llu maxQ=%d lead=%.2f",
                 reason?[reason UTF8String]:(s.productRearmReason?[s.productRearmReason UTF8String]:"stop"),
                 (unsigned long)s.fieldWidth,(unsigned long)s.fieldHeight,
                 (unsigned long)s.colorWidth,(unsigned long)s.colorHeight,
                 [pres[@"actualWindowSeconds"] doubleValue],(unsigned long long)ivCount,
                 [pres[@"actualPresentedHz"] doubleValue],[pres[@"actualP95IntervalMs"] doubleValue],
                 (unsigned long long)[pres[@"repeatOrMissedVsyncs"] unsignedLongLongValue],
                 c2g.p50,p50,acq,com,p2t,t2a,bpw,
                 (unsigned long long)[pres[@"backpressureWaits"] unsignedLongLongValue],
                 (unsigned long long)[pres[@"pacerQueuedPairs"] unsignedLongLongValue],
                 pres[@"maxPacerQueuedConfig"]?[pres[@"maxPacerQueuedConfig"] intValue]:-1,
                 [pres[@"pacerSubmissionLeadPeriods"] doubleValue]);
        }
    }
    if(reason&&!s.failure)s.failure=[reason copy];
    const bool presentationLoss=s.productMode&&reason&&
        [reason containsString:@"actual-drawable-not-presented"];
    const bool occludedPause=presentationLoss&&s.productEverPresentedVisible;
    const bool transientPresentation=presentationLoss&&!occludedPause&&
        s.productTransientPresentationRearms<kMaximumTransientPresentationRearms;
    const bool backbufferHitch=s.productMode&&!s.productConfigStopping&&reason&&
        [reason isEqual:@"presentation:offscreen-backbuffer-timeout"];
    if(occludedPause) {
        s.productAwaitingVisiblePresent=true;
        s.productVisibleProbePending=false;
        s.productVisibleProbeAt=0;
        s.productRearmReason=@"presentation-occluded";
        s.productController.rearmTransient();
    } else if(transientPresentation) {
        s.productAwaitingVisiblePresent=true;
        s.productVisibleProbePending=false;
        s.productVisibleProbeAt=0;
        s.productRearmReason=@"presentation-occluded";
    } else if(backbufferHitch) {
        s.productRearmReason=@"offscreen-backbuffer-timeout";
        s.productController.rearmTransient();
    } else if(s.productMode&&reason&&!transientPresentation&&!s.productConfigStopping&&![reason isEqual:@"runtime-stop"]&&
       s.productController.state()!=FG::State::Fallback&&s.productController.state()!=FG::State::Disabled) {
        s.productController.fallback(ProductFailureReason(reason),Now());
    }
    s.phase=Phase::Draining;collecting.store(false,std::memory_order_release);
    g_ufrFGProducerLimit.store(0,std::memory_order_release);
    g_ufrFGVSyncLimit.store(-1,std::memory_order_release);
    if(s.stream)s.stream->stop();if(s.scheduler)s.scheduler->stop();
    if(s.completionPresenter)s.completionPresenter->stop();
    s.offscreenSourceFactory=nil;
    if(s.offscreenPresenter)s.offscreenPresenter->stop();
}
static UFRFG_AVAILABLE void RearmProductLocked(State& s,NSString* reason) {
    if(!s.productMode||s.productConfigStopping||(s.phase!=Phase::Scan&&s.phase!=Phase::Active))return;
    s.productRearmReason=[reason copy];
    s.productWaitingForDrawableSize=true;
    s.productUIReady=false;
    s.productStatusCache=nil;
    s.productController.rearmTransient();
    StopLocked(s,nil);
}
static UFRFG_AVAILABLE bool CheckProductDrawableLocked(State& s) {
    const CGSize expected=CGSizeMake(s.colorWidth,s.colorHeight);
    const bool matches=s.layer&&CGSizeEqualToSize(s.layer.drawableSize,expected)&&
        CGSizeEqualToSize(s.observedDrawableSize,expected);
    if(s.productMode&&ShouldStopForProductDrawable(s.phase,matches)){
        RearmProductLocked(s,@"drawable-size-changed");
        return false;
    }
    return true;
}
static UFRFG_AVAILABLE NSDictionary* PresentationStatus(State& s) {
    if(s.offscreenPresenter)return s.offscreenPresenter->status();
    if(s.completionPresenter)return s.completionPresenter->status();
    if(s.scheduler)return s.scheduler->status();
    return s.terminalPresentation?:@{};
}
static UFRFG_AVAILABLE NSDictionary* DetailedPresentationStatusLocked(State& s) {
    if(s.offscreenPresenter)return s.offscreenPresenter->status(true);
    if(s.completionPresenter)return s.completionPresenter->status(true);
    if(s.scheduler)return s.scheduler->status(true);
    return s.terminalPresentation?:@{};
}
static UFRFG_AVAILABLE void CaptureTerminalPresentationLocked(State& s) {
    if(s.offscreenPresenter||s.completionPresenter||s.scheduler)
        s.terminalPresentation=[DetailedPresentationStatusLocked(s) copy];
}
static UFRFG_AVAILABLE void ClearTerminalPresentationLocked(State& s) {
    s.terminalPresentation=nil;
}
static double ProductRate(std::vector<double>& values,double now) {
    values.erase(std::remove_if(values.begin(),values.end(),[now](double value){return value<now-1.0;}),values.end());
    return values.size();
}
static bool ProductStatusCacheFresh(double now,double cachedAt) {
    constexpr double kCacheSeconds=.100;
    return std::isfinite(now)&&std::isfinite(cachedAt)&&now>cachedAt&&now-cachedAt<kCacheSeconds;
}
static double ProductPercentile(const std::vector<double>& values,double percentile) {
    if(values.empty())return 0;
    std::vector<double> sorted=values;std::sort(sorted.begin(),sorted.end());
    const size_t index=std::min(sorted.size()-1,size_t(std::ceil(percentile*sorted.size())-1));return sorted[index];
}
static double ProductTimingDeltaMs(double begin,double end) {
    if(!std::isfinite(begin)||!std::isfinite(end)||begin<=0||end<begin)return NAN;
    return (end-begin)*1000.0;
}
static UFRFG_AVAILABLE void AddProductFITimingLocked(State& s,double commitHost,double gpuStart,double gpuEnd,double callbackHost,double readyHost) {
    s.productFICommitEntryToGPUStartMs.add(ProductTimingDeltaMs(commitHost,gpuStart));
    s.productFIGPUEndToCompletionCallbackMs.add(ProductTimingDeltaMs(gpuEnd,callbackHost));
    s.productFICompletionCallbackToReadyMs.add(ProductTimingDeltaMs(callbackHost,readyHost));
}
static NSDictionary* ProductTimingSummaryDictionary(const UFRFramePacerV1::TimingSummary& summary) {
    return @{@"p50":@(summary.p50),@"p95":@(summary.p95),@"maximum":@(summary.maximum),
        @"sampleCount":@(summary.sampleCount),@"totalValid":@(summary.totalValid),@"missing":@(summary.missing)};
}
static unsigned ProductGridFPS(unsigned displayMax,int producerFPS) {
    // A source contributes at most one generated and one real display slot.
    const unsigned producer=static_cast<unsigned>(std::clamp(producerFPS,30,90));
    return std::min(displayMax,producer*2);
}
static unsigned ProductDisplayMaxFPS() {
    unsigned displayMax=120;
#if defined(UFR_DESKTOP_UIKIT)
    if(@available(macOS 27.0,macCatalyst 27.0,*)) {
        UIScreen* screen=[UIScreen mainScreen];if(screen.maximumFramesPerSecond>0)displayMax=(unsigned)screen.maximumFramesPerSecond;
    }
#endif
    return ProductGridFPS(displayMax,cfg_fg_producer_fps());
}
static unsigned ProductLayerDisplayHz(CAMetalLayer* layer) {
#if defined(UFR_DESKTOP_UIKIT)
    if(@available(macOS 27.0,macCatalyst 27.0,*)){
        CALayer* node=layer;
        for(unsigned depth=0;node&&depth<32;node=node.superlayer,++depth){
            id delegate=node.delegate;
            if(![delegate isKindOfClass:[UIView class]])continue;
            UIScreen* screen=((UIView*)delegate).window.windowScene.screen;
            if(screen.maximumFramesPerSecond>0)
                return ProductGridFPS(static_cast<unsigned>(screen.maximumFramesPerSecond),cfg_fg_producer_fps());
        }
    }
#else
    (void)layer;
#endif
    return ProductDisplayMaxFPS();
}
static UFRFG_AVAILABLE void UpdateProductStatsLocked(State& s,NSDictionary* presentation) {
    if(!s.productMode)return;
    const double now=Now();
    ProductRate(s.productNativeGPUEnds,now);ProductRate(s.productGeneratedPresents,now);ProductRate(s.productPresents,now);
    if(s.offscreenPresenter||s.terminalPresentation) {
        const double gapThreshold=1.5/double(s.productDisplayHz?s.productDisplayHz:ProductDisplayMaxFPS());
        NSArray* rows=presentation[@"recentObservations"]?:presentation[@"observations"]?:@[];
        for(NSDictionary* row in rows) {
            double actual=[row[@"actualPresentedHostTime"] doubleValue];
            if(!std::isfinite(actual)||actual<=0)continue;
            s.productEverPresentedVisible=true;
            if(s.productLastPresentedTime>0&&actual<=s.productLastPresentedTime)continue;
            const bool generated=[row[@"kind"] isEqual:@"generated"];
            s.productPresents.push_back(actual);if(generated)s.productGeneratedPresents.push_back(actual);
            if(s.productLastPresentedTime>0&&actual-s.productLastPresentedTime>gapThreshold) {
                ++s.productRepeatOrMissedVsyncs;
                s.productHealthyPresents=s.productHealthyGeneratedPresents=0;
            }
            if(s.productHealthyPresents<180)++s.productHealthyPresents;
            if(generated&&s.productHealthyGeneratedPresents<60)++s.productHealthyGeneratedPresents;
            if(s.productHealthyPresents>=180&&s.productHealthyGeneratedPresents>=60)
                s.productTransientPresentationRearms=0;
            s.productLastPresentedTime=actual;
        }
        s.productPresentationCursor=rows.count;
    }
}
static UFRFG_AVAILABLE NSDictionary* ProductStatusLocked(State& s) {
    const double now=Now();
    // HUDText is called from Unity's main-thread rendering path and the
    // periodic report writer also asks for this snapshot. Presenter::status()
    // materializes recent drawable observations, so rebuilding it every HUD
    // tick can consume the same thread that must submit the next source
    // frame. A 100-ms cache keeps the diagnostic counters responsive while
    // bounding their extra age.
    if(s.productStatusCache&&ProductStatusCacheFresh(now,s.productStatusCacheTime))return s.productStatusCache;
    NSDictionary* presentation=PresentationStatus(s);
    UpdateProductStatsLocked(s,presentation);const auto snapshot=s.productController.snapshot();
    ProductRate(s.productNativeGPUEnds,now);ProductRate(s.productGeneratedPresents,now);ProductRate(s.productPresents,now);
    std::vector<double> recent(s.productFIMilliseconds.begin(),s.productFIMilliseconds.end());
    NSDictionary* timingStages=@{
        @"commitEntryToGPUStartMs":ProductTimingSummaryDictionary(s.productFICommitEntryToGPUStartMs.summary()),
        @"gpuEndToCompletionCallbackMs":ProductTimingSummaryDictionary(s.productFIGPUEndToCompletionCallbackMs.summary()),
        @"completionCallbackToReadyMs":ProductTimingSummaryDictionary(s.productFICompletionCallbackToReadyMs.summary()),
        @"definitions":@{
            @"commitEntryToGPUStartMs":@"fiGPUStartTime - fiCommitHostTime; includes FI encoding, [fiCB commit], Metal API submission, and GPU scheduling/queue wait",
            @"gpuEndToCompletionCallbackMs":@"fiCompletionCallbackHostTime - fiGPUEndTime",
            @"completionCallbackToReadyMs":@"CPU-completion fallback only; event-backed readiness is published at FI commit"
        }
    };
    NSDictionary* timeoutAge=presentation[@"candidateTimeoutAgeMs"];
    if(![timeoutAge isKindOfClass:[NSDictionary class]])
        timeoutAge=ProductTimingSummaryDictionary(UFRFramePacerV1::TimingSummary{});
    std::vector<double> intervals;std::vector<double> realLatency;double previous=0;
    if(s.offscreenPresenter||s.terminalPresentation) {
        NSArray* rows=presentation[@"recentObservations"]?:presentation[@"observations"]?:@[];
        for(NSDictionary* row in rows) {
            double actual=[row[@"actualPresentedHostTime"] doubleValue];if(actual<=0||!std::isfinite(actual))continue;
            if(previous>0&&actual>previous)intervals.push_back((actual-previous)*1000.0);previous=actual;
            const double producerEnd=[row[@"producerGPUEndTime"] doubleValue];
            if([row[@"kind"] isEqual:@"real"]&&producerEnd>0&&actual>=producerEnd)
                realLatency.push_back((actual-producerEnd)*1000.0);
        }
        // Alternate presenters retain producer times in the terminal pair
        // records. The live offscreen path only needs recent observations.
        if(realLatency.empty()&&s.terminalPresentation) {
            for(NSDictionary* pair in presentation[@"pairs"]) {
                const double actual=[pair[@"realActualHostTime"] doubleValue];
                const double producerEnd=[pair[@"producerGPUEndTime"] doubleValue];
                if(std::isfinite(actual)&&producerEnd>0&&actual>=producerEnd)
                    realLatency.push_back((actual-producerEnd)*1000.0);
            }
        }
    }
    if(intervals.size()>240)intervals.erase(intervals.begin(),intervals.end()-240);
    if(realLatency.size()>240)realLatency.erase(realLatency.begin(),realLatency.end()-240);
    NSDictionary* result=@{ @"mode":[NSString stringWithUTF8String:FG::ModeName(snapshot.mode)],
        @"state":[NSString stringWithUTF8String:FG::StateName(snapshot.state)],
        @"fallbackReason":[NSString stringWithUTF8String:FG::FailureName(snapshot.fallbackReason)],
        @"fallbackCount":@(snapshot.fallbackCount),@"nativeFPS":@(s.productNativeGPUEnds.size()),
        @"generatedFPS":@(s.productGeneratedPresents.size()),@"presentFPS":@(s.productPresents.size()),
        @"displayMaxFPS":@(s.productDisplayHz?s.productDisplayHz:ProductDisplayMaxFPS()),
        @"fiGPUms":@{@"p50":@(ProductPercentile(recent,.50)),@"p95":@(ProductPercentile(recent,.95)),
                     @"sampleCount":@(recent.size()),@"totalValid":@(s.productFITimed),
                     @"missingTime":@(s.productFIMissingTime)},
        @"fiTimingStages":timingStages,@"candidateTimeoutAgeMs":timeoutAge,
        @"pacerGridHz":@([presentation[@"pacerGridHz"] doubleValue]),
        @"pacerPresented":@([presentation[@"pacerPresented"] unsignedLongLongValue]),
        @"pacerQueuedPairs":@([presentation[@"pacerQueuedPairs"] unsignedLongLongValue]),
        @"maxPacerQueuedConfig":@(presentation[@"maxPacerQueuedConfig"] ? [presentation[@"maxPacerQueuedConfig"] intValue] : -1),
        @"backpressureWaits":@([presentation[@"backpressureWaits"] unsignedLongLongValue]),
        @"backpressureTimeouts":@([presentation[@"backpressureTimeouts"] unsignedLongLongValue]),
        @"sameFrameLatency":presentation[@"sameFrameLatency"]?:@{},
        @"generatedDropped":@([presentation[@"generatedDropped"] unsignedLongLongValue]),
        @"presentedIntervalP50Ms":@(ProductPercentile(intervals,.50)),
        @"presentedIntervalP95Ms":@(ProductPercentile(intervals,.95)),
        @"presentedIntervalP99Ms":@(ProductPercentile(intervals,.99)),
        @"latencyRealMs":@(ProductPercentile(realLatency,.50)),
        @"repeatOrMissedVsyncs":@(s.productRepeatOrMissedVsyncs+[presentation[@"repeatOrMissedVsyncs"] unsignedLongLongValue]),@"historyResets":@(s.historyResetCount),
        @"warmups":@(s.productWarmups),@"producerFPS":@(snapshot.producerFPS),
        @"uiReady":@(s.productUIReady),@"uiMode":s.productUIMode?:@"none",
        @"uiFallbackReason":s.productUIFallbackReason?:(id)[NSNull null],
        @"lastTransientRearmReason":s.productRearmReason?:(id)[NSNull null],
        @"orientationRejects":@(s.productOrientationRejects),
        @"transientUIRejects":@(s.productTransientUIRejects),@"uiRescanCount":@(s.productRescanCount),
        @"uiRescanRequested":@(s.productRescanRequested),
        @"fiEventAvailable":@(s.productFIEventAvailable),
        @"fiEventSignals":@(s.productFIEventSignals),
        @"fiPending":@(s.productFIPending),
        @"nativeSampling":@(s.productNativeSampling),
        @"candidateSourceCount":@(s.productCandidateSourceCount),
        @"transientPresentationRearms":@(s.productTransientPresentationRearms),
        @"stableSourceFrames":@(s.productStableSourceFrames),
        @"producerOverride":@(snapshot.producerOverride),@"vSyncZero":@(snapshot.vSyncZero),
        @"cooldownUntil":@(snapshot.cooldownUntil)};
    s.productStatusCache=[result copy];
    s.productStatusCacheTime=now;
    return s.productStatusCache;
}
static UFRFG_AVAILABLE NSDictionary* StatusLocked(State& s,bool detailed) {
    static NSArray* names=@[@"IDLE",@"WAITING_FOR_SOURCE_PACING",@"SCANNING",@"ACTIVE",@"DRAINING",@"FINISHED"];
    // Polling runs on Unity's main thread. While a product session is live,
    // keep the transport report aggregate-only; serializing every drawable
    // observation here can compete with the render/present cadence. The
    // terminal snapshot is captured after the drain gate and requests the
    // detailed evidence path explicitly.
    return @{@"schema":@"ufr.game-fg.v1",@"pid":@(getpid()),@"tag":s.tag?:@"",
        @"status":names[(unsigned)s.phase],@"failure":s.failure?:(id)[NSNull null],
        @"freezeRejection":s.freezeRejection?:(id)[NSNull null],
        @"projectionGateRejection":s.projectionGateRejection?:(id)[NSNull null],
        @"lastFinishedOrdinal":@(s.lastFinishedOrdinal),@"historyResetCount":@(s.historyResetCount),
        @"maximumResetSourceGapSeconds":@(s.maximumResetSourceGapSeconds),
        @"lastHistoryReset":s.lastHistoryReset?:(id)[NSNull null],
        @"uiSlotSkips":@(s.uiSlotSkips),@"consecutiveUISlotSkips":@(s.consecutiveUISlotSkips),
        @"maximumConsecutiveUISlotSkips":@(s.maximumConsecutiveUISlotSkips),
        @"pendingUISlotSkip":@(s.pendingUISlotSkip),@"lastUISlotSkip":s.lastUISlotSkip?:(id)[NSNull null],
        @"fiStats":@{@"attempted":@(s.fiAttempted),@"seedEncoded":@(s.fiSeedEncoded),
            @"warmupEncoded":@(s.fiWarmupEncoded),@"candidateEncoded":@(s.fiCandidateEncoded),
            @"gpuCompleted":@(s.fiGPUCompleted),@"gpuFailed":@(s.fiGPUFailed),
            @"uiSlotSkips":@(s.uiSlotSkips),
            @"historyResetsByUISkip":@(s.historyResetsByUISkip),
            @"historyResetsBySceneCut":@(s.historyResetsBySceneCut),
            @"historyResetsByTimeGap":@(s.historyResetsByTimeGap),
            @"overloadPauses":@(s.overloadGuard.pauseCount),
            @"overloadPausedFrames":@(s.fiOverloadPausedFrames),
            @"overloadCooldownActive":@(s.overloadGuard.cooldownActive()),
            @"consecutiveResetsWithoutCandidate":@(s.overloadGuard.consecutiveResetsWithoutCandidate)},
        @"requestedPresentation":@(s.display),@"targetPresentedFPS":@(s.productDisplayHz?s.productDisplayHz:ProductDisplayMaxFPS()),@"producerOverride":@(g_ufrFGProducerLimit.load()),
        @"requestedProducerFPS":@(s.producerFPS),@"outputReadback":s.evidencePath?:(id)[NSNull null],
        @"requestedReadinessLeadSourceIntervals":@(s.readinessLeadSourceIntervals),
        @"requestedPresentationMode":s.offscreenQueue?@"offscreen-queue":(s.completionQueue?@"completion-queue":@"same-cb"),
        @"fieldInputSize":@[@(s.fieldWidth),@(s.fieldHeight)],
        @"colorOutputSize":@[@(s.colorWidth),@(s.colorHeight)],
        @"fieldDimensionsObserved":@(s.fieldDimensionsObserved),
        @"inputShapeRejection":s.inputShapeRejection?:(id)[NSNull null],
        @"productWaitingForDrawableSize":@(s.productWaitingForDrawableSize),
        @"observedDrawableSize":s.observedDrawableSize.width>0?
            @[@(s.observedDrawableSize.width),@(s.observedDrawableSize.height)]:(id)[NSNull null],
        @"evidenceAllocatedBytes":s.evidenceBuffer?@(s.evidenceBuffer.allocatedSize):@0,
        @"sourceBudget":@(s.limit),@"selected":@(s.selected),@"completed":@(s.completed),@"rejected":@(s.rejected),
        @"sourceGPUTimed":@(s.sourceGPUTimed),
        @"cameraMatches":@(s.matches),@"cameraID":@(s.cameraID),@"nearPlane":std::isfinite(s.nearPlane)?@(s.nearPlane):(id)[NSNull null],
        @"farPlane":std::isfinite(s.farPlane)?@(s.farPlane):(id)[NSNull null],
        @"fov":std::isfinite(s.fov)?@(s.fov):(id)[NSNull null],@"aspect":std::isfinite(s.aspect)?@(s.aspect):(id)[NSNull null],
        @"nativeRenderHook":@(renderHookInstalled.load()),@"nativeRenderHookGate":renderHookGate,
        @"uiTemplateOwnAllocatedBytes":s.templates?@(((UFRUIAlphaFrameV1*)s.templates[0])->ownedBytes*s.templates.count):@0,
        @"coreOwnAllocatedBytes":s.stream?@(s.stream->liveOwnAllocatedBytes()):@0,
        @"corePending":s.stream?@(s.stream->pendingFrames()):@0,
        @"gameDrawableAcquisitions":s.drawableAcquisitions?:@[],@"gameDrawableAcquisitionCount":@(s.drawableAcquisitionCount),
        @"gameDrawableCallsWhileCollecting":@(s.drawableDiscoveryCount),
        @"maximumGameDrawableWaitMs":@(s.maxDrawableWaitMs),
        @"slotBusy":@[@(s.busy[0]),@(s.busy[1]),@(s.busy[2]),@(s.busy[3])],@"uiFullGPUChecks":@(s.checks),
        @"beforeFinalDiag":@{@"noFrame":@(s.beforeFinalNoFrame),@"unmatched":@(s.beforeFinalUnmatched),
            @"noSpatial":@(s.beforeFinalNoSpatial),@"pendingMismatch":@(s.beforeFinalPendingMismatch),
            @"openEncoders":@(s.beforeFinalOpenEncoders),@"passed":@(s.beforeFinalPassed)},
        @"temporalOptimization":@{@"linkedTemporalScaler":@(s.linkedTemporalScalerActive),
            @"linkedTemporalScalerGen":@(s.linkedTemporalScalerGen),
            @"zeroCopyColorFrames":@(s.zeroCopyColorFrames),
            @"sharedMotionFrames":@(s.sharedMotionFrames)},
        @"presentation":detailed?DetailedPresentationStatusLocked(s):PresentationStatus(s),
        @"frames":detailed?(s.observations?:@[]):@[],
        @"product":s.productMode?ProductStatusLocked(s):@{@"mode":@"off",@"state":@"Off",@"fallbackReason":@"",
            @"uiMode":@"none",@"uiFallbackReason":[NSNull null],
            @"fallbackCount":@0,@"nativeFPS":@0,@"generatedFPS":@0,@"presentFPS":@0,@"displayMaxFPS":@(ProductDisplayMaxFPS()),
            @"fiGPUms":@{@"p50":@0,@"p95":@0,@"sampleCount":@0,@"totalValid":@0,@"missingTime":@0},
            @"fiTimingStages":@{
                @"commitEntryToGPUStartMs":ProductTimingSummaryDictionary(UFRFramePacerV1::TimingSummary{}),
                @"gpuEndToCompletionCallbackMs":ProductTimingSummaryDictionary(UFRFramePacerV1::TimingSummary{}),
                @"completionCallbackToReadyMs":ProductTimingSummaryDictionary(UFRFramePacerV1::TimingSummary{}),
                @"definitions":@{
                    @"commitEntryToGPUStartMs":@"fiGPUStartTime - fiCommitHostTime; includes FI encoding, [fiCB commit], Metal API submission, and GPU scheduling/queue wait",
                    @"gpuEndToCompletionCallbackMs":@"fiCompletionCallbackHostTime - fiGPUEndTime",
                    @"completionCallbackToReadyMs":@"CPU-completion fallback only; event-backed readiness is published at FI commit"
                }
            },
            @"candidateTimeoutAgeMs":ProductTimingSummaryDictionary(UFRFramePacerV1::TimingSummary{}),
            @"pacerGridHz":@0,@"pacerPresented":@0,@"generatedDropped":@0,
            @"presentedIntervalP50Ms":@0,@"presentedIntervalP95Ms":@0,@"presentedIntervalP99Ms":@0,@"latencyRealMs":@0,
            @"repeatOrMissedVsyncs":@0,@"historyResets":@0,@"warmups":@0},
        @"qualityAccepted":@NO,@"sustained120Verified":@NO,
        @"reportDetail":detailed?@"terminal-detailed":@"active-aggregate",
        @"scope":@"Finite current-build experiment; actual presented callbacks and output quality require separate acceptance"};
}
static UFRFG_AVAILABLE void WriteLocked(State& s) {
    if(!s.tag)return;
    // `terminalPresentation` is set only after all pending GPU/presentation
    // work has drained. Every earlier write stays bounded and cheap; the
    // terminal write retains the detailed observations for post-run evidence.
    NSData* data=UFRGameFGReportV1::Encode(StatusLocked(s,s.terminalPresentation!=nil));
    if(!data){ULog("[GAME-FG] report serialization failed for PID=%d",getpid());return;}
    NSString* stem=[NSString stringWithFormat:@"ufr-game-fg-%@-%d.json",s.tag,getpid()];
    NSError* error=nil;
    BOOL tagged=[data writeToFile:[NSTemporaryDirectory() stringByAppendingPathComponent:stem] options:NSDataWritingAtomic error:&error];
    BOOL latest=[data writeToFile:[NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-game-fg.status.json"] options:NSDataWritingAtomic error:&error];
    if(!tagged||!latest)ULog("[GAME-FG] report atomic write failed for PID=%d: %s",getpid(),error.localizedDescription.UTF8String?:"unknown");
}
static FG::Config ProductConfig() {
    FG::Config config;
    config.mode=g_ufrBackgroundFPS.load(std::memory_order_acquire)>0 ? FG::Mode::Off : static_cast<FG::Mode>(cfg_fg());
    config.producerFPS=(unsigned)cfg_fg_producer_fps();
    config.hud=cfg_fg_hud()!=0;return config;
}
static UFRFG_AVAILABLE void ClearProductMeasurements(State& s) {
    s.productNativeGPUEnds.clear();s.productGeneratedPresents.clear();s.productPresents.clear();
    s.productFIMilliseconds.clear();s.productFITimed=0;s.productFIMissingTime=0;
    s.productFICommitEntryToGPUStartMs={};
    s.productFIGPUEndToCompletionCallbackMs={};
    s.productFICompletionCallbackToReadyMs={};
    s.productPresentationCursor=0;s.productRepeatOrMissedVsyncs=0;
    s.productLastPresentedTime=0;s.productHistoryDiscontinuities=0;s.productWarmups=0;s.productLastStatusWrite=0;
    s.productHealthyPresents=s.productHealthyGeneratedPresents=0;
    s.productCandidateSourceCount=0;s.productLastSourceCompletedAt=0;
    s.productRealPresentedCount=0;s.productLastRealPresentedAt=0;
    s.productStatusCache=nil;s.productStatusCacheTime=0;
}
static UFRFG_AVAILABLE void BeginProductSessionLocked(State& s, bool keepDrawableObservation=false) {
    ClearTerminalPresentationLocked(s);
    s.sourceGPUTimed=0;
    s.tag=@"fg-product";s.failure=nil;s.phase=Phase::CapWait;s.capReady=Now();s.deadline=INFINITY;
    s.seconds=30;s.limit=UFRFramePresentV1::kMaximumSourceFrames;s.display=true;s.checks=true;
    s.productCapDeadline=Now()+30.0;
    s.productConfigStopping=false;
    s.productWaitingForDrawableSize=false;
    ++s.productSession;s.productNativeSampling=false;s.productInWarmup=true;
    s.productHistoryEpisode=0;s.productPreviousProjectionInvalid=false;
    if (!keepDrawableObservation) ClearDrawableObservationLocked(s);
    s.productComposited=FG::RuntimeConfig::uiMode()==FG::RuntimeConfig::UIMode::Composited||
        s.productUIFallbackReason!=nil;
    s.productUIMode=@"none";s.scanTag=nil;
    s.producerFPS=(unsigned)cfg_fg_producer_fps();s.capture=false;s.captured=false;s.evidencePath=nil;
    s.readinessLeadSourceIntervals=2;s.completionQueue=false;s.offscreenQueue=true;
    s.fieldWidth=FI::kFieldWidth;s.fieldHeight=FI::kFieldHeight;s.fieldDimensionsObserved=false;
    s.colorWidth=FI::kColorWidth;s.colorHeight=FI::kColorHeight;
    s.inputShapeRejection=nil;
    s.selected=s.completed=s.rejected=s.matches=s.ring=0;
    s.beforeFinalNoFrame=s.beforeFinalUnmatched=s.beforeFinalNoSpatial=0;
    s.beforeFinalPendingMismatch=s.beforeFinalOpenEncoders=s.beforeFinalPassed=0;
    s.linkedTemporalScalerActive=false;s.linkedTemporalScalerGen=0;
    s.zeroCopyColorFrames=0;s.sharedMotionFrames=0;
    ClearUISlots(s.busy);s.inputs={};s.observations=[NSMutableArray array];
    s.lastFrozenCamera={};s.lastFrozenOrdinal=s.lastFrozenPath=0;s.lastFrozenTime=0;s.freezeRejection=nil;
    s.lastFinishedOrdinal=0;s.historyResetCount=0;s.maximumResetSourceGapSeconds=0;s.lastHistoryReset=nil;
    s.uiSlotSkips=s.consecutiveUISlotSkips=s.maximumConsecutiveUISlotSkips=0;s.pendingUISlotSkip=false;
    s.firstUISlotSkipOrdinal=s.lastUISlotSkipOrdinal=0;s.lastUISlotSkip=nil;
    s.overloadGuard.reset();
    s.fiAttempted=s.fiSeedEncoded=s.fiWarmupEncoded=s.fiCandidateEncoded=0;
    s.fiGPUCompleted=s.fiGPUFailed=s.fiOverloadPausedFrames=0;
    s.historyResetsByUISkip=s.historyResetsBySceneCut=s.historyResetsByTimeGap=0;
    s.drawableAcquisitions=[NSMutableArray array];s.drawableAcquisitionCount=0;s.drawableDiscoveryCount=0;s.maxDrawableWaitMs=0;
    ClearProductMeasurements(s);s.productUIReady=false;s.productOrientationRejects=0;s.productTransientUIRejects=0;
    if(!keepDrawableObservation)s.productRescanCount=0;
    s.productRescanRequested=false;
    s.productFIEventAvailable=false;s.productFIEventSignals=0;
    s.productStableSourceFrames=0;
    g_ufrFGProducerLimit.store(0);g_ufrFGVSyncLimit.store(-1);
    collecting.store(false,std::memory_order_release);presenting.store(false,std::memory_order_release);
}
static UFRFG_AVAILABLE void ProductPollLocked(State& s) {
    const double now=Now();const FG::Config config=ProductConfig();
    if(config.mode==FG::Mode::Off) {
        if(!s.productMode)return;
        s.productConfigStopping=true;
        s.productWaitingForDrawableSize=false;
        if(cfg_fg()==0){
            s.productController.resetFailures();
            s.productTransientPresentationRearms=0;
        }
        s.productController.configure(config,now);
        s.productStatusCache=nil;
        if(s.phase!=Phase::Idle&&s.phase!=Phase::Finished) {
            NSString* reason=g_ufrBackgroundFPS.load(std::memory_order_acquire)>0 && cfg_fg()!=0 ?
                @"product-suspended-in-background" : @"product-config-off";
            StopLocked(s,reason);
        }
        else {
            ClearDrawableObservationLocked(s);
            s.productMode=false;
            s.productUIMode=@"none";
            g_ufrFGProducerLimit.store(0);g_ufrFGVSyncLimit.store(-1);
        }
        return;
    }
    if(!s.productMode) {
        if(s.phase!=Phase::Idle&&s.phase!=Phase::Finished)return;
        s.productMode=true;s.productConfigStopping=false;s.productController.configure(config,now);
        s.productUIFallbackReason=nil;s.productRearmReason=nil;
        BeginProductSessionLocked(s);return;
    }
    if(s.productController.mode()!=config.mode){
        s.productController.configure(config,now);
        if(config.mode==FG::Mode::Auto)RearmProductLocked(s,@"auto-native-measurement");
    }
    if(s.productMode&&s.phase==Phase::Draining&&s.productController.state()==FG::State::Active&&s.failure&&
       [s.failure containsString:@"actual-drawable-not-presented"]) {
        if(s.productTransientPresentationRearms<kMaximumTransientPresentationRearms) {
            ++s.productTransientPresentationRearms;
            s.productController.rearmTransient();
            ULog("[GAME-FG] transient presentation loss rearm=%u reason=%s",
                s.productTransientPresentationRearms,s.failure.UTF8String);
        }
    }
    if(s.productController.state()==FG::State::Cooldown||s.productController.state()==FG::State::Fallback) {
        FG::Input waiting;waiting.drained=s.phase==Phase::Finished||s.phase==Phase::Idle;
        s.productController.tick(now,waiting);
    }
    if(!s.productAwaitingVisiblePresent&&s.productController.state()==FG::State::Arming&&(s.phase==Phase::Idle||s.phase==Phase::Finished)) {
        const bool freshDrawable=s.layer && s.drawableObservedAt>0 && now-s.drawableObservedAt<=.5 &&
            ProductDrawableSizeSupported(s.observedDrawableSize) && CGSizeEqualToSize(s.layer.drawableSize,s.observedDrawableSize);
        if (!s.productWaitingForDrawableSize || freshDrawable) {
            BeginProductSessionLocked(s,s.productWaitingForDrawableSize&&freshDrawable);
            return;
        }
    }
    if(!CheckProductDrawableLocked(s))return;
    if(s.layer&&(s.phase==Phase::CapWait||s.phase==Phase::Scan||s.phase==Phase::Active)){
        const unsigned hz=ProductLayerDisplayHz(s.layer);
        if(s.phase==Phase::Active&&s.productDisplayHz&&hz!=s.productDisplayHz){
            RearmProductLocked(s,@"display-refresh-rate-changed");return;
        }
        s.productDisplayHz=hz;
    }
    FG::Input input;input.inputShapeMatches=s.fieldDimensionsObserved;
    input.cameraMatches=std::isfinite(s.fov)&&std::isfinite(s.aspect)&&s.cameraID!=0;
    input.drawableStable=true;input.historyDiscontinuities=s.productHistoryDiscontinuities;
    input.nativeFPS=ProductRate(s.productNativeGPUEnds,now);
    input.rescan=s.productRescanRequested||!collecting.load(std::memory_order_acquire);
    input.warmup=!s.productNativeSampling&&(s.productInWarmup||!s.productUIReady);
    input.candidateSourceCount=s.productCandidateSourceCount;
    if(s.offscreenPresenter) {
        NSDictionary* presentation=s.offscreenPresenter->status();
        input.generatedFrameCount=[presentation[@"presentedGeneratedFrames"] unsignedLongLongValue];
        input.generationCountersValid=true;
        const uint64_t presented=[presentation[@"presentedRealFrames"] unsignedLongLongValue];
        if(presented>s.productRealPresentedCount){
            s.productRealPresentedCount=presented;s.productLastRealPresentedAt=now;
            s.productEverPresentedVisible=true;
        }
        input.consecutivePresentedTimeZero=[presentation[@"peakConsecutiveUnpresented"] unsignedIntValue];
        if(s.phase==Phase::Active&&![presentation[@"active"] boolValue]){
            StopLocked(s,[@"presentation:" stringByAppendingString:presentation[@"terminalReason"]?:@"stopped"]);
            return;
        }
    }
    const bool sourceActive=ProductActivityRecent(s.productLastSourceCompletedAt,now);
    input.loading=!sourceActive;
    if(s.phase==Phase::Active&&s.productLastSourceCompletedAt>0&&now-s.productLastSourceCompletedAt>=3.0&&
       ProductActivityRecent(s.productLastRealPresentedAt,now)) {
        RearmProductLocked(s,@"no-matched-scene-source");
        return;
    }
    if(s.productController.state()==FG::State::Arming&&s.phase==Phase::Scan&&s.productNativeSampling) {
        s.productController.tick(now,input);
    } else if(s.productController.state()==FG::State::Active&&s.phase==Phase::Active) {
        s.productController.tick(now,input);
        if(s.productController.state()==FG::State::Fallback) {
            NSString* reason=[NSString stringWithUTF8String:FG::FailureName(s.productController.fallbackReason())];
            StopLocked(s,[@"product-controller:" stringByAppendingString:reason]);
        }
        if(s.productController.state()==FG::State::Active&&s.phase==Phase::Active&&!s.productRescanRequested) {
            g_ufrFGProducerLimit.store((int)s.productController.producerFPS(),std::memory_order_release);
            g_ufrFGVSyncLimit.store(0,std::memory_order_release);
        } else if(s.productRescanRequested||s.phase!=Phase::Active) {
            // Keep native pacing while the UI scan is being replaced. The
            // product controller remains Active so a scene transition does
            // not consume its process-wide failure budget.
            g_ufrFGProducerLimit.store(0,std::memory_order_release);
            g_ufrFGVSyncLimit.store(-1,std::memory_order_release);
        }
    }
    if(s.productMode&&now-s.productLastStatusWrite>=.5) {s.productLastStatusWrite=now;WriteLocked(s);}
}
static UFRFG_AVAILABLE void CaptureInput(uintptr_t path,const void* parameters) {
    if(!collecting.load(std::memory_order_acquire)||!parameters)return;
    State& s=Shared();std::lock_guard<std::mutex> lock(s.mutex);
    if (!collecting.load(std::memory_order_acquire)) return;
    const char* p=(const char*)parameters;int basic=0,global=0,dims[2]{},final[2]{};
    memcpy(&basic,p+16,4);memcpy(&global,p+12,4);memcpy(dims,p+216,8);memcpy(final,p+240,8);
    NSString* rejection = nil;
    if (basic != 1312 || global != 3328) rejection = @"render-abi-mismatch";
    else {
        if(!CheckProductDrawableLocked(s))return;
        // Ignore other render paths targeting a differently sized surface.
        // Drawable discovery owns the resize decision for the game layer.
        if(final[0]!=static_cast<int>(s.colorWidth)||final[1]!=static_cast<int>(s.colorHeight))return;
        if(!ufr_fg_dynamic_dimensions_supported(s.colorWidth,s.colorHeight,dims[0],dims[1]))
            rejection=@"render-field-size-unsupported";
    }
    if (rejection) {
        if (s.productMode) {
            s.inputShapeRejection = @{@"reason":rejection, @"basicBytes":@(basic), @"globalBytes":@(global),
                @"fieldSize":@[@(dims[0]),@(dims[1])], @"finalSize":@[@(final[0]),@(final[1])]};
            ULog("[GAME-FG] input rejected reason=%s basic=%d global=%d field=%dx%d final=%dx%d",
                rejection.UTF8String,basic,global,dims[0],dims[1],final[0],final[1]);
            StopLocked(s,rejection);
        }
        return;
    }
    const void* v=nullptr;const void* o=nullptr;memcpy(&v,p+40,8);memcpy(&o,p+24,8);
    if(!v||!o||(uintptr_t(v)&3)||(uintptr_t(o)&3))return;
    Source input;memcpy(input.view,v,sizeof(input.view));memcpy(input.other,o,sizeof(input.other));
    memcpy(&input.frame,p+96,4);memcpy(&input.reset,p+74,1);uint32_t otherFrame=0;memcpy(&otherFrame,(const char*)o+64,4);
    if(!input.frame||input.frame!=otherFrame)return;
    for(float f:input.view)if(!std::isfinite(f))return;
    input.fieldWidth=static_cast<uint32_t>(dims[0]);input.fieldHeight=static_cast<uint32_t>(dims[1]);
    input.path=path;input.time=Now();input.valid=true;
#if defined(UFR_PIPELINE_TIMELINE_API)
    UFRPipelineTimeline::NoteRenderPathStart(input.time);
#endif
    s.inputs[s.ring++%s.inputs.size()]=input;
}
using Render=void(*)(uintptr_t,const void*,const void*,const void*,const void*,const void*);
static void RenderHook(uintptr_t path,const void* p,const void* before,const void* a,const void* b,const void* c) {
    auto original=(Render)__atomic_load_n(&originalRender,__ATOMIC_ACQUIRE);if(!original)return;
    if(@available(macOS 27.0,macCatalyst 27.0,*))CaptureInput(path,p);
    original(path,p,before,a,b,c);
}
static bool InstallRenderHook() {
    if(renderHookInstalled.load())return true;
    if(!UFRUIRecordV1::UIUnityBuild()){renderHookGate=@"uninspected-unity-uuid";return false;}
    const mach_header_64* image=nullptr;
    for(uint32_t i=0;i<_dyld_image_count();i++) {
        const char* n=_dyld_get_image_name(i);
        if(n&&strstr(n,"/UnityFramework.framework/UnityFramework")){
            image=reinterpret_cast<const mach_header_64*>(_dyld_get_image_header(i));break;
        }
    }
    if(!image||image->magic!=MH_MAGIC_64||image->cputype!=CPU_TYPE_ARM64||
       image->ncmds>4096||image->sizeofcmds>16*1024*1024){
        renderHookGate=@"native-unity-text-unavailable";return false;
    }
    size_t textSize=0;
    const auto* commandBytes=reinterpret_cast<const uint8_t*>(image+1);
    const auto* commandEnd=commandBytes+image->sizeofcmds;
    for(uint32_t i=0;i<image->ncmds&&size_t(commandEnd-commandBytes)>=sizeof(load_command);++i){
        const auto* command=reinterpret_cast<const load_command*>(commandBytes);
        if(command->cmdsize<sizeof(load_command)||(command->cmdsize&7)||command->cmdsize>size_t(commandEnd-commandBytes))break;
        if(command->cmd==LC_SEGMENT_64&&command->cmdsize>=sizeof(segment_command_64)){
            const auto* segment=reinterpret_cast<const segment_command_64*>(command);
            // The dyld image header is at the mapped beginning of the
            // file-offset-zero __TEXT segment, with ASLR already applied.
            if(!strcmp(segment->segname,"__TEXT")&&segment->fileoff==0&&
               (segment->initprot&VM_PROT_EXECUTE)){textSize=segment->vmsize;break;}
        }
        commandBytes+=command->cmdsize;
    }
    if(!textSize){renderHookGate=@"native-unity-text-unavailable";return false;}
    auto resolve=(void*(*)(const char*))dlsym(RTLD_DEFAULT,"il2cpp_resolve_icall");
    void* entry=resolve?resolve("UnityEngine.HyperGryphEngineCode.HGRenderGraphCPP::HGRenderPath_Render(System.Int64,UnityEngine.HyperGryphEngineCode.HGRenderPathParamsCPP*,UnityEngine.HyperGryphEngineCode.HGRenderPathBeforeCullingParamsCPP*,System.IntPtr,System.IntPtr,System.IntPtr)"):nullptr;
    if(!entry){renderHookGate=@"native-render-icall-unresolved";return false;}
    auto read=[](uintptr_t address,void* bytes,size_t size){
        void* source=reinterpret_cast<void*>(address);
        std::vector<UFRRegion> regions;
        if(!ufr_regions(source,size,regions)||!std::all_of(regions.begin(),regions.end(),
            [](const UFRRegion& region){return (region.protection&VM_PROT_EXECUTE)!=0;}))return false;
        memcpy(bytes,source,size);return true;
    };
    namespace Tail=UFRGameFGRenderTailPolicy;
    uintptr_t target=0;
    switch(Tail::resolve((uintptr_t)image,textSize,(uintptr_t)entry,read,target)){
        case Tail::Result::EntryOutsideText:renderHookGate=@"native-render-icall-outside-text";return false;
        case Tail::Result::NotBranch:renderHookGate=@"native-render-icall-not-b-imm26";return false;
        case Tail::Result::TargetOutsideText:renderHookGate=@"native-render-tail-outside-text";return false;
        case Tail::Result::Unreadable:renderHookGate=@"native-render-icall-or-tail-unreadable";return false;
        case Tail::Result::TailMismatch:renderHookGate=@"native-render-tail-disassembly-mismatch";return false;
        case Tail::Result::Matched:break;
    }
    bool ok=ufr_trace_exact_render_tail12((void*)target,(void*)RenderHook,&originalRender);
    renderHookInstalled.store(ok);renderHookGate=ok?@"exact-uuid-unique-icall-tail12":@"native-render-tail12-range-or-write-refused";return ok;
}
static UFRFG_AVAILABLE bool ReadCamera(State& s) {
    auto* cls=get_class("UnityEngine.CoreModule","UnityEngine","Camera");
    const MethodInfo* main=cls?f_method_from_name(cls,"get_main",0):nullptr;
    Il2CppObject* exception=nullptr;Il2CppObject* object=main?f_runtime_invoke(main,nullptr,nullptr,&exception):nullptr;
    if(!object||exception)return false;
    const char* names[]={"get_nearClipPlane","get_farClipPlane","get_fieldOfView","get_aspect"};
    float values[4]{};
    for(unsigned i=0;i<4;i++) {
        const MethodInfo* m=f_method_from_name(cls,names[i],0);exception=nullptr;
        Il2CppObject* value=m?f_runtime_invoke(m,object,nullptr,&exception):nullptr;
        void* bytes=!exception&&value&&f_object_unbox?f_object_unbox(value):nullptr;
        if(!bytes)return false;memcpy(values+i,bytes,4);if(!std::isfinite(values[i]))return false;
    }
    const float drawableAspect=float(s.colorWidth)/float(s.colorHeight);
    if(values[0]<=0||values[1]<=values[0]||values[2]<.1f||values[2]>=179||
       std::abs(values[3]-drawableAspect)>.03f)return false;
    s.nearPlane=values[0];s.farPlane=values[1];s.fov=values[2];s.aspect=values[3];s.cameraID=(uintptr_t)object;return true;
}
static UFRFG_AVAILABLE void ObservePass(id<MTLCommandBuffer> cb,MTLRenderPassDescriptor* d) {
    if(!cb||!d||cb.status!=MTLCommandBufferStatusNotEnqueued)return;
    auto* m=d.colorAttachments[1];auto* z=d.depthAttachment;
    auto shape=[](id<MTLTexture> t,NSUInteger store){return t?UFRFGInputShape{t.width,t.height,t.pixelFormat,t.usage,t.storageMode,t.sampleCount,store}:UFRFGInputShape{};};
    const auto motion=shape(m.texture,m.storeAction),depth=shape(z.texture,z.storeAction);
    if(motion.format!=90||depth.format!=260||
       m.resolveTexture||z.resolveTexture||m.level||m.slice||m.depthPlane||z.level||z.slice||z.depthPlane)return;
    {
        State& s=Shared();std::lock_guard<std::mutex> lock(s.mutex);
        if (!collecting.load(std::memory_order_acquire)) return;
        if(!ufr_fg_dynamic_dimensions_supported(s.colorWidth,s.colorHeight,motion.width,motion.height)||
           !ufr_fg_readable_dynamic_input(motion,90,motion.width,motion.height)||
           !ufr_fg_readable_dynamic_input(depth,260,motion.width,motion.height))return;
    }
    auto frame=GetFrame(cb,&frameKey);if(frame&&frame->frozen)return;
    if(!frame){frame=std::make_shared<Frame>();SetFrame(cb,&frameKey,frame);}
    // Stage the newly opened pass without wiping an earlier matched scene pass
    // on the same command buffer (3D dialogue cutscenes append an unmatched
    // motion+depth pass before the final Spatial composite).
    frame->pendingMotion=m.texture;frame->pendingDepth=z.texture;
    frame->pendingMatched=false;frame->basic=nil;frame->global=nil;
}
static UFRFG_AVAILABLE void BindBytes(id encoder,const void* bytes,size_t length,unsigned index) {
    auto frame=GetFrame(encoder,&encoderKey);if(!frame||frame->frozen||frame->pendingMatched||!bytes||(uintptr_t(bytes)&3)||index>1)return;
    if(index==0&&length>=1312)frame->basic=[NSData dataWithBytes:bytes length:1312];
    else if(index==1&&length>=432){
        const uint32_t width=static_cast<uint32_t>(frame->pendingMotion.width),height=static_cast<uint32_t>(frame->pendingMotion.height);
        State& s=Shared();std::lock_guard<std::mutex> lock(s.mutex);uint32_t number=0;
        if(!ufr_fg_shader_scene_frame(bytes,length,&number,width,height,s.colorWidth,s.colorHeight))return;
        frame->global=[NSData dataWithBytes:bytes length:432];
    }
    if(!frame->basic||!frame->global)return;
    State& s=Shared();std::lock_guard<std::mutex> lock(s.mutex);unsigned matches=0;Source selected;
    const uint32_t fieldWidth=static_cast<uint32_t>(frame->pendingMotion.width),fieldHeight=static_cast<uint32_t>(frame->pendingMotion.height);
    uint32_t frameNumber=0;
    if(!collecting.load(std::memory_order_acquire)||
       !ufr_fg_shader_scene_frame(frame->global.bytes,frame->global.length,&frameNumber,fieldWidth,fieldHeight,s.colorWidth,s.colorHeight))return;
    for(const auto& source:s.inputs) {
        if(!source.valid||Now()-source.time>.25||source.fieldWidth!=fieldWidth||source.fieldHeight!=fieldHeight)continue;
        if(source.frame==frameNumber&&ufr_fg_camera_matches((const float*)frame->basic.bytes,frame->basic.length,
            source.view,sizeof(source.view))){++matches;selected=source;}
    }
    if(matches==1){
        frame->motion=frame->pendingMotion;frame->depth=frame->pendingDepth;
        frame->source=selected;frame->matched=true;frame->pendingMatched=true;++s.matches;
    }
}
static void GPUComplete(id object,id buffer);
static void UIReady(id object);
static void CompositedFinalEnded(id<MTLCommandBuffer> cb,bool ended);
static UFRFG_AVAILABLE void SourceGPUComplete(std::shared_ptr<Frame> frame,id<MTLCommandBuffer> buffer,
    NSString* uiFailure,AlphaFailure failureClass,NSDictionary* report);
static bool IsAlphaAdmissionFailure(AlphaFailure failureClass) {
    return failureClass==AlphaFailure::Descriptor||failureClass==AlphaFailure::Validation||
        failureClass==AlphaFailure::GpuResult;
}
static UFRFG_AVAILABLE bool HandleProductAlphaRejectionLocked(State& s,NSString* reason,AlphaFailure failureClass) {
    if(!s.productMode||s.productComposited||!reason||!IsAlphaAdmissionFailure(failureClass)||
       (s.phase!=Phase::Scan&&s.phase!=Phase::Active))return false;
    if(FG::RuntimeConfig::uiMode()==FG::RuntimeConfig::UIMode::Auto){
        s.productUIFallbackReason=[reason copy];
    } else {
        if(s.productRescanCount>=1||!FG::ShouldRearmProductScan(reason.UTF8String))return false;
        ++s.productRescanCount;s.productRescanRequested=true;
    }
    ++s.productTransientUIRejects;
    RearmProductLocked(s,reason);
    return true;
}
static NSString* EvidenceSource() {return @R"MSL(
#include <metal_stdlib>
using namespace metal;
kernel void ufr_fg_evidence_v1(texture2d<float,access::read> generated [[texture(0)]],
    texture2d<float,access::read> reference [[texture(1)]],
    texture2d<float,access::read> pureUI [[texture(2)]],
    device uchar4 *out [[buffer(0)]],uint2 p [[thread_position_in_grid]]) {
    if(p.x>=504||p.y>=315)return;
    uint2 size=uint2(reference.get_width(),reference.get_height());
    uint2 finalPixel=(p*2+1)*size/uint2(1008,630),rawPixel=uint2(finalPixel.x,size.y-1-finalPixel.y);
    uint i=(p.y*504+p.x)*3;
    out[i]=uchar4(round(clamp(generated.read(rawPixel),0.0f,1.0f)*255.0f));
    out[i+1]=uchar4(round(clamp(reference.read(finalPixel),0.0f,1.0f)*255.0f));
    out[i+2]=uchar4(round(clamp(pureUI.read(finalPixel),0.0f,1.0f)*255.0f));
})MSL";}
static UFRFG_AVAILABLE bool PrepareEvidence(State& s,NSError** error) {
    if(!s.capture)return true;
    UFRProbeScope internal;
    id<MTLLibrary> library=[s.device newLibraryWithSource:EvidenceSource() options:nil error:error];
    id<MTLFunction> function=library?[library newFunctionWithName:@"ufr_fg_evidence_v1"]:nil;
    s.evidencePipeline=function?[s.device newComputePipelineStateWithFunction:function error:error]:nil;
    s.evidenceBuffer=[s.device newBufferWithLength:504*315*3*4 options:MTLResourceStorageModeShared];
    return s.evidencePipeline&&s.evidenceBuffer&&s.evidenceBuffer.allocatedSize<=2*1024*1024;
}
static UFRFG_AVAILABLE void NoteProductHistoryResetLocked(State& s,bool unexpected) {
    if(!s.productMode)return;
    ++s.productHistoryEpisode;s.productInWarmup=true;
    if(unexpected)++s.productHistoryDiscontinuities;
    else s.productHistoryDiscontinuities=0;
}
static UFRFG_AVAILABLE void NoteProductProjectionValidityLocked(State& s,bool valid) {
    if(!s.productMode)return;
    if(valid&&s.productPreviousProjectionInvalid)s.productHistoryDiscontinuities=0;
    s.productPreviousProjectionInvalid=!valid;
}
static UFRFG_AVAILABLE void BeforeFinal(id<MTLCommandBuffer> cb,MTLRenderPassDescriptor* d) {
    State& s=Shared();std::unique_lock<std::mutex> lock(s.mutex);
    if((s.phase!=Phase::Active&&s.phase!=Phase::Scan)||!CheckProductDrawableLocked(s))return;
    id<MTLTexture> target=d.colorAttachments[0].texture;
    const bool finalSized=target&&target.width==s.colorWidth&&target.height==s.colorHeight&&
        target.pixelFormat==MTLPixelFormatBGRA8Unorm;
    auto frame=GetFrame(cb,&frameKey);
    if(!frame){if(finalSized)++s.beforeFinalNoFrame;return;}
    if(frame->frozen)return;
    if(!frame->matched){if(finalSized)++s.beforeFinalUnmatched;return;}
    if(!finalSized)return;
    id spatial=objc_getAssociatedObject(cb,s.spatialKey);bool selected=false,encoded=false;
    uintptr_t pending=0;unsigned open=UINT32_MAX;
    if(!Alpha::Field(spatial,"selected",&selected,sizeof(selected))||!selected||
       !Alpha::Field(spatial,"encoded",&encoded,sizeof(encoded))||!encoded){
        ++s.beforeFinalNoSpatial;
        return;
    }
    bool finalClosed=false,applied=false;
    const bool allowOffscreenComposite=s.productMode&&
        (s.productComposited||FG::RuntimeConfig::uiMode()==FG::RuntimeConfig::UIMode::Auto);
    const bool offscreenSpatialDone=allowOffscreenComposite&&
        Alpha::Field(spatial,"finalClosed",&finalClosed,sizeof(finalClosed))&&finalClosed&&
        Alpha::Field(spatial,"applied",&applied,sizeof(applied))&&applied;
    if((!Alpha::Field(spatial,"pendingDescriptor",&pending,sizeof(pending))||pending!=(uintptr_t)(__bridge void*)d)&&
       !offscreenSpatialDone){
        ++s.beforeFinalPendingMismatch;
        return;
    }
    if(!Alpha::Field(spatial,"openEncoders",&open,sizeof(open))||open){
        ++s.beforeFinalOpenEncoders;
        return;
    }
    if(offscreenSpatialDone&&!s.productComposited){
        s.productUIFallbackReason=@"offscreen-spatial-composite";
        if(s.phase==Phase::Active){
            RearmProductLocked(s,@"offscreen-spatial-composite");
            return;
        }
        s.productComposited=true;
    }
    ++s.beforeFinalPassed;
    frame->matchedFinalTexture=(uintptr_t)(__bridge void*)target;
    // A render path only owns the field dimensions after the exact camera
    // bind and the matching Spatial final pass agree on its provenance.
    if(!SetFieldDimensionsLocked(s,frame->source.fieldWidth,frame->source.fieldHeight)){
        if(s.productMode){
            s.inputShapeRejection=@{@"reason":@"render-field-size-changed",
                @"fieldSize":@[@(frame->source.fieldWidth),@(frame->source.fieldHeight)],
                @"finalSize":@[@(s.colorWidth),@(s.colorHeight)]};
            RearmProductLocked(s,@"render-field-size-changed");
        }
        return;
    }
    if(s.phase!=Phase::Active)return;
    if(s.productMode&&s.lastFinishedOrdinal!=s.lastFrozenOrdinal)return;
    if(s.scheduler||s.completionPresenter||s.offscreenPresenter) {
        NSDictionary* status=PresentationStatus(s);
        if(![status[@"active"] boolValue]){StopLocked(s,[@"presentation:" stringByAppendingString:status[@"terminalReason"]?:@"stopped"]);return;}
    }
    if(!s.productMode&&(s.selected>=s.limit||Now()>s.deadline)){StopLocked(s,nil);return;}
    ++s.fiAttempted;
    if(s.productMode&&s.overloadGuard.cooldownActive()){
        const double now=Now();
        if(!s.overloadGuard.readyToResume(now,AnyUISlotBusy(s.busy),s.productFIPending)){
            ++s.fiOverloadPausedFrames;
            return;
        }
        s.stream->reset();
        s.overloadGuard.completeResume();
        s.pendingUISlotSkip=false;
        ULog("[GAME-FG] overload cooldown drained; resuming clean FI history at ordinal=%u",frame->source.frame);
    }
    const bool composited=s.productMode&&s.productComposited;
    const unsigned slotCount=UISlotCapacity(composited,s.templates.count);
    unsigned slot=0;while(slot<slotCount&&s.busy[slot])++slot;
    if(slot>=slotCount){
        ++s.uiSlotSkips;++s.consecutiveUISlotSkips;
        s.maximumConsecutiveUISlotSkips=std::max(s.maximumConsecutiveUISlotSkips,s.consecutiveUISlotSkips);
        if(!s.pendingUISlotSkip)s.firstUISlotSkipOrdinal=frame->source.frame;
        s.pendingUISlotSkip=true;s.lastUISlotSkipOrdinal=frame->source.frame;
        s.lastUISlotSkip=@{@"reason":@"all-ui-slots-still-in-flight",@"previousFrozenOrdinal":@(s.lastFrozenOrdinal),
            @"previousFinishedOrdinal":@(s.lastFinishedOrdinal),@"currentOrdinal":@(frame->source.frame),
            @"consecutiveSkips":@(s.consecutiveUISlotSkips),@"firstSkippedOrdinal":@(s.firstUISlotSkipOrdinal)};
        if(s.productMode&&s.overloadGuard.noteResourceReset(Now())){
            ULog("[GAME-FG] overload cooldown entered (%.1fs) after %u resource skips/resets without candidate; pausing FI",
                 FG::OverloadGuard::kCooldownSeconds,s.overloadGuard.consecutiveResetsWithoutCandidate);
        }
        return;
    }
    s.consecutiveUISlotSkips=0;
    __unsafe_unretained id<MTLTexture> color=nil;if(!Alpha::Field(spatial,"output",&color,sizeof(color)))return;
    id<MTLTexture> final=d.colorAttachments[0].texture;
    if(composited&&(!FI::Detail::ExactCompositedFinalSource(final,cb.device,s.colorWidth,s.colorHeight)||
       final==color||final.pixelFormat!=MTLPixelFormatBGRA8Unorm||
       d.colorAttachments[0].storeAction!=MTLStoreActionStore||d.colorAttachments[0].level||
       d.colorAttachments[0].slice||d.colorAttachments[0].depthPlane||d.colorAttachments[0].resolveTexture)){
        StopLocked(s,@"composited-final-input-shape-invalid");return;
    }
    FI::CameraSnapshot camera;memcpy(&camera.worldToView,frame->source.view,64);memcpy(&camera.viewToClip,(const char*)frame->source.view+192,64);
#if defined(UFR_CPP_TEMPORAL_GRAFT_API)
    // C++ OnePassDeferred Temporal (AA=2) puts sub-pixel Halton jitter in columns[2].x/.y,
    // whereas UFRCPPTemporalGraft outputs unjittered native-resolution SDR. Clear the tiny
    // Halton offset so SameProjection stays continuous and FI matches the unjittered color.
    if(UFRCPPTemporalGraft::Active())UFRCPPTemporalGraft::ClearSubpixelProjectionJitter(camera.viewToClip);
#endif
    // The GPU projection uses the integer field target and can animate its
    // FOV between managed camera samples.
    const float fieldAspect=float(frame->source.fieldWidth)/float(frame->source.fieldHeight);
    float liveNear=NAN,liveFar=NAN;
    const bool validPlanes=FI::Existing::LiveGPUReversedZPlanes(camera.viewToClip,s.farPlane,&liveNear,&liveFar);
    camera.nearPlane=liveNear;camera.farPlane=liveFar;camera.aspectRatio=fieldAspect;
    camera.jitterPixelsX=0;camera.jitterPixelsY=0;camera.depthReversed=true;camera.continuityID=s.cameraID^frame->source.path;
    if(!camera.continuityID)camera.continuityID=s.cameraID;
    if(frame->source.reset&&s.selected&&!s.productMode) {
        s.projectionGateRejection=@{@"reason":@"source-reset-after-selection",@"sourceOrdinal":@(frame->source.frame),
            @"sourcePath":@(frame->source.path),@"selected":@(s.selected),@"fieldInputSize":@[@(frame->source.fieldWidth),@(frame->source.fieldHeight)]};
        StopLocked(s,@"camera-cut-or-GPU-projection-changed");return;
    }
    camera.fieldOfViewDegrees=FI::Existing::LiveGPUVerticalFOV(camera.viewToClip,fieldAspect);
    const bool validProjection=validPlanes&&std::isfinite(camera.fieldOfViewDegrees)&&
        FI::Existing::SaneMatrix(camera.viewToClip)&&FI::Existing::ProjectionMatchesCamera(camera);
    NoteProductProjectionValidityLocked(s,validProjection);
    if(!validProjection) {
        // JSON cannot represent non-finite components from a rejected matrix.
        const auto number=[](float value)->id{return std::isfinite(value)?@(value):(id)[NSNull null];};
        const auto& projection=camera.viewToClip;
        s.projectionGateRejection=@{@"reason":@"invalid-gpu-perspective",@"sourceOrdinal":@(frame->source.frame),
            @"sourcePath":@(frame->source.path),@"fieldInputSize":@[@(frame->source.fieldWidth),@(frame->source.fieldHeight)],
            @"cpuFOVDegrees":@(s.fov),@"cpuAspect":@(s.aspect),@"gpuFieldAspect":@(fieldAspect),
            @"actualX":number(projection.columns[0].x),@"actualY":number(projection.columns[1].y),
            @"perspectiveW":number(projection.columns[2].w),@"reverseZNearTerm":number(projection.columns[3].z),
            @"depthScale":number(projection.columns[2].z),@"depthProduct":number(projection.columns[3].z),
            @"cpuNearPlane":number(s.nearPlane),@"cpuFarPlane":number(s.farPlane),
            @"liveNearPlane":number(liveNear),@"liveFarPlane":number(liveFar),
            @"gpuFOVDegrees":number(camera.fieldOfViewDegrees)};
        ++s.rejected;
        if(!s.productMode){StopLocked(s,@"camera-cut-or-GPU-projection-changed");return;}
        s.stream->reset();++s.historyResetCount;
        NoteProductHistoryResetLocked(s,true);
        return;
    }
    NSError* error=nil;bool okay=false;
    if(s.productMode&&!frame->fiReady)frame->fiReady=std::make_shared<std::atomic<bool>>(false);
    const double sourceGap=frame->source.time-s.lastFrozenTime;
    bool resetThisFrame=false;
    // A skipped source advances only the native ordinal. Break FI history
    // only after the preceding selected source has fully finished, then seed a
    // new pair instead of pairing across the skipped ordinal.
    if(s.pendingUISlotSkip && s.lastFrozenOrdinal && s.lastFinishedOrdinal==s.lastFrozenOrdinal &&
       s.lastFrozenOrdinal<UINT64_MAX && frame->source.frame>s.lastFrozenOrdinal+1 &&
       frame->source.path==s.lastFrozenPath && !frame->source.reset &&
       FI::Existing::SaneCamera(camera,s.colorWidth,s.colorHeight) && FI::Detail::SameProjection(s.lastFrozenCamera,camera)) {
        const uint64_t skipped=frame->source.frame-s.lastFrozenOrdinal-1;
        s.stream->reset();++s.historyResetCount;++s.historyResetsByUISkip;
        NoteProductHistoryResetLocked(s,false);
        s.lastHistoryReset=@{@"reason":@"ui-slot-skip",@"previousOrdinal":@(s.lastFrozenOrdinal),
            @"previousFinishedOrdinal":@(s.lastFinishedOrdinal),@"currentOrdinal":@(frame->source.frame),
            @"skippedSourceCount":@(skipped),@"path":@(frame->source.path)};
        s.pendingUISlotSkip=false;resetThisFrame=true;
    }
    // A completed source can hitch without a camera cut. Reseed rather than
    // pairing across that gap; keep the stream's original budget and deadline.
    // Never reset over an unfinished UI/finish ticket or another discontinuity.
    if(!resetThisFrame && s.lastFrozenOrdinal && s.lastFinishedOrdinal==s.lastFrozenOrdinal &&
       s.lastFrozenOrdinal<UINT64_MAX && frame->source.frame==s.lastFrozenOrdinal+1 &&
       frame->source.path==s.lastFrozenPath && !frame->source.reset &&
       FI::Existing::SaneCamera(camera,s.colorWidth,s.colorHeight) && FI::Detail::SameProjection(s.lastFrozenCamera,camera) &&
       std::isfinite(s.lastFrozenTime) && s.lastFrozenTime>0 &&
       std::isfinite(frame->source.time) && frame->source.time>0 &&
       std::isfinite(sourceGap) && sourceGap>(s.productMode?.1:.05)) {
        s.stream->reset();
        ++s.historyResetCount;++s.historyResetsByTimeGap;
        NoteProductHistoryResetLocked(s,false);
        s.pendingUISlotSkip=false;
        s.maximumResetSourceGapSeconds=std::max(s.maximumResetSourceGapSeconds,sourceGap);
        s.lastHistoryReset=@{@"reason":@"source-time-gap",@"previousOrdinal":@(s.lastFrozenOrdinal),
            @"previousFinishedOrdinal":@(s.lastFinishedOrdinal),@"previousTime":@(s.lastFrozenTime),
            @"currentOrdinal":@(frame->source.frame),@"currentTime":@(frame->source.time),
            @"deltaTimeSeconds":@(sourceGap),@"path":@(frame->source.path)};
        resetThisFrame=true;
    }
#if defined(UFR_GAME_FG_BRIDGE_API)
    if(s.productMode&&!resetThisFrame&&s.lastFrozenOrdinal&&s.lastFinishedOrdinal==s.lastFrozenOrdinal&&
       s.lastFrozenOrdinal<UINT64_MAX) {
        const bool ordinalRegression=frame->source.frame<=s.lastFrozenOrdinal;
        const bool pathBreak=frame->source.path!=s.lastFrozenPath||frame->source.reset;
        const bool projectionBreak=!FI::Existing::SaneCamera(camera,s.colorWidth,s.colorHeight)||!FI::Detail::SameProjection(s.lastFrozenCamera,camera);
        const bool longGap=std::isfinite(sourceGap)&&sourceGap>.1;
        if(ordinalRegression||pathBreak||projectionBreak||longGap) {
            s.stream->reset();resetThisFrame=true;++s.historyResetCount;
            if(pathBreak||projectionBreak||ordinalRegression)++s.historyResetsBySceneCut;
            else ++s.historyResetsByTimeGap;
            NoteProductHistoryResetLocked(s,ordinalRegression&&!pathBreak);
            s.lastHistoryReset=@{@"reason":pathBreak?@"scene-cut":(ordinalRegression?@"source-ordinal-regression":
                (projectionBreak?@"projection-change":@"source-time-gap")),@"previousOrdinal":@(s.lastFrozenOrdinal),
                @"currentOrdinal":@(frame->source.frame),@"previousTime":@(s.lastFrozenTime),@"currentTime":@(frame->source.time),
                @"deltaTimeSeconds":@(sourceGap),@"path":@(frame->source.path)};
        }
    }
#endif
#if defined(UFR_CPP_TEMPORAL_GRAFT_API)
    if(s.productMode && s.linkedTemporalScalerActive &&
       (!UFRCPPTemporalGraft::Active() || UFRCPPTemporalGraft::ScalerGeneration()!=s.linkedTemporalScalerGen)) {
        RearmProductLocked(s,@"temporal-scaler-changed");
        return;
    }
    std::shared_ptr<void> colorLease,motionLease;
    id<MTLTexture> preDecodedMotion=nil;
    UFRCPPTemporalGraft::TryLeaseForFG(cb,color,&colorLease,&preDecodedMotion,&motionLease);
    const bool leasedColor=static_cast<bool>(colorLease);
    const bool leasedMotion=(preDecodedMotion!=nil && static_cast<bool>(motionLease));
    {UFRProbeScope internal;okay=s.stream->freeze(cb,color,frame->depth,frame->motion,camera,frame->source.frame,frame->source.time,&frame->ticket,&error,std::move(colorLease),preDecodedMotion,std::move(motionLease));}
    if(okay){if(leasedColor)++s.zeroCopyColorFrames;if(leasedMotion)++s.sharedMotionFrames;}
#else
    {UFRProbeScope internal;okay=s.stream->freeze(cb,color,frame->depth,frame->motion,camera,frame->source.frame,frame->source.time,&frame->ticket,&error);}
#endif
    if(!okay){
        double projectionDifference=0;
        for(unsigned c=0;c<4;++c)for(unsigned r=0;r<4;++r)
            projectionDifference=std::max(projectionDifference,double(std::abs(camera.viewToClip.columns[c][r]-s.lastFrozenCamera.viewToClip.columns[c][r])));
        s.freezeRejection=@{@"attemptedOrdinal":@(frame->source.frame),@"attemptedTime":@(frame->source.time),
            @"attemptedPath":@(frame->source.path),@"attemptedCamera":FI::Existing::CameraInfo(camera),
            @"previousOrdinal":@(s.lastFrozenOrdinal),@"previousTime":@(s.lastFrozenTime),
            @"previousPath":@(s.lastFrozenPath),@"previousCamera":s.lastFrozenOrdinal?FI::Existing::CameraInfo(s.lastFrozenCamera):(id)[NSNull null],
            @"ordinalConsecutive":@(s.lastFrozenOrdinal&&frame->source.frame==s.lastFrozenOrdinal+1),
            @"deltaTimeSeconds":@(frame->source.time-s.lastFrozenTime),
            @"sameProjection":@(s.lastFrozenOrdinal&&FI::Detail::SameProjection(s.lastFrozenCamera,camera)),
            @"maximumProjectionDifference":@(projectionDifference),@"sourceReset":@(frame->source.reset),
            @"errorDomain":error.domain?:@"",@"errorCode":@(error.code)};
        ++s.rejected;StopLocked(s,[@"freeze:" stringByAppendingString:error.localizedDescription?:@"unknown"]);return;
    }
    s.lastFrozenCamera=camera;s.lastFrozenOrdinal=frame->source.frame;s.lastFrozenTime=frame->source.time;s.lastFrozenPath=frame->source.path;
    frame->slot=slot;frame->frozen=true;frame->historyEpisode=s.productHistoryEpisode;s.busy[slot]=true;++s.selected;
    if(composited){
        frame->finalBackbuffer=final;
        auto completion=std::make_shared<UFRCompletionPresentV1::Detail::ProducerBlockToken>();
        completion->abandon=[frame]{
            dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY,0),^{
                SourceGPUComplete(frame,nil,@"composited-source-command-buffer-abandoned",AlphaFailure::GpuExecution,nil);
            });
        };
        [cb addCompletedHandler:^(id<MTLCommandBuffer> completed) {
            if(!completed||(completed.status!=MTLCommandBufferStatusCompleted&&completed.status!=MTLCommandBufferStatusError))return;
            if(completion->terminal.exchange(true,std::memory_order_acq_rel))return;
            completion->abandon={};
            SourceGPUComplete(frame,completed,nil,AlphaFailure::None,nil);
        }];
        if(!Alpha::ObserveFinalEnd(cb,d,^(id<MTLCommandBuffer> finished,BOOL ended) {
            CompositedFinalEnded(finished,ended);
        }))StopLocked(s,@"composited-final-end-registration-failed");
        return;
    }
    const bool fullUIChecks=FG::ProductUIAdmissionNeedsFullGPUChecks(s.productMode,s.productUIReady,s.checks);
    auto* alpha=Alpha::FrameFromTemplate((UFRUIAlphaFrameV1*)s.templates[slot],s.tag,s.owner,Alpha::Now()+s.seconds,fullUIChecks);
    alpha->uiReady=UIReady;alpha->gpuDone=GPUComplete;alpha->liveContext=frame;
    Alpha::RegisterCompletion(alpha,cb);
    lock.unlock();
    if(!Alpha::ActivateStreamFrame(alpha)) {
        lock.lock();
        Alpha::Fail(alpha,@"alpha-frame-activation-conflict",AlphaFailure::Lifecycle);
        alpha->ended=true;++s.rejected;StopLocked(s,@"alpha-frame-activation-conflict");
    }
}
static void UIReady(id object) {
    if(@available(macOS 27.0,macCatalyst 27.0,*)) {
        auto* alpha=(UFRUIAlphaFrameV1*)object;auto frame=std::static_pointer_cast<Frame>(alpha->liveContext);if(!frame)return;
        State& s=Shared();std::lock_guard<std::mutex> lock(s.mutex);
        if(s.phase!=Phase::Active)return;
        if(alpha->failure) {
            // Wait for source completion so a hard GPU error on the same
            // product frame takes priority over an alpha rejection.
            if(s.productMode)collecting.store(false,std::memory_order_release);
            else StopLocked(s,alpha->failure);
            return;
        }
        frame->uiNeedsGPUValidation=s.productMode&&alpha->checkGPU;
        NSError* error=nil;bool okay=false;
        {UFRProbeScope internal;okay=s.productMode?s.stream->finishProduct(alpha->commandBuffer,frame->ticket,alpha->ui,true,&frame->result,&error):
            s.stream->finish(alpha->commandBuffer,frame->ticket,alpha->ui,true,&frame->result,&error);}
        if(!okay){++s.rejected;StopLocked(s,[@"finish:" stringByAppendingString:error.localizedDescription?:@"unknown"]);}
        if(okay){
            s.lastFinishedOrdinal=frame->source.frame;
            if(frame->result->kind==FI::FrameKind::Seed)++s.fiSeedEncoded;
            else if(frame->result->kind==FI::FrameKind::Warmup){++s.fiWarmupEncoded;if(s.productMode)++s.productWarmups;}
            else if(frame->result->kind==FI::FrameKind::Candidate)++s.fiCandidateEncoded;
        }
        if(okay&&s.capture&&!s.captured&&frame->result->kind==FI::FrameKind::Candidate) {
            UFRProbeScope internal;
            id<MTLComputeCommandEncoder> encoder=[alpha->commandBuffer computeCommandEncoder];
            if(!encoder){StopLocked(s,@"evidence-encoder-unavailable");return;}
            encoder.label=@"UFR bounded generated/current/pure-UI readback";
            [encoder setComputePipelineState:s.evidencePipeline];
            [encoder setTexture:frame->result->output->texture() atIndex:0];
            [encoder setTexture:alpha->snapshot atIndex:1];[encoder setTexture:alpha->ui atIndex:2];
            [encoder setBuffer:s.evidenceBuffer offset:0 atIndex:0];
            [encoder dispatchThreads:MTLSizeMake(504,315,1) threadsPerThreadgroup:MTLSizeMake(8,8,1)];
            [encoder endEncoding];frame->evidence=s.evidenceBuffer;s.captured=true;
        }
    }
}
static void CompositedFinalEnded(id<MTLCommandBuffer> cb,bool ended) {
    if(@available(macOS 27.0,macCatalyst 27.0,*)){
        auto frame=GetFrame(cb,&frameKey);if(!frame)return;
        State& s=Shared();std::lock_guard<std::mutex> lock(s.mutex);
        id<MTLTexture> final=frame->finalBackbuffer;frame->finalBackbuffer=nil;
        if(s.phase!=Phase::Active||!final)return;
        id spatial=objc_getAssociatedObject(cb,s.spatialKey);
        bool closed=false,applied=false;unsigned open=UINT32_MAX;
        const bool haveClosed=Alpha::Field(spatial,"finalClosed",&closed,sizeof(closed));
        const bool haveApplied=Alpha::Field(spatial,"applied",&applied,sizeof(applied));
        const bool haveOpen=Alpha::Field(spatial,"openEncoders",&open,sizeof(open));
        if(!ended||!haveClosed||!closed||!haveApplied||!haveOpen||open){
            ULog("[GAME-FG] composited-final-close-boundary-unproven ended=%d closed=%d applied=%d open=%u",
                 ended?1:0,closed?1:0,applied?1:0,open);
            StopLocked(s,@"composited-final-close-boundary-unproven");return;
        }
        if(!applied) {
            if(s.productMode) {
                ULog("[GAME-FG] composited-final-unapplied-transition ended=%d closed=%d open=%u; transient rearm",
                     ended?1:0,closed?1:0,open);
                RearmProductLocked(s,@"composited-final-unapplied-transition");
                return;
            }
            ULog("[GAME-FG] composited-final-close-boundary-unproven ended=%d closed=%d applied=%d open=%u",
                 ended?1:0,closed?1:0,applied?1:0,open);
            StopLocked(s,@"composited-final-close-boundary-unproven");return;
        }
        NSError* error=nil;UFRProbeScope internal;
        if(!s.stream->finishProduct(cb,frame->ticket,final,true,true,&frame->result,&error)){
            ++s.rejected;StopLocked(s,[@"finish:" stringByAppendingString:error.localizedDescription?:@"composited"]);return;
        }
        s.lastFinishedOrdinal=frame->source.frame;
        if(frame->result->kind==FI::FrameKind::Seed)++s.fiSeedEncoded;
        else if(frame->result->kind==FI::FrameKind::Warmup){++s.fiWarmupEncoded;++s.productWarmups;}
        else if(frame->result->kind==FI::FrameKind::Candidate)++s.fiCandidateEncoded;
    }
}
static void GPUComplete(id object,id buffer) {
    if(@available(macOS 27.0,macCatalyst 27.0,*)) {
        auto* alpha=(UFRUIAlphaFrameV1*)object;auto frame=std::static_pointer_cast<Frame>(alpha->liveContext);if(!frame)return;
        SourceGPUComplete(frame,buffer,alpha->failure,alpha->failureClass,alpha->report);
        alpha->liveContext.reset();
    }
}
static UFRFG_AVAILABLE void SourceGPUComplete(std::shared_ptr<Frame> frame,id<MTLCommandBuffer> buffer,
    NSString* uiFailure,AlphaFailure failureClass,NSDictionary* report) {
        State& s=Shared();std::lock_guard<std::mutex> lock(s.mutex);++s.completed;s.busy[frame->slot]=false;
        const bool hardGPUError=buffer&&(buffer.status!=MTLCommandBufferStatusCompleted||buffer.error);
        if(s.productMode&&buffer) {
            id<MTLCommandBuffer> sourceCB=buffer;const double end=sourceCB.GPUEndTime;
            if(!hardGPUError&&std::isfinite(end)&&end>0){
                s.productNativeGPUEnds.push_back(end);
                s.productLastSourceCompletedAt=Now();
                if(frame->result&&frame->result->kind==FI::FrameKind::Candidate&&!frame->uiNeedsGPUValidation){
                    ++s.productCandidateSourceCount;
                    if(frame->historyEpisode==s.productHistoryEpisode)s.productInWarmup=false;
                }
            }
        }
        NSMutableDictionary* row=[@{@"ordinal":@(frame->source.frame),@"sourceTime":@(frame->source.time),@"slot":@(frame->slot),
            @"uiFailure":uiFailure?:(id)[NSNull null],@"gpuStatus":buffer?@(buffer.status):@0,
            @"gpuChecks":report[@"gpuChecks"]?:@"NOT_SAMPLED",@"counters":report[@"counters"]?:@[],
            @"boundary":s.productComposited?@"exact GlobalConstants and BasicTransform; postfinal composited color":
                @"exact GlobalConstants frame plus 15 BasicTransform matrices; prefinal owned fields, postfinal pure UI"} mutableCopy];
        if(buffer) {
            id<MTLCommandBuffer> cb=buffer;
            row[@"gpuError"]=cb.error.localizedDescription?:(id)[NSNull null];
            const double begin=cb.GPUStartTime,end=cb.GPUEndTime;
            if(std::isfinite(begin)&&std::isfinite(end)&&begin>0&&end>begin) {
                row[@"gpuStartTime"]=@(begin);row[@"gpuEndTime"]=@(end);row[@"gpuDurationMs"]=@((end-begin)*1000);
                if(cb.status==MTLCommandBufferStatusCompleted&&!cb.error)++s.sourceGPUTimed;
            }
            if(s.productMode&&hardGPUError)
                StopLocked(s,@"product-game-gpu-error");
        }
        if(frame->ticket)row[@"input"]=frame->ticket->metadata?:@{};
        if(frame->result)row[@"result"]=frame->result->metadata?:@{};
        if(frame->evidence&&buffer&&[(id<MTLCommandBuffer>)buffer status]==MTLCommandBufferStatusCompleted&&!
           [(id<MTLCommandBuffer>)buffer error]) {
            NSString* path=[NSTemporaryDirectory() stringByAppendingPathComponent:[NSString stringWithFormat:
                @"ufr-game-fg-%@-%d-output-%u.bin",s.tag,getpid(),frame->source.frame]];
            NSData* bytes=[NSData dataWithBytes:frame->evidence.contents length:504*315*3*4];
            if([bytes writeToFile:path options:NSDataWritingAtomic error:nullptr]) {
                s.evidencePath=path;row[@"readback"]=@{@"path":path,@"width":@504,@"height":@315,
                    @"layout":@"interleaved RGBA8 generated, current final RGB, pure premultiplied UI; final display orientation",
                    @"samplePixel":@"center of each proportional sample cell",@"bytes":@(bytes.length),@"fullResolutionQualityVerified":@NO};
            }else StopLocked(s,@"evidence-file-write-failed");
        }
        if(s.observations.count<64)[s.observations addObject:row];
        if(uiFailure) {
            NSArray* counters=report[@"counters"];
            NSString* samplePath=report[@"sampleGridPath"];
            ULog("[GAME-FG] alpha admission failed pid=%d ordinal=%u reason=%s counters=%s sample=%s",
                getpid(),frame->source.frame,uiFailure.UTF8String?:"unknown",
                counters.description.UTF8String?:"[]",samplePath.UTF8String?:"none");
            if(s.phase==Phase::Active&&!hardGPUError&&!HandleProductAlphaRejectionLocked(s,uiFailure,failureClass))
                StopLocked(s,failureClass==AlphaFailure::GpuExecution?[@"alpha-gpu:" stringByAppendingString:uiFailure]:uiFailure);
        } else if(s.phase==Phase::Active&&s.productMode&&s.productComposited&&!frame->result&&!hardGPUError) {
            StopLocked(s,@"composited-final-end-not-observed");
        } else if(s.phase==Phase::Active&&s.productMode&&frame->result&&!hardGPUError) {
            s.productUIReady=true;s.productOrientationRejects=0;s.productTransientUIRejects=0;
            if(s.productStableSourceFrames<180)++s.productStableSourceFrames;
        }
        if(!s.productMode&&s.completed>=s.limit)StopLocked(s,nil);
        // A pooled Metal CB or encoder may retain its associated Frame after
        // completion. Presentation owns a separate lease through its final
        // same-CB generated copy, independently of displayed-pair metadata;
        // the bridge must release its completed output independently of CB life.
        const bool retainResultForProductCommit=s.productMode&&frame->result&&
            frame->result->kind!=FI::FrameKind::Seed&&!frame->fiCommitAttempted;
        if(!retainResultForProductCommit)frame->result.reset();
        frame->ticket.reset();frame->evidence=nil;
        frame->basic=nil;frame->global=nil;frame->motion=nil;frame->depth=nil;
        frame->pendingMotion=nil;frame->pendingDepth=nil;
        frame->finalBackbuffer=nil;
}
static UFRFG_AVAILABLE void PrepareProductFITimingLocked(State& s,Frame& frame,bool candidate) {
    if(frame.fiTiming)return;
    frame.fiTiming=std::make_shared<UFROffscreenPresentV1::FITiming>();
    if(!candidate||!s.productFIEventAvailable)return;
    UFRProbeScope internal;
    // Each candidate owns its event. A later FI signal must be unable to
    // satisfy the wait of a failed older candidate.
    id<MTLSharedEvent> event=[s.device newSharedEvent];
    id<MTLBuffer> validity=[s.device newBufferWithLength:sizeof(uint32_t) options:MTLResourceStorageModeShared];
    if(!event||!validity||!validity.contents)return;
    *static_cast<uint32_t*>(validity.contents)=0;
    frame.fiTiming->validity=validity;
    frame.fiTiming->event=event;
    frame.fiTiming->eventValue=1;
}
static UFRFG_AVAILABLE double PublishProductFIReadyLocked(State& s,Frame& frame) {
    if(!frame.fiReady)return 0;
    frame.fiReady->store(true,std::memory_order_release);
    const double readyHost=Now();
    {std::lock_guard<std::mutex> timingLock(frame.fiTiming->mutex);frame.fiTiming->readinessHost=readyHost;}
#if defined(UFR_PIPELINE_TIMELINE_API)
    UFRPipelineTimeline::NoteFGFIReady(frame.source.frame, readyHost);
#endif
    if(s.offscreenPresenter)s.offscreenPresenter->wake();
    return readyHost;
}
static void Commit(id object) {
    if(@available(macOS 27.0,macCatalyst 27.0,*)) {
        id<MTLCommandBuffer> gameCB=(id<MTLCommandBuffer>)object;auto frame=GetFrame(gameCB,&frameKey);if(!frame)return;
        State& s=Shared();std::lock_guard<std::mutex> lock(s.mutex);
        if(!s.productMode||s.phase!=Phase::Active||frame->fiCommitAttempted||!frame->result||
           frame->result->kind==FI::FrameKind::Seed)return;
        frame->fiCommitAttempted=true;
        if(!frame->frozen||!frame->result->independentContext||!frame->result->independentCompletion){
            StopLocked(s,@"product-fi-encode-missing-context");return;
        }
        PrepareProductFITimingLocked(s,*frame,frame->result->kind==FI::FrameKind::Candidate&&!frame->uiNeedsGPUValidation);
        NSError* error=nil;
        UFRProbeScope internal;
        id<MTLCommandBuffer> fiCB=[gameCB.commandQueue commandBuffer];
        auto timing=frame->fiTiming;
        const double fiCommitHost=Now();
        {std::lock_guard<std::mutex> timingLock(timing->mutex);timing->commitHost=fiCommitHost;}
        fiCB.label=@"UFR product FI independent CB after game CB";
        if(!fiCB||!fiCB.retainedReferences||!s.stream->encodeIndependentFI(frame->result,fiCB,&error)){
            StopLocked(s,[@"product-fi-encode:" stringByAppendingString:error.localizedDescription?:@"command-buffer-unavailable"]);
            return;
        }
        id<MTLSharedEvent> fiEvent=(id<MTLSharedEvent>)timing->event;
        uint64_t fiEventValue=timing->eventValue;
        @try {
            if(fiEvent&&fiEventValue&&!UFRGameFGEventCopy::EncodeSuccess(fiCB,timing->validity)){
                std::lock_guard<std::mutex> timingLock(timing->mutex);
                timing->event=nil;timing->eventValue=0;timing->validity=nil;
                fiEvent=nil;fiEventValue=0;
            }
            if(fiEvent&&fiEventValue)[fiCB encodeSignalEvent:fiEvent value:fiEventValue];
        }@catch(NSException* exception){
            StopLocked(s,[@"product-fi-encode-event:" stringByAppendingString:exception.name]);return;
        }
        const bool candidate=frame->result->kind==FI::FrameKind::Candidate;
        const bool lastWarmup=frame->result->kind==FI::FrameKind::Warmup&&
            [frame->result->metadata[@"fiSubmissionIndex"] unsignedIntValue]==1;
        auto completion=frame->result->independentCompletion;auto heldFrame=frame;State* state=&s;
        // The source CB can drop Frame::result before this CB completes.
        // Retain the owned texture leases through independent FI.
        __block std::shared_ptr<void> independentLease=std::move(frame->result->independentContext);
        [fiCB addCompletedHandler:^(id<MTLCommandBuffer> done) {
            if(!done||(done.status!=MTLCommandBufferStatusCompleted&&done.status!=MTLCommandBufferStatusError))return;
            const double callbackHost=Now();
            const bool okay=done.status==MTLCommandBufferStatusCompleted&&!done.error;
            std::lock_guard<std::mutex> callbackLock(state->mutex);
            completion->status=done.status;completion->error=[done.error.localizedDescription copy];
            completion->gpuStartTime=done.GPUStartTime;completion->gpuEndTime=done.GPUEndTime;completion->gpuSucceeded=okay;
            {std::lock_guard<std::mutex> timingLock(timing->mutex);
                timing->gpuStart=done.GPUStartTime;timing->gpuEnd=done.GPUEndTime;
                timing->completionCallbackHost=callbackHost;}
            completion->completed.store(true,std::memory_order_release);
            const double cpuReadyHost=okay&&!fiEvent?PublishProductFIReadyLocked(*state,*heldFrame):0;
            AddProductFITimingLocked(*state,fiCommitHost,done.GPUStartTime,done.GPUEndTime,callbackHost,cpuReadyHost);
            if(okay) {
                ++state->fiGPUCompleted;
                if(candidate)state->overloadGuard.noteCandidateCompleted();
                if(heldFrame->historyEpisode==state->productHistoryEpisode){
                    if(candidate)state->productHistoryDiscontinuities=0;
                    if(lastWarmup)state->productInWarmup=false;
                }
                const double start=completion->gpuStartTime,end=completion->gpuEndTime;
                if(std::isfinite(start)&&std::isfinite(end)&&start>0&&end>start) {
                    if(state->productFIMilliseconds.size()==240)state->productFIMilliseconds.pop_front();
                    state->productFIMilliseconds.push_back((end-start)*1000.0);
                    ++state->productFITimed;
                } else ++state->productFIMissingTime;
            } else {
                ++state->fiGPUFailed;
                timing->gpuFailed.store(true,std::memory_order_release);
                StopLocked(*state,@"product-fi-gpu-error");
                if(fiEvent&&fiEvent.signaledValue<fiEventValue){
                    // A failed FI CB may never execute its event signal. The
                    // guarded copy reads the original instead of this output.
                    *static_cast<uint32_t*>(timing->validity.contents)=0;
                    fiEvent.signaledValue=fiEventValue;
                }
            }
            independentLease.reset();
            --state->productFIPending;
        }];
        ++s.productFIPending;
#if defined(UFR_PIPELINE_TIMELINE_API)
        UFRPipelineTimeline::NoteFGFICB(frame->source.frame, fiCommitHost, fiCB);
#endif
        @try {[fiCB commit];}
        @catch(NSException* exception){
            if(fiCB.status<MTLCommandBufferStatusCommitted){
                // No independent lease was submitted and no pacer wait was
                // published, so this command buffer has nothing to drain.
                independentLease.reset();--s.productFIPending;
            }
            StopLocked(s,[@"product-fi-encode-commit:" stringByAppendingString:exception.name]);return;
        }
        if(fiEvent&&fiEventValue){
            ++s.productFIEventSignals;
            PublishProductFIReadyLocked(s,*frame);
        }
    }
}
// Public hot paths are inert unless a finite request is active.
static void Before(id cb,MTLRenderPassDescriptor* d) {
    if(!collecting.load(std::memory_order_acquire)||g_probeInternal||ufr_runtime_stopping())return;
    if(@available(macOS 27.0,macCatalyst 27.0,*)){ObservePass(cb,d);BeforeFinal(cb,d);}
}
static void EncoderBegin(id cb,id encoder,MTLRenderPassDescriptor* d) {
    if(!collecting.load(std::memory_order_acquire)||!encoder||!d)return;
    if(@available(macOS 27.0,macCatalyst 27.0,*)) {
        auto frame=GetFrame(cb,&frameKey);
        if(frame&&!frame->frozen&&d.colorAttachments[1].texture==frame->pendingMotion&&d.depthAttachment.texture==frame->pendingDepth)SetFrame(encoder,&encoderKey,frame);
    }
}
static void Bind(id encoder,id buffer,NSUInteger offset,NSUInteger index) {
    if(!collecting.load(std::memory_order_acquire)||g_probeInternal||index>1||!buffer)return;
    if(@available(macOS 27.0,macCatalyst 27.0,*)) {
        id<MTLBuffer> b=buffer;const size_t required=index?432:1312;
        if(b.storageMode==MTLStorageModeShared&&b.contents&&!(offset&3)&&offset<=b.length&&b.length-offset>=required)
            BindBytes(encoder,(const char*)b.contents+offset,required,(unsigned)index);
    }
}
static void BindArray(id encoder,const id __unsafe_unretained* buffers,const NSUInteger* offsets,NSRange range) {
    if(!collecting.load(std::memory_order_acquire)||!buffers||!offsets||range.location>=31||range.length>31||range.length>31-range.location)return;
    for(NSUInteger i=0;i<range.length&&range.location+i<=1;i++)Bind(encoder,buffers[i],offsets[i],range.location+i);
}
static void Inline(id encoder,const void* bytes,NSUInteger length,NSUInteger index) {
    if(!collecting.load(std::memory_order_acquire)||g_probeInternal||index>1||length>4096)return;
    if(@available(macOS 27.0,macCatalyst 27.0,*))BindBytes(encoder,bytes,length,(unsigned)index);
}
static double DrawableStart() {
    return !g_probeInternal&&!ufr_runtime_stopping()&&presenting.load(std::memory_order_acquire)&&
        collecting.load(std::memory_order_acquire)?Now():0;
}
static id<CAMetalDrawable> SourceDrawable(id layer) {
    if(g_probeInternal||ufr_runtime_stopping()||!Alpha::Enabled()||!presenting.load(std::memory_order_acquire))return nil;
    if(@available(macOS 27.0,macCatalyst 27.0,*)) {
        UFROffscreenPresentV1::SourceFactory source=nil;
        {State& s=Shared();std::lock_guard<std::mutex> lock(s.mutex);
            if(s.phase==Phase::Active&&(!s.productMode||layer==s.layer)&&CheckProductDrawableLocked(s))
                source=[s.offscreenSourceFactory copy];}
        // Slot backpressure belongs at nextDrawable, outside the bridge mutex.
        return source?source(layer):nil;
    }
    return nil;
}
static void Drawable(id object,double started=0) {
    if(g_probeInternal||ufr_runtime_stopping()||!Alpha::Enabled())return;
    if(@available(macOS 27.0,macCatalyst 27.0,*)) {
        const double returned=started>0?Now():0;
        id<CAMetalDrawable> drawable=object;State& s=Shared();std::lock_guard<std::mutex> lock(s.mutex);
        if(collecting.load(std::memory_order_acquire))++s.drawableDiscoveryCount;
        if(drawable){
            id<MTLTexture> texture=drawable.texture;
            CAMetalLayer* layer=drawable.layer;
            if (s.productMode) {
                if (!layer) return;
                if (!AcceptProductDrawableLayer(s.phase,s.layer!=nil,layer==s.layer)) {
                    if (s.phase==Phase::Active && s.drawableObservedAt>0 && Now()-s.drawableObservedAt>2.0)
                        StopLocked(s,@"layer-changed-or-no-drawable");
                    return;
                }
            }
            s.layer=layer;s.device=texture.device;
            s.observedDrawableSize=texture?CGSizeMake(texture.width,texture.height):CGSize{};
            s.drawableObservedAt=Now();
            if(!s.layerPropertiesLogged&&s.layer){
                unsigned screenHz=0;
#if defined(UFR_DESKTOP_UIKIT)
                if(@available(macOS 27.0,macCatalyst 27.0,*)){
                    UIScreen* screen=[UIScreen mainScreen];
                    if(screen.maximumFramesPerSecond>0)screenHz=(unsigned)screen.maximumFramesPerSecond;
                }
#endif
                ULog("[GAME-FG] layer props displaySync=%d presentsWithTransaction=%d maxDrawable=%lu allowsTimeout=%d drawable=%lux%lu screenMaxHz=%u",
                    s.layer.displaySyncEnabled?1:0,s.layer.presentsWithTransaction?1:0,
                    (unsigned long)s.layer.maximumDrawableCount,s.layer.allowsNextDrawableTimeout?1:0,
                    (unsigned long)s.layer.drawableSize.width,(unsigned long)s.layer.drawableSize.height,screenHz);
#if defined(UFR_PIPELINE_TIMELINE_API)
                UFRPipelineTimeline::NoteDisplaySyncEnabled(s.layer.displaySyncEnabled);
#endif
                s.layerPropertiesLogged=true;
            }
            CheckProductDrawableLocked(s);
        }
        if(started>0&&returned>=started) {
            ++s.drawableAcquisitionCount;s.maxDrawableWaitMs=std::max(s.maxDrawableWaitMs,(returned-started)*1000);
            if(s.drawableAcquisitions.count<64)[s.drawableAcquisitions addObject:@{@"enteredHostTime":@(started),
                @"returnedHostTime":@(returned),@"waitMs":@((returned-started)*1000),@"drawableID":@(drawable?drawable.drawableID:0)}];
        }
    }
}
static void RegisterPresent(Class cls,UFRFramePresentV1::PresentAtTime callback) {
    if(!cls||!callback)return;
    if(@available(macOS 27.0,macCatalyst 27.0,*)){State& s=Shared();std::lock_guard<std::mutex> lock(s.mutex);s.factories[cls]=[callback copy];}
}
static UFRFG_AVAILABLE void SampleNativeOnCompletionLocked(State& s,Frame& frame,id<MTLCommandBuffer> cb) {
    if(frame.nativeSampleRegistered)return;
    frame.nativeSampleRegistered=true;
    const uint64_t session=s.productSession;
    [cb addCompletedHandler:^(id<MTLCommandBuffer> done) {
        if(done.status!=MTLCommandBufferStatusCompleted||done.error)return;
        const double end=done.GPUEndTime;
        if(!std::isfinite(end)||end<=0)return;
        State& current=Shared();std::lock_guard<std::mutex> lock(current.mutex);
        if(current.productSession!=session||!current.productNativeSampling||current.phase!=Phase::Scan)return;
        current.productNativeGPUEnds.push_back(end);
        current.productLastSourceCompletedAt=Now();
    }];
}
static bool Present(id cb,id drawable,unsigned kind,double value) {
    if(g_probeInternal||(!Alpha::Enabled()&&!presenting.load(std::memory_order_acquire)))return false;
    if(@available(macOS 27.0,macCatalyst 27.0,*)) {
        State& s=Shared();std::lock_guard<std::mutex> lock(s.mutex);
        auto frame=GetFrame(cb,&frameKey);
        if(s.productMode&&s.layer){
            const bool metalDrawable=[drawable conformsToProtocol:@protocol(CAMetalDrawable)];
            id<CAMetalDrawable> actual=metalDrawable?drawable:nil;
            CAMetalLayer* layer=actual.layer;
            if(s.productAwaitingVisiblePresent&&actual&&layer==s.layer&&
               (!s.productVisibleProbePending||Now()-s.productVisibleProbeAt>=1.0)) {
                s.productVisibleProbePending=true;
                s.productVisibleProbeAt=Now();
                [actual addPresentedHandler:^(id<MTLDrawable> presented) {
                    State& current=Shared();std::lock_guard<std::mutex> cbLock(current.mutex);
                    current.productVisibleProbePending=false;
                    if(presented&&std::isfinite(presented.presentedTime)&&presented.presentedTime>0) {
                        current.productAwaitingVisiblePresent=false;
                    }
                }];
            }
            if(layer&&layer!=s.layer&&frame&&frame->matchedFinalTexture&&
               frame->matchedFinalTexture==(uintptr_t)(__bridge void*)actual.texture&&
               (s.phase==Phase::Active||s.phase==Phase::Scan)){
                const CGSize size=CGSizeMake(actual.texture.width,actual.texture.height);
                if(actual.texture.device==s.device&&actual.texture.pixelFormat==MTLPixelFormatBGRA8Unorm&&
                   ProductDrawableSizeSupported(size)&&CGSizeEqualToSize(layer.drawableSize,size)){
                    s.replacementDrawableLayer=layer;s.replacementDrawableSize=size;
                    RearmProductLocked(s,@"main-drawable-layer-replaced");
                } else StopLocked(s,@"layer-changed-incompatible-drawable");
                return false;
            }
            if((s.offscreenPresenter||s.completionPresenter||s.scheduler)&&layer!=s.layer)return false;
        }
        auto it=s.factories.find(object_getClass(cb));
        if(it!=s.factories.end()){s.presentClass=object_getClass(cb);s.presentAtTime=it->second;}
        CheckProductDrawableLocked(s);
        if(s.productNativeSampling&&s.phase==Phase::Scan&&frame&&frame->matched&&
           [drawable conformsToProtocol:@protocol(CAMetalDrawable)]&&[(id<CAMetalDrawable>)drawable layer]==s.layer)
            SampleNativeOnCompletionLocked(s,*frame,cb);
        if(s.offscreenPresenter&&(s.phase==Phase::Active||s.phase==Phase::Draining||
           [drawable isKindOfClass:[UFROffscreenDrawableV1 class]])) {
            const bool usable=s.phase==Phase::Active&&frame&&frame->result&&!frame->presentConsumed&&
                (!s.productMode||s.productUIReady);
            const bool candidate=usable&&frame->result->kind==FI::FrameKind::Candidate&&!frame->uiNeedsGPUValidation;
            if(usable)frame->presentConsumed=true;
            if(s.productMode&&candidate)PrepareProductFITimingLocked(s,*frame,true);
            UFRProbeScope internal;
            const bool consumed=s.offscreenPresenter->consume(cb,drawable,s.layer,
                candidate?frame->result->output->texture():nil,
                candidate?std::static_pointer_cast<void>(frame->result->output):std::shared_ptr<void>{},
                usable?frame->source.frame:0,usable?frame->source.time:0,
                s.productMode&&candidate?frame->fiReady:std::shared_ptr<std::atomic<bool>>{},
                nil,0,0,0,0,
                s.productMode&&candidate?frame->fiTiming:std::shared_ptr<UFROffscreenPresentV1::FITiming>{});
            NSDictionary* status=PresentationStatus(s);
            if(s.phase==Phase::Active&&![status[@"active"] boolValue])
                StopLocked(s,[@"presentation:" stringByAppendingString:status[@"terminalReason"]?:@"stopped"]);
            if(consumed)return true;
            double target=s.offscreenPresenter->minimumFallbackTime();
            if(target>Now()+.00001&&s.presentAtTime) {
                if(kind==1&&std::isfinite(value))target=std::max(target,value);
                if(kind==2&&std::isfinite(value)&&value>0)target=std::max(target,Now()+value);
                s.presentAtTime(cb,drawable,target);return true;
            }
            return false;
        }
        if(s.completionPresenter&&(s.phase==Phase::Active||s.phase==Phase::Draining)) {
            const bool usable=s.phase==Phase::Active&&frame&&frame->result&&!frame->presentConsumed;
            const bool candidate=usable&&frame->result->kind==FI::FrameKind::Candidate;
            if(usable)frame->presentConsumed=true;
            UFRProbeScope internal;
            const bool consumed=s.completionPresenter->consume(cb,drawable,s.layer,
                candidate?frame->result->output->texture():nil,
                candidate?std::static_pointer_cast<void>(frame->result->output):std::shared_ptr<void>{},
                usable?frame->source.frame:0,usable?frame->source.time:0);
            if(s.phase==Phase::Active&&![PresentationStatus(s)[@"active"] boolValue])
                StopLocked(s,[@"presentation:" stringByAppendingString:PresentationStatus(s)[@"terminalReason"]?:@"stopped"]);
            return consumed;
        }
        if(!s.scheduler)return false;
        if(s.phase==Phase::Active&&frame&&frame->result&&!frame->presentConsumed) {
            frame->presentConsumed=true;
            const bool candidate=frame->result->kind==FI::FrameKind::Candidate;
            UFRProbeScope internal;
            auto result=s.scheduler->trySchedule(cb,drawable,s.layer,candidate?frame->result->output->texture():nil,
                candidate?std::static_pointer_cast<void>(frame->result->output):std::shared_ptr<void>{},frame->source.frame,frame->source.time);
            NSDictionary* status=s.scheduler->status();
            if(![status[@"active"] boolValue])StopLocked(s,[@"presentation:" stringByAppendingString:status[@"terminalReason"]?:@"stopped"]);
            if(result.scheduled)return true;
        }
        double target=s.scheduler->minimumFallbackTime();
        if(target>Now()+.00001&&s.presentAtTime) {
            if(kind==1&&std::isfinite(value))target=std::max(target,value);
            if(kind==2&&std::isfinite(value)&&value>0)target=std::max(target,Now()+value);
            s.presentAtTime(cb,drawable,target);return true;
        }
    }
    return false;
}
static UFRFG_AVAILABLE bool ArmUIScanLocked(State& s,const void* spatialKey) {
    if(s.scanTag)return true;
    NSString* tag=s.productMode?[NSString stringWithFormat:@"fg-scan-product-%llu",(unsigned long long)(s.scanSequence+1)]:
        [@"fg-scan-" stringByAppendingString:s.tag];
    if(!Alpha::Arm(spatialKey,tag,false,1,s.colorWidth,s.colorHeight))return false;
    s.scanTag=tag;++s.scanSequence;return true;
}
static UFRFG_AVAILABLE void PollInternal(const void* spatialKey) {
    State& s=Shared();std::unique_lock<std::mutex> lock(s.mutex);
    // Poll the product controller on every main-thread tick so a live settings
    // page transition to OFF reaches ProductPollLocked's stop branch.
    ProductPollLocked(s);
    const Phase previous=s.phase;
    // armed() becomes false at the LAST freeze, before its required finish.
    // Completion/source count and the deadline own termination of this window.
    if(s.phase==Phase::Active&&((!s.productMode&&Now()>s.deadline)||!s.stream))StopLocked(s,nil);
    const double timeoutNow=Now();
    if(s.phase==Phase::Scan&&timeoutNow>s.deadline) {
        if(s.productMode)s.deadline=timeoutNow+8;
        else StopLocked(s,@"ui-scan-not-ready-within-window");
    }
    if(s.phase==Phase::Draining&&s.scanTag){
        Alpha::CancelScan(s.scanTag);s.scanTag=nil;
    }
    if(s.phase==Phase::Draining&&!AnyUISlotBusy(s.busy)&&!s.productFIPending&&(!s.stream||!s.stream->pendingFrames())) {
        NSDictionary* p=PresentationStatus(s);unsigned pending=[p[@"pendingPairs"] unsignedIntValue];
        const bool borrowed=[p[@"borrowedSlots"] unsignedIntValue]||[p[@"queuedOriginals"] unsignedIntValue]||[p[@"submitting"] boolValue];
        if(!pending&&!borrowed){
            CaptureTerminalPresentationLocked(s);
            UFRUIRecordV1::UIReleaseMutation(s.owner);s.owner=0;s.templates=nil;s.evidenceBuffer=nil;s.evidencePipeline=nil;
            if(s.productMode&&s.productController.state()==FG::State::Fallback) {FG::Input drained;drained.drained=true;s.productController.tick(Now(),drained);}
            s.offscreenSourceFactory=nil;s.offscreenPresenter.reset();s.completionPresenter.reset();s.scheduler.reset();s.stream.reset();
            if(s.productConfigStopping||(s.replacementDrawableSize.width>0&&!s.replacementDrawableLayer))
                ClearDrawableObservationLocked(s);
            else if(s.replacementDrawableLayer){
                s.layer=s.replacementDrawableLayer;s.device=s.layer.device;
                s.observedDrawableSize=s.replacementDrawableSize;s.drawableObservedAt=Now();
            }
            s.replacementDrawableLayer=nil;s.replacementDrawableSize={};
            s.phase=Phase::Finished;presenting.store(false);
        }
    }
    if(s.phase==Phase::CapWait&&Now()>=s.capReady) {
        const CGSize drawableSize=s.layer&&CGSizeEqualToSize(s.layer.drawableSize,s.observedDrawableSize)?
            s.observedDrawableSize:CGSize{};
        if (s.productMode) {
            if (!ProductDrawableSizeSupported(drawableSize)) {
                if (!s.productWaitingForDrawableSize) {
                    s.productWaitingForDrawableSize = true;
                    WriteLocked(s);
                }
                const double now=Now();
                if (AwaitingSupportedDrawable(drawableSize, now, s.productCapDeadline)) {
                    s.capReady = now + .5;
                } else {
                    // Unsupported startup geometry is a native wait condition.
                    // Drain this attempt without spending a runtime failure.
                    s.productController.rearmTransient();
                    StopLocked(s,nil);
                    WriteLocked(s);
                }
                return;
            }
            if (s.productWaitingForDrawableSize) {
                s.productWaitingForDrawableSize = false;
            }
        }
        if(ProductDrawableSizeSupported(drawableSize)){
            s.colorWidth=static_cast<NSUInteger>(drawableSize.width);
            s.colorHeight=static_cast<NSUInteger>(drawableSize.height);
        }
        const bool hookReady=InstallRenderHook();
        const bool cameraReady=hookReady&&ReadCamera(s);
        const double capNow=Now();
        const ProductCapWaitAction capAction=ProductCapWaitActionFor(s.productMode,hookReady,cameraReady,
            capNow,s.productCapDeadline);
        if(capAction==ProductCapWaitAction::Retry) {
            if(s.productMode) {
                s.capReady=capNow+.5;
                if(hookReady)s.productCapDeadline=capNow+30.0;
                return;
            }
        }
        if(capAction==ProductCapWaitAction::Fail) {
            StopLocked(s,hookReady?@"live-camera-unavailable":@"native-render-hook-unavailable");
            WriteLocked(s);return;
        }
        s.spatialKey=spatialKey;s.phase=Phase::Scan;
        s.productNativeSampling=s.productMode&&s.productController.mode()==FG::Mode::Auto;
        s.deadline=Now()+8;
        collecting.store(true,std::memory_order_release);
    }
    if(s.phase==Phase::Scan) {
        if(s.productNativeSampling){
            if(s.productController.state()!=FG::State::Active)return;
            s.productNativeSampling=false;
            s.deadline=Now()+8;
        }
        if(s.productMode&&!s.fieldDimensionsObserved)return;
        const bool composited=s.productMode&&s.productComposited;
        UFRUIAlphaFrameV1* scan=nil;
        if(!composited){
            if(!ArmUIScanLocked(s,spatialKey)){
                // A resize can cancel an older scan while its native final
                // encoder is still unwinding. Wait within this scan window.
                if(!s.productMode)StopLocked(s,@"initial-ui-scan-conflict");
                return;
            }
            auto& a=Alpha::Shared();std::lock_guard<std::mutex> l(a.mutex);scan=a.scan;
            if(a.active&&a.active->completed.load(std::memory_order_acquire)&&
               a.active->failure&&[a.active->tag isEqual:s.scanTag])scan=a.active;
        }
        if(composited||(scan&&scan->ended&&[scan->tag isEqual:s.scanTag])) {
          if(!composited){
            if(scan->failure){
                if(s.productMode&&[scan->failure isEqual:@"request-expired-before-selection"]){
                    s.scanTag=nil;return;
                }
                if(!HandleProductAlphaRejectionLocked(s,scan->failure,scan->failureClass))
                    StopLocked(s,scan->failureClass==AlphaFailure::GpuExecution?
                        [@"alpha-gpu:" stringByAppendingString:scan->failure]:scan->failure);
                WriteLocked(s);return;
            }
            if(!s.productMode)for(NSNumber* key in scan->pipelines) {
                bool first=[key isEqual:scan->pipelineSequence.firstObject];
                NSDictionary* m=UFRUIRecordV1::uiPipelineMetadata?UFRUIRecordV1::uiPipelineMetadata(scan->pipelines[key]):nil;
                if(!UFRGameUIShaderAdmissionV1::Admits(m,first)) {
                    StopLocked(s,@"uninspected-shader-pair-in-current-UI-scan");WriteLocked(s);return;
                }
            }
          }
            if(!s.fieldDimensionsObserved)return;
            if(s.productMode&&(!s.presentAtTime||!s.layer))return;
            if(!composited){
            NSString* tag=s.tag;NSString* scanTag=s.scanTag;lock.unlock();
            NSString* errorString=nil;uint64_t owner=0;AlphaFailure failureClass=AlphaFailure::None;
            NSArray* templates=Alpha::PrepareStream(spatialKey,tag,3,&owner,&errorString,&failureClass,scanTag);lock.lock();
            if(s.phase!=Phase::Scan){if(owner)UFRUIRecordV1::UIReleaseMutation(owner);return;}
            if(!CheckProductDrawableLocked(s)){if(owner)UFRUIRecordV1::UIReleaseMutation(owner);return;}
            if(!templates) {
                // The scan ledger is retained until its terminal UI frame has
                // unwound. A product poll can observe that short hand-off
                // window; wait for the next main-thread tick instead of
                // converting it into a permanent FG fallback.
                if([errorString isEqual:@"alpha-stream-not-idle"]) return;
                if(!HandleProductAlphaRejectionLocked(s,errorString,failureClass))
                    StopLocked(s,failureClass==AlphaFailure::GpuExecution?
                        [@"alpha-gpu:" stringByAppendingString:errorString?:@"template-preparation-failed"]:
                        errorString?:@"alpha-template-preparation-failed");
                WriteLocked(s);return;
            }
            s.templates=templates;s.owner=owner;
            }
            NSError* error=nil;
            if(!PrepareEvidence(s,&error)){StopLocked(s,error.localizedDescription?:@"evidence-preparation-failed");WriteLocked(s);return;}
            id linkedScaler=nil;
            uint64_t linkedGen=0;
#if defined(UFR_CPP_TEMPORAL_GRAFT_API)
            linkedScaler=UFRCPPTemporalGraft::CopyScalerForFG(s.fieldWidth,s.fieldHeight,s.colorWidth,s.colorHeight,&linkedGen);
#endif
            {UFRProbeScope internal;s.stream=FI::Stream::create(s.device,s.colorWidth,s.colorHeight,
                s.fieldWidth,s.fieldHeight,&error,linkedScaler);}
            s.linkedTemporalScalerActive=(s.stream && s.stream->linkedScalerActive());
            s.linkedTemporalScalerGen=s.linkedTemporalScalerActive?linkedGen:0;
            if(!s.stream||!(s.productMode?s.stream->armProduct(&error):s.stream->arm(s.limit,&error,s.seconds))){StopLocked(s,error.localizedDescription?:@"stream-factory-or-arm-failed");WriteLocked(s);return;}
            if(s.display) {
                UFRFramePresentV1::Options options;options.maximumSourceFrames=s.limit;options.maximumSeconds=s.seconds;options.unbounded=s.productMode;
                options.width=s.colorWidth;options.height=s.colorHeight;
                options.readinessLeadSourceIntervals=s.readinessLeadSourceIntervals;
                if(!s.layer||!s.presentAtTime){StopLocked(s,@"real-layer-or-original-atTime-IMP-not-observed");WriteLocked(s);return;}
                if(s.offscreenQueue) {
                    UFRProbeScope internal;
                    id<MTLCommandQueue> queue=[s.device newCommandQueue];queue.label=@"UFR finite offscreen copy presentation queue";
                    id<MTLRenderPipelineState> pipeline=UFROffscreenPresentV1::CreateCopyPipeline(s.device,&error);
                    id<MTLRenderPipelineState> flipPipeline=UFROffscreenPresentV1::CreateFlipPipeline(s.device,&error);
                    const Class expected=s.presentClass;UFRFramePresentV1::PresentAtTime present=[s.presentAtTime copy];
                    UFROffscreenPresentV1::SubmitGuardedCopy guardedCopy=nil;
                    if(s.productMode&&[s.device newSharedEvent]){
                        NSError* guardedError=nil;
                        id<MTLRenderPipelineState> guarded=UFRGameFGEventCopy::CreatePipeline(s.device,&guardedError);
                        if(guarded){
                            s.productFIEventAvailable=true;
                            guardedCopy=^bool(id<CAMetalDrawable> drawable,id<MTLTexture> generated,id<MTLTexture> original,
                                id<MTLBuffer> validity,double target,id<MTLEvent> waitEvent,uint64_t waitValue,MTLCommandBufferHandler completed) {
                                UFRProbeScope presentInternal;id<MTLCommandBuffer> buffer=[queue commandBuffer];
                                if(!buffer||!buffer.retainedReferences||object_getClass(buffer)!=expected)return false;
                                buffer.label=@"UFR event-guarded copy and present";
                                [buffer encodeWaitForEvent:waitEvent value:waitValue];
                                if(!UFRGameFGEventCopy::Encode(buffer,drawable.texture,generated,original,validity,guarded))return false;
                                [buffer addCompletedHandler:completed];present(buffer,drawable,target);[buffer commit];return true;
                            };
                        } else ULog("[GAME-FG] event copy unavailable; using CPU readiness reason=%s",
                            guardedError.localizedDescription.UTF8String?:"pipeline-creation-failed");
                    }
                    if(queue&&pipeline&&flipPipeline)s.offscreenPresenter=UFROffscreenPresentV1::Presenter::Create(s.device,s.layer,options,
                        ^bool(id<CAMetalDrawable> drawable,id<MTLTexture> source,double target,bool rawGenerated,id<MTLEvent> waitEvent,uint64_t waitValue,MTLCommandBufferHandler completed) {
                            UFRProbeScope presentInternal;id<MTLCommandBuffer> buffer=[queue commandBuffer];
                            if(!buffer||!buffer.retainedReferences||object_getClass(buffer)!=expected)return false;
                            buffer.label=@"UFR actual drawable single-copy present";[buffer addCompletedHandler:completed];
                            if(waitEvent&&waitValue) [buffer encodeWaitForEvent:waitEvent value:waitValue];
                            if(source&&!(rawGenerated?UFROffscreenPresentV1::EncodeFlipCopy(buffer,drawable.texture,source,flipPipeline):
                                UFROffscreenPresentV1::EncodeCopy(buffer,drawable.texture,source,pipeline)))return false;
                            present(buffer,drawable,target);[buffer commit];return true;
                        },&error,^id<CAMetalDrawable>(CAMetalLayer* layer){UFRProbeScope acquireInternal;return [layer nextDrawable];},
                        s.productMode,guardedCopy);
                    if(s.offscreenPresenter&&s.productMode){
                        s.productDisplayHz=ProductLayerDisplayHz(s.layer);
                        const double pacerLead = FG::RuntimeConfig::pacerLeadPeriodsForHz(s.productDisplayHz);
                        const int maxQueued = FG::RuntimeConfig::maxPacerQueued();
                        const int maxInFlight = FG::RuntimeConfig::maxInFlight();
                        const int inFlightMode = FG::RuntimeConfig::inFlightMode();
                        s.offscreenPresenter->configureProductHz(s.productDisplayHz);
                        s.offscreenPresenter->configureProductLead(pacerLead);
                        s.offscreenPresenter->configureProductMaxPacerQueued(maxQueued);
                        s.offscreenPresenter->configureProductMaxInFlight(maxInFlight);
                        s.offscreenPresenter->configureProductInFlightMode(inFlightMode);
                        ULog("[GAME-FG] pacer config hz=%u lead=%.2f maxPacerQueued=%d maxInFlight=%d inFlightMode=%d",
                             s.productDisplayHz, pacerLead, maxQueued, maxInFlight, inFlightMode);
                    }
                    if(!s.offscreenPresenter||!s.offscreenPresenter->arm(Now())) {
                        if(CheckProductDrawableLocked(s))StopLocked(s,error.localizedDescription?:@"offscreen-presenter-arm-failed");
                        WriteLocked(s);return;
                    }
                    s.offscreenSourceFactory=s.offscreenPresenter->sourceFactory();
                } else if(s.completionQueue) {
                    UFRProbeScope internal;
                    id<MTLCommandQueue> queue=[s.device newCommandQueue];
                    queue.label=@"UFR finite ordered completion presentation queue";
                    const Class expected=s.presentClass;
                    UFRFramePresentV1::PresentAtTime present=[s.presentAtTime copy];
                    if(queue)s.completionPresenter=UFRCompletionPresentV1::Presenter::Create(s.device,s.layer,options,
                        ^bool(id<CAMetalDrawable> drawable,double target,MTLCommandBufferHandler completed) {
                            UFRProbeScope presentInternal;
                            id<MTLCommandBuffer> buffer=[queue commandBuffer];
                            if(!buffer||object_getClass(buffer)!=expected)return false;
                            buffer.label=@"UFR independent single-drawable present";
                            [buffer addCompletedHandler:completed];
                            present(buffer,drawable,target);[buffer commit];return true;
                        },&error,^id<CAMetalDrawable>(CAMetalLayer* layer){UFRProbeScope acquireInternal;return [layer nextDrawable];});
                    if(!s.completionPresenter||!s.completionPresenter->arm(Now())) {
                        StopLocked(s,error.localizedDescription?:@"completion-presenter-arm-failed");WriteLocked(s);return;
                    }
                } else {
                    {UFRProbeScope internal;s.scheduler=UFRFramePresentV1::Scheduler::Create(s.device,s.layer,options,s.presentAtTime,&error,
                        ^id<CAMetalDrawable>(CAMetalLayer* layer){UFRProbeScope acquireInternal;return [layer nextDrawable];});}
                    if(!s.scheduler||!s.scheduler->arm(Now())){StopLocked(s,error.localizedDescription?:@"present-scheduler-arm-failed");WriteLocked(s);return;}
                }
                presenting.store(true);
            }
            s.deadline=s.productMode?INFINITY:Now()+s.seconds;s.phase=Phase::Active;
            if(s.productMode) {
                s.productUIMode=composited?@"metalfx-composited":@"alpha-recovered";
                s.productStatusCache=nil;
                if(s.productController.state()==FG::State::Arming){
                    FG::Input ready;ready.inputShapeMatches=s.fieldDimensionsObserved;ready.cameraMatches=true;
                    s.productController.tick(Now(),ready);
                }
                if(s.productController.state()==FG::State::Active) {
                    g_ufrFGProducerLimit.store((int)s.productController.producerFPS(),std::memory_order_release);
                    g_ufrFGVSyncLimit.store(0,std::memory_order_release);
                }
            }
        }
    }
    if(s.phase==Phase::Active||s.phase==Phase::Draining||(s.phase==Phase::Finished&&previous!=Phase::Finished))WriteLocked(s);
    if(s.productMode)return;
    if(s.phase!=Phase::Idle&&s.phase!=Phase::Finished)return;
    NSString* path=[NSTemporaryDirectory() stringByAppendingPathComponent:@"ufr-game-fg.request.json"];
    int fd=open(path.fileSystemRepresentation,O_RDONLY|O_NOFOLLOW|O_CLOEXEC|O_NONBLOCK);if(fd<0)return;
    struct stat info{};char bytes[1025]{};ssize_t count=-1;
    if(!fstat(fd,&info)&&S_ISREG(info.st_mode)&&info.st_size>0&&info.st_size<=1024)count=read(fd,bytes,1024);close(fd);
    if(count<=0||count!=info.st_size)return;
    id q=[NSJSONSerialization JSONObjectWithData:[NSData dataWithBytes:bytes length:count] options:0 error:nullptr];
    const double age=NSDate.date.timeIntervalSince1970-double(info.st_mtimespec.tv_sec)-double(info.st_mtimespec.tv_nsec)*1.e-9;
    if(![q isKindOfClass:[NSDictionary class]]||![q[@"schema"] isEqual:@"ufr.game-fg.request.v1"]||
       ![q[@"pid"] isKindOfClass:[NSNumber class]]||!UFRUIAlphaPolicy::requestIdentity([q[@"pid"] doubleValue],getpid(),age)||
       ![q[@"tag"] isKindOfClass:[NSString class]])return;
    NSData* tagData=[q[@"tag"] dataUsingEncoding:NSASCIIStringEncoding allowLossyConversion:NO];
    if(!tagData||!UFRUIAlphaPolicy::validTag((const char*)tagData.bytes,tagData.length)||tagData.length>24)return;
    const bool display=[q[@"mode"] isEqual:@"present"];
    if(!display&&![q[@"mode"] isEqual:@"offscreen"])return;
    for(NSString* key in @[@"frames",@"seconds",@"checks"])if(![q[key] isKindOfClass:[NSNumber class]])return;
    const double frames=[q[@"frames"] doubleValue],seconds=[q[@"seconds"] doubleValue],checks=[q[@"checks"] doubleValue];
    if(!std::isfinite(frames)||frames<4||frames>1800||std::trunc(frames)!=frames||!std::isfinite(seconds)||seconds<1||seconds>30||(checks!=0&&checks!=1))return;
    const id producer=q[@"producerFPS"],capture=q[@"capture"];
    if(producer&&(![producer isKindOfClass:[NSNumber class]]||([producer doubleValue]!=60&&[producer doubleValue]!=120)))return;
    if(capture&&(![capture isKindOfClass:[NSNumber class]]||([capture doubleValue]!=0&&[capture doubleValue]!=1)))return;
    const id lead=q[@"readinessLeadSourceIntervals"];
    if(lead&&(![lead isKindOfClass:[NSNumber class]]||([lead doubleValue]!=1&&[lead doubleValue]!=2)))return;
    const id presentationMode=q[@"presentationMode"];
    if(presentationMode&&(![presentationMode isKindOfClass:[NSString class]]||
       (![presentationMode isEqual:@"same-cb"]&&![presentationMode isEqual:@"completion-queue"]&&![presentationMode isEqual:@"offscreen-queue"])))return;
    ClearTerminalPresentationLocked(s);
    s.scheduler.reset();s.completionPresenter.reset();s.offscreenSourceFactory=nil;s.offscreenPresenter.reset();s.stream.reset();s.phase=Phase::CapWait;s.capReady=Now()+2;s.seconds=seconds;s.limit=(unsigned)frames;
    s.display=display;s.checks=checks;s.tag=[q[@"tag"] copy];s.failure=nil;s.selected=s.completed=s.rejected=s.matches=s.ring=0;
    s.sourceGPUTimed=0;
    s.producerFPS=producer?[producer unsignedIntValue]:60;s.capture=[capture boolValue];s.captured=false;s.evidencePath=nil;
    s.readinessLeadSourceIntervals=lead?[lead unsignedIntValue]:2;
    s.completionQueue=display&&[presentationMode isEqual:@"completion-queue"];
    s.offscreenQueue=display&&[presentationMode isEqual:@"offscreen-queue"];
    s.fieldWidth=FI::kFieldWidth;s.fieldHeight=FI::kFieldHeight;s.fieldDimensionsObserved=false;
    s.colorWidth=FI::kColorWidth;s.colorHeight=FI::kColorHeight;
    s.inputShapeRejection=nil;s.productWaitingForDrawableSize=false;
    ClearUISlots(s.busy);s.inputs={};s.observations=[NSMutableArray array];
    s.lastFrozenCamera={};s.lastFrozenOrdinal=s.lastFrozenPath=0;s.lastFrozenTime=0;s.freezeRejection=nil;
    s.lastFinishedOrdinal=0;s.historyResetCount=0;s.maximumResetSourceGapSeconds=0;s.lastHistoryReset=nil;
    s.uiSlotSkips=s.consecutiveUISlotSkips=s.maximumConsecutiveUISlotSkips=0;s.pendingUISlotSkip=false;
    s.firstUISlotSkipOrdinal=s.lastUISlotSkipOrdinal=0;s.lastUISlotSkip=nil;
    s.overloadGuard.reset();
    s.fiAttempted=s.fiSeedEncoded=s.fiWarmupEncoded=s.fiCandidateEncoded=0;
    s.fiGPUCompleted=s.fiGPUFailed=s.fiOverloadPausedFrames=0;
    s.historyResetsByUISkip=s.historyResetsBySceneCut=s.historyResetsByTimeGap=0;
    s.drawableAcquisitions=[NSMutableArray array];s.drawableAcquisitionCount=0;s.drawableDiscoveryCount=0;s.maxDrawableWaitMs=0;
    g_ufrFGProducerLimit.store((int)s.producerFPS,std::memory_order_release);
    [[NSFileManager defaultManager] removeItemAtPath:path error:nullptr];WriteLocked(s);
}
static void Poll(const void* key) {
    if(ufr_runtime_stopping()||!pthread_main_np()||!key)return;
    if(!Alpha::Enabled()) {
        if(@available(macOS 27.0,macCatalyst 27.0,*)) {
            State& s=Shared();std::lock_guard<std::mutex> lock(s.mutex);
            if(!s.productMode)return;
        } else return;
    }
    if(@available(macOS 27.0,macCatalyst 27.0,*))@try{PollInternal(key);}@catch(NSException* e){State& s=Shared();std::lock_guard<std::mutex> lock(s.mutex);StopLocked(s,[@"poll-exception:" stringByAppendingString:e.name]);WriteLocked(s);}
}
static void Stop() {
    if(@available(macOS 27.0,macCatalyst 27.0,*)){State& s=Shared();std::lock_guard<std::mutex> lock(s.mutex);StopLocked(s,@"runtime-stop");}
}
static NSString* HUDText() {
    if(!Alpha::Enabled())return nil;
    if(@available(macOS 27.0,macCatalyst 27.0,*)) {
        State& s=Shared();std::lock_guard<std::mutex> lock(s.mutex);
        if(s.productMode) {
            if(!cfg_fg_hud())return nil;
            NSDictionary* product=ProductStatusLocked(s);
            NSDictionary* fi=product[@"fiGPUms"];
            return [NSString stringWithFormat:@"Frame generation: %@\nNative %.1f FPS  Gen %.1f FPS  Present %.1f FPS\nPresent interval p95 %.2f ms\nFI %.2f/%.2f ms (p50/p95)",
                product[@"state"], [product[@"nativeFPS"] doubleValue],[product[@"generatedFPS"] doubleValue],
                [product[@"presentFPS"] doubleValue],[product[@"presentedIntervalP95Ms"] doubleValue],
                [fi[@"p50"] doubleValue],[fi[@"p95"] doubleValue]];
        }
        if(!s.tag)return nil;
        NSDictionary* p=PresentationStatus(s);
        const bool active=s.phase==Phase::Active;
        NSString* state=active?(s.display?@"TEST (presentation)":@"TEST (offscreen)"):
            ((s.phase==Phase::CapWait||s.phase==Phase::Scan)?@"PREPARING TEST":@"OFF (test ended)");
        return [NSString stringWithFormat:@"Frame generation: %@\nGPU finished: %u  presented gen: %llu\nUI skips: %u  unpresented: %llu\nObserved test rate: %.1f Hz",state,s.completed,
            [p[@"presentedGeneratedFrames"] unsignedLongLongValue],s.uiSlotSkips,
            [p[@"skippedOrUnpresented"] unsignedLongLongValue],[p[@"actualPresentedHz"] doubleValue]];
    }
    return nil;
}
}
#undef UFRFG_AVAILABLE
