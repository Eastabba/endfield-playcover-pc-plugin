#!/usr/bin/env python3
"""CPU-only real presenter policy, ARC ownership and discriminating controls."""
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
    parser = argparse.ArgumentParser()
    parser.add_argument('--report', type=Path, required=True)
    args = parser.parse_args()
    root = Path(__file__).resolve().parent.parent
    resource.setrlimit(resource.RLIMIT_CORE, (0, 0))
    names = ['UFRCompletionPresent.hpp', 'completion-present-fixture.mm',
             'UFRFramePresent.hpp', 'frame-present-fixture.mm']
    report = {'scope': 'CPU-only; no Metal device, GPU work or live game',
              'sourceSHA256': {n: hashlib.sha256((root/'tools'/n).read_bytes()).hexdigest() for n in names},
              'results': {}}
    base = ['xcrun', 'clang++', '-std=c++17', '-fobjc-arc', '-fblocks',
            '-Wall', '-Wextra', '-Werror', '-Wno-unused-function']
    frameworks = ['-framework', 'Foundation', '-framework', 'Metal', '-framework', 'QuartzCore']
    with tempfile.TemporaryDirectory(prefix='ufr-completion-regression-') as tmp:
        work = Path(tmp)
        for n in names:
            shutil.copy2(root/'tools'/n, work/n)

        def run(name, flags, source='completion-present-fixture.mm', negative=False, syntax=False):
            cmd = base + flags + [source]
            if not syntax:
                cmd += frameworks + ['-o', str(work/name)]
            compiled = subprocess.run(cmd, cwd=work, capture_output=True, text=True)
            row = {'command': cmd, 'compileExit': compiled.returncode,
                   'compileOutput': compiled.stdout+compiled.stderr}
            if not compiled.returncode and not syntax:
                env = dict(os.environ, MallocNanoZone='0')
                tested = subprocess.run([str(work/name)], cwd=work, capture_output=True,
                                        text=True, env=env, timeout=15)
                row.update(runExit=tested.returncode, runOutput=tested.stdout+tested.stderr)
            row['expectedFailure'] = negative
            row['passed'] = compiled.returncode == 0 and (syntax or
                (row.get('runExit', 0) != 0 if negative else row.get('runExit', -1) == 0))
            report['results'][name] = row

        run('O0', ['-O0'])
        run('O2', ['-O2'])
        run('ASanUBSan', ['-O1', '-fsanitize=address,undefined', '-fno-omit-frame-pointer'])
        run('CatalystSyntax', ['-target', 'arm64-apple-ios15.0-macabi', '-fsyntax-only'], syntax=True)
        run('LegacyPresenter', ['-O2'], source='frame-present-fixture.mm')
        original = (work/'UFRCompletionPresent.hpp').read_text()
        guard = 'if(!cb||(cb.status!=MTLCommandBufferStatusCompleted&&cb.status!=MTLCommandBufferStatusError))return;'
        prefix, body = original.split('inline void ProducerTerminal(', 1)
        assert guard in body
        variants = {
            'MutantNonterminal': prefix+'inline void ProducerTerminal('+body.replace(guard, 'if(!cb)return;', 1),
            'MutantLIFO': original.replace('s->jobs.front()', 's->jobs.back()').replace('s->jobs.pop_front()', 's->jobs.pop_back()'),
            'MutantDuplicateGPU': original.replace('if(alreadyDone)return;alreadyDone=true;', 'alreadyDone=true;'),
        }
        for name, source in variants.items():
            assert source != original
            (work/'UFRCompletionPresent.hpp').write_text(source)
            run(name, ['-O0'], negative=True)
        (work/'UFRCompletionPresent.hpp').write_text(original)
    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps(report, indent=2)+'\n')
    for name, row in report['results'].items():
        print(name, 'PASS' if row['passed'] else 'FAIL',
              'compile', row['compileExit'], 'run', row.get('runExit', 'syntax'))
        if not row['passed']:
            print(row['compileOutput'], row.get('runOutput', ''))
    return 0 if all(r['passed'] for r in report['results'].values()) else 1


if __name__ == '__main__':
    raise SystemExit(main())
