#!/usr/bin/env python3
"""Exercise the production report writer with a long finite-run snapshot."""
import argparse
import hashlib
import json
from pathlib import Path
import resource
import subprocess
import tempfile


FIXTURE = r'''
#import <Foundation/Foundation.h>
#include <unistd.h>
#include <cassert>
#include <cstdarg>
#if __has_include("UFRGameFGReport.hpp")
#include "UFRGameFGReport.hpp"
#endif
#define UFRFG_AVAILABLE
struct State { NSString* tag; NSDictionary* terminalPresentation=nil; };
static NSDictionary* report;
static NSString* outputDirectory;
static NSDictionary* StatusLocked(State&) { return report; }
static NSDictionary* StatusLocked(State&, bool detailed) {
    if (detailed) return report;
    NSMutableDictionary* summary=[report mutableCopy];
    if ([report[@"presentation"] isKindOfClass:[NSDictionary class]]) {
        NSMutableDictionary* presentation=[report[@"presentation"] mutableCopy];
        presentation[@"observations"]=[NSMutableArray array];
        presentation[@"pairs"]=[NSMutableArray array];
        summary[@"presentation"]=presentation;
    }
    summary[@"frames"]=[NSMutableArray array];
    summary[@"reportCompleteness"]=@"active-summary";
    summary[@"reportDetail"]=@"active-aggregate";
    return summary;
}
static NSString* FixtureDirectory() { return outputDirectory; }
static void ULog(const char*,...) {}
#define NSTemporaryDirectory FixtureDirectory
PRODUCTION_WRITER
#undef NSTemporaryDirectory
static NSDictionary* ReadReport() {
    NSData* data=[NSData dataWithContentsOfFile:[outputDirectory stringByAppendingPathComponent:@"ufr-game-fg.status.json"]];
    assert(data && "long-run terminal status must not disappear at the byte cap");
    assert(data.length<=1024*1024);
    NSDictionary* decoded=[NSJSONSerialization JSONObjectWithData:data options:0 error:nullptr];
    assert(decoded && [decoded[@"status"] isEqual:@"FINISHED"]);
    assert([decoded[@"pid"] intValue]==getpid());
    return decoded;
}
static void Clear() {
    for(NSString* file in [[NSFileManager defaultManager] contentsOfDirectoryAtPath:outputDirectory error:nullptr])
        [[NSFileManager defaultManager] removeItemAtPath:[outputDirectory stringByAppendingPathComponent:file] error:nullptr];
}
int main(int argc,const char** argv) { @autoreleasepool {
    assert(argc==2);outputDirectory=[NSString stringWithUTF8String:argv[1]];
    State state{@"longReport"};
    report=@{@"schema":@"ufr.game-fg.v1",@"pid":@(getpid()),@"tag":state.tag,@"status":@"FINISHED",
        @"failure":[NSNull null],@"selected":@1800,@"completed":@1800,@"rejected":@0,
        @"qualityAccepted":@NO,@"sustained120Verified":@NO};
    WriteLocked(state);assert([ReadReport()[@"completed"] intValue]==1800);Clear();
    NSMutableArray* observations=[NSMutableArray array];
    NSString* padding=[@"x" stringByPaddingToLength:320 withString:@"x" startingAtIndex:0];
    for(int i=0;i<10000;i++)[observations addObject:@{@"sourceOrdinal":@(i),@"actualPresentedHostTime":@(i/120.0),@"payload":padding}];
    NSMutableDictionary* large=[report mutableCopy];
    large[@"presentation"]=@{@"observations":observations,@"presentedCallbacks":@10000,
        @"actualPresentedHz":@120,@"presentQueueGPUCompleted":@10000,@"presentQueueGPUErrors":@0,
        @"ownAllocatedBytes":@0,@"borrowedSlots":@0,@"pendingPairs":@0};
    state.terminalPresentation=@{};report=large;WriteLocked(state);NSDictionary* decoded=ReadReport();
    assert([decoded[@"presentation"][@"presentedCallbacks"] intValue]==10000);
    assert([decoded[@"presentation"][@"actualPresentedHz"] intValue]==120);
    assert([decoded[@"presentation"][@"ownAllocatedBytes"] intValue]==0);
    assert(![decoded[@"qualityAccepted"] boolValue] && ![decoded[@"sustained120Verified"] boolValue]);
    NSArray* sampled=decoded[@"presentation"][@"observations"];
    assert(sampled.count>0 && sampled.count<10000);
    assert([sampled[0][@"sourceOrdinal"] intValue]==0 && [sampled.lastObject[@"sourceOrdinal"] intValue]==9999);
    assert([decoded[@"reportArraySamples"][@"presentation.observations"][@"originalCount"] intValue]==10000);
    assert([decoded[@"reportArraySamples"][@"presentation.observations"][@"omittedCount"] unsignedIntegerValue]==10000-sampled.count);
    assert(observations.count==10000 && ((NSArray*)report[@"presentation"][@"observations"]).count==10000);
    Clear();
    // Active reports retain aggregate counters while avoiding a full JSON walk
    // of live presentation observations. The source object remains untouched
    // so the terminal snapshot can still retain evidence.
    state.terminalPresentation=nil;report=large;WriteLocked(state);decoded=ReadReport();
    assert([decoded[@"reportDetail"] isEqual:@"active-aggregate"]);
    assert([decoded[@"presentation"][@"presentedCallbacks"] intValue]==10000);
    assert([decoded[@"presentation"][@"observations"] count]==0);
    assert([decoded[@"frames"] count]==0);
    assert(((NSArray*)report[@"presentation"][@"observations"]).count==10000);
    Clear();
    state.terminalPresentation=@{};
    large=[report mutableCopy];large[@"unexpectedHugeField"]=[@"z" stringByPaddingToLength:2*1024*1024 withString:@"z" startingAtIndex:0];
    report=large;WriteLocked(state);decoded=ReadReport();
    assert([decoded[@"reportCompleteness"] isEqual:@"serialization-fallback"] && decoded[@"reportWriteFailure"]);
    assert([decoded[@"selected"] intValue]==1800 && [decoded[@"failure"] isEqual:[NSNull null]]);
    assert(![decoded[@"sustained120Verified"] boolValue]);Clear();
    puts("production FG writer: small, sampled long run, explicit oversized fallback PASS");
} }
'''


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--report',type=Path,required=True)
    args=parser.parse_args()
    root=Path(__file__).resolve().parent.parent
    source=(root/'tools/UFRGameFrameBridge.hpp').read_text()
    writer=source.split('static UFRFG_AVAILABLE void WriteLocked(State& s) {',1)[1].split('static FG::Config ProductConfig',1)[0]
    writer='static UFRFG_AVAILABLE void WriteLocked(State& s) {'+writer
    resource.setrlimit(resource.RLIMIT_CORE,(0,0))
    result={'scope':'CPU-only production report writer, no game or GPU interaction',
            'bridgeSHA256':hashlib.sha256(source.encode()).hexdigest(),'results':{}}
    with tempfile.TemporaryDirectory(prefix='ufr-fg-report-') as temp:
        work=Path(temp);(work/'fixture.mm').write_text(FIXTURE.replace('PRODUCTION_WRITER',writer))
        (work/'reports').mkdir()
        for name,flags in [('O0',['-O0']),('O2',['-O2']),('ASanUBSan',['-O1','-fsanitize=address,undefined']),
                           ('CatalystSyntax',['-target','arm64-apple-ios15.0-macabi','-fsyntax-only'])]:
            command=['xcrun','clang++','-std=c++17','-fobjc-arc','-fblocks','-Wall','-Wextra','-Werror','-Wno-unused-function',
                     '-I',str(root/'tools')]+flags+[str(work/'fixture.mm')]
            syntax=name=='CatalystSyntax'
            if not syntax:command+=['-framework','Foundation','-o',str(work/name)]
            build=subprocess.run(command,capture_output=True,text=True)
            row={'compileExit':build.returncode,'compileOutput':build.stdout+build.stderr}
            if build.returncode==0 and not syntax:
                run=subprocess.run([str(work/name),str(work/'reports')],capture_output=True,text=True,timeout=20)
                row.update(runExit=run.returncode,runOutput=run.stdout+run.stderr)
            row['passed']=build.returncode==0 and (syntax or row.get('runExit')==0)
            result['results'][name]=row
            print(name,'PASS' if row['passed'] else 'FAIL',row['compileExit'],row.get('runExit','syntax'))
    args.report.write_text(json.dumps(result,indent=2)+'\n')
    return 0 if all(r['passed'] for r in result['results'].values()) else 1


if __name__=='__main__':raise SystemExit(main())
