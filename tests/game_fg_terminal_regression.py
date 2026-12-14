#!/usr/bin/env python3
"""Exercise the bridge's presentation terminal snapshot and stop classification.

The fixture extracts production Objective-C++ functions from the bridge and
supplies CPU-only presenter/controller doubles. It never creates a Metal device
or launches the game.
"""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]
BRIDGE = ROOT / "tools/UFRGameFrameBridge.hpp"

FIXTURE = r'''
#import <Foundation/Foundation.h>
#import <CoreGraphics/CoreGraphics.h>
#include "UFRFrameGenController.hpp"
#include <atomic>
#include <algorithm>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <memory>
#include <string>
#include <vector>
#include <deque>
#define UFRFG_AVAILABLE
@interface FGFixtureLayer : NSObject
@property CGSize drawableSize;
@end
@implementation FGFixtureLayer
@end
namespace UFRFramePacerV1 {
struct TimingSummary {
    double p50=0,p95=0,maximum=0;
    size_t sampleCount=0;
    uint64_t totalValid=0,missing=0;
};
struct FixedTimingWindow {
    std::vector<double> values;
    uint64_t totalValid=0,missing=0;
    void add(double value){
        if(!std::isfinite(value)){++missing;return;}
        values.push_back(value);++totalValid;
        if(values.size()>240)values.erase(values.begin());
    }
    TimingSummary summary() const {
        TimingSummary result;
        result.sampleCount=values.size();result.totalValid=totalValid;result.missing=missing;
        if(values.empty())return result;
        std::vector<double> sorted=values;
        std::sort(sorted.begin(),sorted.end());
        const auto pick=[&](double percentile){
            return sorted[std::min(sorted.size()-1,size_t(std::ceil(percentile*sorted.size())-1))];
        };
        result.p50=pick(.50);result.p95=pick(.95);result.maximum=sorted.back();
        return result;
    }
};
}
namespace FG {
enum class Mode { Off, On, Auto };
enum class State { Off, Arming, Active, Fallback, Cooldown, Disabled };
enum class FailureReason { None, GPUError, InputShape, MemoryBudget, PresentedTimeZero,
    DrawableSize, HistoryDiscontinuity, AutoNativeHigh, AutoNativeLow, Unknown, PresentationTiming };
struct Snapshot {
    Mode mode=Mode::On; State state=State::Active; FailureReason fallbackReason=FailureReason::None;
    unsigned fallbackCount=0,producerFPS=60; bool producerOverride=false,vSyncZero=false; double cooldownUntil=0;
};
inline const char* ModeName(Mode m){return m==Mode::Auto?"auto":m==Mode::On?"on":"off";}
inline const char* StateName(State s){return s==State::Active?"Active":s==State::Fallback?"Fallback":"Off";}
inline const char* FailureName(FailureReason r){
    switch(r){case FailureReason::GPUError:return "gpu-error";case FailureReason::InputShape:return "input-shape-mismatch";
    case FailureReason::MemoryBudget:return "memory-budget";case FailureReason::PresentedTimeZero:return "presented-time-zero";
    case FailureReason::DrawableSize:return "drawable-size-changed";case FailureReason::HistoryDiscontinuity:return "history-discontinuity";
    case FailureReason::AutoNativeHigh:return "auto-native-fps-high";case FailureReason::AutoNativeLow:return "auto-native-fps-low";
    case FailureReason::PresentationTiming:return "presentation-timing";
    case FailureReason::Unknown:return "unknown";case FailureReason::None:return "";}return "unknown";
}
class Controller {
public:
    Snapshot value{}; FailureReason lastFallback=FailureReason::None;
    Snapshot snapshot()const{return value;}
    State state()const{return value.state;}
    void rearmTransient(){value.state=State::Arming;value.producerOverride=false;value.vSyncZero=false;}
    void fallback(FailureReason reason,double){lastFallback=reason;value.fallbackReason=reason;value.state=State::Fallback;++value.fallbackCount;}
};
}
struct FakePresenter {
    NSDictionary* value=nil;
    mutable unsigned aggregateReads=0, detailedReads=0;
    NSDictionary* status(bool detailed=false)const{
        ++(detailed?detailedReads:aggregateReads);
        return value?:@{};
    }
    void stop(){}
};
struct StopStub { void stop(){} };
enum class Phase { Idle,CapWait,Scan,Active,Draining,Finished };
static constexpr unsigned kMaximumUISlots=4;
struct State {
    Phase phase=Phase::Active; NSString* failure=nil; bool productMode=true,productConfigStopping=false;
    double deadline=0;
    bool busy[kMaximumUISlots]{};
    FG::Controller productController; FakePresenter* offscreenPresenter=nullptr;
    FakePresenter* completionPresenter=nullptr; FakePresenter* scheduler=nullptr;
    NSString* offscreenSourceFactory=nil; StopStub* stream=nullptr;
    NSDictionary* terminalPresentation=nil;
    std::vector<double> productNativeGPUEnds,productGeneratedPresents,productPresents;
    std::deque<double> productFIMilliseconds;
    UFRFramePacerV1::FixedTimingWindow productFICommitEntryToGPUStartMs;
    UFRFramePacerV1::FixedTimingWindow productFIGPUEndToCompletionCallbackMs;
    UFRFramePacerV1::FixedTimingWindow productFICompletionCallbackToReadyMs;
    uint64_t productFITimed=0,productFIMissingTime=0;
    NSUInteger productPresentationCursor=0; uint64_t productRepeatOrMissedVsyncs=0;
    double productLastPresentedTime=0,productLastStatusWrite=0;
    unsigned productHistoryDiscontinuities=0,productWarmups=0;
    unsigned historyResetCount=0,productOrientationRejects=0,productTransientUIRejects=0;
    unsigned productRescanCount=0; bool productRescanRequested=false;
    bool productUIReady=false;
    NSString* productUIMode=@"none";
    NSString* productUIFallbackReason=nil;
    NSString* productRearmReason=nil;
    bool productWaitingForDrawableSize=false;
    NSUInteger colorWidth=3550,colorHeight=2220;
    CGSize observedDrawableSize={3550,2220};
    FGFixtureLayer* layer=nil;
    NSDictionary* productStatusCache=nil; double productStatusCacheTime=0;
    bool productFIEventAvailable=false,productNativeSampling=false;
    uint64_t productFIEventSignals=0,productCandidateSourceCount=0;
    unsigned productFIPending=0;
    double productLastSourceCompletedAt=0;
    unsigned productDisplayHz=0;
    uint64_t productRealPresentedCount=0;
    double productLastRealPresentedAt=0;
    unsigned productTransientPresentationRearms=0,productStableSourceFrames=0;
    unsigned productHealthyPresents=0,productHealthyGeneratedPresents=0;
    bool productEverPresentedVisible=false;
    bool productAwaitingVisiblePresent=false;
    bool productVisibleProbePending=false;
    double productVisibleProbeAt=0;
};
static constexpr unsigned kMaximumTransientPresentationRearms=3;
static std::atomic<bool> collecting{true};
static std::atomic<int> g_ufrFGProducerLimit{120},g_ufrFGVSyncLimit{0};
static double Now(){return 100.0;}
static unsigned g_testProducerFPS=60;
static int cfg_fg_producer_fps(){return static_cast<int>(g_testProducerFPS);}
static int failures=0;
#define CHECK(condition) do{if(!(condition)){std::fprintf(stderr,"FAIL %s:%d: %s\n",__FILE__,__LINE__,#condition);++failures;return false;}}while(0)

PRODUCTION_CAPTURE_HELPERS
PRODUCTION_CLASSIFIER
PRODUCTION_STOP
PRODUCTION_PRODUCT_HELPERS
PRODUCTION_FI_TIMING_HELPERS

static NSDictionary* CurrentPresentation(State& s){bool detailed=s.terminalPresentation!=nil;return PRESENTATION_EXPRESSION;}
static NSArray* CurrentSlotBusy(State& s){return UI_SLOT_BUSY_EXPRESSION;}
static NSDictionary* SnapshotFor(unsigned count,double start=99.970){
    NSMutableArray* rows=[NSMutableArray array];
    for(unsigned i=0;i<count;i++)[rows addObject:@{@"sourceOrdinal":@(i+1),@"drawableID":@(900+i),
        @"kind":(i%2)?@"generated":@"real",@"targetHostTime":@(start+i*.008),
        @"actualPresentedHostTime":@(start+i*.008)}];
    NSArray* pairs=@[@{@"realActualHostTime":@(start+3*.008),@"producerGPUEndTime":@(start+3*.008-.004)}];
    return @{@"backend":@"fixture",@"active":@NO,@"terminalReason":@"stopped",@"failure":[NSNull null],
        @"presentedCallbacks":@(count),@"presentedRealFrames":@((count+1)/2),@"presentedGeneratedFrames":@(count/2),
        @"actualPresentedHz":@125,@"observations":rows,@"pairs":pairs,@"pacerGridHz":@120,
        @"pacerPresented":@41,@"generatedDropped":@7,@"repeatOrMissedVsyncs":@2,
        @"candidateTimeoutAgeMs":@{@"p50":@17.5,@"p95":@25.0,@"maximum":@25.0,
            @"sampleCount":@2,@"totalValid":@2,@"missing":@0},
        @"ownAllocatedBytes":@12345,@"borrowedSlots":@0,@"pendingPairs":@0};
}
static bool TestUIAdmissionUsesFourSlots(){
    CHECK(kMaximumUISlots==4);
    State s;
    CHECK(sizeof(s.busy)/sizeof(s.busy[0])==kMaximumUISlots);
    CHECK(UISlotCapacity(true,0)==4);
    CHECK(UISlotCapacity(false,1)==1);
    CHECK(UISlotCapacity(false,4)==4);
    CHECK(UISlotCapacity(false,8)==4);

    const bool pattern[kMaximumUISlots]={true,false,true,false};
    for(unsigned slot=0;slot<kMaximumUISlots;++slot)s.busy[slot]=pattern[slot];
    NSArray* slots=CurrentSlotBusy(s);
    CHECK([slots count]==kMaximumUISlots);
    for(unsigned slot=0;slot<kMaximumUISlots;++slot)
        CHECK([slots[slot] boolValue]==pattern[slot]);
    CHECK(AnyUISlotBusy(s.busy));

    for(unsigned busySlot=0;busySlot<kMaximumUISlots;++busySlot){
        ClearUISlots(s.busy);
        s.busy[busySlot]=true;
        CHECK(AnyUISlotBusy(s.busy));
        const bool drainGate=!AnyUISlotBusy(s.busy);
        CHECK(!drainGate);
    }
    ClearUISlots(s.busy);
    for(bool inFlight:s.busy)CHECK(!inFlight);
    CHECK(!AnyUISlotBusy(s.busy));
    return true;
}
static bool TestTerminalSnapshotForPresenterModes(){
    for(unsigned mode=0;mode<3;mode++){
        State s;FakePresenter offscreen,completion,scheduler;NSDictionary* final=SnapshotFor(4);
        offscreen.value=completion.value=scheduler.value=final;
        FakePresenter*& selected=mode==0?s.offscreenPresenter:mode==1?s.completionPresenter:s.scheduler;
        selected=mode==0?&offscreen:mode==1?&completion:&scheduler;
#ifdef UFR_HAS_TERMINAL_CAPTURE
        CaptureTerminalPresentationLocked(s);
#endif
        selected=nullptr;
        NSDictionary* drained=CurrentPresentation(s);
        CHECK([drained[@"presentedCallbacks"] unsignedIntValue]==4);
        CHECK([drained[@"observations"] count]==4);
        CHECK([drained[@"terminalReason"] isEqual:@"stopped"]);
        CHECK([drained[@"ownAllocatedBytes"] unsignedLongLongValue]==12345);
        CHECK([drained[@"borrowedSlots"] unsignedIntValue]==0&&[drained[@"pendingPairs"] unsignedIntValue]==0);
        NSError* serializationError=nil;
        NSData* serialized=[NSJSONSerialization dataWithJSONObject:@{@"presentation":drained} options:0 error:&serializationError];
        CHECK(serialized!=nil&&serializationError==nil);
        NSDictionary* newer=SnapshotFor(2);offscreen.value=newer;completion.value=newer;scheduler.value=newer;
        selected=mode==0?&offscreen:mode==1?&completion:&scheduler;
        CHECK([CurrentPresentation(s)[@"presentedCallbacks"] unsignedIntValue]==2);
        selected=nullptr;
        CHECK([CurrentPresentation(s)[@"presentedCallbacks"] unsignedIntValue]==4);
    }
    return true;
}
static bool TestProductStatusUsesTerminalPresentation(){
    State s;FakePresenter live;live.value=SnapshotFor(4);s.offscreenPresenter=&live;
    s.productFICommitEntryToGPUStartMs.add(2.0);
    s.productFICommitEntryToGPUStartMs.add(4.0);
    s.productFIGPUEndToCompletionCallbackMs.add(3.0);
    s.productFIGPUEndToCompletionCallbackMs.add(5.0);
    s.productFICompletionCallbackToReadyMs.add(1.0);
    s.productFICompletionCallbackToReadyMs.add(1.5);
#ifdef UFR_HAS_TERMINAL_CAPTURE
    CaptureTerminalPresentationLocked(s);
#endif
    s.offscreenPresenter=nullptr;
    NSDictionary* presentation=CurrentPresentation(s);
    CHECK([presentation[@"presentedCallbacks"] unsignedIntValue]==4);
    CHECK([presentation[@"observations"] count]==4);
    NSDictionary* product=ProductStatusLocked(s);
    CHECK([product[@"pacerPresented"] unsignedIntValue]==41);
    CHECK([product[@"generatedDropped"] unsignedIntValue]==7);
    CHECK([product[@"repeatOrMissedVsyncs"] unsignedIntValue]==2);
    CHECK([product[@"presentFPS"] unsignedIntValue]==4);
    CHECK([product[@"generatedFPS"] unsignedIntValue]==2);
    CHECK([product[@"presentedIntervalP50Ms"] doubleValue]>7.9&&[product[@"presentedIntervalP50Ms"] doubleValue]<8.1);
    CHECK(std::abs([product[@"latencyRealMs"] doubleValue]-4.0)<1.e-6);
    CHECK([product[@"candidateTimeoutAgeMs"][@"p50"] doubleValue]==17.5);
    NSDictionary* stages=product[@"fiTimingStages"];
    CHECK(std::abs([stages[@"commitEntryToGPUStartMs"][@"p50"] doubleValue]-2.0)<1.e-9);
    CHECK(std::abs([stages[@"commitEntryToGPUStartMs"][@"p95"] doubleValue]-4.0)<1.e-9);
    CHECK([stages[@"commitEntryToGPUStartMs"][@"sampleCount"] unsignedIntValue]==2);
    CHECK([stages[@"commitEntryToGPUStartMs"][@"totalValid"] unsignedLongLongValue]==2);
    CHECK(std::abs([stages[@"gpuEndToCompletionCallbackMs"][@"p50"] doubleValue]-3.0)<1.e-9);
    CHECK(std::abs([stages[@"completionCallbackToReadyMs"][@"p95"] doubleValue]-1.5)<1.e-9);
    CHECK([stages[@"definitions"][@"commitEntryToGPUStartMs"] containsString:@"API submission"]);
    NSError* serializationError=nil;
    NSData* serialized=[NSJSONSerialization dataWithJSONObject:@{@"product":product} options:0 error:&serializationError];
    CHECK(serialized!=nil&&serializationError==nil);
    CHECK(s.productPresentationCursor==4);
    State empty;NSDictionary* emptyProduct=ProductStatusLocked(empty);
    CHECK([emptyProduct[@"presentFPS"] doubleValue]==0&&[emptyProduct[@"generatedFPS"] doubleValue]==0);
    CHECK([emptyProduct[@"fiTimingStages"][@"commitEntryToGPUStartMs"][@"sampleCount"] unsignedIntValue]==0);
    CHECK([emptyProduct[@"fiTimingStages"][@"commitEntryToGPUStartMs"][@"totalValid"] unsignedLongLongValue]==0);
    return true;
}
static bool TestProductStatusUsesOneAggregateSnapshot(){
    State s;
    FakePresenter live;
    live.value=@{
        @"recentObservations":@[
            @{@"kind":@"real",@"actualPresentedHostTime":@99.98,@"producerGPUEndTime":@99.974},
            @{@"kind":@"generated",@"actualPresentedHostTime":@99.99,@"producerGPUEndTime":@99.8},
        ],
        @"pairs":@[@{@"realActualHostTime":@99.98,@"producerGPUEndTime":@99.9}]
    };
    s.offscreenPresenter=&live;
    NSDictionary* product=ProductStatusLocked(s);
    CHECK(live.aggregateReads==1&&live.detailedReads==0);
    CHECK(std::abs([product[@"latencyRealMs"] doubleValue]-6.0)<1.e-6);
    CHECK([product[@"presentFPS"] unsignedIntValue]==2);
    return true;
}
static bool TestProductFITimingBreakdown(){
    State s;
    AddProductFITimingLocked(s,0.010,0.012,0.020,0.023,0.024);
    AddProductFITimingLocked(s,0.030,0.034,0.040,0.045,0.0465);
    AddProductFITimingLocked(s,0.050,0.049,0.060,0.063,0.064);
    NSDictionary* stages=ProductStatusLocked(s)[@"fiTimingStages"];
    CHECK(std::abs([stages[@"commitEntryToGPUStartMs"][@"p50"] doubleValue]-2.0)<1.e-9);
    CHECK(std::abs([stages[@"commitEntryToGPUStartMs"][@"p95"] doubleValue]-4.0)<1.e-9);
    CHECK([stages[@"commitEntryToGPUStartMs"][@"missing"] unsignedIntValue]==1);
    CHECK(std::abs([stages[@"gpuEndToCompletionCallbackMs"][@"p50"] doubleValue]-3.0)<1.e-9);
    CHECK(std::abs([stages[@"completionCallbackToReadyMs"][@"p95"] doubleValue]-1.5)<1.e-9);
    CHECK([stages[@"gpuEndToCompletionCallbackMs"][@"sampleCount"] unsignedIntValue]==3);
    CHECK([stages[@"completionCallbackToReadyMs"][@"totalValid"] unsignedLongLongValue]==3);
    ClearProductMeasurements(s);
    stages=ProductStatusLocked(s)[@"fiTimingStages"];
    CHECK([stages[@"commitEntryToGPUStartMs"][@"sampleCount"] unsignedIntValue]==0);
    CHECK([stages[@"commitEntryToGPUStartMs"][@"totalValid"] unsignedLongLongValue]==0);
    return true;
}
static bool TestProductMatchedSourceHealth(){
    namespace Controller = UFRFrameGenControllerV1;
    Controller::Input input;
    State scene;
    scene.productLastSourceCompletedAt=97.0;
    scene.productLastRealPresentedAt=99.9;
    g_ufrFGProducerLimit.store(60);g_ufrFGVSyncLimit.store(0);
    ApplyMatchedSourceHealth(scene,input,99.99);
    CHECK(input.loading&&scene.phase==Phase::Active);
    ApplyMatchedSourceHealth(scene,input,100.0);
    CHECK(input.loading&&scene.phase==Phase::Draining);
    CHECK([scene.productRearmReason isEqual:@"no-matched-scene-source"]&&!scene.failure);
    CHECK(scene.productController.state()==FG::State::Arming&&scene.productController.value.fallbackCount==0);
    CHECK(g_ufrFGProducerLimit.load()==0&&g_ufrFGVSyncLimit.load()==-1);

    Controller::Config config;
    config.mode=Controller::Mode::On;
    Controller::Controller controller(config);
    State stalled;
    stalled.productLastSourceCompletedAt=99.9;
    input.inputShapeMatches=input.cameraMatches=true;
    input.generationCountersValid=true;
    ApplyMatchedSourceHealth(stalled,input,100.0);
    CHECK(!input.loading&&stalled.phase==Phase::Active);
    controller.tick(100.0,input);
    CHECK(controller.state()==Controller::State::Active);
    input.candidateSourceCount=Controller::kGeneratedFrameCandidateThreshold;
    controller.tick(100.1,input);
    CHECK(controller.fallbackReason()==Controller::FailureReason::GeneratedFrameStalled);
    return true;
}
static bool TestProductWaitTransitions(){
    using C=ProductCapWaitAction;
    CHECK(ProductCapWaitActionFor(false,true,true,100.0,130.0)==C::Ready);
    CHECK(ProductCapWaitActionFor(false,false,false,100.0,130.0)==C::Fail);
    CHECK(ProductCapWaitActionFor(true,false,false,129.9,130.0)==C::Retry);
    CHECK(ProductCapWaitActionFor(true,false,false,130.0,130.0)==C::Fail);
    CHECK(ProductCapWaitActionFor(true,true,false,130.0,100.0)==C::Retry);
    CHECK(ProductCapWaitActionFor(true,true,true,100.0,100.0)==C::Ready);
    State sceneScan;sceneScan.phase=Phase::Scan;sceneScan.deadline=100.0;
    sceneScan.productController.rearmTransient();
    for(unsigned attempt=0;attempt<10;++attempt){
        const double now=sceneScan.deadline+1;
        ApplyScanTimeout(sceneScan,now);
        CHECK(sceneScan.deadline==now+8.0&&sceneScan.phase==Phase::Scan);
    }
    CHECK(sceneScan.productController.state()==FG::State::Arming&&sceneScan.productController.value.fallbackCount==0);
    State finiteScan;finiteScan.phase=Phase::Scan;finiteScan.productMode=false;finiteScan.deadline=100.0;
    ApplyScanTimeout(finiteScan,101.0);
    CHECK(finiteScan.phase==Phase::Draining&&[finiteScan.failure isEqual:@"ui-scan-not-ready-within-window"]);
    State cameraWait;
    for(unsigned attempt=0;attempt<120;++attempt)
        CHECK(ProductCapWaitActionFor(true,true,false,100.0+attempt,130.0)==C::Retry);
    CHECK(cameraWait.productController.value.fallbackCount==0&&cameraWait.phase==Phase::Active);
    State hookFailure;
    if(ProductCapWaitActionFor(true,false,false,130.0,130.0)==C::Fail)
        StopLocked(hookFailure,@"native-render-hook-unavailable");
    CHECK(hookFailure.productController.value.fallbackCount==1&&hookFailure.phase==Phase::Draining);
    return true;
}
static bool TestProductDisplayRateFollowsProducerBudget(){
    CHECK(ProductGridFPS(120,30)==60);
    CHECK(ProductGridFPS(120,45)==90);
    CHECK(ProductGridFPS(120,60)==120);
    CHECK(ProductGridFPS(144,60)==120);
    CHECK(ProductGridFPS(90,60)==90);
    CHECK(ProductGridFPS(60,60)==60);
    g_testProducerFPS=60;
    CHECK(ProductDisplayMaxFPS()==120);
    g_testProducerFPS=30;
    CHECK(ProductDisplayMaxFPS()==60);
    g_testProducerFPS=45;
    CHECK(ProductDisplayMaxFPS()==90);
    g_testProducerFPS=90;
    CHECK(ProductDisplayMaxFPS()==120);
    g_testProducerFPS=60;
    return true;
}
static bool CheckStopReason(NSString* reason,FG::FailureReason expected){
    State s;StopLocked(s,reason);CHECK(s.productController.lastFallback==expected);CHECK([s.failure isEqual:reason]);return true;
}
static bool CheckTransientPresentationStop(NSString* reason){
    State s;StopLocked(s,reason);CHECK(s.productController.lastFallback==FG::FailureReason::None);CHECK([s.failure isEqual:reason]);
    CHECK(s.productAwaitingVisiblePresent&&[s.productRearmReason isEqual:@"presentation-occluded"]);return true;
}
static bool TestStopReasonClassification(){
    CHECK(CheckStopReason(@"product-controller:presented-time-zero",FG::FailureReason::PresentedTimeZero));
    CHECK(CheckTransientPresentationStop(@"presentation:actual-drawable-not-presented"));
    State exhausted;
    exhausted.productTransientPresentationRearms=kMaximumTransientPresentationRearms;
    StopLocked(exhausted,@"presentation:actual-drawable-not-presented");
    CHECK(exhausted.productController.lastFallback==FG::FailureReason::PresentedTimeZero);
    State occluded;
    occluded.productEverPresentedVisible=true;
    occluded.productTransientPresentationRearms=kMaximumTransientPresentationRearms;
    StopLocked(occluded,@"presentation:actual-drawable-not-presented");
    CHECK(occluded.productController.lastFallback==FG::FailureReason::None);
    CHECK(occluded.productAwaitingVisiblePresent&&occluded.productController.state()==FG::State::Arming);
    CHECK([occluded.productRearmReason isEqual:@"presentation-occluded"]);
    State hitch;
    StopLocked(hitch,@"presentation:offscreen-backbuffer-timeout");
    CHECK(hitch.productController.lastFallback==FG::FailureReason::None&&hitch.productController.value.fallbackCount==0);
    CHECK(hitch.productController.state()==FG::State::Arming&&[hitch.productRearmReason isEqual:@"offscreen-backbuffer-timeout"]);
    CHECK(CheckStopReason(@"presentation:gpu-error",FG::FailureReason::GPUError));
    CHECK(CheckStopReason(@"product-fi-gpu-error",FG::FailureReason::GPUError));
    CHECK(CheckStopReason(@"presentation:copy-present-GPU-error",FG::FailureReason::GPUError));
    CHECK(CheckStopReason(@"presentation:producer-GPU-error",FG::FailureReason::GPUError));
    CHECK(CheckStopReason(@"invalid-gpu-perspective",FG::FailureReason::GPUError));
    CHECK(CheckStopReason(@"drawable-size-changed",FG::FailureReason::DrawableSize));
    CHECK(CheckStopReason(@"presentation:presented-time-non-finite",FG::FailureReason::PresentedTimeZero));
    CHECK(CheckStopReason(@"presentation:actual-drawable-identity-mismatch",FG::FailureReason::Unknown));
    CHECK(CheckStopReason(@"camera-cut-or-GPU-projection-changed",FG::FailureReason::HistoryDiscontinuity));
    CHECK(CheckStopReason(@"input-shape-mismatch",FG::FailureReason::InputShape));
    CHECK(CheckStopReason(@"render-abi-mismatch",FG::FailureReason::InputShape));
    CHECK(CheckStopReason(@"render-field-size-unsupported",FG::FailureReason::InputShape));
    CHECK(CheckStopReason(@"render-field-size-changed",FG::FailureReason::InputShape));
    CHECK(CheckStopReason(@"render-final-size-unsupported",FG::FailureReason::InputShape));
    CHECK(CheckStopReason(@"presentation:presentation-timing",FG::FailureReason::PresentationTiming));
    CHECK(CheckStopReason(@"presentation:within-pair-presentation-timing",FG::FailureReason::PresentationTiming));
    CHECK(CheckStopReason(@"presentation:within-pair-actual-presentation-timing",FG::FailureReason::PresentationTiming));
    CHECK(CheckStopReason(@"presentation:skipped-presentation",FG::FailureReason::Unknown));
    CHECK(CheckStopReason(@"presentation:invalid-acquired-drawable",FG::FailureReason::DrawableSize));
    return true;
}
static bool TestDrawableMismatchOnlyStopsLiveSession(){
    for (Phase phase : {Phase::Idle, Phase::CapWait, Phase::Draining, Phase::Finished})
        CHECK(!ShouldStopForProductDrawable(phase,false));
    for (Phase phase : {Phase::Scan, Phase::Active}) {
        CHECK(ShouldStopForProductDrawable(phase,false));
        CHECK(!ShouldStopForProductDrawable(phase,true));
    }
    return true;
}
static bool TestDrawableSizeWaitIsBounded(){
    const CGSize missing = {0,0}, unsupported = {3550.5,2220}, supported = {3024,1890};
    CHECK(AwaitingSupportedDrawable(missing, 0.0, 30.0));
    CHECK(AwaitingSupportedDrawable(unsupported, 29.9, 30.0));
    CHECK(!AwaitingSupportedDrawable(unsupported, 30.0, 30.0));
    CHECK(!AwaitingSupportedDrawable(supported, 1.0, 30.0));
    CHECK(ProductDrawableSizeSupported({3550,2220}));
    CHECK(ProductDrawableSizeSupported({3928,2466}));
    CHECK(!ProductDrawableSizeSupported({8193,2466}));
    CHECK(!ProductDrawableSizeSupported({3928,NAN}));
    return true;
}
static bool TestDrawableAndFieldResizeRearmWithoutPermanentFailure(){
    State s;s.layer=[FGFixtureLayer new];s.layer.drawableSize=CGSizeMake(3550,2220);
    CHECK(CheckProductDrawableLocked(s)&&s.phase==Phase::Active);
    s.layer.drawableSize=CGSizeMake(3928,2466);
    CHECK(!CheckProductDrawableLocked(s)&&s.phase==Phase::Draining);
    CHECK(s.productController.state()==FG::State::Arming&&s.productController.value.fallbackCount==0);
    CHECK(s.productWaitingForDrawableSize&&[s.productRearmReason isEqual:@"drawable-size-changed"]);
    CHECK(!s.failure&&!collecting.load()&&g_ufrFGProducerLimit.load()==0&&g_ufrFGVSyncLimit.load()==-1);
    State field;
    RearmProductLocked(field,@"render-field-size-changed");
    CHECK(field.phase==Phase::Draining&&[field.productRearmReason isEqual:@"render-field-size-changed"]);
    CHECK(field.productController.state()==FG::State::Arming&&field.productController.value.fallbackCount==0);
    return true;
}
static bool TestRearmBudgetRequiresHealthyDrawableCadence(){
    State unhealthy;
    unhealthy.productTransientPresentationRearms=2;
    NSMutableArray* slow=[NSMutableArray array];
    NSMutableArray* healthy=[NSMutableArray array];
    for(unsigned index=0;index<180;index++){
        NSString* kind=index%2?@"generated":@"real";
        [slow addObject:@{@"kind":kind,@"actualPresentedHostTime":@(90+index/60.0)}];
        [healthy addObject:@{@"kind":kind,@"actualPresentedHostTime":@(98+index/120.0)}];
    }
    unhealthy.terminalPresentation=@{@"observations":slow};
    UpdateProductStatsLocked(unhealthy,unhealthy.terminalPresentation);
    CHECK(unhealthy.productTransientPresentationRearms==2);
    State recovered;
    recovered.productTransientPresentationRearms=2;
    recovered.terminalPresentation=@{@"observations":healthy};
    UpdateProductStatsLocked(recovered,recovered.terminalPresentation);
    CHECK(recovered.productTransientPresentationRearms==0);
    return true;
}
static bool TestProductIgnoresAuxiliaryDrawableLayers(){
    for (Phase phase : {Phase::Scan, Phase::Active, Phase::Draining}) {
        CHECK(!AcceptProductDrawableLayer(phase, true, false));
        CHECK(AcceptProductDrawableLayer(phase, true, true));
    }
    for (Phase phase : {Phase::Idle, Phase::CapWait, Phase::Finished})
        CHECK(AcceptProductDrawableLayer(phase, true, false));
    return true;
}
static bool TestNewSessionClearHelper(){
    State s;s.terminalPresentation=SnapshotFor(9);
#ifdef UFR_HAS_TERMINAL_CLEAR
    ClearTerminalPresentationLocked(s);
#endif
    CHECK(s.terminalPresentation==nil);
    CHECK([CurrentPresentation(s) count]==0);
    return true;
}
int main(){@autoreleasepool{
    bool okay=true;
    okay=TestUIAdmissionUsesFourSlots()&&okay;
    okay=TestTerminalSnapshotForPresenterModes()&&okay;
    okay=TestProductStatusUsesTerminalPresentation()&&okay;
    okay=TestProductStatusUsesOneAggregateSnapshot()&&okay;
    okay=TestProductFITimingBreakdown()&&okay;
    okay=TestProductMatchedSourceHealth()&&okay;
    okay=TestProductWaitTransitions()&&okay;
    okay=TestProductDisplayRateFollowsProducerBudget()&&okay;
    okay=TestStopReasonClassification()&&okay;
    okay=TestDrawableMismatchOnlyStopsLiveSession()&&okay;
    okay=TestDrawableSizeWaitIsBounded()&&okay;
    okay=TestDrawableAndFieldResizeRearmWithoutPermanentFailure()&&okay;
    okay=TestRearmBudgetRequiresHealthyDrawableCadence()&&okay;
    okay=TestProductIgnoresAuxiliaryDrawableLayers()&&okay;
    okay=TestNewSessionClearHelper()&&okay;
    if(okay)std::puts("PASS terminal presentation snapshot, product counters, session isolation, and stop classification");
    return okay&&failures==0?0:1;
}}
'''


def extract_function(source: str, signature: str):
    start = source.find(signature)
    if start < 0:
        return None
    brace = source.find("{", start)
    depth = 0
    quote = None
    escaped = False
    line_comment = block_comment = False
    i = brace
    while i < len(source):
        c = source[i]
        n = source[i + 1] if i + 1 < len(source) else ""
        if line_comment:
            if c == "\n":
                line_comment = False
        elif block_comment:
            if c == "*" and n == "/":
                block_comment = False
                i += 1
        elif quote:
            if escaped:
                escaped = False
            elif c == "\\":
                escaped = True
            elif c == quote:
                quote = None
        elif c == "/" and n == "/":
            line_comment = True
            i += 1
        elif c == "/" and n == "*":
            block_comment = True
            i += 1
        elif c in ("\"", "'"):
            quote = c
        elif c == "{":
            depth += 1
        elif c == "}":
            depth -= 1
            if depth == 0:
                end = i + 1
                suffix = end
                while suffix < len(source) and source[suffix] in " \t":
                    suffix += 1
                if suffix < len(source) and source[suffix] == ";":
                    end = suffix + 1
                return source[start:end]
        i += 1
    raise ValueError("unterminated function: " + signature)


def required(source: str, signature: str) -> str:
    result = extract_function(source, signature)
    if result is None:
        raise ValueError("production function not found: " + signature)
    return result


def production_fixtures(source: str):
    status = required(source, "static UFRFG_AVAILABLE NSDictionary* StatusLocked(State& s,bool detailed) {")
    body = status.split("{", 1)[1].rsplit("}", 1)[0]
    expression = body.split('@"presentation":', 1)[1].split('@"frames"', 1)[0].rstrip().rstrip(',').strip()
    slot_expression = body.split('@"slotBusy":', 1)[1].split(',@"uiFullGPUChecks"', 1)[0].strip()
    optional = lambda sig: extract_function(source, sig) or ""
    captures = [optional("static UFRFG_AVAILABLE NSDictionary* PresentationStatus(State& s) {")]
    captures += [optional("static UFRFG_AVAILABLE NSDictionary* DetailedPresentationStatusLocked(State& s) {")]
    captures += [optional("static UFRFG_AVAILABLE void CaptureTerminalPresentationLocked(State& s) {")]
    captures += [optional("static UFRFG_AVAILABLE void ClearTerminalPresentationLocked(State& s) {")]
    captures = "\n".join(x for x in captures if x)
    classify = optional("static UFRFG_AVAILABLE FG::FailureReason ProductFailureReason(NSString* reason) {")
    present = (ROOT / "tools/UFRFramePresent.hpp").read_text()
    drawable_policy = required(present, "inline bool ProductDrawableSizeSupported(CGSize size) {")
    stop = "namespace UFRFramePresentV1 {\n" + drawable_policy + "\n}\n"
    stop += "\n".join(required(source, signature) for signature in (
        "static bool ProductDrawableSizeSupported(CGSize size) {",
        "static bool AwaitingSupportedDrawable(CGSize size, double time, double deadline) {",
        "static bool ShouldStopForProductDrawable(Phase phase, bool sizeMatches) {",
        "static bool AcceptProductDrawableLayer(Phase phase, bool hasLayer, bool sameLayer) {",
        "static UFRFG_AVAILABLE void StopLocked(State& s,NSString* reason) {",
        "static UFRFG_AVAILABLE void RearmProductLocked(State& s,NSString* reason) {",
        "static UFRFG_AVAILABLE bool CheckProductDrawableLocked(State& s) {",
    ))
    products = []
    for sig in (
        "static unsigned UISlotCapacity(bool composited, size_t templateCount) {",
        "static bool AnyUISlotBusy(const bool (&busy)[kMaximumUISlots]) {",
        "static void ClearUISlots(bool (&busy)[kMaximumUISlots]) {",
        "static bool ProductActivityRecent(double timestamp, double now) {",
        "enum class ProductCapWaitAction { Ready, Retry, Fail };",
        "static ProductCapWaitAction ProductCapWaitActionFor(bool productMode,bool hookReady,bool cameraReady,",
        "static double ProductRate(std::vector<double>& values,double now) {",
        "static bool ProductStatusCacheFresh(double now,double cachedAt) {",
        "static double ProductPercentile(const std::vector<double>& values,double percentile) {",
        "static UFRFG_AVAILABLE void ClearProductMeasurements(State& s) {",
        "static NSDictionary* ProductTimingSummaryDictionary(const UFRFramePacerV1::TimingSummary& summary) {",
        "static unsigned ProductGridFPS(unsigned displayMax,int producerFPS) {",
        "static unsigned ProductDisplayMaxFPS() {",
        "static UFRFG_AVAILABLE void UpdateProductStatsLocked(State& s,NSDictionary* presentation) {",
        "static UFRFG_AVAILABLE NSDictionary* ProductStatusLocked(State& s) {",
    ):
        products.append(required(source, sig))
    product_poll = required(source, "static UFRFG_AVAILABLE void ProductPollLocked(State& s) {")
    source_health = product_poll.split("const bool sourceActive=", 1)[1].split(
        "if(s.productController.state()==FG::State::Arming&&s.phase==Phase::Scan", 1)[0]
    products.append("static void ApplyMatchedSourceHealth(State& s,UFRFrameGenControllerV1::Input& input,double now) {\n"
                    "const bool sourceActive=" + source_health + "}")
    scan_timeout = required(source, "if(s.phase==Phase::Scan&&timeoutNow>s.deadline) {")
    products.append("static void ApplyScanTimeout(State& s,double timeoutNow) {\n" + scan_timeout + "\n}")
    fi_timing = "\n".join(required(source, sig) for sig in (
        "static double ProductTimingDeltaMs(double begin,double end) {",
        "static UFRFG_AVAILABLE void AddProductFITimingLocked(State& s,double commitHost,double gpuStart,double gpuEnd,double callbackHost,double readyHost) {",
    ))
    return expression, slot_expression, captures, classify, stop, "\n".join(products), fi_timing


def session_checks(source: str):
    clear_call = "ClearTerminalPresentationLocked(s);"
    product_begin = required(source, "static UFRFG_AVAILABLE void BeginProductSessionLocked(State& s, bool keepDrawableObservation=false) {")
    poll = required(source, "static UFRFG_AVAILABLE void PollInternal(const void* spatialKey) {")
    product_poll = required(source, "static UFRFG_AVAILABLE void ProductPollLocked(State& s) {")
    window_grid = required(source, "static unsigned ProductLayerDisplayHz(CAMetalLayer* layer) {")
    drain = poll.split("if(s.phase==Phase::Draining", 1)[1].split("if(s.phase==Phase::CapWait", 1)[0]
    gate = drain.find("if(!pending&&!borrowed)")
    capture = drain.find("CaptureTerminalPresentationLocked(s);")
    reset = drain.find("s.offscreenSourceFactory=nil;s.offscreenPresenter.reset()")
    request_start = poll.find("s.scheduler.reset();s.completionPresenter.reset();s.offscreenSourceFactory=nil;s.offscreenPresenter.reset();s.stream.reset();")
    clear_request = poll.find(clear_call, request_start - 400 if request_start >= 0 else 0)
    finite_start = poll.find("const bool display=[q[@\"mode\"] isEqual:@\"present\"];")
    finite_region = poll[finite_start:request_start] if finite_start >= 0 and request_start >= 0 else ""
    return {
        "drainCaptureAfterRealReleaseGate": gate >= 0 and capture > gate and reset > capture,
        "drainWaitsForIndependentFI": "&&!s.productFIPending&&" in poll,
        "confirmedLayerReplacementAdoptedOnlyAfterDrain": reset < drain.find("s.layer=s.replacementDrawableLayer"),
        "displayPeriodChangeRearms": 'RearmProductLocked(s,@"display-refresh-rate-changed")' in product_poll,
        "windowRefreshUsesProducerGridCap": "return ProductGridFPS(" in window_grid,
        "zeroCandidateAndGeneratedCountsAreValid": "input.generationCountersValid=true" in product_poll,
        "productWaitsForMatchedSourceBeforeStartingUIScan":
            0 <= poll.find("if(s.productMode&&!s.fieldDimensionsObserved)return;") <
            poll.find("if(!ArmUIScanLocked(s,spatialKey))"),
        "capWaitSplitsHookAndCamera":
            "const bool hookReady=InstallRenderHook();" in poll and
            "const bool cameraReady=hookReady&&ReadCamera(s);" in poll,
        "cameraWaitRenewsWithoutPermanentFailure":
            "if(hookReady)s.productCapDeadline=capNow+30.0;" in poll and
            'hookReady?@"live-camera-unavailable":@"native-render-hook-unavailable"' in poll,
        "hookFailureStillFailsFast": '@"native-render-hook-unavailable"' in poll,
        "productSessionClearsTerminalState": product_begin.find(clear_call) >= 0 and product_begin.find(clear_call) < product_begin.find("s.tag=@\"fg-product\""),
        "finiteSessionClearsTerminalState": clear_call in finite_region,
        "finiteClearBeforePresenterReset": clear_request >= 0 and clear_request < request_start,
        "terminalClearEncapsulated": source.count("s.terminalPresentation=nil") <= 1,
    }


def ui_slot_checks(source: str):
    status = required(source, "static UFRFG_AVAILABLE NSDictionary* StatusLocked(State& s,bool detailed) {")
    product_begin = required(source, "static UFRFG_AVAILABLE void BeginProductSessionLocked(State& s, bool keepDrawableObservation=false) {")
    poll = required(source, "static UFRFG_AVAILABLE void PollInternal(const void* spatialKey) {")
    before_final = required(source, "static UFRFG_AVAILABLE void BeforeFinal(id<MTLCommandBuffer> cb,MTLRenderPassDescriptor* d) {")
    completion_signature = "static UFRFG_AVAILABLE void SourceGPUComplete(std::shared_ptr<Frame> frame,id<MTLCommandBuffer> buffer,"
    completion_start = source.find(completion_signature)
    completion_start = source.find(completion_signature, completion_start + 1)
    completion = extract_function(source[completion_start:], completion_signature) if completion_start >= 0 else None
    if completion is None:
        raise ValueError("production function not found: " + completion_signature)
    any_busy = required(source, "static bool AnyUISlotBusy(const bool (&busy)[kMaximumUISlots]) {")
    clear_slots = required(source, "static void ClearUISlots(bool (&busy)[kMaximumUISlots]) {")
    status_start = status.find('@"slotBusy":')
    status_end = status.find('@"uiFullGPUChecks"', status_start)
    status_slots = status[status_start:status_end] if 0 <= status_start < status_end else ""
    return {
        "constantIsFour": "static constexpr unsigned kMaximumUISlots=4;" in source,
        "stateStoresFourSlots": "bool busy[kMaximumUISlots]{}" in source,
        "statusExportsWholeSlotArray": bool(status_slots) and
            all(("s.busy[%d]" % slot) in status_slots for slot in range(4)),
        "anyBusyHelperScansWholeArray":
            "for(bool inFlight:busy)" in any_busy and "if(inFlight)return true;" in any_busy,
        "clearHelperResetsWholeArray": "for(bool& inFlight:busy)inFlight=false;" in clear_slots,
        "productBeginClearsWholeArray": "ClearUISlots(s.busy);" in product_begin,
        "requestResetClearsWholeArray": "ClearUISlots(s.busy);" in poll,
        "legacyTwoSlotClearRemoved": "s.busy[0]=s.busy[1]=false" not in source,
        "drainingUsesWholeArrayBusyGate": "!AnyUISlotBusy(s.busy)" in poll,
        "slotRequestUsesBoundedCapacity":
            "const unsigned slotCount=UISlotCapacity(" in before_final and
            "while(slot<slotCount&&s.busy[slot])" in before_final,
        "completionReleasesOwnedSlot": "s.busy[frame->slot]=false;" in completion,
    }


def completion_checks(source: str):
    commit = required(source, "static void Commit(id object) {")
    publish = required(source, "static UFRFG_AVAILABLE double PublishProductFIReadyLocked(State& s,Frame& frame) {")
    store = publish.find("frame.fiReady->store(true,std::memory_order_release);")
    ready = publish.find("const double readyHost=Now();")
    timing = publish.find("frame.fiTiming->readinessHost=readyHost;")
    signal = commit.find("[fiCB encodeSignalEvent:fiEvent value:fiEventValue]")
    submitted = commit.find("[fiCB commit]")
    event_ready = commit.find("PublishProductFIReadyLocked(s,*frame);")
    failed = commit.find("timing->gpuFailed.store(true,std::memory_order_release)")
    unblock = commit.find("fiEvent.signaledValue=fiEventValue;")
    present = required(source, "static bool Present(id cb,id drawable,unsigned kind,double value) {")
    return {
        "readyCapturedAfterReleaseStore": store >= 0 and ready > store,
        "readinessRecordedFromCapturedReady": timing > ready,
        "aggregateUsesCapturedCallbackAndCPUReady": "callbackHost,cpuReadyHost);" in commit,
        "eventReadinessPublishedOnlyAfterSignalAndSubmit": 0 <= signal < submitted < event_ready,
        "noEventFallsBackToGPUCompletion": "okay&&!fiEvent?PublishProductFIReadyLocked" in commit,
        "GPUFailureFlagBeforeCPUUnblock": 0 <= failed < unblock,
        "fiLeaseReleasedInTerminalCallback": 0 <= commit.find("independentLease.reset()") < submitted,
        "candidateFenceBeforeConsume": 0 <= present.find("PrepareProductFITimingLocked(s,*frame,true)") < present.find("->consume("),
    }


def perspective_checks(source: str):
    marker = "NSError* error=nil;bool okay=false;"
    gate_signature = "const float fieldAspect=float(frame->source.fieldWidth)"
    gate_start = source.find(gate_signature)
    gate_end = source.find(marker, gate_start if gate_start >= 0 else 0)
    gate = source[gate_start:gate_end] if 0 <= gate_start < gate_end else ""
    invalid = gate.find('@"invalid-gpu-perspective"')
    reset = gate.find("s.stream->reset();")
    counted = gate.find("NoteProductHistoryResetLocked(s,true);")
    valid = gate.find("const bool validProjection=")
    validity = gate.find("NoteProductProjectionValidityLocked(s,validProjection);")
    live_planes = gate.find(
        "LiveGPUReversedZPlanes(camera.viewToClip,s.farPlane,&liveNear,&liveFar);")
    live_plane_apply = gate.find("camera.nearPlane=liveNear;camera.farPlane=liveFar;")
    return {
        "extractionBoundaryRetained": marker in source,
        "historyResetMarkerRetained": "static UFRFG_AVAILABLE void NoteProductHistoryResetLocked(State& s,bool unexpected) {" in source,
        "projectionValidityMarkerRetained":
            "static UFRFG_AVAILABLE void NoteProductProjectionValidityLocked(State& s,bool valid) {" in source,
        "projectionValidityTrackedBeforeRejection": 0 <= valid < validity < invalid,
        "projectionRecoveryClearsMalformedStreak":
            "if(valid&&s.productPreviousProjectionInvalid)s.productHistoryDiscontinuities=0;" in source,
        "projectionValidityClearedOnNewSession":
            "s.productHistoryEpisode=0;s.productPreviousProjectionInvalid=false;" in source,
        "gpuGateUsesRealPerspective": gate_start >= 0 and "LiveGPUVerticalFOV(camera.viewToClip,fieldAspect)" in gate,
        "gpuGateRecoversLiveReversedZPlanes": live_planes >= 0,
        "livePlanesAppliedBeforeProjectionValidation": 0 <= live_planes < live_plane_apply < valid,
        "projectionValidationUsesLiveReverseZPlanes": "validPlanes&&std::isfinite(camera.fieldOfViewDegrees)" in gate and
            "FI::Existing::ProjectionMatchesCamera(camera)" in gate,
        "invalidGpuPerspectiveRejectedAndCounted": 0 <= invalid < reset < counted,
        "projectionChangeCountsOnlyOrdinalRegressionAsUnexpected":
            "NoteProductHistoryResetLocked(s,ordinalRegression&&!pathBreak);" in source,
        "explicitSourceResetUnifiedIntoPathBreak":
            "const bool pathBreak=frame->source.path!=s.lastFrozenPath||frame->source.reset;" in source,
        "nonProductSourceResetStillStops": "frame->source.reset&&s.selected&&!s.productMode" in source,
        "cameraRefreshFlagRemoved": "productCameraRefreshRequested" not in source,
        "projectionResetStubRemoved": "productProjectionReset" not in source,
    }


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--report", type=Path, default=Path("/tmp/ufr-game-fg-terminal-regression.json"))
    args = parser.parse_args()
    source = BRIDGE.read_text()
    expression, slot_expression, captures, classifier, stop, products, fi_timing = production_fixtures(source)
    has_capture = "CaptureTerminalPresentationLocked" in captures
    has_clear = "ClearTerminalPresentationLocked" in captures
    fixture = FIXTURE.replace("PRODUCTION_CAPTURE_HELPERS", captures)
    fixture = fixture.replace("PRODUCTION_CLASSIFIER", classifier)
    fixture = fixture.replace("PRODUCTION_STOP", stop)
    fixture = fixture.replace("PRODUCTION_PRODUCT_HELPERS", products)
    fixture = fixture.replace("PRODUCTION_FI_TIMING_HELPERS", fi_timing)
    fixture = fixture.replace("PRESENTATION_EXPRESSION", expression)
    fixture = fixture.replace("UI_SLOT_BUSY_EXPRESSION", slot_expression)
    fixture = fixture.replace("#define UFRFG_AVAILABLE", "#define UFRFG_AVAILABLE\n" +
                              ("#define UFR_HAS_TERMINAL_CAPTURE 1\n" if has_capture else "") +
                              ("#define UFR_HAS_TERMINAL_CLEAR 1\n" if has_clear else ""))
    session = session_checks(source)
    ui_slots = ui_slot_checks(source)
    completion = completion_checks(source)
    perspective = perspective_checks(source)
    runs = []
    common = ["xcrun", "clang++", "-std=c++17", "-fobjc-arc", "-fblocks", "-Wall", "-Wextra", "-Werror",
              "-I", str(ROOT / "tools"),
              "-Wno-unused-function"]
    with tempfile.TemporaryDirectory(prefix="ufr-fg-terminal-") as temp:
        work = Path(temp)
        fixture_path = work / "fixture.mm"
        fixture_path.write_text(fixture)
        for name, flags in (("O0", ["-O0"]), ("O2", ["-O2"]),
                            ("ASanUBSan", ["-O1", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"])):
            binary = work / name
            command = common + flags + [str(fixture_path), "-framework", "Foundation", "-framework", "CoreGraphics", "-o", str(binary)]
            built = subprocess.run(command, capture_output=True, text=True, timeout=60)
            row = {"name": name, "compileExit": built.returncode, "compilerOutput": (built.stdout + built.stderr)[-6000:]}
            if built.returncode == 0:
                executed = subprocess.run([str(binary)], capture_output=True, text=True, timeout=20)
                row.update(runExit=executed.returncode, stdout=executed.stdout, stderr=executed.stderr)
            row["passed"] = built.returncode == 0 and row.get("runExit") == 0
            runs.append(row)
            print(name, "PASS" if row["passed"] else "FAIL",
                  "compile=" + str(row["compileExit"]), "run=" + str(row.get("runExit", "not-run")))
        syntax = subprocess.run(common + ["-target", "arm64-apple-ios15.0-macabi", "-fsyntax-only", str(fixture_path)],
                                capture_output=True, text=True, timeout=60)
        runs.append({"name": "CatalystSyntax", "compileExit": syntax.returncode,
                     "compilerOutput": syntax.stdout + syntax.stderr, "passed": syntax.returncode == 0})
        print("CatalystSyntax", "PASS" if syntax.returncode == 0 else "FAIL")
    passed = (all(row["passed"] for row in runs) and all(session.values()) and
              all(ui_slots.values()) and all(completion.values()) and all(perspective.values()))
    result = {
        "schema": "ufr.game-fg-terminal-regression.v2",
        "scope": "CPU-only extracted bridge behavior, including real-GPU perspective gate structure and malformed-GPU classification; no game launch, Metal device, GPU, or display claim",
        "bridgeSHA256": hashlib.sha256(source.encode()).hexdigest(),
        "productionFunctions": ["StatusLocked presentation expression", "StopLocked", "ProductStatusLocked",
                                "UpdateProductStatsLocked", "invalid GPU perspective gate",
                                "terminal capture/clear helpers when present"],
        "sessionChecks": session,
        "uiSlotChecks": ui_slots,
        "completionChecks": completion,
        "perspectiveChecks": perspective,
        "runs": runs,
        "passed": passed,
    }
    args.report.write_text(json.dumps(result, ensure_ascii=False, indent=2) + "\n")
    print(json.dumps(result, ensure_ascii=False, indent=2))
    return 0 if passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
