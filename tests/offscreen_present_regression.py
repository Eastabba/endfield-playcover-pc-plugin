#!/usr/bin/env python3
"""CPU-only real offscreen presenter with discriminating ownership controls."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import resource
import shutil
import subprocess
import tempfile


def main():
    parser=argparse.ArgumentParser()
    parser.add_argument('--report',type=Path,required=True)
    args=parser.parse_args()
    root=Path(__file__).resolve().parent.parent
    resource.setrlimit(resource.RLIMIT_CORE,(0,0))
    names=['UFROffscreenPresent.hpp','UFRFramePacer.hpp','offscreen-present-fixture.mm','UFRCompletionPresent.hpp',
           'UFRFramePresent.hpp','frame-present-fixture.mm']
    report={'scope':'CPU-only: no Metal device, GPU execution or game interaction',
            'sourceSHA256':{n:hashlib.sha256((root/'tools'/n).read_bytes()).hexdigest() for n in names},'results':{}}
    base=['xcrun','clang++','-std=c++17','-fobjc-arc','-fblocks','-Wall','-Wextra','-Werror','-Wno-unused-function']
    with tempfile.TemporaryDirectory(prefix='ufr-offscreen-regression-',dir='/tmp') as tmp:
        work=Path(tmp)
        for n in names:shutil.copy2(root/'tools'/n,work/n)

        def run(name,flags,source='offscreen-present-fixture.mm',negative=False,syntax=False):
            cmd=base+flags+[source]
            if not syntax:cmd+=['-framework','Foundation','-framework','Metal','-framework','QuartzCore','-o',str(work/name)]
            c=subprocess.run(cmd,cwd=work,capture_output=True,text=True)
            row={'command':cmd,'compileExit':c.returncode,'compileOutput':c.stdout+c.stderr,'expectedFailure':negative}
            if c.returncode==0 and not syntax:
                p=subprocess.run([str(work/name)],cwd=work,capture_output=True,text=True,
                                 env=dict(os.environ,MallocNanoZone='0'),timeout=15)
                row.update(runExit=p.returncode,runOutput=p.stdout+p.stderr)
            row['passed']=c.returncode==0 and (syntax or (row.get('runExit',0)!=0 if negative else row.get('runExit',-1)==0))
            report['results'][name]=row

        run('O0',['-O0'])
        run('O2',['-O2'])
        run('ASanUBSan',['-O1','-fsanitize=address,undefined','-fno-omit-frame-pointer'])
        run('CatalystSyntax',['-target','arm64-apple-ios15.0-macabi','-fsyntax-only'],syntax=True)
        run('LegacyPresenter',['-O2'],source='frame-present-fixture.mm')
        original=(work/'UFROffscreenPresent.hpp').read_text()
        guard='if(!cb||(cb.status!=MTLCommandBufferStatusCompleted&&cb.status!=MTLCommandBufferStatusError))return;'
        prefix,producer=original.split('inline void ProducerTerminal(',1)
        variants={
            'MutantProducerNonterminal':prefix+'inline void ProducerTerminal('+producer.replace(guard,'if(!cb)return;',1),
            'MutantLIFO':original.replace('s->jobs.front()','s->jobs.back()').replace('s->jobs.pop_front()','s->jobs.pop_back()'),
            'MutantEarlyReadRelease':original.replace('r.presentGPUDone+r.copyAbandoned>=unsigned(r.generatedSubmitted)+unsigned(r.realSubmitted)','true'),
            'MutantAsyncReference':original.replace('inline void Drain(std::shared_ptr<State> s)','inline void Drain(const std::shared_ptr<State>& s)'),
            'MutantCopyNonterminal':original.replace('if(!cb||(cb.status!=MTLCommandBufferStatusCompleted&&cb.status!=MTLCommandBufferStatusError))return;\n        if(hold->terminal','if(!cb)return;\n        if(hold->terminal'),
            'MutantImmediateUnpresentedStop':original.replace('kMaximumConsecutiveUnpresented=16','kMaximumConsecutiveUnpresented=1'),
            'MutantImmediateProductPairTimingStop':original.replace(
                'kMaximumConsecutiveProductPairTimingFailures=6',
                'kMaximumConsecutiveProductPairTimingFailures=1'),
            'MutantUnboundedProductPairTimingLogs':original.replace(
                'kMaximumPairTimingLogs=16','kMaximumPairTimingLogs=100000'),
            'MutantGuardedFaultTreatedAsGenerated':original.replace(
                'timing->gpuFailed.load(std::memory_order_acquire)','false'),
            'MutantFinitePairTimingTolerated':original.replace(
                'terminal=!softSkip&&disposition==PairTimingDisposition::HardFailure;',
                'terminal=false;'),
            'MutantPacerLastOwnerOnWorker':original.replace(
                'auto draining = std::move(state_);','return;\n            auto draining = std::move(state_);'),
        }
        for name,source in variants.items():
            assert source!=original,name
            (work/'UFROffscreenPresent.hpp').write_text(source)
            run(name,['-O0'],negative=True)
        (work/'UFROffscreenPresent.hpp').write_text(original)
    args.report.parent.mkdir(parents=True,exist_ok=True)
    args.report.write_text(json.dumps(report,indent=2)+'\n')
    for name,row in report['results'].items():
        print(name,'PASS' if row['passed'] else 'FAIL','compile',row['compileExit'],'run',row.get('runExit','syntax'))
        if not row['passed']:print(row['compileOutput'],row.get('runOutput',''))
    return 0 if all(row['passed'] for row in report['results'].values()) else 1


if __name__=='__main__':raise SystemExit(main())
