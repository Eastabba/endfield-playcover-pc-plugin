#!/usr/bin/env python3
"""Run the local Il2CppDumper with isolated, workspace-only output."""
import argparse
from datetime import datetime
import json
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parent.parent
BIN = ROOT / 'tools/il2cppdumper/bin/Il2CppDumper'
OUTPUT = ROOT / 'analysis/il2cppdumper'


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('binary', type=Path, help='UnityFramework or another IL2CPP binary')
    parser.add_argument('metadata', type=Path, help='matching global-metadata.dat')
    parser.add_argument('--name', default=datetime.now().strftime('%Y%m%d-%H%M%S-%f'),
                        help='new directory name under analysis/il2cppdumper')
    args = parser.parse_args()
    if args.name in ('', '.', '..') or Path(args.name).name != args.name:
        parser.error('--name must be a single directory name')
    for source in (args.binary, args.metadata):
        if not source.is_file():
            parser.error(f'input file does not exist: {source}')
    with args.metadata.open('rb') as stream:
        if stream.read(4) != bytes.fromhex('af1bb1fa'):
            parser.error('metadata magic is invalid; encrypted/custom metadata needs separate analysis')
    # Resolve existing symlinks before creating anything, including the output root.
    output = (OUTPUT / args.name).resolve()
    expected = ROOT / 'analysis/il2cppdumper' / args.name
    if output != expected or any(part.lower() == 'vfs' or part.lower().endswith('.app')
                                 for part in output.parts):
        parser.error('output path must remain inside the dedicated workspace directory without symlinks')
    if output.exists():
        parser.error(f'output already exists: {output}')
    output.mkdir(parents=True)
    command = [str(BIN), str(args.binary.resolve()), str(args.metadata.resolve()), str(output)]
    (output / 'invocation.json').write_text(json.dumps({'command': command}, indent=2) + '\n')
    try:
        with (output / 'run.log').open('w') as log:
            result = subprocess.run(command, cwd=output, stdin=subprocess.DEVNULL,
                                    stdout=log, stderr=subprocess.STDOUT, timeout=600)
    except (OSError, subprocess.TimeoutExpired) as error:
        print(f'Il2CppDumper failed: {error}; evidence: {output}', file=sys.stderr)
        return 1
    # Upstream catches exceptions and may exit zero; require real dump artifacts.
    success = result.returncode == 0 and all(
        (output / name).is_file() and (output / name).stat().st_size > 0
        for name in ('dump.cs', 'script.json'))
    print(f'{"SUCCESS" if success else "FAILED"}: {output}')
    if not success:
        print((output / 'run.log').read_text(errors='replace')[-6000:], file=sys.stderr)
    return 0 if success else 1


if __name__ == '__main__':
    sys.exit(main())
