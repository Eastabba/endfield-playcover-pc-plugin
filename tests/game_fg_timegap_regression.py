#!/usr/bin/env python3
"""Execute the bridge's actual pre-freeze fragment against the real FI Policy.

Only the Metal-encoding boundary is replaced by an adapter to the production
CPU state machine. No device, GPU callback, presentation or pixel is simulated
as successful. This catches missing/wrong history-reset decisions, budget or
deadline renewal, and recovery that conceals an unfinished previous source.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
BRIDGE = ROOT / "tools/UFRGameFrameBridge.hpp"

HARNESS = r'''
#include "UFRGameFrameInterpolationStream.hpp"
#include <cstdio>
#include <memory>
#define UFR_GAME_FG_BRIDGE_API 1
namespace FI=UFRGameFrameInterpolationStreamV1;
namespace UFRGameFrameInterpolationStreamV1::Detail {
using UFRGameFrameInterpolationV1::Detail::LiveGPUReversedZPlanes;
}
struct UFRProbeScope { ~UFRProbeScope(){} };
#define CHECK(x) do {if(!(x)){std::fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x);return false;}}while(0)
struct PolicyBoundary {
    FI::Detail::Policy policy;
    FI::Detail::Reservation reservation;
    FI::Reject rejection=FI::Reject::None;
    FI::CameraSnapshot previousCamera{},currentCamera{};
    uintptr_t queue=101,lastCB=0;
    double now=100.1;
    unsigned resets=0;
    bool history=false;
    void reset(){policy.reset();history=false;++resets;}
    bool freeze(uintptr_t cb,uintptr_t,uintptr_t,uintptr_t,const FI::CameraSnapshot& camera,
                uint64_t ordinal,double time,std::shared_ptr<FI::Ticket>*,NSError**) {
        if(!FI::Existing::SaneCamera(camera)){rejection=FI::Reject::InvalidSource;return false;}
        FI::Detail::Source source;
        source.commandBuffer=cb;source.queue=queue;source.ordinal=ordinal;source.time=time;source.now=now;
        source.projectionContinuous=!history||FI::Detail::SameProjection(previousCamera,camera);
        rejection=policy.freeze(source,&reservation);currentCamera=camera;lastCB=cb;
        return rejection==FI::Reject::None;
    }
    bool finish(){
        rejection=policy.finish(reservation.token,lastCB,now);
        if(rejection!=FI::Reject::None)return false;
        history=true;previousCamera=currentCamera;return true;
    }
};
struct Source {uint64_t frame=0;double time=0;uintptr_t path=901;bool reset=false;
    NSUInteger fieldWidth=FI::kFieldWidth,fieldHeight=FI::kFieldHeight;};
struct Frame {Source source;uintptr_t depth=2,motion=3;std::shared_ptr<FI::Ticket> ticket;std::shared_ptr<std::atomic<bool>> fiReady;};
struct State {
    std::unique_ptr<PolicyBoundary> stream=std::make_unique<PolicyBoundary>();
    NSUInteger colorWidth=FI::kColorWidth,colorHeight=FI::kColorHeight;
    float nearPlane=.1f,farPlane=10000,fov=58,aspect=FI::kColorWidth/float(FI::kColorHeight);
    uintptr_t cameraID=77;
    uint64_t lastFrozenOrdinal=0,lastFinishedOrdinal=0;
    double lastFrozenTime=0,maximumResetSourceGapSeconds=0;
    uintptr_t lastFrozenPath=0;
    FI::CameraSnapshot lastFrozenCamera{};
    NSDictionary* projectionGateRejection=nil;
    unsigned historyResetCount=0;
    unsigned rejected=0,selected=0;
    __strong NSDictionary* lastHistoryReset=nil;
    bool pendingUISlotSkip=false;
    bool productMode=false;
    bool productInWarmup=false;
    bool productPreviousProjectionInvalid=false;
    uint64_t productHistoryEpisode=0;
    unsigned productHistoryDiscontinuities=0;
};
/*ACTUAL_HISTORY_RESET*/
static void StopLocked(State&,NSString*){}
static FI::CameraSnapshot Camera(float fov=58){
    FI::CameraSnapshot c;c.worldToView=matrix_identity_float4x4;
    c.nearPlane=.1f;c.farPlane=10000;c.aspectRatio=float(FI::kColorWidth)/float(FI::kColorHeight);
    c.depthReversed=true;c.continuityID=123;c.jitterPixelsX=c.jitterPixelsY=0;
    const float y=1/std::tan(fov*float(M_PI)/360);
    const float range=c.farPlane-c.nearPlane;
    c.viewToClip.columns[0]=simd_float4{y/c.aspectRatio,0,0,0};
    c.viewToClip.columns[1]=simd_float4{0,-y,0,0};
    c.viewToClip.columns[2]=simd_float4{0,0,c.nearPlane/range,-1};
    c.viewToClip.columns[3]=simd_float4{0,0,c.nearPlane*c.farPlane/range,0};
    c.fieldOfViewDegrees=FI::Existing::LiveGPUVerticalFOV(c.viewToClip,c.aspectRatio);
    return c;
}
static FI::CameraSnapshot UltimateCamera(){
    FI::CameraSnapshot c;c.worldToView=matrix_identity_float4x4;
    c.nearPlane=.01f;c.farPlane=5000;c.aspectRatio=2662.f/1664.f;
    c.depthReversed=true;c.continuityID=123;c.jitterPixelsX=c.jitterPixelsY=0;
    c.viewToClip.columns[0]=simd_float4{1.62061727f,0,0,0};
    c.viewToClip.columns[1]=simd_float4{0,-2.59259796f,0,0};
    c.viewToClip.columns[2]=simd_float4{0,0,2.e-6f,-1};
    c.viewToClip.columns[3]=simd_float4{0,0,static_cast<float>(0.010000019334256649),0};
    c.fieldOfViewDegrees=FI::Existing::LiveGPUVerticalFOV(c.viewToClip,c.aspectRatio);
    return c;
}
static bool Boundary(State& s,Frame* frame,FI::CameraSnapshot camera,uintptr_t cb){
    uintptr_t color=1;
/*ACTUAL_PERSPECTIVE_GATE*/
/*ACTUAL_BRIDGE_FRAGMENT*/
    return okay;
}
static void Frozen(State& s,const Frame& f,const FI::CameraSnapshot& c,bool finished){
    (void)c;
    s.lastFrozenOrdinal=f.source.frame;s.lastFrozenTime=f.source.time;
    s.lastFrozenPath=f.source.path;s.lastFrozenCamera=s.stream->currentCamera;
    if(finished)s.lastFinishedOrdinal=f.source.frame;
}
static bool Seed(State& s,unsigned budget=5,bool finish=true,float fov=58){
    CHECK(s.stream->policy.arm(budget,30,100)==FI::Reject::None);
    Frame f;f.source={7,5,901,false};auto c=Camera(fov);
    CHECK(Boundary(s,&f,c,201));CHECK(s.stream->reservation.kind==FI::FrameKind::Seed);
    if(finish)CHECK(s.stream->finish());Frozen(s,f,c,finish);return true;
}
static bool StreamLimitsMatchFourSourceDesign(){
    CHECK(FI::kMaximumPendingSources==4);
    CHECK(FI::kMaximumOwnBytes==UINT64_C(768)*1024*1024);
    CHECK(UFRGameFrameInterpolationV1::kMaximumPooledTextures==12);
    return true;
}
static bool RecoverAndRewarmWithoutRenewingBudget(){
    State s;CHECK(Seed(s));Frame f;f.source={8,5.1006278749962803,901,false};auto c=Camera();
    CHECK(Boundary(s,&f,c,202));
    CHECK(s.historyResetCount==1&&s.stream->resets==1);
    CHECK(s.stream->reservation.kind==FI::FrameKind::Seed);
    CHECK(s.stream->reservation.previousOrdinal==0&&s.stream->reservation.deltaTime==0);
    CHECK(s.stream->finish());Frozen(s,f,c,true);
    const FI::FrameKind kinds[]={FI::FrameKind::Warmup,FI::FrameKind::Warmup,FI::FrameKind::Candidate};
    for(unsigned i=0;i<3;i++){
        ++f.source.frame;f.source.time+=.015625;
        CHECK(Boundary(s,&f,c,203+i));CHECK(s.stream->reservation.kind==kinds[i]);
        CHECK(s.stream->finish());Frozen(s,f,c,true);
    }
    ++f.source.frame;f.source.time+=.015625;
    CHECK(!Boundary(s,&f,c,206));CHECK(s.stream->rejection==FI::Reject::Exhausted);
    CHECK(s.historyResetCount==1);return true;
}
static bool NormalDeltaKeepsHistory(){
    State s;CHECK(Seed(s));Frame f;f.source={8,5.015625,901,false};
    CHECK(Boundary(s,&f,Camera(),202));CHECK(s.stream->reservation.kind==FI::FrameKind::Warmup);
    CHECK(s.historyResetCount==0&&s.stream->resets==0);return true;
}
static bool ProductSub100msKeepsHistory(){
    State s;s.productMode=true;CHECK(Seed(s));Frame f;f.source={8,5.080000,901,false};
    CHECK(Boundary(s,&f,Camera(),202));CHECK(s.historyResetCount==0&&s.stream->resets==0);
    CHECK(s.stream->reservation.deltaTime>.079&&s.stream->reservation.deltaTime<.081);return true;
}
static bool ProductOrdinalGapWithSaneTimeKeepsHistory(){
    State s;s.productMode=true;CHECK(Seed(s));Frame f;f.source={9,5.033333333333,901,false};
    CHECK(Boundary(s,&f,Camera(),202));
    CHECK(s.historyResetCount==0&&s.stream->resets==0);
    CHECK(s.stream->reservation.kind==FI::FrameKind::Warmup);
    CHECK(s.stream->reservation.previousOrdinal==7);
    CHECK(s.stream->reservation.deltaTime>.033&&s.stream->reservation.deltaTime<.034);
    return true;
}
static bool UIOrdinalSkipReseedsOnlyAfterFinishedSource(){
    State s;CHECK(Seed(s));Frame f;f.source={9,5.03,901,false};auto c=Camera();s.pendingUISlotSkip=true;
    CHECK(Boundary(s,&f,c,202));CHECK(s.stream->resets==1&&s.historyResetCount==1);
    CHECK([s.lastHistoryReset[@"reason"] isEqual:@"ui-slot-skip"]);
    CHECK(s.stream->reservation.kind==FI::FrameKind::Seed&&s.stream->reservation.previousOrdinal==0);
    CHECK(s.stream->finish());Frozen(s,f,c,true);
    State pending;CHECK(Seed(pending,5,false));Frame p; p.source={9,5.03,901,false};pending.pendingUISlotSkip=true;
    CHECK(!Boundary(pending,&p,Camera(),202));CHECK(pending.stream->rejection==FI::Reject::MissingFinish);
    CHECK(pending.stream->resets==0&&pending.historyResetCount==0);
    State path;path.productMode=true;CHECK(Seed(path));Frame q;q.source={9,5.03,902,false};path.pendingUISlotSkip=true;
    CHECK(Boundary(path,&q,Camera(),202));CHECK(path.stream->resets==1&&path.historyResetCount==1);
    CHECK(path.stream->reservation.kind==FI::FrameKind::Seed);
    State projection;projection.productMode=true;CHECK(Seed(projection));Frame r;r.source={9,5.03,901,false};
    auto different=Camera(68);projection.pendingUISlotSkip=true;
    CHECK(Boundary(projection,&r,different,202));CHECK(projection.stream->resets==1&&projection.historyResetCount==1);
    CHECK(projection.stream->reservation.kind==FI::FrameKind::Seed);
    return true;
}
static bool DoNotHideOtherDiscontinuities(){
    for(unsigned variant=0;variant<8;variant++){
        State s;CHECK(Seed(s));Frame f;f.source={8,5.1006278749962803,901,false};auto c=Camera();
        switch(variant){
            case 0:f.source.frame=6;break;
            case 1:f.source.reset=true;break;
            case 2:c.viewToClip.columns[0].x=2;break;
            case 3:c.viewToClip.columns[2].x=.02f;break;
            case 4:f.source.time=5;break;
            case 5:f.source.time=INFINITY;break;
            case 6:f.source.time=NAN;break;
            case 7:c.worldToView.columns[0].x=NAN;break;
        }
        CHECK(!Boundary(s,&f,c,202));CHECK(s.stream->resets==0&&s.historyResetCount==0);
    }
    State path;path.productMode=true;CHECK(Seed(path));Frame pathFrame;pathFrame.source={8,5.03,902,false};
    CHECK(Boundary(path,&pathFrame,Camera(),202));CHECK(path.stream->resets==1&&path.historyResetCount==1);
    State pending;CHECK(Seed(pending,5,false));Frame f;f.source={8,5.0506278749962803,901,false};
    CHECK(!Boundary(pending,&f,Camera(),202));
    CHECK(pending.stream->rejection==FI::Reject::MissingFinish&&pending.stream->resets==0);
    return true;
}
static bool OriginalDeadlineAndQueueStillEnforced(){
    State late;CHECK(Seed(late));late.stream->now=130.001;Frame f;f.source={8,5.1006278749962803,901,false};
    CHECK(!Boundary(late,&f,Camera(),202));CHECK(late.stream->rejection==FI::Reject::Expired);
    State queue;CHECK(Seed(queue));queue.stream->queue=102;
    CHECK(!Boundary(queue,&f,Camera(),202));CHECK(queue.stream->rejection==FI::Reject::QueueChanged);
    return true;
}
static bool BattleDynamicFovKeepsHistory(){
    State s;s.productMode=true;CHECK(Seed(s,8));
    float fov=58;
    const FI::FrameKind kinds[]={FI::FrameKind::Warmup,FI::FrameKind::Warmup,
        FI::FrameKind::Candidate,FI::FrameKind::Candidate};
    for(unsigned i=0;i<4;++i){
        fov+=.7f;
        Frame f;f.source={8+i,5.02+i*.015625,901,false};auto camera=Camera(fov);
        CHECK(Boundary(s,&f,camera,202+i));
        CHECK(s.stream->resets==0&&s.historyResetCount==0);
        CHECK(s.productHistoryEpisode==0&&s.productHistoryDiscontinuities==0);
        CHECK(s.stream->reservation.kind==kinds[i]);
        CHECK(s.stream->finish());Frozen(s,f,camera,true);
    }
    return true;
}
static bool ProjectionChangeResetsWithoutFailure(){
    State fov;fov.productMode=true;CHECK(Seed(fov));
    Frame switched;switched.source={8,5.02,901,false};auto tenDegree=Camera(68);
    CHECK(Boundary(fov,&switched,tenDegree,202));
    CHECK(fov.stream->resets==1&&fov.historyResetCount==1);
    CHECK(fov.stream->reservation.kind==FI::FrameKind::Seed);
    CHECK(fov.productHistoryEpisode==1&&fov.productHistoryDiscontinuities==0);
    CHECK([fov.lastHistoryReset[@"reason"] isEqual:@"projection-change"]);

    State topology;topology.productMode=true;CHECK(Seed(topology));
    Frame offCenter;offCenter.source={8,5.02,901,false};auto changed=Camera();
    changed.viewToClip.columns[2].x=.02f;
    CHECK(Boundary(topology,&offCenter,changed,202));
    CHECK(topology.stream->resets==1&&topology.stream->reservation.kind==FI::FrameKind::Seed);
    CHECK(topology.productHistoryEpisode==1&&topology.productHistoryDiscontinuities==0);
    return true;
}
static bool CloseUpProjectionResetsAsNormalChange(){
    State s;s.productMode=true;CHECK(Seed(s));
    Frame f;f.source={8,5.02,901,false};auto camera=UltimateCamera();
    CHECK(FI::Existing::ProjectionMatchesCamera(camera));
    const uint64_t previousEpisode=s.productHistoryEpisode;
    CHECK(Boundary(s,&f,camera,202));
    CHECK(s.rejected==0);
    CHECK(std::abs(s.stream->currentCamera.nearPlane-.01f)<1.e-6f);
    CHECK(std::abs(s.stream->currentCamera.farPlane-5000.0097f)<.02f);
    CHECK(s.stream->resets==1&&s.historyResetCount==1);
    CHECK(s.stream->reservation.kind==FI::FrameKind::Seed);
    CHECK([s.lastHistoryReset[@"reason"] isEqual:@"projection-change"]);
    CHECK(s.productHistoryEpisode>=previousEpisode);
    CHECK(s.productHistoryDiscontinuities==0);
    return true;
}
static bool ProjectionContinuityBoundaries(){
    State inside;inside.productMode=true;CHECK(Seed(inside));
    Frame nearby;nearby.source={8,5.02,901,false};
    CHECK(Boundary(inside,&nearby,Camera(60.95f),202));
    CHECK(inside.stream->resets==0&&inside.historyResetCount==0);
    CHECK(inside.stream->reservation.kind==FI::FrameKind::Warmup);

    State beyond;beyond.productMode=true;CHECK(Seed(beyond));
    Frame changed;changed.source={8,5.02,901,false};
    CHECK(Boundary(beyond,&changed,Camera(61.1f),202));
    CHECK(beyond.stream->resets==1&&beyond.stream->reservation.kind==FI::FrameKind::Seed);
    CHECK(beyond.productHistoryDiscontinuities==0);
    return true;
}
static bool InvalidGpuPerspectiveRejectsAndCounts(){
    for(unsigned variant=0;variant<8;++variant){
        State s;s.productMode=true;CHECK(Seed(s));
        Frame f;f.source={8,5.02,901,false};auto camera=Camera();
        switch(variant){
            case 0:camera.viewToClip.columns[0].x*=1.1f;break;
            case 1:camera.viewToClip.columns[1].y*=-1;break;
            case 2:camera.viewToClip.columns[2].w=0;break;
            case 3:camera.viewToClip.columns[3].z=0;break;
            case 4:camera.viewToClip.columns[0].x=NAN;break;
            case 5:camera.viewToClip.columns[2].x=NAN;break;
            case 6:camera.viewToClip.columns[1].x=.1f;break;
            case 7:camera.viewToClip.columns[3].w=-1;break;
        }
        CHECK(!Boundary(s,&f,camera,202));
        CHECK([s.projectionGateRejection[@"reason"] isEqual:@"invalid-gpu-perspective"]);
        CHECK(s.rejected==1&&s.stream->resets==1&&s.historyResetCount==1);
        CHECK(s.productHistoryEpisode==1&&s.productHistoryDiscontinuities==1);
    }
    return true;
}
static bool ProjectionRecoveryClearsMalformedStreak(){
    State s;s.productMode=true;CHECK(Seed(s));
    auto malformed=Camera();
    malformed.viewToClip.columns[0].x*=1.1f;
    for(unsigned i=0;i<3;++i){
        Frame f;f.source={8+i,5.02+i*.02,901,false};
        CHECK(!Boundary(s,&f,malformed,202+i));
        CHECK([s.projectionGateRejection[@"reason"] isEqual:@"invalid-gpu-perspective"]);
        CHECK(s.productPreviousProjectionInvalid);
        CHECK(s.productHistoryDiscontinuities==i+1);
    }
    CHECK(s.stream->resets==3&&s.historyResetCount==3&&s.productHistoryEpisode==3);

    Frame recovered;recovered.source={11,5.08,901,false};auto camera=Camera();
    CHECK(Boundary(s,&recovered,camera,205));
    CHECK(!s.productPreviousProjectionInvalid);
    CHECK(s.productHistoryDiscontinuities==0);
    CHECK(s.stream->resets==3&&s.stream->reservation.kind==FI::FrameKind::Seed);
    CHECK(s.stream->finish());Frozen(s,recovered,camera,true);

    Frame again;again.source={12,5.10,901,false};
    CHECK(!Boundary(s,&again,malformed,206));
    CHECK(s.productPreviousProjectionInvalid);
    CHECK(s.productHistoryEpisode==4&&s.productHistoryDiscontinuities==1);
    return true;
}
static bool OnlyConsecutiveUnexpectedHistoryBreaksCount(){
    State scene;scene.productMode=true;CHECK(Seed(scene,12));
    const auto camera=Camera();
    for(unsigned i=0;i<5;++i){
        Frame f;f.source={8+i,5.02+i*.02,902+i,false};
        CHECK(Boundary(scene,&f,camera,202+i));
        CHECK(scene.stream->reservation.kind==FI::FrameKind::Seed);
        CHECK(scene.stream->finish());Frozen(scene,f,camera,true);
        CHECK(scene.productHistoryDiscontinuities==0);
    }
    CHECK(scene.productHistoryEpisode==5&&scene.productInWarmup);
    State stalled;stalled.productMode=true;CHECK(Seed(stalled,12));
    for(unsigned i=0;i<3;++i){
        Frame f;f.source={6-i,5.02+i*.02,901,false};
        CHECK(Boundary(stalled,&f,camera,202+i));
        CHECK(stalled.stream->finish());Frozen(stalled,f,camera,true);
    }
    CHECK(stalled.productHistoryDiscontinuities==3&&stalled.productHistoryEpisode==3);
    return true;
}
int main(){@autoreleasepool{
    const bool okay=StreamLimitsMatchFourSourceDesign()&&
        RecoverAndRewarmWithoutRenewingBudget()&&NormalDeltaKeepsHistory()&&ProductSub100msKeepsHistory()&&
        ProductOrdinalGapWithSaneTimeKeepsHistory()&&
        DoNotHideOtherDiscontinuities()&&UIOrdinalSkipReseedsOnlyAfterFinishedSource()&&
        OriginalDeadlineAndQueueStillEnforced()&&BattleDynamicFovKeepsHistory()&&
        ProjectionChangeResetsWithoutFailure()&&CloseUpProjectionResetsAsNormalChange()&&ProjectionContinuityBoundaries()&&
        InvalidGpuPerspectiveRejectsAndCounts()&&ProjectionRecoveryClearsMalformedStreak()&&
        OnlyConsecutiveUnexpectedHistoryBreaksCount();
    if(okay)std::puts("PASS actual bridge recovery/projection gates: four-source limits, ultimate close-up projection-change, battle FOV history, malformed-GPU streak reset, finite budget/deadline and source discontinuities");
    return okay?0:1;
}}
'''


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--report", required=True)
    ap.add_argument("--mutations", action="store_true")
    args = ap.parse_args()
    bridge = BRIDGE.read_text()
    source_checks = {
        "livePlaneGateUsesExistingNamespace": "FI::Existing::LiveGPUReversedZPlanes(" in bridge,
    }
    history_reset = bridge.split("static UFRFG_AVAILABLE void NoteProductHistoryResetLocked", 1)[1].split(
        "static UFRFG_AVAILABLE void BeforeFinal(", 1)[0]
    history_helpers = ("static void NoteProductHistoryResetLocked" + history_reset).replace(
        "UFRFG_AVAILABLE ", "")
    harness_template = HARNESS.replace("/*ACTUAL_HISTORY_RESET*/", "/*ACTUAL_HISTORY_HELPERS*/")
    harness = harness_template.replace("/*ACTUAL_HISTORY_HELPERS*/", history_helpers)
    body = bridge.split("static UFRFG_AVAILABLE void BeforeFinal(", 1)[1]
    marker = "NSError* error=nil;bool okay=false;"
    perspective_signature = "const float fieldAspect=float(frame->source.fieldWidth)"
    perspective_start = body.index(perspective_signature)
    perspective_end = body.index(marker, perspective_start)
    perspective_gate = body[perspective_start:perspective_end].rstrip().replace("return;", "return false;")
    fragment = body.split(marker, 1)[1].split("    if(!okay){", 1)[0]
    fragment = "    NSError* error=nil;bool okay=false;" + fragment
    def assemble(history, perspective, freeze_fragment):
        source = harness_template.replace("/*ACTUAL_HISTORY_HELPERS*/", history)
        source = source.replace("/*ACTUAL_PERSPECTIVE_GATE*/", perspective)
        return source.replace("/*ACTUAL_BRIDGE_FRAGMENT*/", freeze_fragment)

    base = assemble(history_helpers, perspective_gate, fragment)
    common = ["xcrun", "--sdk", "macosx", "clang++", "-std=c++17", "-fobjc-arc", "-Wall", "-Wextra", "-Werror",
              "-I", str(ROOT / "tools")]
    frameworks = ["-framework", "Foundation", "-framework", "Metal", "-framework", "QuartzCore", "-weak_framework", "MetalFX"]
    runs = []
    with tempfile.TemporaryDirectory(prefix="ufr-fg-timegap-") as td:
        work = Path(td)

        def run(name, source, extra, syntax=False):
            mm = work / (name + ".mm")
            mm.write_text(source)
            binary = work / name
            command = common + extra + [str(mm)] + (["-fsyntax-only"] if syntax else frameworks + ["-o", str(binary)])
            compiled = subprocess.run(command, text=True, capture_output=True, timeout=60)
            row = {"name": name, "compileExit": compiled.returncode, "compilerOutput": (compiled.stdout + compiled.stderr)[-5000:]}
            if not syntax and compiled.returncode == 0:
                executed = subprocess.run([str(binary)], text=True, capture_output=True, timeout=12, env=os.environ.copy())
                row.update(runExit=executed.returncode, stdout=executed.stdout, stderr=executed.stderr)
            runs.append(row)
            return row

        first = run("O0", base, ["-target", "arm64-apple-macos27.0", "-O0"])
        if first.get("runExit") == 0:
            run("O2", base, ["-target", "arm64-apple-macos27.0", "-O2"])
            run("asan-ubsan", base, ["-target", "arm64-apple-macos27.0", "-O1", "-fsanitize=address,undefined", "-fno-omit-frame-pointer"])
            run("Catalyst", base, ["-target", "arm64-apple-ios15.0-macabi"], syntax=True)
            if args.mutations:
                projection_break = ("const bool projectionBreak=!FI::Existing::SaneCamera(camera,s.colorWidth,s.colorHeight)"
                                    "||!FI::Detail::SameProjection(s.lastFrozenCamera,camera);")
                mutations = {
                    "missing-reset": ("fragment", "s.stream->reset();", "/* removed reset */"),
                    "reset-normal-intervals": ("fragment", "s.productMode?.1:.05", "s.productMode?0:.05"),
                    "hide-unfinished-UI": ("fragment", "s.lastFinishedOrdinal==s.lastFrozenOrdinal &&", ""),
                    "hide-projection-change": ("fragment", projection_break, "const bool projectionBreak=false;"),
                    "reset-invalid-camera": ("fragment",
                                               "FI::Existing::SaneCamera(camera,s.colorWidth,s.colorHeight) &&", ""),
                    "hide-ui-ordinal-skip": ("fragment", "s.pendingUISlotSkip && s.lastFrozenOrdinal", "s.lastFrozenOrdinal"),
                    "accept-invalid-gpu-perspective": (
                        "perspective", "if(!validProjection) {", "if(false) {"),
                    "invalid-gpu-not-abnormal": (
                        "perspective", "NoteProductHistoryResetLocked(s,true);",
                        "NoteProductHistoryResetLocked(s,false);"),
                    "projection-recovery-does-not-clear": (
                        "history",
                        "if(valid&&s.productPreviousProjectionInvalid)s.productHistoryDiscontinuities=0;",
                        "if(false&&s.productPreviousProjectionInvalid)s.productHistoryDiscontinuities=0;"),
                    "count-projection-reset-as-failure": (
                        "fragment", "NoteProductHistoryResetLocked(s,ordinalRegression&&!pathBreak);",
                        "NoteProductHistoryResetLocked(s,(ordinalRegression&&!pathBreak)||projectionBreak);"),
                }
                for name, (target, old, new) in mutations.items():
                    original = {"history": history_helpers, "perspective": perspective_gate,
                                "fragment": fragment}[target]
                    if not original.count(old):
                        raise RuntimeError("Mutation boundary missing: " + name)
                    mutated_history = history_helpers.replace(old, new) if target == "history" else history_helpers
                    mutated_fragment = fragment.replace(old, new) if target == "fragment" else fragment
                    mutated_perspective = perspective_gate.replace(old, new) if target == "perspective" else perspective_gate
                    mutated = assemble(mutated_history, mutated_perspective, mutated_fragment)
                    run(name, mutated,
                        ["-target", "arm64-apple-macos27.0", "-O0"])
    positives = [r for r in runs if r["name"] in {"O0", "O2", "asan-ubsan", "Catalyst"}]
    negatives = [r for r in runs if r not in positives]
    passed = len(positives) == 4 and all(r["compileExit"] == 0 and r.get("runExit", 0) == 0 for r in positives)
    passed = passed and all(r["compileExit"] == 0 and r.get("runExit", 0) != 0 for r in negatives)
    passed = passed and all(source_checks.values())
    report = {"schema": "ufr.fg-timegap-regression.v2", "bridgeSHA256": hashlib.sha256(bridge.encode()).hexdigest(),
              "scope": "Actual bridge invalid-perspective gate and pre-freeze control flow plus actual FI CPU Policy; real inverse-Z projection fixtures, no Metal device/GPU/display result claimed.",
              "sourceChecks": source_checks, "passed": passed, "runs": runs}
    out = Path(args.report)
    out.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n")
    print(json.dumps(report, ensure_ascii=False, indent=2))
    return 0 if passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
